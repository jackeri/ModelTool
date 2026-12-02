#include "gtest/gtest.h"
#include "app_options.h"

using namespace mt;

namespace {
	AppOptions parse(std::vector<std::string> args)
	{
		args.insert(args.begin(), "ModelTool");
		std::vector<char *> argv;
		for (auto &arg : args)
		{
			argv.push_back(arg.data());
		}
		return AppOptions::parse(int(argv.size()), argv.data());
	}
}

TEST(AppOptionsTest, CameraPoseAndHeadless)
{
	auto options = parse({"--camera", "left", "--ortho", "--pose", "a:30", "--export", "x.glb"});
	EXPECT_EQ(options.camera, "left");
	EXPECT_TRUE(options.orthographic);
	EXPECT_TRUE(options.pose);
	EXPECT_FLOAT_EQ(options.poseArmAngle, 30.0f);
	EXPECT_TRUE(options.headless()); // --export alone runs without a window

	EXPECT_FALSE(parse({"--model", "x.md3"}).headless());
	EXPECT_TRUE(parse({"--screenshot", "x.png"}).headless());
	EXPECT_THROW(parse({"--pose", "b"}), mt_exception);
}

TEST(AppOptionsTest, Numbers)
{
	EXPECT_EQ(parse({"--frames", "30"}).frames, 30);
	// --frames is the number of window frames, not a frame range
	EXPECT_THROW(parse({"--frames", "0:40"}), mt_exception);
	EXPECT_THROW(parse({"--frame", "3x"}), mt_exception);
	EXPECT_THROW(parse({"--size", "800x"}), mt_exception);
	auto size = parse({"--size", "800x600"});
	EXPECT_EQ(size.width, 800);
	EXPECT_EQ(size.height, 600);
}
