#pragma once

#include "library.h"
#include "skeletal_model.h"

namespace mt::model::skeletal {

	/**
	 * Frames a pose change applies to: fully from first to last, fading out over easeIn frames before and easeOut
	 * frames after (smoothstep), so the change blends into the animation around it
	 */
	struct FrameRange {
		int first = 0;	 ///< first fully changed frame
		int last = 0;	 ///< last fully changed frame
		int easeIn = 0;	 ///< frames before first that blend in
		int easeOut = 0; ///< frames after last that blend out

		/**
		 * @param frame frame number
		 * @return how much of the change the frame gets, 0..1
		 */
		[[nodiscard]] float weight(int frame) const;
	};

	/**
	 * @param model skeletal model
	 * @param bone bone index
	 * @return the bone and every bone under it, in index order
	 */
	std::vector<int> boneSubtree(const SkeletalModel &model, int bone);

	/**
	 * Turn a bone with everything under it around its position. The rotation is given in model space as seen at the
	 * reference frame, and is applied in the bone's own space to every frame of the range (like an animation layer:
	 * "bend the elbow 20 degrees more" stays that in frames where the arm is elsewhere)
	 * @param model model to change
	 * @param bone bone index
	 * @param rotation model space rotation at the reference frame
	 * @param reference frame the rotation was made in
	 * @param range frames to change (clamped to the model's frames)
	 * @throws mt::mt_exception for an invalid bone or reference frame
	 */
	void rotateBone(SkeletalModel &model, int bone, const glm::quat &rotation, int reference, const FrameRange &range);

	/**
	 * Move a bone with everything under it. The offset is given in model space as seen at the reference frame and is
	 * applied in the parent bone's space (model space for a root bone) to every frame of the range. Moving a bone that
	 * has a parent changes the bone's length
	 * @param model model to change
	 * @param bone bone index
	 * @param offset model space offset at the reference frame
	 * @param reference frame the offset was made in
	 * @param range frames to change (clamped to the model's frames)
	 * @throws mt::mt_exception for an invalid bone or reference frame
	 */
	void moveBone(SkeletalModel &model, int bone, const glm::vec3 &offset, int reference, const FrameRange &range);
}
