#pragma once

#include "mt.h"
#include "model.h"

namespace mt {
	const float CAMERA_ZOOM_STEP = 0.1f;	  ///< Zoom step, as a fraction of the distance
	const float CAMERA_ROTATION_SCALE = 0.5f; ///< Degrees per pixel when rotating
	const float DEFAULT_FOV = 90.0f;		  ///< Default vertical field of view in degrees

	/*! Orbit camera around a target point */
	class Camera {
	  public:
		Camera();

		/**
		 * Default view angles, looking at the origin
		 */
		void modelViewCamera();

		/**
		 * Point the camera at bounds so they fill the view. In perspective the bounding sphere fits the view; in
		 * orthographic the box as seen from the current direction.
		 * @param bounds bounds to frame
		 * @param aspect width / height of the view
		 */
		void frame(const Bounds &bounds, float aspect = 1.0f);

		/**
		 * Zoom in (positive steps) or out (negative steps)
		 * @param steps scroll steps
		 */
		void zoom(float steps);

		/**
		 * Rotate around the target
		 * @param dx horizontal mouse movement in pixels
		 * @param dy vertical mouse movement in pixels
		 */
		void rotate(float dx, float dy);

		/**
		 * Move the target in the view plane
		 * @param dx horizontal mouse movement in pixels
		 * @param dy vertical mouse movement in pixels
		 * @param viewHeight height of the view in pixels
		 */
		void pan(float dx, float dy, float viewHeight);

		/**
		 * @return world to view matrix
		 */
		[[nodiscard]] glm::mat4 view() const;

		/**
		 * @return rotation from the world to the view (the view looks along -Z, Y is up on the screen)
		 */
		[[nodiscard]] glm::mat3 rotation() const;

		/**
		 * Look at the target from one of the axis directions, keeping the target and the distance
		 * @param axis 0 = X, 1 = Y, 2 = Z
		 * @param negative from the negative side of the axis
		 */
		void viewFrom(int axis, bool negative);

		/**
		 * Look at the target from a direction, keeping the target and the distance
		 * @param yaw degrees around Z from the front (+X): 90 is the model's left side (+Y), 180 the back
		 * @param pitch degrees above the horizontal plane: 90 looks straight down
		 */
		void viewFrom(float yaw, float pitch);

		/**
		 * Set the view direction from a name: front, back, left, right, top, bottom (the model's sides, idTech models
		 * face +X) or "yaw,pitch" in degrees (viewFrom)
		 * @param text view name, case ignored
		 * @return false if the text is not a view
		 */
		bool viewFrom(const std::string &text);

		/**
		 * @return height of the view at the target distance (world units)
		 */
		[[nodiscard]] float viewHeight() const;

		/**
		 * @return distance of the far clipping plane
		 */
		[[nodiscard]] float farPlane() const
		{
			return distance * 20.0f + 1000.0f;
		}

		/**
		 * @param aspect width / height of the view
		 * @return projection matrix
		 */
		[[nodiscard]] glm::mat4 projection(float aspect) const;

		glm::vec3 target{};		   ///< Point the camera orbits around
		glm::vec3 angles{};		   ///< Camera rotation angles (degrees)
		float distance = 90.0f;	   ///< Distance from the target
		float fov = DEFAULT_FOV;   ///< Vertical field of view in degrees
		bool orthographic = false; ///< orthographic projection: the view is viewHeight() high at every distance
	};
}
