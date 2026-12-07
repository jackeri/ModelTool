#include "gtest/gtest.h"
#include "keyframes.h"
#include "filesystem.h"

#include <filesystem>
#include <memory>

using namespace mt;
using namespace mt::model;
using namespace mt::model::skeletal;

namespace {
	std::unique_ptr<SkeletalModel> load(const std::string &mesh, const std::string &animation = "")
	{
		mt::io::FileSystem disk;
		std::unique_ptr<Model> loaded(model::io::loadModel(disk.loadFile(std::filesystem::absolute(mesh).string())));
		if (!animation.empty())
		{
			model::io::loadAnimation(loaded.get(), disk.loadFile(std::filesystem::absolute(animation).string()));
		}
		return std::unique_ptr<SkeletalModel>(dynamic_cast<SkeletalModel *>(loaded.release()));
	}

	float angle(const glm::quat &a, const glm::quat &b)
	{
		return glm::degrees(2.0f * std::acos(std::min(std::abs(glm::dot(a, b)), 1.0f)));
	}
}

TEST(KeyframesTest, FindKeysGivesTheFramesBack)
{
	auto model = load("data/models/mdm/mannequin.mdm", "data/models/mdm/mannequin.mdx");
	model->animations.clear();
	model->animations.push_back({"a", 0, 20, 20});
	model->animations.push_back({"b", 20, model->numFrames() - 20, 20});
	const SkeletalModel original = *model;

	const auto segments = keySegments(*model);
	ASSERT_EQ(segments.size(), 2);
	EXPECT_EQ(segments[0], std::make_pair(0, 19));
	EXPECT_EQ(segments[1], std::make_pair(20, model->numFrames() - 1));

	const KeyOptions options{0.5f, 0.05f};
	const size_t keys = findKeys(*model, options);
	EXPECT_GT(keys, 0);
	EXPECT_LT(keys, model->joints.size() * size_t(model->numFrames()));
	for (const auto &joint : model->joints)
	{
		// Every part starts and ends with a key
		for (int frame : {0, 19, 20, model->numFrames() - 1})
		{
			EXPECT_TRUE(std::binary_search(joint.keys.begin(), joint.keys.end(), frame)) << joint.name << " " << frame;
		}
	}
	EXPECT_TRUE(hasKeys(*model));
	EXPECT_FALSE(keyFrames(*model, -1).empty());

	// Interpolating every frame from the keys stays within the tolerance (in each bone's parent space)
	interpolateKeys(*model, {}, 0, model->numFrames() - 1);
	for (int frame = 0; frame < model->numFrames(); frame++)
	{
		const Pose now = localPose(*model, framePose(*model, frame));
		const Pose was = localPose(original, framePose(original, frame));
		for (size_t bone = 0; bone < now.size(); bone++)
		{
			EXPECT_LE(angle(now[bone].rotation, was[bone].rotation), options.angle * 1.01f) << frame << " " << bone;
			EXPECT_LE(glm::distance(now[bone].location, was[bone].location), options.distance * 1.01f) << frame << " " << bone;
		}
	}

	clearKeys(*model);
	EXPECT_FALSE(hasKeys(*model));
}

TEST(KeyframesTest, AnimateAModelWithoutFrames)
{
	auto model = load("data/models/md5/bob_lamp_update_export.md5mesh");
	ASSERT_TRUE(model);
	ASSERT_EQ(model->numFrames(), 0);
	ASSERT_FALSE(model->joints.empty());

	createAnimation(*model, 21, 24, "wave");
	EXPECT_EQ(model->numFrames(), 21);
	ASSERT_EQ(model->animations.size(), 1);
	EXPECT_EQ(model->animations[0].name, "wave");
	EXPECT_EQ(model->animations[0].numFrames, 21);
	EXPECT_EQ(model->bounds.size(), 21);
	EXPECT_EQ(model->joints[0].keys, (std::vector<int>{0, 20}));
	EXPECT_EQ(model->joints[0].frames[10].location, model->joints[0].location);
	EXPECT_THROW(createAnimation(*model, 5, 24, "again"), mt_exception);

	// Turn a bone in frame 10 and make it a key: the frames around follow smoothly, the ends stay
	int bone = 1;
	while (bone < int(model->joints.size()) && model->joints[size_t(bone)].parentId < 0)
	{
		bone++;
	}
	const glm::quat bind = model->joints[size_t(bone)].rotation;
	rotateBone(*model, bone, glm::angleAxis(glm::radians(60.0f), glm::vec3(0, 0, 1)), 10, {10, 10});
	addKey(*model, bone, 10);
	interpolateAround(*model, {bone}, 10);
	EXPECT_EQ(model->joints[size_t(bone)].keys, (std::vector<int>{0, 10, 20}));
	const float at5 = angle(model->joints[size_t(bone)].frames[5].rotation, bind);
	EXPECT_GT(at5, 5.0f);
	EXPECT_LT(at5, 55.0f);
	EXPECT_LT(angle(model->joints[size_t(bone)].frames[2].rotation, bind), at5);
	EXPECT_NEAR(angle(model->joints[size_t(bone)].frames[10].rotation, bind), 60.0f, 0.01f);
	EXPECT_NEAR(angle(model->joints[size_t(bone)].frames[0].rotation, bind), 0.0f, 0.01f);
	EXPECT_NEAR(angle(model->joints[size_t(bone)].frames[20].rotation, bind), 0.0f, 0.01f);
	// Its children moved along (they keep their place relative to it)
	for (size_t child = 0; child < model->joints.size(); child++)
	{
		if (model->joints[child].parentId == bone)
		{
			EXPECT_GT(glm::distance(model->joints[child].frames[5].location, model->joints[child].location), 0.0f);
		}
	}

	// Without the key the frames go back to the curve between the ends
	removeKey(*model, bone, 10);
	EXPECT_NEAR(angle(model->joints[size_t(bone)].frames[10].rotation, bind), 0.0f, 0.01f);

	// Frame edits keep the keys on their frames
	insertFrames(*model, 0, 2, 0);
	EXPECT_EQ(model->joints[0].keys, (std::vector<int>{0, 1, 2, 22}));
}

TEST(KeyframesTest, AppendBindPose)
{
	auto model = load("data/models/md5/bob_lamp_update_export.md5mesh", "data/models/md5/bob_lamp_update_export.md5anim");
	ASSERT_TRUE(model->hasBindPose);
	const int frames = model->numFrames();
	EXPECT_EQ(appendBindPose(*model), frames);
	EXPECT_EQ(model->numFrames(), frames + 1);
	EXPECT_EQ(model->bounds.size(), size_t(frames + 1));
	EXPECT_EQ(model->joints[3].frames.back().location, model->joints[3].location);
	EXPECT_EQ(model->animations.back().name, "bindpose");
	EXPECT_EQ(model->animations.back().startFrame, frames);
	EXPECT_EQ(model->animations.back().numFrames, 1);

	model->hasBindPose = false;
	EXPECT_THROW(appendBindPose(*model), mt_exception);
}
