#include "camera.h"

mt::Camera::Camera()
{
	modelViewCamera();
}

void mt::Camera::modelViewCamera()
{
	target = {0, 0, 0};
	angles = {-57.5f, -38.5f, 0};
	distance = 90.0f;
}

void mt::Camera::frame(const Bounds &bounds, float aspect)
{
	glm::vec3 size = bounds.max - bounds.min;
	float radius = std::max(glm::length(size) * 0.5f, 1.0f);
	target = (bounds.min + bounds.max) * 0.5f;
	if (orthographic)
	{
		// The box's corners as seen from the view direction fit the view
		const glm::mat3 view = rotation();
		glm::vec2 extent{0.0f};
		for (int corner = 0; corner < 8; corner++)
		{
			const glm::vec3 point{corner & 1 ? bounds.max.x : bounds.min.x, corner & 2 ? bounds.max.y : bounds.min.y,
								  corner & 4 ? bounds.max.z : bounds.min.z};
			extent = glm::max(extent, glm::abs(glm::vec2(view * (point - target))));
		}
		const float halfHeight = std::max(std::max(extent.y, extent.x / std::max(aspect, 0.01f)), 1.0f) * 1.05f;
		distance = halfHeight / std::tan(glm::radians(fov) * 0.5f);
		return;
	}
	// The bounding sphere fits the view when its angular radius is half of the field of view
	distance = radius / std::sin(glm::radians(fov) * 0.5f) * 1.05f;
}

float mt::Camera::viewHeight() const
{
	return 2.0f * distance * std::tan(glm::radians(fov) * 0.5f);
}

void mt::Camera::zoom(float steps)
{
	distance *= std::pow(1.0f - CAMERA_ZOOM_STEP, steps);
	distance = std::clamp(distance, 0.1f, 100000.0f);
}

void mt::Camera::rotate(float dx, float dy)
{
	angles.x = std::fmod(angles.x + dy * CAMERA_ROTATION_SCALE, 360.0f);
	angles.y = std::fmod(angles.y + dx * CAMERA_ROTATION_SCALE, 360.0f);
}

void mt::Camera::pan(float dx, float dy, float viewHeight)
{
	// World units per pixel at the target distance
	float scale = this->viewHeight() / std::max(viewHeight, 1.0f);
	glm::mat3 rotation = glm::mat3(glm::orientate4(glm::radians(angles)));
	// Rows of the rotation are the view axes in world space
	glm::vec3 right = glm::transpose(rotation)[0];
	glm::vec3 up = glm::transpose(rotation)[1];
	target -= right * dx * scale;
	target += up * dy * scale;
}

glm::mat4 mt::Camera::view() const
{
	return glm::translate(glm::vec3{0, 0, -distance}) * glm::orientate4(glm::radians(angles)) * glm::translate(-target);
}

glm::mat4 mt::Camera::projection(float aspect) const
{
	if (orthographic)
	{
		// The same size as the perspective view at the target, nothing in front of the camera is clipped
		const float halfHeight = viewHeight() * 0.5f;
		const float halfWidth = halfHeight * std::max(aspect, 0.01f);
		return glm::ortho(-halfWidth, halfWidth, -halfHeight, halfHeight, -farPlane(), farPlane());
	}
	float nearPlane = std::max(distance * 0.01f, 0.01f);
	return glm::perspective(glm::radians(fov), std::max(aspect, 0.01f), nearPlane, farPlane());
}

glm::mat3 mt::Camera::rotation() const
{
	return glm::mat3(glm::orientate4(glm::radians(angles)));
}

void mt::Camera::viewFrom(int axis, bool negative)
{
	// Angles without roll (mouse orbiting keeps working), Z up on the screen for the side views, +X up for the top and
	// bottom views
	static const glm::vec3 views[3][2] = {
		{{-90, -90, 0}, {-90, 90, 0}}, // +X (front), -X (back)
		{{-90, -180, 0}, {-90, 0, 0}}, // +Y (left), -Y (right)
		{{0, 90, 0}, {-180, -90, 0}},  // +Z (top), -Z (bottom)
	};
	angles = views[std::clamp(axis, 0, 2)][negative ? 1 : 0];
}

void mt::Camera::viewFrom(float yaw, float pitch)
{
	angles = {std::clamp(pitch, -90.0f, 90.0f) - 90.0f, std::fmod(-90.0f - yaw, 360.0f), 0};
}

bool mt::Camera::viewFrom(const std::string &text)
{
	std::string name = text;
	std::transform(name.begin(), name.end(), name.begin(), [](unsigned char c) { return char(std::tolower(c)); });
	static const std::pair<const char *, std::pair<int, bool>> names[] = {
		{"front", {0, false}}, {"back", {0, true}}, {"left", {1, false}}, {"right", {1, true}}, {"top", {2, false}}, {"bottom", {2, true}},
	};
	for (const auto &[viewName, axis] : names)
	{
		if (name == viewName)
		{
			viewFrom(axis.first, axis.second);
			return true;
		}
	}

	float yaw = 0, pitch = 0;
	char rest = 0;
	if (std::sscanf(name.c_str(), "%f,%f%c", &yaw, &pitch, &rest) == 2)
	{
		viewFrom(yaw, pitch);
		return true;
	}
	return false;
}
