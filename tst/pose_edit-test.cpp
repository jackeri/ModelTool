#include "gtest/gtest.h"
#include "pose_edit.h"
#include "model_history.h"
#include "model_export.h"
#include "filesystem.h"
#include "morph_model.h"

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

	/*! A bone with children: the one with the most bones under it, other than a root */
	int innerBone(const SkeletalModel &model)
	{
		int best = -1;
		size_t most = 0;
		for (int bone = 0; bone < int(model.joints.size()); bone++)
		{
			const size_t size = boneSubtree(model, bone).size();
			if (model.joints[size_t(bone)].parentId >= 0 && size > most && size < model.joints.size())
			{
				best = bone;
				most = size;
			}
		}
		return best;
	}

	void expectNear(const glm::quat &a, const glm::quat &b)
	{
		EXPECT_NEAR(std::abs(glm::dot(a, b)), 1.0f, 1e-5f);
	}

	void expectNear(const glm::vec3 &a, const glm::vec3 &b)
	{
		EXPECT_NEAR(glm::distance(a, b), 0.0f, 1e-3f);
	}
}

TEST(PoseEditTest, FrameRangeWeights)
{
	const FrameRange range{10, 12, 3, 1};
	EXPECT_EQ(range.weight(6), 0.0f);
	EXPECT_GT(range.weight(7), 0.0f);
	EXPECT_LT(range.weight(7), range.weight(8));
	EXPECT_LT(range.weight(9), 1.0f);
	EXPECT_EQ(range.weight(10), 1.0f);
	EXPECT_EQ(range.weight(12), 1.0f);
	EXPECT_FLOAT_EQ(range.weight(13), 0.5f);
	EXPECT_EQ(range.weight(14), 0.0f);
	EXPECT_EQ((FrameRange{5, 5}).weight(4), 0.0f);
}

TEST(PoseEditTest, RotateBoneWithItsSubtree)
{
	auto model = mannequin();
	ASSERT_TRUE(model);
	ASSERT_GT(model->numFrames(), 4);
	const SkeletalModel before = *model;
	const int bone = innerBone(*model);
	ASSERT_GE(bone, 0);
	const auto subtree = boneSubtree(*model, bone);
	ASSERT_GT(subtree.size(), 1);

	// 30 degrees around model Z in frame 2 only
	const glm::quat turn = glm::angleAxis(glm::radians(30.0f), glm::vec3(0, 0, 1));
	rotateBone(*model, bone, turn, 2, {2, 2});

	const glm::vec3 pivot = before.joints[size_t(bone)].frames[2].location;
	for (int i = 0; i < int(model->joints.size()); i++)
	{
		const auto &now = model->joints[size_t(i)].frames;
		const auto &old = before.joints[size_t(i)].frames;
		const bool inside = std::find(subtree.begin(), subtree.end(), i) != subtree.end();
		if (inside)
		{
			expectNear(now[2].location, pivot + turn * (old[2].location - pivot));
			expectNear(now[2].rotation, turn * old[2].rotation);
		}
		else
		{
			EXPECT_EQ(now[2].location, old[2].location) << i;
		}
		// Other frames stay
		EXPECT_EQ(now[1].location, old[1].location);
		EXPECT_EQ(now[3].rotation, old[3].rotation);
	}

	// In other frames the change is the same in the bone's own space
	auto all = std::make_unique<SkeletalModel>(before);
	rotateBone(*all, bone, turn, 2, {0, all->numFrames() - 1});
	const glm::quat start = before.joints[size_t(bone)].frames[2].rotation;
	const glm::quat local = glm::inverse(start) * turn * start;
	for (int frame : {0, 3, all->numFrames() - 1})
	{
		const glm::quat old = before.joints[size_t(bone)].frames[size_t(frame)].rotation;
		expectNear(all->joints[size_t(bone)].frames[size_t(frame)].rotation, old * local);
	}

	EXPECT_THROW(rotateBone(*model, -1, turn, 0, {0, 0}), mt_exception);
	EXPECT_THROW(rotateBone(*model, bone, turn, model->numFrames(), {0, 0}), mt_exception);
}

TEST(PoseEditTest, EasedRotationAndMove)
{
	auto model = mannequin();
	const SkeletalModel before = *model;
	const int bone = innerBone(*model);
	const glm::quat turn = glm::angleAxis(glm::radians(40.0f), glm::vec3(1, 0, 0));
	rotateBone(*model, bone, turn, 2, {2, 2, 2, 0});

	// Frame 1 gets part of the change, frame 0 (2 before, weight > 0) a smaller part, frame 3 none
	auto angle = [&](int frame) {
		const glm::quat change = model->joints[size_t(bone)].frames[size_t(frame)].rotation
								 * glm::inverse(before.joints[size_t(bone)].frames[size_t(frame)].rotation);
		return glm::degrees(2.0f * std::acos(std::min(std::abs(change.w), 1.0f)));
	};
	EXPECT_NEAR(angle(2), 40.0f, 0.01f);
	EXPECT_GT(angle(1), angle(0));
	EXPECT_GT(angle(0), 0.0f);
	EXPECT_LT(angle(1), 40.0f);
	EXPECT_NEAR(angle(3), 0.0f, 1e-3f);

	// Moving a root bone moves the whole skeleton in model space
	int root = 0;
	while (model->joints[size_t(root)].parentId >= 0)
	{
		root++;
	}
	auto moved = std::make_unique<SkeletalModel>(before);
	moveBone(*moved, root, {1, 2, 3}, 0, {0, moved->numFrames() - 1});
	for (const int i : boneSubtree(*moved, root))
	{
		expectNear(moved->joints[size_t(i)].frames[3].location, before.joints[size_t(i)].frames[3].location + glm::vec3(1, 2, 3));
	}
}

TEST(ModelHistoryTest, UndoRedo)
{
	auto model = mannequin();
	History history(2);
	EXPECT_FALSE(history.canUndo());
	model->currentFrame = 3;

	// An interaction that changes nothing is no step
	history.begin(*model);
	EXPECT_TRUE(history.active());
	EXPECT_FALSE(history.end());
	EXPECT_FALSE(history.canUndo());

	const std::string name = model->joints[0].name;
	history.begin(*model);
	model->joints[0].name = "first";
	history.changed("Rename");
	history.changed("Ignored"); // the first label counts
	EXPECT_TRUE(history.end());
	EXPECT_EQ(history.undoLabel(), "Rename");

	history.record(*model, "Remove");
	model->meshes.pop_back();
	history.end();

	Model *same = model.get();
	model->currentFrame = 4;
	ASSERT_TRUE(history.undo(*model));
	EXPECT_EQ(model.get(), same);
	EXPECT_EQ(model->currentFrame, 4); // the view's frame stays
	EXPECT_EQ(model->meshes.size(), 4);
	EXPECT_EQ(history.redoLabel(), "Remove");
	ASSERT_TRUE(history.undo(*model));
	EXPECT_EQ(model->joints[0].name, name);
	EXPECT_FALSE(history.undo(*model));

	ASSERT_TRUE(history.redo(*model));
	EXPECT_EQ(model->joints[0].name, "first");
	ASSERT_TRUE(history.redo(*model));
	EXPECT_EQ(model->meshes.size(), 3);
	EXPECT_FALSE(history.redo(*model));

	// A new step drops the redo steps; the limit drops the oldest
	history.undo(*model);
	history.record(*model, "Three");
	history.end();
	EXPECT_FALSE(history.canRedo());
	history.record(*model, "Four");
	history.end();
	EXPECT_TRUE(history.undo(*model));
	EXPECT_TRUE(history.undo(*model));
	EXPECT_FALSE(history.undo(*model)); // limit 2

	// Morph models too
	morph::MorphModel tube;
	tube.name = "tube";
	History morphs;
	morphs.record(tube, "Rename");
	tube.name = "pipe";
	morphs.end();
	morphs.undo(tube);
	EXPECT_EQ(tube.name, "tube");

	history.clear();
	EXPECT_FALSE(history.canUndo());
	EXPECT_FALSE(history.canRedo());
}

TEST(ModelAxesTest, RotationsAndAxes)
{
	auto near = [](const glm::vec3 &a, const glm::vec3 &b) { return glm::distance(a, b) < 1e-5f; };
	// z:90 turns X to Y; turns apply in order
	EXPECT_TRUE(near(parseRotation("z:90") * glm::vec3(1, 0, 0), {0, 1, 0}));
	EXPECT_TRUE(near(parseRotation("x:90,z:90") * glm::vec3(0, 1, 0), {0, 0, 1}));
	EXPECT_TRUE(near(parseRotation("Z:-90") * glm::vec3(0, 1, 0), {1, 0, 0}));
	EXPECT_THROW(parseRotation(""), mt_exception);
	EXPECT_THROW(parseRotation("z90"), mt_exception);
	EXPECT_THROW(parseRotation("z:abc"), mt_exception);
	EXPECT_THROW(parseAxis("w"), mt_exception);
	EXPECT_TRUE(near(parseAxis("-Y"), {0, -1, 0}));

	// Facing -Y with Z up (Blender): -Y becomes +X, Z stays
	const glm::quat blender = axesRotation({0, -1, 0}, {0, 0, 1});
	EXPECT_TRUE(near(blender * glm::vec3(0, -1, 0), {1, 0, 0}));
	EXPECT_TRUE(near(blender * glm::vec3(0, 0, 1), {0, 0, 1}));
	EXPECT_TRUE(near(blender * glm::vec3(1, 0, 0), {0, 1, 0}));
	// Facing +Z with Y up: +Z becomes +X, +Y becomes +Z
	const glm::quat yUp = axesRotation({0, 0, 1}, {0, 1, 0});
	EXPECT_TRUE(near(yUp * glm::vec3(0, 0, 1), {1, 0, 0}));
	EXPECT_TRUE(near(yUp * glm::vec3(0, 1, 0), {0, 0, 1}));
	EXPECT_THROW(axesRotation({1, 0, 0}, {1, 0, 0}), mt_exception);

	// Any two of forward, up and right
	auto same = [](const glm::quat &a, const glm::quat &b) { return std::abs(glm::dot(a, b)) > 1 - 1e-5f; };
	const glm::vec3 f{0, -1, 0}, u{0, 0, 1}, r{-1, 0, 0}; // Blender: faces -Y, Z up, right is -X
	EXPECT_TRUE(same(modelAxesRotation(&f, &u, nullptr), blender));
	EXPECT_TRUE(same(modelAxesRotation(&f, nullptr, &r), blender));
	EXPECT_TRUE(same(modelAxesRotation(nullptr, &u, &r), blender));
	EXPECT_TRUE(same(modelAxesRotation(nullptr, nullptr, &r), blender));
	EXPECT_TRUE(same(modelAxesRotation(&f, &u, &r), blender));
	const glm::vec3 left{1, 0, 0};
	EXPECT_THROW(modelAxesRotation(&f, &u, &left), mt_exception); // mirrored
	const glm::vec3 y{0, 1, 0};
	EXPECT_TRUE(near(modelAxesRotation(nullptr, &y, nullptr) * y, {0, 0, 1}));
	EXPECT_TRUE(same(modelAxesRotation(nullptr, nullptr, nullptr), glm::quat(1, 0, 0, 0)));
}
