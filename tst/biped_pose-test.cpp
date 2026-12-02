#include "gtest/gtest.h"
#include "biped_pose.h"
#include "filesystem.h"
#include "model.h"
#include "skeletal_model.h"

#include <filesystem>
#include <memory>

using namespace mt;
using model::skeletal::SkeletalModel;

namespace {
	std::unique_ptr<Model> loadMannequin()
	{
		io::FileSystem disk;
		std::unique_ptr<Model> loaded(
			model::io::loadModel(disk.loadFile(std::filesystem::absolute("data/models/mdm/mannequin.mdm").string())));
		model::io::loadAnimation(loaded.get(), disk.loadFile(std::filesystem::absolute("data/models/mdm/mannequin.mdx").string()));
		return loaded;
	}

	int bone(const SkeletalModel &skeletal, const std::string &name)
	{
		for (size_t i = 0; i < skeletal.joints.size(); i++)
		{
			if (skeletal.joints[i].name == name)
			{
				return int(i);
			}
		}
		return -1;
	}

	glm::vec3 direction(const SkeletalModel &skeletal, const std::string &from, const std::string &to)
	{
		const auto &frame = [&](const std::string &name) { return skeletal.joints.at(size_t(bone(skeletal, name))).frames.at(0); };
		return glm::normalize(frame(to).location - frame(from).location);
	}
}

TEST(BipedPoseTest, Parse)
{
	float angle = -1.0f;
	EXPECT_TRUE(model::skeletal::parseBipedPose("t", angle));
	EXPECT_FLOAT_EQ(angle, 0.0f);
	EXPECT_TRUE(model::skeletal::parseBipedPose("A", angle));
	EXPECT_FLOAT_EQ(angle, model::skeletal::A_POSE_ARM_ANGLE);
	EXPECT_TRUE(model::skeletal::parseBipedPose("a:30", angle));
	EXPECT_FLOAT_EQ(angle, 30.0f);
	for (const char *invalid : {"", "x", "a:", "a:30x", "a:100", "t:10"})
	{
		EXPECT_FALSE(model::skeletal::parseBipedPose(invalid, angle)) << invalid;
	}
}

TEST(BipedPoseTest, APose)
{
	auto loaded = loadMannequin();
	auto &skeletal = dynamic_cast<SkeletalModel &>(*loaded);
	ASSERT_GT(skeletal.numFrames(), 1);
	const int source = 3;
	const auto before = skeletal.joints;

	model::skeletal::applyBipedPose(skeletal, source, 40.0f);
	EXPECT_EQ(skeletal.numFrames(), 1);
	EXPECT_TRUE(skeletal.animations.empty());
	EXPECT_EQ(skeletal.bounds.size(), 1);

	auto near = [](const glm::vec3 &a, const glm::vec3 &b) { return glm::length(a - b) < 1e-3f; };
	const glm::vec3 up{0, 0, 1};
	EXPECT_TRUE(near(direction(skeletal, "Bip01 Spine", "Bip01 Spine1"), up));
	EXPECT_TRUE(near(direction(skeletal, "Bip01 Neck", "Bip01 Head"), up));
	EXPECT_TRUE(near(direction(skeletal, "Bip01 L Thigh", "Bip01 L Calf"), -up));
	EXPECT_TRUE(near(direction(skeletal, "Bip01 R Calf", "Bip01 R Foot"), -up));

	// The arms 40 degrees below horizontal, out to their own sides, and the forearms and hands in line
	const glm::vec3 left = direction(skeletal, "Bip01 L UpperArm", "Bip01 L Forearm");
	const glm::vec3 right = direction(skeletal, "Bip01 R UpperArm", "Bip01 R Forearm");
	EXPECT_NEAR(left.z, -std::sin(glm::radians(40.0f)), 1e-3f);
	EXPECT_NEAR(right.z, -std::sin(glm::radians(40.0f)), 1e-3f);
	EXPECT_LT(glm::dot(glm::vec2(left), glm::vec2(right)), -0.99f * glm::dot(glm::vec2(left), glm::vec2(left)));
	EXPECT_TRUE(near(direction(skeletal, "Bip01 L Forearm", "Bip01 L Hand"), left));
	EXPECT_TRUE(near(direction(skeletal, "Bip01 R Hand", "Bip01 R Finger2"), right));

	// The head and the feet keep their orientation
	for (const char *name : {"Bip01 Head", "Bip01 L Foot", "Bip01 R Foot"})
	{
		const glm::quat a = before[size_t(bone(skeletal, name))].frames[source].rotation;
		const glm::quat b = skeletal.joints[size_t(bone(skeletal, name))].frames[0].rotation;
		EXPECT_GT(std::abs(glm::dot(a, b)), 0.9999f) << name;
	}

	// The bones keep their lengths
	for (size_t i = 0; i < skeletal.joints.size(); i++)
	{
		const int parent = skeletal.joints[i].parentId;
		if (parent < 0)
		{
			continue;
		}
		const float was = glm::distance(before[i].frames[source].location, before[size_t(parent)].frames[source].location);
		const float is = glm::distance(skeletal.joints[i].frames[0].location, skeletal.joints[size_t(parent)].frames[0].location);
		EXPECT_NEAR(was, is, 1e-3f) << skeletal.joints[i].name;
	}
}

TEST(BipedPoseTest, TPoseAndErrors)
{
	auto loaded = loadMannequin();
	auto &skeletal = dynamic_cast<SkeletalModel &>(*loaded);
	const auto pose = model::skeletal::bipedPose(skeletal, 0, 0.0f);
	const auto arm = glm::normalize(pose[size_t(bone(skeletal, "Bip01 L Forearm"))].location
									- pose[size_t(bone(skeletal, "Bip01 L UpperArm"))].location);
	EXPECT_NEAR(arm.z, 0.0f, 1e-3f);

	EXPECT_THROW(model::skeletal::bipedPose(skeletal, skeletal.numFrames(), 0.0f), mt_exception);

	// No Biped arms
	SkeletalModel plain;
	plain.joints.resize(1);
	plain.joints[0].name = "root";
	plain.joints[0].parentId = -1;
	EXPECT_THROW(model::skeletal::bipedPose(plain, FRAME_BIND_POSE, 0.0f), mt_exception);
}
