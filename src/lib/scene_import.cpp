#include "scene_import.h"
#include "skeletal_model.h"
#include "skeletal_tools.h"
#include "morph_model.h"
#include "normals.h"
#include "et_armature.h"

#include <glm/gtx/matrix_decompose.hpp>
#include <algorithm>
#include <cctype>
#include <limits>

namespace mt::model::import {

	bool isTagName(const std::string &name)
	{
		return name.size() >= 4 && std::equal(name.begin(), name.begin() + 4, "tag_", [](char a, char b) { return std::tolower(a) == b; });
	}

	void placeBoneTags(Scene &scene, const std::vector<glm::mat4> &rest)
	{
		if (rest.size() != scene.nodes.size())
		{
			throw mt_ex("The rest pose does not have every node");
		}

		for (size_t i = 0; i < scene.nodes.size(); i++)
		{
			Node &node = scene.nodes[i];
			if (node.boneTag && node.parent >= 0 && node.parent < int(i))
			{
				const auto parent = size_t(node.parent);
				node.bind = scene.nodes[parent].bind * glm::inverse(rest[parent]) * rest[i];
			}
		}
	}

	namespace {
		/*! Applies the scene's axis and unit conversion */
		struct Conversion {
			glm::mat3 rotation;
			float scale;

			[[nodiscard]] glm::vec3 position(const glm::vec3 &pos) const
			{
				return rotation * pos * scale;
			}

			[[nodiscard]] glm::vec3 direction(const glm::vec3 &dir) const
			{
				glm::vec3 out = rotation * dir;
				float length = glm::length(out);
				return length > 0.0f ? out / length : out;
			}

			/**
			 * Rigid part of a world transform, converted. Scaling in the transform is dropped (bones can not scale).
			 */
			[[nodiscard]] Point point(const glm::mat4 &world) const
			{
				glm::vec3 scaleOut, translation, skew;
				glm::vec4 perspective;
				glm::quat orientation;
				if (!glm::decompose(world, scaleOut, orientation, translation, skew, perspective))
				{
					throw mt_ex("Invalid node transform");
				}

				// Mirrored transforms decompose with a negative scale, keep the rotation proper
				orientation = glm::normalize(orientation);

				glm::quat axis = glm::quat_cast(rotation);
				return {position(translation), glm::normalize(axis * orientation * glm::inverse(axis))};
			}
		};

		void checkFrames(const Scene &scene)
		{
			for (const auto &node : scene.nodes)
			{
				if (!node.frames.empty() && int(node.frames.size()) != scene.numFrames)
				{
					throw mt_ex("Node " + node.name + " does not have every frame");
				}
			}

			for (size_t i = 0; i < scene.nodes.size(); i++)
			{
				if (scene.nodes[i].parent >= int(i))
				{
					throw mt_ex("Node " + scene.nodes[i].name + " comes before its parent");
				}
			}
		}

		/**
		 * Does a bone keep its place and rotation on its parent bone in every frame? A bone tag is fixed to its bone, so
		 * only such a bone becomes one without losing its own animation.
		 */
		bool fixedOnParent(const skeletal::SkeletalModel &model, int index)
		{
			constexpr float DISTANCE_TOLERANCE = 0.01f; // game units
			constexpr float ROTATION_TOLERANCE = 1e-5f; // 1 - |dot| of the quaternions, about 0.5 degrees

			const auto &joint = model.joints.at(size_t(index));
			if (joint.parentId < 0)
			{
				return false;
			}

			const auto &parent = model.joints.at(size_t(joint.parentId));
			auto local = [](const Point &bone, const Point &parentBone) {
				const glm::quat inverse = glm::inverse(parentBone.rotation);
				return Point{inverse * (bone.location - parentBone.location), glm::normalize(inverse * bone.rotation)};
			};

			const Point rest = local(joint, parent);
			for (size_t frame = 0; frame < joint.frames.size() && frame < parent.frames.size(); frame++)
			{
				const Point posed = local(joint.frames[frame], parent.frames[frame]);
				if (glm::distance(posed.location, rest.location) > DISTANCE_TOLERANCE
					|| 1.0f - std::abs(glm::dot(posed.rotation, rest.rotation)) > ROTATION_TOLERANCE)
				{
					return false;
				}
			}
			return true;
		}

		Model *toSkeletal(Scene &scene, const Conversion &convert)
		{
			auto model = std::make_unique<skeletal::SkeletalModel>();
			model->name = scene.name;
			model->hasBindPose = true;

			for (const auto &node : scene.nodes)
			{
				skeletal::Joint joint;
				joint.name = node.name;
				joint.parentId = node.parent;
				static_cast<Point &>(joint) = convert.point(node.bind);

				for (int frame = 0; frame < scene.numFrames; frame++)
				{
					joint.frames.push_back(node.frames.empty() ? convert.point(node.bind) : convert.point(node.frames[frame]));
				}

				model->joints.push_back(joint);
			}

			for (auto &source : scene.meshes)
			{
				skeletal::Mesh mesh;
				mesh.name = source.name;
				mesh.materialName = source.material;
				mesh.tris = source.tris;

				std::vector<glm::vec3> normals;
				for (const auto &vert : source.vertices)
				{
					skeletal::SkeletalVertex out;
					out.pos = convert.position(vert.pos);
					out.tex = vert.tex;
					out.startWeight = int(mesh.weights.size());

					float total = 0;
					for (const auto &influence : vert.influences)
					{
						if (influence.weight > 0.0f)
						{
							total += influence.weight;
						}
					}

					for (const auto &influence : vert.influences)
					{
						if (influence.weight <= 0.0f)
						{
							continue;
						}

						if (influence.node < 0 || influence.node >= int(model->joints.size()))
						{
							throw mt_ex("Vertex has a weight for an invalid bone: " + std::to_string(influence.node));
						}

						// Our weights are positions in the (rigid) bone space
						const Point &bone = model->joints[influence.node];
						glm::vec3 local = glm::inverse(bone.rotation) * (out.pos - bone.location);
						mesh.weights.push_back({influence.node, influence.weight / total, local});
						out.weightCount++;
					}

					if (out.weightCount == 0)
					{
						throw mt_ex("Mesh " + source.name + " has a vertex that is not bound to a bone");
					}

					mesh.vertices.push_back(out);
					normals.push_back(convert.direction(vert.normal));
				}

				for (const auto &tri : mesh.tris)
				{
					for (int i = 0; i < 3; i++)
					{
						if (tri[i] < 0 || tri[i] >= int(mesh.vertices.size()))
						{
							throw mt_ex("Mesh " + source.name + " has a triangle pointing to an invalid vertex");
						}
					}
				}

				setNormals(*model, mesh, normals, FRAME_BIND_POSE);
				model->meshes.push_back(std::move(mesh));
			}

			skeletal::optimizeVertices(*model);
			for (auto &mesh : model->meshes)
			{
				mesh.minLod = int(mesh.vertices.size());
			}

			et::markTagBones(*model);
			et::applyDefaultJointInformation(*model);
			// Torso settings from the file override the defaults
			for (size_t i = 0; i < scene.nodes.size() && i < model->joints.size(); i++)
			{
				if (scene.nodes[i].torsoWeight >= 0.0f)
				{
					if (scene.nodes[i].torsoWeight > 1.0f)
					{
						throw mt_ex("Bone " + scene.nodes[i].name
									+ " has a torso weight over 1: " + std::to_string(scene.nodes[i].torsoWeight));
					}
					model->joints[i].torsoWeight = scene.nodes[i].torsoWeight;
				}
				if (scene.nodes[i].torsoParent)
				{
					model->torsoParent = int(i);
				}
			}

			// Tags that are no bones in the file become bone tags, last first so the indices still match the nodes
			for (int i = std::min(int(scene.nodes.size()), int(model->joints.size())) - 1; i >= 0; i--)
			{
				if (scene.nodes[size_t(i)].boneTag && fixedOnParent(*model, i))
				{
					skeletal::bakeTag(*model, i);
				}
			}

			if (scene.numFrames > 0)
			{
				skeletal::calculateBounds(*model);
			}

			return model.release();
		}

		Model *toMorph(Scene &scene, const Conversion &convert)
		{
			auto model = std::make_unique<morph::MorphModel>();
			model->name = scene.name;

			const int numFrames = std::max(scene.numFrames, 1);
			model->frames.resize(size_t(numFrames));

			for (auto &source : scene.meshes)
			{
				morph::Mesh mesh;
				mesh.name = source.name;
				mesh.materialName = source.material;
				mesh.tris = source.tris;

				for (const auto &vert : source.vertices)
				{
					mesh.texCoords.push_back(vert.tex);
				}

				for (int frame = 0; frame < numFrames; frame++)
				{
					const bool animated = frame < int(source.framePositions.size());
					std::vector<morph::FrameVertex> vertices(source.vertices.size());

					for (size_t v = 0; v < source.vertices.size(); v++)
					{
						glm::vec3 pos = animated ? source.framePositions[frame].at(v) : source.vertices[v].pos;
						glm::vec3 normal = animated ? source.frameNormals[frame].at(v) : source.vertices[v].normal;
						vertices[v] = {convert.position(pos), convert.direction(normal)};
					}

					mesh.frames.push_back(std::move(vertices));
				}

				model->meshes.push_back(std::move(mesh));
			}

			for (int tag : scene.tags)
			{
				const Node &node = scene.nodes.at(size_t(tag));
				morph::Tag out;
				out.name = node.name;
				for (int frame = 0; frame < numFrames; frame++)
				{
					out.frames.push_back(convert.point(node.frames.empty() ? node.bind : node.frames[frame]));
				}
				model->tags.push_back(out);
			}

			// Frame bounds from the vertices
			for (int frame = 0; frame < numFrames; frame++)
			{
				glm::vec3 min{std::numeric_limits<float>::max()}, max{std::numeric_limits<float>::lowest()};
				bool any = false;
				for (const auto &mesh : model->meshes)
				{
					for (const auto &vert : mesh.frames[frame])
					{
						min = glm::min(min, vert.pos);
						max = glm::max(max, vert.pos);
						any = true;
					}
				}

				auto &info = model->frames[frame];
				if (any)
				{
					info.bounds = {min, max};
					info.localOrigin = (min + max) * 0.5f;
					info.radius = glm::distance(info.localOrigin, max);
				}
			}

			model->validate();
			return model.release();
		}
	}

	/**
	 * Static scenes whose animations do not move anything (only other properties were animated) get a single frame
	 */
	static void dropStillFrames(Scene &scene)
	{
		if (scene.skinned || scene.numFrames == 0)
		{
			return;
		}

		for (const auto &mesh : scene.meshes)
		{
			for (const auto &frame : mesh.framePositions)
			{
				for (size_t v = 0; v < frame.size(); v++)
				{
					if (glm::distance(frame[v], mesh.vertices[v].pos) > 1e-5f)
					{
						return;
					}
				}
			}
		}

		for (int tag : scene.tags)
		{
			for (const auto &frame : scene.nodes[tag].frames)
			{
				if (frame != scene.nodes[tag].bind)
				{
					return;
				}
			}
		}

		for (auto &mesh : scene.meshes)
		{
			mesh.framePositions.clear();
			mesh.frameNormals.clear();
		}
		for (auto &node : scene.nodes)
		{
			node.frames.clear();
		}
		scene.numFrames = 0;
		scene.animations.clear();
	}

	Model *toModel(Scene &&scene)
	{
		checkFrames(scene);
		layoutFrames(scene);
		dropStillFrames(scene);

		Conversion convert{scene.axisConversion, scene.unitScale};
		std::unique_ptr<Model> model(scene.skinned ? toSkeletal(scene, convert) : toMorph(scene, convert));

		for (const auto &source : scene.animations)
		{
			if (source.startFrame < 0 || source.numFrames < 0 || source.startFrame + source.numFrames > scene.numFrames)
			{
				throw mt_ex("Animation " + source.name + " points outside the frames");
			}

			model::Animation animation;
			animation.name = source.name;
			animation.startFrame = source.startFrame;
			animation.numFrames = source.numFrames;
			animation.fps = source.fps;
			animation.loop = source.loop;
			model->animations.push_back(animation);
		}

		model->images = std::move(scene.images);
		model->materialSettings = std::move(scene.materialSettings);
		return model.release();
	}

	namespace {
		int sampleRateSetting = 0;
		std::vector<SequenceEntry> layoutSetting{};

		bool sameName(const std::string &a, const std::string &b)
		{
			return a.size() == b.size()
				   && std::equal(a.begin(), a.end(), b.begin(), [](char x, char y) { return std::tolower(x) == std::tolower(y); });
		}

		bool close(const glm::mat4 &a, const glm::mat4 &b)
		{
			for (int c = 0; c < 4; c++)
			{
				for (int r = 0; r < 4; r++)
				{
					if (std::abs(a[c][r] - b[c][r]) > 1e-4f * (1.0f + std::abs(a[c][r])))
					{
						return false;
					}
				}
			}
			return true;
		}

		/*! two frames of the scene hold the same pose */
		bool samePose(const Scene &scene, int a, int b)
		{
			if (a == b)
			{
				return true;
			}
			for (const auto &node : scene.nodes)
			{
				if (!node.frames.empty() && !close(node.frames[size_t(a)], node.frames[size_t(b)]))
				{
					return false;
				}
			}
			for (const auto &mesh : scene.meshes)
			{
				if (mesh.framePositions.empty())
				{
					continue;
				}
				const auto &pa = mesh.framePositions[size_t(a)];
				const auto &pb = mesh.framePositions[size_t(b)];
				for (size_t v = 0; v < pa.size(); v++)
				{
					if (glm::distance(pa[v], pb[v]) > 1e-4f * (1.0f + glm::length(pa[v])))
					{
						return false;
					}
				}
			}
			return true;
		}

		template<typename T>
		void reorder(std::vector<T> &frames, const std::vector<int> &source)
		{
			if (frames.empty())
			{
				return;
			}
			std::vector<T> out{};
			out.reserve(source.size());
			for (int f : source)
			{
				out.push_back(frames[size_t(f)]);
			}
			frames = std::move(out);
		}
	}

	const std::vector<SequenceEntry> &sequenceLayout()
	{
		return layoutSetting;
	}

	void setSequenceLayout(std::vector<SequenceEntry> layout)
	{
		layoutSetting = std::move(layout);
	}

	const SequenceEntry *findSequence(const std::string &name)
	{
		const auto bar = name.rfind('|');
		const std::string tail = bar == std::string::npos ? name : name.substr(bar + 1);
		for (const auto &entry : layoutSetting)
		{
			if (sameName(entry.name, name) || sameName(entry.name, tail))
			{
				return &entry;
			}
		}
		return nullptr;
	}

	int animationRate(const std::string &name, int fileRate, int fallback)
	{
		if (sampleRate() > 0)
		{
			return sampleRate();
		}
		if (const auto *entry = findSequence(name); entry && entry->fps > 0)
		{
			return entry->fps;
		}
		return fileRate > 0 ? fileRate : fallback;
	}

	void layoutFrames(Scene &scene)
	{
		for (auto &animation : scene.animations)
		{
			if (const auto *entry = findSequence(animation.name))
			{
				animation.name = entry->name;
				animation.firstFrame = entry->first;
				animation.expectedFrames = entry->count;
				animation.loop = entry->loop;
			}
		}
		const bool placed
			= std::any_of(scene.animations.begin(), scene.animations.end(), [](const Animation &a) { return a.firstFrame >= 0; });
		if (!placed || scene.numFrames == 0)
		{
			return;
		}

		// the animations that fit first (by frame number), then the ones edited to another length
		std::vector<size_t> order{};
		for (size_t a = 0; a < scene.animations.size(); a++)
		{
			if (scene.animations[a].firstFrame >= 0)
			{
				order.push_back(a);
			}
		}
		auto fits = [&](const Animation &a) { return a.expectedFrames < 0 || a.expectedFrames == a.numFrames; };
		std::stable_sort(order.begin(), order.end(), [&](size_t x, size_t y) {
			const auto &a = scene.animations[x];
			const auto &b = scene.animations[y];
			if (fits(a) != fits(b))
			{
				return fits(a);
			}
			return a.firstFrame < b.firstFrame;
		});

		std::vector<int> source{}; // new frame -> frame in the scene now, -1 free
		std::vector<int> start(scene.animations.size(), -1);
		for (size_t a : order)
		{
			const auto &animation = scene.animations[a];
			if (!fits(animation))
			{
				continue;
			}
			bool free = true;
			for (int k = 0; k < animation.numFrames && free; k++)
			{
				const size_t slot = size_t(animation.firstFrame + k);
				free = slot >= source.size() || source[slot] < 0 || samePose(scene, source[slot], animation.startFrame + k);
			}
			if (!free)
			{
				continue;
			}
			source.resize(std::max(source.size(), size_t(animation.firstFrame + animation.numFrames)), -1);
			for (int k = 0; k < animation.numFrames; k++)
			{
				source[size_t(animation.firstFrame + k)] = animation.startFrame + k;
			}
			start[a] = animation.firstFrame;
		}
		// the rest after them
		for (size_t a = 0; a < scene.animations.size(); a++)
		{
			if (start[a] >= 0)
			{
				continue;
			}
			const auto &animation = scene.animations[a];
			start[a] = int(source.size());
			for (int k = 0; k < animation.numFrames; k++)
			{
				source.push_back(animation.startFrame + k);
			}
		}
		// frames in no animation: the pose before (the first one at the start)
		const auto firstUsed = std::find_if(source.begin(), source.end(), [](int f) { return f >= 0; });
		int previous = firstUsed == source.end() ? 0 : *firstUsed;
		for (auto &f : source)
		{
			f = f < 0 ? previous : f;
			previous = f;
		}

		for (auto &node : scene.nodes)
		{
			reorder(node.frames, source);
		}
		for (auto &mesh : scene.meshes)
		{
			reorder(mesh.framePositions, source);
			reorder(mesh.frameNormals, source);
		}
		scene.numFrames = int(source.size());
		for (size_t a = 0; a < scene.animations.size(); a++)
		{
			scene.animations[a].startFrame = start[a];
		}
	}

	int sampleRate()
	{
		return sampleRateSetting;
	}

	void setSampleRate(int fps)
	{
		if (fps < 0)
		{
			throw mt_ex("The sample rate can not be negative");
		}
		sampleRateSetting = fps;
	}
}
