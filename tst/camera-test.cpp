#include "gtest/gtest.h"
#include "camera.h"

using namespace mt;

TEST(CameraTest, ViewFromAxis)
{
	// The view looks along -Z: the axis we look from points at the camera (+Z in the view)
	const glm::vec3 toCamera{0, 0, 1}, screenUp{0, 1, 0};
	auto near = [](const glm::vec3 &a, const glm::vec3 &b) { return glm::length(a - b) < 1e-4f; };

	Camera camera;
	for (int axis = 0; axis < 3; axis++)
	{
		for (bool negative : {false, true})
		{
			camera.viewFrom(axis, negative);
			glm::vec3 direction{0.0f};
			direction[axis] = negative ? -1.0f : 1.0f;
			EXPECT_TRUE(near(camera.rotation() * direction, toCamera)) << axis << negative;

			// Up on the screen: +Z for the side views, +X (forward) for the top and bottom views
			const glm::vec3 up = axis == 2 ? glm::vec3{1, 0, 0} : glm::vec3{0, 0, 1};
			EXPECT_TRUE(near(camera.rotation() * up, screenUp)) << axis << negative;
			EXPECT_FLOAT_EQ(camera.angles.z, 0.0f);
		}
	}
}

TEST(CameraTest, ViewFromYawPitch)
{
	auto near = [](const glm::vec3 &a, const glm::vec3 &b) { return glm::length(a - b) < 1e-4f; };
	const glm::vec3 toCamera{0, 0, 1};

	Camera camera;
	// Yaw 0 looks at the front (+X), 90 at the model's left (+Y); pitch looks down from above
	camera.viewFrom(0.0f, 0.0f);
	EXPECT_TRUE(near(camera.rotation() * glm::vec3(1, 0, 0), toCamera));
	camera.viewFrom(90.0f, 0.0f);
	EXPECT_TRUE(near(camera.rotation() * glm::vec3(0, 1, 0), toCamera));
	camera.viewFrom(180.0f, 0.0f);
	EXPECT_TRUE(near(camera.rotation() * glm::vec3(-1, 0, 0), toCamera));
	camera.viewFrom(-90.0f, 0.0f);
	EXPECT_TRUE(near(camera.rotation() * glm::vec3(0, -1, 0), toCamera));
	camera.viewFrom(45.0f, 30.0f);
	const glm::vec3 eye{std::cos(glm::radians(30.0f)) * glm::vec2(std::cos(glm::radians(45.0f)), std::sin(glm::radians(45.0f))),
						std::sin(glm::radians(30.0f))};
	EXPECT_TRUE(near(camera.rotation() * eye, toCamera));
	// No roll: Z points straight up on the screen
	const glm::vec3 screenZ = camera.rotation() * glm::vec3(0, 0, 1);
	EXPECT_NEAR(screenZ.x, 0.0f, 1e-4f);
	EXPECT_GT(screenZ.y, 0.0f);

	// Names: the model's sides
	ASSERT_TRUE(camera.viewFrom("Left"));
	EXPECT_TRUE(near(camera.rotation() * glm::vec3(0, 1, 0), toCamera));
	ASSERT_TRUE(camera.viewFrom("back"));
	EXPECT_TRUE(near(camera.rotation() * glm::vec3(-1, 0, 0), toCamera));
	ASSERT_TRUE(camera.viewFrom("top"));
	EXPECT_TRUE(near(camera.rotation() * glm::vec3(0, 0, 1), toCamera));
	ASSERT_TRUE(camera.viewFrom("10,-20"));
	EXPECT_FALSE(camera.viewFrom("sideways"));
	EXPECT_FALSE(camera.viewFrom("10,20,30"));
	EXPECT_FALSE(camera.viewFrom("10"));
}

TEST(CameraTest, Orthographic)
{
	Camera camera;
	camera.orthographic = true;
	camera.viewFrom("front");

	// A tall box from the front: its height fills the view (5 percent margin), whatever the depth
	const Bounds bounds{{-50, -10, 0}, {50, 10, 70}};
	camera.frame(bounds, 1.0f);
	EXPECT_NEAR(camera.viewHeight(), 70.0f * 1.05f, 1e-3f);
	EXPECT_EQ(camera.target, glm::vec3(0, 0, 35));
	// A narrow view: the width fits
	camera.frame(bounds, 0.1f);
	EXPECT_NEAR(camera.viewHeight() * 0.1f, 20.0f * 1.05f, 1e-3f);

	// The projection keeps the size at every depth
	camera.frame(bounds, 1.0f);
	const glm::mat4 matrix = camera.projection(1.0f) * camera.view();
	for (float x : {-40.0f, 0.0f, 40.0f})
	{
		const glm::vec4 top = matrix * glm::vec4(x, 0, 70, 1);
		EXPECT_NEAR(top.y / top.w, 1.0f / 1.05f, 1e-4f);
		EXPECT_GT(top.z / top.w, -1.0f); // not clipped
		EXPECT_LT(top.z / top.w, 1.0f);
	}
}
