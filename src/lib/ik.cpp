#include "ik.h"

namespace mt::model::skeletal {

	namespace {
		const float EPSILON = 1e-5f;

		/*! Turn bones (a subtree) around a place */
		void turn(Pose &pose, const std::vector<int> &bones, const glm::vec3 &pivot, const glm::quat &rotation)
		{
			for (int bone : bones)
			{
				Point &point = pose[size_t(bone)];
				point.location = pivot + rotation * (point.location - pivot);
				point.rotation = glm::normalize(rotation * point.rotation);
			}
		}

		/*! The shortest rotation that turns direction from to direction to */
		glm::quat arc(const glm::vec3 &from, const glm::vec3 &to)
		{
			const float a = glm::length(from), b = glm::length(to);
			if (a < EPSILON || b < EPSILON)
			{
				return {1, 0, 0, 0};
			}
			const glm::vec3 u = from / a, v = to / b;
			const float dot = glm::clamp(glm::dot(u, v), -1.0f, 1.0f);
			if (dot > 1.0f - 1e-7f)
			{
				return {1, 0, 0, 0};
			}
			if (dot < -1.0f + 1e-7f)
			{
				// Opposite: half a turn around any axis across u
				glm::vec3 axis = glm::cross(u, glm::vec3(1, 0, 0));
				if (glm::length(axis) < 1e-3f)
				{
					axis = glm::cross(u, glm::vec3(0, 1, 0));
				}
				return glm::angleAxis(glm::pi<float>(), glm::normalize(axis));
			}
			return glm::normalize(glm::angleAxis(std::acos(dot), glm::normalize(glm::cross(u, v))));
		}

		/*! Turn the bone (with its subtree) so its child moves from where it is to a place */
		void aim(Pose &pose, const std::vector<int> &subtree, int bone, const glm::vec3 &child, const glm::vec3 &place)
		{
			const glm::vec3 pivot = pose[size_t(bone)].location;
			turn(pose, subtree, pivot, arc(child - pivot, place - pivot));
		}

		void twoBone(Pose &pose, const std::vector<int> &chain, const std::vector<std::vector<int>> &subtrees, const glm::vec3 &target)
		{
			const glm::vec3 a = pose[size_t(chain[0])].location;
			const glm::vec3 b = pose[size_t(chain[1])].location;
			const glm::vec3 c = pose[size_t(chain[2])].location;
			const float upper = glm::distance(a, b), lower = glm::distance(b, c);
			const glm::vec3 toTarget = target - a;
			if (upper < EPSILON || lower < EPSILON || glm::length(toTarget) < EPSILON)
			{
				return;
			}
			const glm::vec3 direction = glm::normalize(toTarget);
			const float reach = glm::clamp(glm::length(toTarget), std::abs(upper - lower) + 1e-4f, upper + lower - 1e-4f);

			// The bend keeps its side: the middle joint's offset from the line, across the new direction
			glm::vec3 pole = (b - a) - direction * glm::dot(b - a, direction);
			if (glm::length(pole) < 1e-4f * upper)
			{
				// A straight limb: the side the limb bent to before, else any side
				pole = (b - a) - glm::normalize(c - a) * glm::dot(b - a, glm::normalize(c - a));
				pole -= direction * glm::dot(pole, direction);
				if (glm::length(pole) < 1e-4f * upper)
				{
					pole = glm::cross(direction, glm::vec3(0, 0, 1));
					if (glm::length(pole) < 1e-3f)
					{
						pole = glm::cross(direction, glm::vec3(1, 0, 0));
					}
				}
			}
			pole = glm::normalize(pole);

			// Law of cosines for the angle at the top joint
			const float cosine = glm::clamp((upper * upper + reach * reach - lower * lower) / (2.0f * upper * reach), -1.0f, 1.0f);
			const glm::vec3 middle = a + direction * (upper * cosine) + pole * (upper * std::sqrt(1.0f - cosine * cosine));

			aim(pose, subtrees[0], chain[0], b, middle);
			aim(pose, subtrees[1], chain[1], pose[size_t(chain[2])].location, a + direction * reach);
		}

		void fabrik(Pose &pose, const std::vector<int> &chain, const std::vector<std::vector<int>> &subtrees, const glm::vec3 &target)
		{
			const size_t count = chain.size();
			std::vector<glm::vec3> places;
			std::vector<float> lengths;
			for (size_t i = 0; i < count; i++)
			{
				places.push_back(pose[size_t(chain[i])].location);
				if (i > 0)
				{
					lengths.push_back(glm::distance(places[i - 1], places[i]));
				}
			}
			const glm::vec3 root = places[0];
			for (int iteration = 0; iteration < 32; iteration++)
			{
				places[count - 1] = target;
				for (size_t i = count - 1; i-- > 0;)
				{
					const glm::vec3 direction = places[i] - places[i + 1];
					places[i]
						= places[i + 1] + (glm::length(direction) > EPSILON ? glm::normalize(direction) : glm::vec3(0, 0, 1)) * lengths[i];
				}
				places[0] = root;
				for (size_t i = 0; i + 1 < count; i++)
				{
					const glm::vec3 direction = places[i + 1] - places[i];
					places[i + 1]
						= places[i] + (glm::length(direction) > EPSILON ? glm::normalize(direction) : glm::vec3(0, 0, 1)) * lengths[i];
				}
				if (glm::distance(places[count - 1], target) < 1e-3f)
				{
					break;
				}
			}
			// Each bone turns so its child reaches its place (the bones above are already where they go)
			for (size_t i = 0; i + 1 < count; i++)
			{
				aim(pose, subtrees[i], chain[i], pose[size_t(chain[i + 1])].location, places[i + 1]);
			}
		}

		void setFrame(SkeletalModel &model, int frame, const Pose &pose)
		{
			for (size_t bone = 0; bone < pose.size(); bone++)
			{
				model.joints[bone].frames[size_t(frame)] = pose[bone];
			}
		}

		std::pair<int, int> touched(const SkeletalModel &model, const FrameRange &range)
		{
			return {std::max(range.first - std::max(range.easeIn, 0), 0),
					std::min(range.last + std::max(range.easeOut, 0), model.numFrames() - 1)};
		}
	}

	std::vector<int> ikChain(const SkeletalModel &model, int end, int length)
	{
		if (end < 0 || end >= int(model.joints.size()))
		{
			throw mt_ex("Invalid bone: " + std::to_string(end));
		}
		if (length < 1)
		{
			throw mt_ex("An IK chain bends at least one bone");
		}
		std::vector<int> chain{end};
		for (int i = 0; i < length; i++)
		{
			const int parent = model.joints[size_t(chain.back())].parentId;
			if (parent < 0 || parent >= int(model.joints.size()) || std::find(chain.begin(), chain.end(), parent) != chain.end())
			{
				throw mt_ex("The bone " + model.joints[size_t(end)].name + " has not " + std::to_string(length) + " bones above it for IK");
			}
			chain.push_back(parent);
		}
		std::reverse(chain.begin(), chain.end());
		return chain;
	}

	void solveIk(const SkeletalModel &model, Pose &pose, const std::vector<int> &chain, const glm::vec3 &target, bool keepEndRotation)
	{
		if (chain.size() < 2)
		{
			return;
		}
		std::vector<std::vector<int>> subtrees;
		for (int bone : chain)
		{
			subtrees.push_back(boneSubtree(model, bone));
		}
		const glm::quat endRotation = pose[size_t(chain.back())].rotation;

		if (chain.size() == 2)
		{
			aim(pose, subtrees[0], chain[0], pose[size_t(chain[1])].location, target);
		}
		else if (chain.size() == 3)
		{
			twoBone(pose, chain, subtrees, target);
		}
		else
		{
			fabrik(pose, chain, subtrees, target);
		}

		if (keepEndRotation)
		{
			const Point &end = pose[size_t(chain.back())];
			turn(pose, subtrees.back(), end.location, glm::normalize(endRotation * glm::inverse(end.rotation)));
		}
	}

	void reachBone(SkeletalModel &model, int bone, int length, const glm::vec3 &offset, const FrameRange &range)
	{
		const auto chain = ikChain(model, bone, length);
		const auto [first, last] = touched(model, range);
		for (int frame = first; frame <= last; frame++)
		{
			const float weight = range.weight(frame);
			if (weight <= 0.0f)
			{
				continue;
			}
			Pose pose = framePose(model, frame);
			solveIk(model, pose, chain, pose[size_t(bone)].location + offset * weight);
			setFrame(model, frame, pose);
		}
	}

	void pinBone(SkeletalModel &model, int bone, int length, int reference, const FrameRange &range)
	{
		const auto chain = ikChain(model, bone, length);
		const Point pinned = framePose(model, reference)[size_t(bone)];
		const auto subtree = boneSubtree(model, bone);
		const auto [first, last] = touched(model, range);
		for (int frame = first; frame <= last; frame++)
		{
			const float weight = range.weight(frame);
			if (weight <= 0.0f)
			{
				continue;
			}
			Pose pose = framePose(model, frame);
			const Point own = pose[size_t(bone)];
			solveIk(model, pose, chain, glm::mix(own.location, pinned.location, weight));
			// The rotation too, blended like the place
			const glm::quat rotation = glm::normalize(glm::slerp(own.rotation, pinned.rotation, weight));
			const Point &end = pose[size_t(bone)];
			turn(pose, subtree, end.location, glm::normalize(rotation * glm::inverse(end.rotation)));
			setFrame(model, frame, pose);
		}
	}
}
