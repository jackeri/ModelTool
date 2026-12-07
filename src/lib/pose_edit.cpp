#include "pose_edit.h"

namespace mt::model::skeletal {

	namespace {
		void check(const SkeletalModel &model, int bone, int reference)
		{
			if (bone < 0 || bone >= int(model.joints.size()))
			{
				throw mt_ex("Invalid bone: " + std::to_string(bone));
			}
			if (reference < 0 || reference >= model.numFrames())
			{
				throw mt_ex("The model has no frame " + std::to_string(reference));
			}
		}

		/*! Frames the range touches, clamped to the model */
		std::pair<int, int> touched(const SkeletalModel &model, const FrameRange &range)
		{
			return {std::max(range.first - std::max(range.easeIn, 0), 0),
					std::min(range.last + std::max(range.easeOut, 0), model.numFrames() - 1)};
		}
	}

	float FrameRange::weight(int frame) const
	{
		auto smooth = [](float t) { return t * t * (3.0f - 2.0f * t); };
		if (frame >= first && frame <= last)
		{
			return 1.0f;
		}
		if (frame < first && easeIn > 0 && frame >= first - easeIn)
		{
			return smooth(float(frame - (first - easeIn - 1)) / float(easeIn + 1));
		}
		if (frame > last && easeOut > 0 && frame <= last + easeOut)
		{
			return smooth(float(last + easeOut + 1 - frame) / float(easeOut + 1));
		}
		return 0.0f;
	}

	std::vector<int> boneSubtree(const SkeletalModel &model, int bone)
	{
		std::vector<int> out;
		for (int i = 0; i < int(model.joints.size()); i++)
		{
			// Walk up to the root (the guard stops parent loops)
			int at = i;
			for (int guard = 0; at >= 0 && guard <= int(model.joints.size()); guard++)
			{
				if (at == bone)
				{
					out.push_back(i);
					break;
				}
				at = model.joints[size_t(at)].parentId;
			}
		}
		return out;
	}

	void rotateBone(SkeletalModel &model, int bone, const glm::quat &rotation, int reference, const FrameRange &range)
	{
		check(model, bone, reference);
		const auto subtree = boneSubtree(model, bone);
		// The rotation in the bone's own space
		const glm::quat start = model.joints[size_t(bone)].frames[size_t(reference)].rotation;
		const glm::quat local = glm::normalize(glm::inverse(start) * rotation * start);

		const auto [first, last] = touched(model, range);
		for (int frame = first; frame <= last; frame++)
		{
			const float weight = range.weight(frame);
			if (weight <= 0.0f)
			{
				continue;
			}
			const Point &at = model.joints[size_t(bone)].frames[size_t(frame)];
			const glm::vec3 pivot = at.location;
			const glm::quat turn
				= glm::normalize(at.rotation * glm::slerp(glm::quat{1, 0, 0, 0}, local, weight) * glm::inverse(at.rotation));
			for (int i : subtree)
			{
				Point &point = model.joints[size_t(i)].frames[size_t(frame)];
				point.location = pivot + turn * (point.location - pivot);
				point.rotation = glm::normalize(turn * point.rotation);
			}
		}
	}

	void moveBone(SkeletalModel &model, int bone, const glm::vec3 &offset, int reference, const FrameRange &range)
	{
		check(model, bone, reference);
		const auto subtree = boneSubtree(model, bone);
		const int parent = model.joints[size_t(bone)].parentId;
		const bool hasParent = parent >= 0 && parent < int(model.joints.size());
		auto parentRotation
			= [&](int frame) { return hasParent ? model.joints[size_t(parent)].frames[size_t(frame)].rotation : glm::quat{1, 0, 0, 0}; };
		// The offset in the parent's space
		const glm::vec3 local = glm::inverse(parentRotation(reference)) * offset;

		const auto [first, last] = touched(model, range);
		for (int frame = first; frame <= last; frame++)
		{
			const float weight = range.weight(frame);
			if (weight <= 0.0f)
			{
				continue;
			}
			const glm::vec3 move = parentRotation(frame) * local * weight;
			for (int i : subtree)
			{
				model.joints[size_t(i)].frames[size_t(frame)].location += move;
			}
		}
	}
}
