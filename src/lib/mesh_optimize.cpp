#include "mesh_optimize.h"
#include "morph_model.h"
#include "skeletal_model.h"
#include "skeletal_tools.h"

#include <meshoptimizer.h>

namespace mt::model {

	namespace {
		using morph::MorphModel;
		using skeletal::SkeletalModel;

		const unsigned int UNUSED = ~0u; ///< meshopt_optimizeVertexFetchRemap's mark of a vertex no triangle uses

		/*! Triangles as an index list for meshoptimizer: counter-clockwise like it expects (idTech is clockwise) */
		std::vector<unsigned int> indexList(const std::vector<glm::ivec3> &tris)
		{
			std::vector<unsigned int> out;
			out.reserve(tris.size() * 3);
			for (const auto &tri : tris)
			{
				out.insert(out.end(), {unsigned(tri.x), unsigned(tri.z), unsigned(tri.y)});
			}
			return out;
		}

		std::vector<glm::ivec3> triangles(const std::vector<unsigned int> &indices, size_t count)
		{
			std::vector<glm::ivec3> out;
			out.reserve(count / 3);
			for (size_t i = 0; i + 2 < count; i += 3)
			{
				out.emplace_back(int(indices[i]), int(indices[i + 2]), int(indices[i + 1]));
			}
			return out;
		}

		void checkIndices(const std::vector<unsigned int> &indices, size_t vertices, const std::string &mesh)
		{
			for (unsigned int index : indices)
			{
				if (index >= vertices)
				{
					throw mt_ex("Mesh " + mesh + " has a triangle with an invalid vertex");
				}
			}
		}

		/*! Pose the error and order are measured in: the bind pose, else the first frame */
		int skeletalPose(const SkeletalModel &model)
		{
			return model.hasBindPose || model.numFrames() == 0 ? FRAME_BIND_POSE : 0;
		}

		std::vector<glm::vec3> positions(const SkeletalModel &model, const skeletal::Mesh &mesh)
		{
			const int pose = skeletalPose(model);
			std::vector<glm::vec3> out;
			out.reserve(mesh.vertices.size());
			for (const auto &vert : mesh.vertices)
			{
				out.push_back(skeletal::posedVertex(model, mesh, vert, pose));
			}
			return out;
		}

		std::vector<glm::vec3> positions(const morph::Mesh &mesh)
		{
			std::vector<glm::vec3> out;
			out.reserve(mesh.numVertices());
			for (size_t v = 0; v < mesh.numVertices(); v++)
			{
				out.push_back(mesh.frames.empty() ? glm::vec3(0) : mesh.frames[0].at(v).pos);
			}
			return out;
		}

		/*! Keep the used vertices in their new order (remap[old] = new or UNUSED) */
		void remapVertices(morph::Mesh &mesh, const std::vector<unsigned int> &remap, size_t count)
		{
			auto apply = [&](auto &list) {
				std::remove_reference_t<decltype(list)> out(count);
				for (size_t v = 0; v < remap.size(); v++)
				{
					if (remap[v] != UNUSED)
					{
						out[remap[v]] = list[v];
					}
				}
				list.swap(out);
			};
			apply(mesh.texCoords);
			for (auto &frame : mesh.frames)
			{
				apply(frame);
			}
			mesh.collapseMap.clear();
			mesh.minLod = std::min(mesh.minLod, int(count));
		}

		void remapVertices(skeletal::Mesh &mesh, const std::vector<unsigned int> &remap, size_t count)
		{
			std::vector<skeletal::SkeletalVertex> vertices(count);
			for (size_t v = 0; v < remap.size(); v++)
			{
				if (remap[v] != UNUSED)
				{
					vertices[remap[v]] = mesh.vertices[v];
				}
			}
			// The weights in the new vertex order, the ones of removed vertices dropped
			std::vector<skeletal::Weight> weights;
			for (auto &vert : vertices)
			{
				const int start = int(weights.size());
				for (int w = 0; w < vert.weightCount; w++)
				{
					weights.push_back(mesh.weights.at(size_t(vert.startWeight) + size_t(w)));
				}
				vert.startWeight = start;
			}
			mesh.vertices.swap(vertices);
			mesh.weights.swap(weights);
			mesh.collapseMap.clear();
			mesh.minLod = std::min(mesh.minLod, int(count));
		}

		/*! Simplify one mesh, the error measured with the positions and the attributes */
		template<typename Mesh>
		void simplify(Mesh &mesh, const std::vector<glm::vec3> &points, const std::vector<float> &attributes, const float *weights,
					  const SimplifyOptions &options, SimplifyResult &result)
		{
			const size_t vertexCount = points.size();
			result.trianglesBefore += mesh.tris.size();
			result.verticesBefore += vertexCount;
			if (mesh.tris.empty() || vertexCount == 0)
			{
				result.trianglesAfter += mesh.tris.size();
				result.verticesAfter += vertexCount;
				return;
			}

			const auto indices = indexList(mesh.tris);
			checkIndices(indices, vertexCount, mesh.name);
			const size_t target = size_t(std::round(double(mesh.tris.size()) * double(options.ratio))) * 3;
			std::vector<unsigned int> simplified(indices.size());
			float error = 0.0f;
			const size_t count = meshopt_simplifyWithAttributes(
				simplified.data(), indices.data(), indices.size(), &points[0].x, vertexCount, sizeof(glm::vec3), attributes.data(),
				5 * sizeof(float), weights, 5, nullptr, target, options.error, options.lockBorder ? meshopt_SimplifyLockBorder : 0, &error);
			result.error = std::max(result.error, error);

			// The used vertices, in vertex fetch order
			std::vector<unsigned int> remap(vertexCount);
			const size_t kept = meshopt_optimizeVertexFetchRemap(remap.data(), simplified.data(), count, vertexCount);
			for (size_t i = 0; i < count; i++)
			{
				simplified[i] = remap[simplified[i]];
			}
			mesh.tris = triangles(simplified, count);
			remapVertices(mesh, remap, kept);

			result.trianglesAfter += mesh.tris.size();
			result.verticesAfter += kept;
		}

		/*! Reorder one mesh for the vertex cache, overdraw and vertex fetch */
		template<typename Mesh>
		void reorder(Mesh &mesh, const std::vector<glm::vec3> &points)
		{
			const size_t vertexCount = points.size();
			auto indices = indexList(mesh.tris);
			checkIndices(indices, vertexCount, mesh.name);

			std::vector<unsigned int> cached(indices.size());
			meshopt_optimizeVertexCache(cached.data(), indices.data(), indices.size(), vertexCount);
			meshopt_optimizeOverdraw(indices.data(), cached.data(), cached.size(), &points[0].x, vertexCount, sizeof(glm::vec3), 1.05f);

			std::vector<unsigned int> remap(vertexCount);
			const size_t kept = meshopt_optimizeVertexFetchRemap(remap.data(), indices.data(), indices.size(), vertexCount);
			for (auto &index : indices)
			{
				index = remap[index];
			}
			mesh.tris = triangles(indices, indices.size());
			remapVertices(mesh, remap, kept);
		}

		std::vector<float> morphAttributes(const morph::Mesh &mesh)
		{
			std::vector<float> out;
			out.reserve(mesh.numVertices() * 5);
			for (size_t v = 0; v < mesh.numVertices(); v++)
			{
				const glm::vec3 normal = mesh.frames.empty() ? glm::vec3(0) : mesh.frames[0].at(v).normal;
				out.insert(out.end(), {normal.x, normal.y, normal.z, mesh.texCoords[v].x, mesh.texCoords[v].y});
			}
			return out;
		}

		std::vector<float> skeletalAttributes(const skeletal::Mesh &mesh)
		{
			std::vector<float> out;
			out.reserve(mesh.vertices.size() * 5);
			for (const auto &vert : mesh.vertices)
			{
				out.insert(out.end(), {0.0f, 0.0f, 0.0f, vert.tex.x, vert.tex.y});
			}
			return out;
		}

		void checkMesh(int mesh, size_t count)
		{
			if (mesh < -1 || (mesh >= 0 && size_t(mesh) >= count))
			{
				throw mt_ex("Invalid mesh index: " + std::to_string(mesh));
			}
		}
	}

	SimplifyResult simplifyMeshes(Model &model, const SimplifyOptions &options)
	{
		if (!(options.ratio >= 0.0f && options.ratio <= 1.0f))
		{
			throw mt_ex("The ratio of triangles to keep must be between 0 and 1");
		}
		if (!(options.error >= 0.0f))
		{
			throw mt_ex("The simplification error can not be negative");
		}

		// Normals count half as much as the texture coordinates (skeletal models: only the texture coordinates)
		static const float morphWeights[5] = {0.5f, 0.5f, 0.5f, 1.0f, 1.0f};
		static const float skeletalWeights[5] = {0.0f, 0.0f, 0.0f, 1.0f, 1.0f};

		SimplifyResult result;
		if (auto *morph = dynamic_cast<MorphModel *>(&model))
		{
			checkMesh(options.mesh, morph->meshes.size());
			for (size_t i = 0; i < morph->meshes.size(); i++)
			{
				if (options.mesh < 0 || size_t(options.mesh) == i)
				{
					auto &mesh = morph->meshes[i];
					simplify(mesh, positions(mesh), morphAttributes(mesh), morphWeights, options, result);
				}
			}
		}
		else if (auto *skeletal = dynamic_cast<SkeletalModel *>(&model))
		{
			checkMesh(options.mesh, skeletal->meshes.size());
			for (size_t i = 0; i < skeletal->meshes.size(); i++)
			{
				if (options.mesh < 0 || size_t(options.mesh) == i)
				{
					auto &mesh = skeletal->meshes[i];
					simplify(mesh, positions(*skeletal, mesh), skeletalAttributes(mesh), skeletalWeights, options, result);
				}
			}
			if (skeletal->hasFrames())
			{
				skeletal::calculateBounds(*skeletal);
			}
		}
		return result;
	}

	size_t optimizeMeshes(Model &model, int mesh)
	{
		size_t changed = 0;
		if (auto *morph = dynamic_cast<MorphModel *>(&model))
		{
			checkMesh(mesh, morph->meshes.size());
			const std::string name = mesh >= 0 ? morph->meshes[size_t(mesh)].name : std::string();
			for (int level = 0; level < morph->lodCount(); level++)
			{
				auto &meshes = morph->lod(level);
				for (size_t i = 0; i < meshes.size(); i++)
				{
					// The chosen mesh and the meshes with its name in the other levels
					const bool chosen = mesh < 0 || (level == 0 ? size_t(mesh) == i : meshes[i].name == name);
					if (chosen && !meshes[i].tris.empty())
					{
						reorder(meshes[i], positions(meshes[i]));
						changed++;
					}
				}
			}
		}
		else if (auto *skeletal = dynamic_cast<SkeletalModel *>(&model))
		{
			checkMesh(mesh, skeletal->meshes.size());
			for (size_t i = 0; i < skeletal->meshes.size(); i++)
			{
				if ((mesh < 0 || size_t(mesh) == i) && !skeletal->meshes[i].tris.empty())
				{
					reorder(skeletal->meshes[i], positions(*skeletal, skeletal->meshes[i]));
					changed++;
				}
			}
		}
		return changed;
	}
}
