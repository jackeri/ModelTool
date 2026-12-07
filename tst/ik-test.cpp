#include "gtest/gtest.h"
#include "ik.h"
#include "filesystem.h"

#include <filesystem>
#include <memory>

using namespace mt;
using namespace mt::model;
using namespace mt::model::skeletal;

namespace {
	std::unique_ptr<SkeletalModel> mannequin()
	{
		mt::io::FileSystem disk;
		std::unique_ptr<Model> loaded(
			model::io::loadModel(disk.loadFile(std::filesystem::absolute("data/models/mdm/mannequin.mdm").string())));
		model::io::loadAnimation(loaded.get(), disk.loadFile(std::filesystem::absolute("data/models/mdm/mannequin.mdx").string()));
		return std::unique_ptr<SkeletalModel>(dynamic_cast<SkeletalModel *>(loaded.release()));
	}

	int find(const SkeletalModel &model, const std::string &name)
	{
		for (size_t i = 0; i < model.joints.size(); i++)
		{
			if (model.joints[i].name == name)
			{
				return int(i);
			}
		}
		return -1;
	}

	/*! Every bone's distance to its parent */
	std::vector<float> lengths(const SkeletalModel &model, const Pose &pose)
	{
		std::vector<float> out;
		for (size_t bone = 0; bone < pose.size(); bone++)
		{
			const int parent = model.joints[bone].parentId;
			out.push_back(parent >= 0 ? glm::distance(pose[bone].location, pose[size_t(parent)].location) : 0.0f);
		}
		return out;
	}

	void expectLengths(const std::vector<float> &a, const std::vector<float> &b)
	{
		ASSERT_EQ(a.size(), b.size());
		for (size_t i = 0; i < a.size(); i++)
		{
			EXPECT_NEAR(a[i], b[i], 1e-3f) << i;
		}
	}
}

TEST(IkTest, Chains)
{
	auto model = mannequin();
	const int hand = find(*model, "Bip01 L Hand");
	ASSERT_GE(hand, 0);
	const auto chain = ikChain(*model, hand, 2);
	ASSERT_EQ(chain.size(), 3);
	EXPECT_EQ(model->joints[size_t(chain[0])].name, "Bip01 L UpperArm");
	EXPECT_EQ(model->joints[size_t(chain[1])].name, "Bip01 L Forearm");
	EXPECT_EQ(chain[2], hand);
	EXPECT_THROW(ikChain(*model, find(*model, "Bip01 Pelvis"), 2), mt_exception);
	EXPECT_THROW(ikChain(*model, hand, 0), mt_exception);
}

TEST(IkTest, TwoBoneReach)
{
	auto model = mannequin();
	const int hand = find(*model, "Bip01 L Hand");
	const auto chain = ikChain(*model, hand, 2);
	const int frame = 5;
	Pose pose = framePose(*model, frame);
	const Pose before = pose;

	// A place nearer to the shoulder (always reachable): the hand gets there, the shoulder and the bone lengths stay
	const glm::vec3 shoulder = before[size_t(chain[0])].location;
	const glm::vec3 target = shoulder + (before[size_t(hand)].location - shoulder) * 0.7f + glm::vec3(0, 0, 1);
	solveIk(*model, pose, chain, target);
	EXPECT_NEAR(glm::distance(pose[size_t(hand)].location, target), 0.0f, 1e-3f);
	EXPECT_EQ(pose[size_t(chain[0])].location, shoulder);
	expectLengths(lengths(*model, pose), lengths(*model, before));
	// The hand keeps its rotation, the other arm does not move
	EXPECT_NEAR(std::abs(glm::dot(pose[size_t(hand)].rotation, before[size_t(hand)].rotation)), 1.0f, 1e-5f);
	const int other = find(*model, "Bip01 R Hand");
	EXPECT_EQ(pose[size_t(other)].location, before[size_t(other)].location);

	// The elbow bends to the same side as before
	auto side = [&](const Pose &p) {
		const glm::vec3 a = p[size_t(chain[0])].location, b = p[size_t(chain[1])].location, c = p[size_t(chain[2])].location;
		return glm::cross(b - a, c - a);
	};
	EXPECT_GT(glm::dot(side(pose), side(before)), 0.0f);

	// Out of reach: the arm stretches towards it
	Pose far = before;
	const glm::vec3 away = shoulder + glm::normalize(before[size_t(hand)].location - shoulder) * 1000.0f;
	solveIk(*model, far, chain, away);
	const float armLength = glm::distance(before[size_t(chain[0])].location, before[size_t(chain[1])].location)
							+ glm::distance(before[size_t(chain[1])].location, before[size_t(chain[2])].location);
	EXPECT_NEAR(glm::distance(far[size_t(hand)].location, shoulder), armLength, 1e-2f);
}

TEST(IkTest, LongChainWithFabrik)
{
	auto model = mannequin();
	const int head = find(*model, "Bip01 Head");
	const auto chain = ikChain(*model, head, 4);
	ASSERT_EQ(chain.size(), 5);
	Pose pose = framePose(*model, 3);
	const Pose before = pose;
	const glm::vec3 target = before[size_t(head)].location + glm::vec3(2, 1, -0.5f);
	solveIk(*model, pose, chain, target);
	EXPECT_NEAR(glm::distance(pose[size_t(head)].location, target), 0.0f, 0.02f);
	expectLengths(lengths(*model, pose), lengths(*model, before));
	EXPECT_EQ(pose[size_t(chain[0])].location, before[size_t(chain[0])].location);
}

TEST(IkTest, ReachAndPinOverFrames)
{
	auto model = mannequin();
	const SkeletalModel original = *model;
	const int foot = find(*model, "Bip01 L Foot");
	ASSERT_GE(foot, 0);

	// Reach: the foot moves by the offset in the range, by part of it in an ease frame
	const glm::vec3 offset{0.5f, 0, 0.5f};
	reachBone(*model, foot, 2, offset, {4, 6, 2, 0});
	for (int frame : {4, 6})
	{
		EXPECT_NEAR(
			glm::distance(framePose(*model, frame)[size_t(foot)].location, framePose(original, frame)[size_t(foot)].location + offset),
			0.0f, 1e-2f)
			<< frame;
	}
	const float eased = glm::distance(framePose(*model, 3)[size_t(foot)].location, framePose(original, 3)[size_t(foot)].location);
	EXPECT_GT(eased, 0.0f);
	EXPECT_LT(eased, glm::length(offset));
	EXPECT_EQ(framePose(*model, 7)[size_t(foot)].location, framePose(original, 7)[size_t(foot)].location);

	// Pin: the foot stays where it is in frame 10 over frames 10..13 (place and rotation)
	auto pinned = std::make_unique<SkeletalModel>(original);
	pinBone(*pinned, foot, 2, 10, {10, 13});
	const Point planted = framePose(original, 10)[size_t(foot)];
	for (int frame = 10; frame <= 13; frame++)
	{
		const Point now = framePose(*pinned, frame)[size_t(foot)];
		EXPECT_NEAR(glm::distance(now.location, planted.location), 0.0f, 1e-2f) << frame;
		EXPECT_NEAR(std::abs(glm::dot(now.rotation, planted.rotation)), 1.0f, 1e-4f) << frame;
		expectLengths(lengths(*pinned, framePose(*pinned, frame)), lengths(original, framePose(original, frame)));
	}
	EXPECT_THROW(pinBone(*pinned, foot, 2, -1, {0, 0}), mt_exception);
}
