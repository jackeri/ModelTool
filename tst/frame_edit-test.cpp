#include "gtest/gtest.h"
#include "frame_edit.h"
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
		auto model = std::unique_ptr<SkeletalModel>(dynamic_cast<SkeletalModel *>(loaded.release()));
		// Known sequences: 0-9, 10-19 played backwards (starts at 19), 20-29
		model->animations.clear();
		model->animations.push_back({"a", 0, 10, 20});
		Animation reversed{"b", 19, 10, 20};
		reversed.reversed = true;
		model->animations.push_back(reversed);
		model->animations.push_back({"c", 20, 10, 20});
		return model;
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

	void expectPose(const Pose &a, const Pose &b, float tolerance = 1e-3f)
	{
		ASSERT_EQ(a.size(), b.size());
		for (size_t i = 0; i < a.size(); i++)
		{
			EXPECT_NEAR(glm::distance(a[i].location, b[i].location), 0.0f, tolerance) << i;
			EXPECT_NEAR(std::abs(glm::dot(a[i].rotation, b[i].rotation)), 1.0f, tolerance) << i;
		}
	}
}

TEST(FrameEditTest, InsertDuplicateDeleteReverse)
{
	auto model = mannequin();
	const SkeletalModel original = *model;
	const int frames = model->numFrames();
	ASSERT_GE(frames, 30);

	// Two copies of frame 3 inside sequence b: b grows, c moves
	insertFrames(*model, 15, 2, 3);
	EXPECT_EQ(model->numFrames(), frames + 2);
	expectPose(framePose(*model, 15), framePose(original, 3));
	expectPose(framePose(*model, 17), framePose(original, 15));
	EXPECT_EQ(model->animations[0].startFrame, 0);
	EXPECT_EQ(model->animations[0].numFrames, 10);
	EXPECT_EQ(model->animations[1].numFrames, 12);
	EXPECT_EQ(model->animations[1].startFrame, 21); // backwards: starts at its last frame
	EXPECT_EQ(model->animations[2].startFrame, 22);
	EXPECT_EQ(model->bounds.size(), size_t(model->numFrames()));

	// Frames 18..21 gone: b loses 4 frames, c moves back
	deleteFrames(*model, 18, 21);
	EXPECT_EQ(model->numFrames(), frames - 2);
	EXPECT_EQ(model->animations[1].numFrames, 8);
	EXPECT_EQ(model->animations[1].startFrame, 17);
	EXPECT_EQ(model->animations[2].startFrame, 18);
	expectPose(framePose(*model, 18), framePose(original, 20));

	// Deleting a whole sequence removes it
	deleteFrames(*model, 0, 9);
	ASSERT_EQ(model->animations.size(), 2);
	EXPECT_EQ(model->animations[0].name, "b");

	// The duplicated end of a sequence belongs to it
	auto dup = std::make_unique<SkeletalModel>(original);
	duplicateFrames(*dup, 5, 9);
	EXPECT_EQ(dup->animations[0].numFrames, 15);
	EXPECT_EQ(dup->animations[2].startFrame, 25);
	expectPose(framePose(*dup, 10), framePose(original, 5));

	auto reversed = std::make_unique<SkeletalModel>(original);
	reverseFrames(*reversed, 2, 6);
	expectPose(framePose(*reversed, 2), framePose(original, 6));
	expectPose(framePose(*reversed, 4), framePose(original, 4));
	expectPose(framePose(*reversed, 7), framePose(original, 7));

	EXPECT_THROW(deleteFrames(*reversed, 0, reversed->numFrames() - 1), mt_exception);
	EXPECT_THROW(insertFrames(*reversed, -1, 1, 0), mt_exception);
	EXPECT_THROW(reverseFrames(*reversed, 5, 2), mt_exception);
	insertFrames(*reversed, reversed->numFrames(), 1, 0); // at the end
	expectPose(framePose(*reversed, reversed->numFrames() - 1), framePose(original, 0));
}

TEST(FrameEditTest, PastePoseWithEase)
{
	auto model = mannequin();
	const SkeletalModel original = *model;
	const Pose pose = framePose(*model, 20);
	pastePose(*model, pose, {5, 6, 2, 0});
	expectPose(framePose(*model, 5), pose);
	expectPose(framePose(*model, 6), pose);
	expectPose(framePose(*model, 7), framePose(original, 7));
	expectPose(framePose(*model, 2), framePose(original, 2));

	// An ease frame is in between, and the bones keep their lengths (blended in the parent spaces)
	const Pose eased = framePose(*model, 4);
	const Pose before = framePose(original, 4);
	float moved = 0.0f;
	for (size_t bone = 0; bone < eased.size(); bone++)
	{
		moved += glm::distance(eased[bone].location, before[bone].location);
		const int parent = model->joints[bone].parentId;
		if (parent >= 0)
		{
			EXPECT_NEAR(glm::distance(eased[bone].location, eased[size_t(parent)].location),
						glm::distance(before[bone].location, before[size_t(parent)].location), 1e-3f);
		}
	}
	EXPECT_GT(moved, 0.0f);

	EXPECT_THROW(pastePose(*model, Pose(3), {0, 0}), mt_exception);
}

TEST(FrameEditTest, MirrorPose)
{
	auto model = mannequin();
	const SkeletalModel original = *model;
	const int left = find(*model, "Bip01 L UpperArm");
	const int right = find(*model, "Bip01 R UpperArm");
	ASSERT_GE(left, 0);
	EXPECT_EQ(mirrorBone(*model, left), right);
	EXPECT_EQ(mirrorBone(*model, right), left);
	EXPECT_EQ(mirrorBone(*model, find(*model, "Bip01 Spine")), find(*model, "Bip01 Spine"));

	const int frame = 12;
	mirrorPose(*model, {frame, frame});
	const Pose before = framePose(original, frame);
	const Pose after = framePose(*model, frame);
	const int root = 0;
	const float plane = before[root].location.y;
	// The left arm is where the right one was, reflected
	glm::vec3 expected = before[size_t(right)].location;
	expected.y = 2.0f * plane - expected.y;
	EXPECT_NEAR(glm::distance(after[size_t(left)].location, expected), 0.0f, 1e-3f);

	// Mirrored twice is the pose again, other frames stay
	mirrorPose(*model, {frame, frame});
	expectPose(framePose(*model, frame), before);
	expectPose(framePose(*model, frame + 1), framePose(original, frame + 1));
}
