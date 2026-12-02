#include "biped_pose.h"
#include "skeletal_tools.h"

namespace mt::model::skeletal {

	namespace {
		/*! A bone turned to a direction: its direction is the vector to the child's position */
		struct Target {
			const char *bone;
			const char *child;
			int direction; ///< 0 up, 1 down, 2 left arm, 3 right arm
		};

		// Parents before children: a bone is turned after the bones above it
		const Target TARGETS[] = {
			{"Bip01 Spine", "Bip01 Spine1", 0},			{"Bip01 Spine1", "Bip01 Spine2", 0},	{"Bip01 Spine2", "Bip01 Spine3", 0},
			{"Bip01 Spine3", "Bip01 Neck", 0},			{"Bip01 Neck", "Bip01 Head", 0},		{"Bip01 L Thigh", "Bip01 L Calf", 1},
			{"Bip01 L Calf", "Bip01 L Foot", 1},		{"Bip01 R Thigh", "Bip01 R Calf", 1},	{"Bip01 R Calf", "Bip01 R Foot", 1},
			{"Bip01 L UpperArm", "Bip01 L Forearm", 2}, {"Bip01 L Forearm", "Bip01 L Hand", 2}, {"Bip01 L Hand", "Bip01 L Finger2", 2},
			{"Bip01 R UpperArm", "Bip01 R Forearm", 3}, {"Bip01 R Forearm", "Bip01 R Hand", 3}, {"Bip01 R Hand", "Bip01 R Finger2", 3},
		};

		// Bones that keep the orientation of the source pose: the head looks ahead, the feet stay flat
		const char *const KEPT[] = {"Bip01 Head", "Bip01 L Foot", "Bip01 R Foot"};

		int findBone(const SkeletalModel &model, const std::string &name)
		{
			const std::string lower = tools::lowercase(name);
			for (size_t i = 0; i < model.joints.size(); i++)
			{
				if (tools::lowercase(model.joints[i].name) == lower)
				{
					return int(i);
				}
			}
			return -1;
		}
	}

	bool parseBipedPose(const std::string &text, float &armAngle)
	{
		const std::string lower = tools::lowercase(text);
		if (lower == "t")
		{
			armAngle = 0.0f;
			return true;
		}
		if (lower == "a")
		{
			armAngle = A_POSE_ARM_ANGLE;
			return true;
		}
		if (lower.size() > 2 && lower.compare(0, 2, "a:") == 0)
		{
			try
			{
				size_t used = 0;
				const float angle = std::stof(lower.substr(2), &used);
				if (used == lower.size() - 2 && angle >= -90.0f && angle <= 90.0f)
				{
					armAngle = angle;
					return true;
				}
			}
			catch (const std::exception &)
			{}
		}
		return false;
	}

	std::vector<Point> bipedPose(const SkeletalModel &model, int frame, float armAngle)
	{
		if (frame != FRAME_BIND_POSE && (frame < 0 || frame >= model.numFrames()))
		{
			throw mt_ex("The model has no frame " + std::to_string(frame) + " to pose from");
		}

		std::vector<Point> pose;
		pose.reserve(model.joints.size());
		for (const auto &joint : model.joints)
		{
			pose.push_back(frame == FRAME_BIND_POSE ? static_cast<const Point &>(joint) : joint.frames.at(size_t(frame)));
		}

		const int leftArm = findBone(model, "Bip01 L UpperArm");
		const int rightArm = findBone(model, "Bip01 R UpperArm");
		if (leftArm < 0 || rightArm < 0)
		{
			throw mt_ex("A T- or A-pose needs a Biped skeleton (Bip01 L UpperArm and Bip01 R UpperArm)");
		}

		// Is bone a in the subtree of bone b (b included)
		auto inSubtree = [&](int a, int b) {
			for (int guard = 0; a >= 0 && guard <= int(model.joints.size()); guard++)
			{
				if (a == b)
				{
					return true;
				}
				a = model.joints[size_t(a)].parentId;
			}
			return false;
		};
		// Turn a bone and everything under it around the bone's position
		auto turn = [&](int bone, const glm::quat &rotation) {
			const glm::vec3 pivot = pose[size_t(bone)].location;
			for (size_t i = 0; i < pose.size(); i++)
			{
				if (inSubtree(int(i), bone))
				{
					pose[i].location = pivot + rotation * (pose[i].location - pivot);
					pose[i].rotation = glm::normalize(rotation * pose[i].rotation);
				}
			}
		};

		std::vector<std::pair<int, glm::quat>> kept;
		for (const char *name : KEPT)
		{
			const int bone = findBone(model, name);
			if (bone >= 0)
			{
				kept.emplace_back(bone, pose[size_t(bone)].rotation);
			}
		}

		// The model's left in the horizontal plane, from the right shoulder to the left one
		const glm::vec3 up{0, 0, 1};
		glm::vec3 side = pose[size_t(leftArm)].location - pose[size_t(rightArm)].location;
		side -= up * glm::dot(side, up);
		if (glm::length(side) < 1e-4f)
		{
			throw mt_ex("The arms of the pose are not side by side");
		}
		side = glm::normalize(side);
		const float angle = glm::radians(armAngle);
		const glm::vec3 directions[4] = {up, -up, glm::normalize(side * std::cos(angle) - up * std::sin(angle)),
										 glm::normalize(-side * std::cos(angle) - up * std::sin(angle))};

		for (const auto &target : TARGETS)
		{
			const int bone = findBone(model, target.bone);
			const int child = findBone(model, target.child);
			if (bone < 0 || child < 0)
			{
				continue;
			}
			const glm::vec3 offset = pose[size_t(child)].location - pose[size_t(bone)].location;
			if (glm::length(offset) < 1e-4f)
			{
				continue;
			}
			turn(bone, glm::rotation(glm::normalize(offset), directions[target.direction]));
		}

		for (const auto &[bone, rotation] : kept)
		{
			turn(bone, glm::normalize(rotation * glm::inverse(pose[size_t(bone)].rotation)));
		}
		return pose;
	}

	void applyBipedPose(SkeletalModel &model, int frame, float armAngle)
	{
		const std::vector<Point> pose = bipedPose(model, frame, armAngle);
		for (size_t i = 0; i < model.joints.size(); i++)
		{
			model.joints[i].frames.assign(1, pose[i]);
		}
		model.animations.clear();
		model.currentFrame = 0;
		model.firstExportFrame = 0;
		model.lastExportFrame = -1;
		if (model.hasBindPose)
		{
			bakeBindPose(model, 0, true);
		}
		calculateBounds(model);
	}
}
