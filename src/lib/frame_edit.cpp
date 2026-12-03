#include "frame_edit.h"
#include "skeletal_tools.h"

namespace mt::model::skeletal {

	namespace {
		void checkRange(const SkeletalModel &model, int first, int last)
		{
			if (first < 0 || last < first || last >= model.numFrames())
			{
				throw mt_ex("Invalid frame range " + std::to_string(first) + "-" + std::to_string(last) + " (the model has "
							+ std::to_string(model.numFrames()) + " frames)");
			}
		}

		/*! New frame i is old frame sources[i]; the bounds follow when there is one per frame */
		void remapFrames(SkeletalModel &model, const std::vector<int> &sources)
		{
			const size_t frames = size_t(model.numFrames());
			for (auto &joint : model.joints)
			{
				std::vector<Point> remapped;
				remapped.reserve(sources.size());
				for (int source : sources)
				{
					remapped.push_back(joint.frames[size_t(source)]);
				}
				joint.frames = std::move(remapped);

				// A new frame is a key if the frame it comes from was one
				if (!joint.keys.empty())
				{
					std::vector<int> keys;
					for (size_t frame = 0; frame < sources.size(); frame++)
					{
						if (std::binary_search(joint.keys.begin(), joint.keys.end(), sources[frame]))
						{
							keys.push_back(int(frame));
						}
					}
					joint.keys = std::move(keys);
				}
			}
			if (model.bounds.size() == frames)
			{
				std::vector<Bounds> remapped;
				remapped.reserve(sources.size());
				for (int source : sources)
				{
					remapped.push_back(model.bounds[size_t(source)]);
				}
				model.bounds = std::move(remapped);
			}
		}

		/*! Frames lo..hi of a sequence, whichever way it plays */
		std::pair<int, int> span(const Animation &animation)
		{
			return {std::min(animation.startFrame, animation.lastFrame()), std::max(animation.startFrame, animation.lastFrame())};
		}

		void setSpan(Animation &animation, int lo, int count)
		{
			animation.numFrames = count;
			animation.startFrame = animation.reversed ? lo + count - 1 : lo;
		}

		/**
		 * count frames were inserted at frame at: later sequences move, one the frames went into grows
		 * @param growAtEnd frames inserted right after a sequence's last frame belong to it (a duplicated end)
		 */
		void sequencesInserted(Model &model, int at, int count, bool growAtEnd)
		{
			auto adjust = [&](int lo, int hi) -> std::pair<int, int> {
				if (at <= lo)
				{
					return {lo + count, hi + count};
				}
				if (at <= hi + (growAtEnd ? 1 : 0))
				{
					return {lo, hi + count};
				}
				return {lo, hi};
			};
			for (auto &animation : model.animations)
			{
				const auto [lo, hi] = span(animation);
				const auto [newLo, newHi] = adjust(lo, hi);
				setSpan(animation, newLo, newHi - newLo + 1);
			}
			if (model.lastExportFrame >= 0)
			{
				const auto [lo, hi] = adjust(model.firstExportFrame, model.lastExportFrame);
				model.firstExportFrame = lo;
				model.lastExportFrame = hi;
			}
			else if (at <= model.firstExportFrame)
			{
				model.firstExportFrame += count;
			}
		}

		void clampCurrentFrame(Model &model)
		{
			if (model.currentFrame != FRAME_BIND_POSE)
			{
				model.currentFrame = std::clamp(model.currentFrame, 0, std::max(model.numFrames() - 1, 0));
			}
		}

		/*! Bone indices with every parent before its children */
		std::vector<int> parentsFirst(const SkeletalModel &model)
		{
			std::vector<int> order;
			std::vector<char> placed(model.joints.size(), 0);
			for (int bone = 0; bone < int(model.joints.size()); bone++)
			{
				// The bones from the root down to this one that are not placed yet
				std::vector<int> chain;
				for (int at = bone, guard = 0;
					 at >= 0 && at < int(model.joints.size()) && !placed[size_t(at)] && guard <= int(model.joints.size());
					 at = model.joints[size_t(at)].parentId, guard++)
				{
					chain.push_back(at);
					placed[size_t(at)] = 1;
				}
				order.insert(order.end(), chain.rbegin(), chain.rend());
			}
			return order;
		}

		int parentOf(const SkeletalModel &model, int bone)
		{
			const int parent = model.joints[size_t(bone)].parentId;
			return parent >= 0 && parent < int(model.joints.size()) && parent != bone ? parent : -1;
		}

		/*! A model space pose in each bone's parent space */
		Pose toLocal(const SkeletalModel &model, const Pose &pose)
		{
			Pose local(pose.size());
			for (size_t bone = 0; bone < pose.size(); bone++)
			{
				const int parent = parentOf(model, int(bone));
				if (parent < 0)
				{
					local[bone] = pose[bone];
					continue;
				}
				const glm::quat inverse = glm::inverse(pose[size_t(parent)].rotation);
				local[bone].location = inverse * (pose[bone].location - pose[size_t(parent)].location);
				local[bone].rotation = glm::normalize(inverse * pose[bone].rotation);
			}
			return local;
		}

		Pose toModel(const SkeletalModel &model, const Pose &local, const std::vector<int> &order)
		{
			Pose pose(local.size());
			for (int bone : order)
			{
				const int parent = parentOf(model, bone);
				if (parent < 0)
				{
					pose[size_t(bone)] = local[size_t(bone)];
					continue;
				}
				const Point &at = pose[size_t(parent)];
				pose[size_t(bone)].location = at.location + at.rotation * local[size_t(bone)].location;
				pose[size_t(bone)].rotation = glm::normalize(at.rotation * local[size_t(bone)].rotation);
			}
			return pose;
		}

		/*! Set a frame to a pose, blended from the frame's pose by weight (in the parent spaces) */
		void blendFrame(SkeletalModel &model, int frame, const Pose &pose, float weight, const std::vector<int> &order)
		{
			Pose result = pose;
			if (weight < 1.0f)
			{
				const Pose from = toLocal(model, framePose(model, frame));
				Pose to = toLocal(model, pose);
				for (size_t bone = 0; bone < to.size(); bone++)
				{
					to[bone].location = glm::mix(from[bone].location, to[bone].location, weight);
					to[bone].rotation = glm::normalize(glm::slerp(from[bone].rotation, to[bone].rotation, weight));
				}
				result = toModel(model, to, order);
			}
			for (size_t bone = 0; bone < result.size(); bone++)
			{
				model.joints[bone].frames[size_t(frame)] = result[bone];
			}
		}

		/*! A name with left and right swapped, empty if it names no side */
		std::string otherSide(const std::string &name)
		{
			// Pairs of markers, tried in order; the match must stand on its own (not "Lid" for "L")
			static const std::pair<const char *, const char *> PAIRS[] = {
				{" L ", " R "}, {" l ", " r "}, {"Left", "Right"}, {"left", "right"}, {"LEFT", "RIGHT"}, {".L", ".R"},
				{".l", ".r"},	{"_L", "_R"},	{"_l", "_r"},	   {"L_", "R_"},	  {"l_", "r_"},
			};
			for (const auto &[left, right] : PAIRS)
			{
				for (int side = 0; side < 2; side++)
				{
					const std::string from = side == 0 ? left : right;
					const std::string to = side == 0 ? right : left;
					const size_t at = name.find(from);
					if (at == std::string::npos)
					{
						continue;
					}
					const size_t end = at + from.size();
					const bool letterMarker = std::isalpha(static_cast<unsigned char>(from.front())) != 0;
					const bool suffixMarker = from.front() == '.' || from.front() == '_';
					// "L_" at the start only, ".L" / "_L" at the end or before a separator
					if (letterMarker && from.size() == 2 && at != 0)
					{
						continue;
					}
					if (suffixMarker && end < name.size() && std::isalnum(static_cast<unsigned char>(name[end])))
					{
						continue;
					}
					return name.substr(0, at) + to + name.substr(end);
				}
			}
			return "";
		}

		/*! A rotation reflected across the XZ plane (S R S, S = diag(1, -1, 1)) */
		glm::quat reflect(const glm::quat &rotation)
		{
			return {rotation.w, -rotation.x, rotation.y, -rotation.z};
		}

		int rootBone(const SkeletalModel &model)
		{
			for (int bone = 0; bone < int(model.joints.size()); bone++)
			{
				if (parentOf(model, bone) < 0)
				{
					return bone;
				}
			}
			return 0;
		}

		/*! The bind pose, else the frame whose bone places are the most symmetric around the root */
		Pose referencePose(const SkeletalModel &model, const std::vector<int> &mirror)
		{
			if (model.hasBindPose)
			{
				Pose pose;
				for (const auto &joint : model.joints)
				{
					pose.push_back(joint);
				}
				return pose;
			}
			const int root = rootBone(model);
			int best = 0;
			float bestError = std::numeric_limits<float>::max();
			for (int frame = 0; frame < model.numFrames(); frame++)
			{
				const glm::vec3 center = model.joints[size_t(root)].frames[size_t(frame)].location;
				float error = 0.0f;
				for (size_t bone = 0; bone < model.joints.size(); bone++)
				{
					glm::vec3 a = model.joints[bone].frames[size_t(frame)].location - center;
					a.y = -a.y;
					error += glm::distance(a, model.joints[size_t(mirror[bone])].frames[size_t(frame)].location - center);
				}
				if (error < bestError)
				{
					bestError = error;
					best = frame;
				}
			}
			return framePose(model, best);
		}
	}

	void insertFrames(SkeletalModel &model, int at, int count, int source)
	{
		const int frames = model.numFrames();
		if (at < 0 || at > frames || count < 1 || source < 0 || source >= frames)
		{
			throw mt_ex("Can not insert " + std::to_string(count) + " copies of frame " + std::to_string(source) + " at frame "
						+ std::to_string(at) + " (the model has " + std::to_string(frames) + " frames)");
		}
		std::vector<int> sources;
		for (int frame = 0; frame < frames; frame++)
		{
			if (frame == at)
			{
				sources.insert(sources.end(), size_t(count), source);
			}
			sources.push_back(frame);
		}
		if (at == frames)
		{
			sources.insert(sources.end(), size_t(count), source);
		}
		remapFrames(model, sources);
		sequencesInserted(model, at, count, false);
	}

	void duplicateFrames(SkeletalModel &model, int first, int last)
	{
		checkRange(model, first, last);
		std::vector<int> sources;
		for (int frame = 0; frame < model.numFrames(); frame++)
		{
			sources.push_back(frame);
			if (frame == last)
			{
				for (int copy = first; copy <= last; copy++)
				{
					sources.push_back(copy);
				}
			}
		}
		remapFrames(model, sources);
		sequencesInserted(model, last + 1, last - first + 1, true);
	}

	void deleteFrames(SkeletalModel &model, int first, int last)
	{
		checkRange(model, first, last);
		const int count = last - first + 1;
		if (count >= model.numFrames())
		{
			throw mt_ex("The model must keep at least one frame");
		}
		std::vector<int> sources;
		for (int frame = 0; frame < model.numFrames(); frame++)
		{
			if (frame < first || frame > last)
			{
				sources.push_back(frame);
			}
		}
		remapFrames(model, sources);

		// lo..hi after the delete, and the frames left
		auto adjust = [&](int lo, int hi) -> std::pair<int, int> {
			const int lost = std::max(0, std::min(hi, last) - std::max(lo, first) + 1);
			const int newLo = lo < first ? lo : (lo > last ? lo - count : first);
			return {newLo, hi - lo + 1 - lost};
		};
		for (size_t i = model.animations.size(); i-- > 0;)
		{
			auto &animation = model.animations[i];
			const auto [lo, hi] = span(animation);
			const auto [newLo, left] = adjust(lo, hi);
			if (left <= 0)
			{
				model.animations.erase(model.animations.begin() + long(i));
				continue;
			}
			setSpan(animation, newLo, left);
		}
		if (model.lastExportFrame >= 0)
		{
			const auto [lo, left] = adjust(model.firstExportFrame, model.lastExportFrame);
			model.firstExportFrame = std::clamp(lo, 0, model.numFrames() - 1);
			model.lastExportFrame = left > 0 ? model.firstExportFrame + left - 1 : -1;
			if (left <= 0)
			{
				model.firstExportFrame = 0;
			}
		}
		else
		{
			model.firstExportFrame = std::clamp(adjust(model.firstExportFrame, model.firstExportFrame).first, 0, model.numFrames() - 1);
		}
		clampCurrentFrame(model);
	}

	void reverseFrames(SkeletalModel &model, int first, int last)
	{
		checkRange(model, first, last);
		std::vector<int> sources;
		for (int frame = 0; frame < model.numFrames(); frame++)
		{
			sources.push_back(frame >= first && frame <= last ? first + last - frame : frame);
		}
		remapFrames(model, sources);
	}

	Pose framePose(const SkeletalModel &model, int frame)
	{
		if (frame < 0 || frame >= model.numFrames())
		{
			throw mt_ex("The model has no frame " + std::to_string(frame));
		}
		Pose pose;
		pose.reserve(model.joints.size());
		for (const auto &joint : model.joints)
		{
			pose.push_back(joint.frames[size_t(frame)]);
		}
		return pose;
	}

	void pastePose(SkeletalModel &model, const Pose &pose, const FrameRange &range)
	{
		if (pose.size() != model.joints.size())
		{
			throw mt_ex("The pose has " + std::to_string(pose.size()) + " bones, the model " + std::to_string(model.joints.size()));
		}
		const auto order = parentsFirst(model);
		const int first = std::max(range.first - std::max(range.easeIn, 0), 0);
		const int last = std::min(range.last + std::max(range.easeOut, 0), model.numFrames() - 1);
		for (int frame = first; frame <= last; frame++)
		{
			const float weight = range.weight(frame);
			if (weight > 0.0f)
			{
				blendFrame(model, frame, pose, weight, order);
			}
		}
	}

	int mirrorBone(const SkeletalModel &model, int bone)
	{
		const std::string other = otherSide(model.joints.at(size_t(bone)).name);
		if (!other.empty())
		{
			for (int i = 0; i < int(model.joints.size()); i++)
			{
				if (model.joints[size_t(i)].name == other)
				{
					return i;
				}
			}
		}
		return bone;
	}

	void mirrorPose(SkeletalModel &model, const FrameRange &range)
	{
		if (model.numFrames() == 0)
		{
			return;
		}
		std::vector<int> mirror;
		for (int bone = 0; bone < int(model.joints.size()); bone++)
		{
			mirror.push_back(mirrorBone(model, bone));
		}

		// The bones' own axes: in the reference pose, bone i = reflect(its mirror bone) * correction
		const Pose reference = referencePose(model, mirror);
		std::vector<glm::quat> correction;
		for (size_t bone = 0; bone < reference.size(); bone++)
		{
			correction.push_back(
				glm::normalize(glm::inverse(reflect(reference[size_t(mirror[bone])].rotation)) * reference[bone].rotation));
		}

		const auto order = parentsFirst(model);
		const int root = rootBone(model);
		const int first = std::max(range.first - std::max(range.easeIn, 0), 0);
		const int last = std::min(range.last + std::max(range.easeOut, 0), model.numFrames() - 1);
		for (int frame = first; frame <= last; frame++)
		{
			const float weight = range.weight(frame);
			if (weight <= 0.0f)
			{
				continue;
			}
			const Pose pose = framePose(model, frame);
			const float plane = pose[size_t(root)].location.y;
			Pose mirrored(pose.size());
			for (size_t bone = 0; bone < pose.size(); bone++)
			{
				const Point &source = pose[size_t(mirror[bone])];
				mirrored[bone].location = {source.location.x, 2.0f * plane - source.location.y, source.location.z};
				mirrored[bone].rotation = glm::normalize(reflect(source.rotation) * correction[bone]);
			}
			blendFrame(model, frame, mirrored, weight, order);
		}
	}

	std::vector<int> bonesParentsFirst(const SkeletalModel &model)
	{
		return parentsFirst(model);
	}

	Pose localPose(const SkeletalModel &model, const Pose &pose)
	{
		return toLocal(model, pose);
	}

	Pose modelPose(const SkeletalModel &model, const Pose &local, const std::vector<int> &order)
	{
		return toModel(model, local, order);
	}

	int appendBindPose(SkeletalModel &model, const std::string &name)
	{
		if (model.joints.empty())
		{
			throw mt_ex("The model has no bones");
		}
		if (!model.hasBindPose)
		{
			throw mt_ex("The model has no bind pose (MDX and MDS have none: their mesh is placed by the frames)");
		}
		const int frame = model.numFrames();
		for (auto &joint : model.joints)
		{
			joint.frames.push_back(static_cast<const Point &>(joint));
		}
		Animation animation;
		animation.name = name;
		animation.startFrame = frame;
		animation.numFrames = 1;
		animation.fps = model.animations.empty() ? 20 : model.animations.back().fps;
		animation.loop = false;
		model.animations.push_back(animation);
		if (model.lastExportFrame >= 0)
		{
			model.lastExportFrame = frame;
		}
		calculateBounds(model, 1.0f, frame, frame + 1);
		return frame;
	}
}
