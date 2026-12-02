#pragma once

#include "library.h"
#include "skeletal_model.h"

namespace mt::model::skeletal {

	const float A_POSE_ARM_ANGLE = 40.0f; ///< degrees the arms point below horizontal in the default A-pose

	/**
	 * Parse a pose name: "t" (arms out horizontally), "a" (arms A_POSE_ARM_ANGLE below horizontal) or "a:degrees"
	 * @param text pose name, case ignored
	 * @param armAngle set to the degrees below horizontal
	 * @return true if the text is a pose
	 */
	bool parseBipedPose(const std::string &text, float &armAngle);

	/**
	 * Pose a Biped skeleton (the ET player armature, "Bip01 ..." bones) into a T- or A-pose. The spine, neck and legs
	 * are turned straight (spine and neck up along +Z, legs down), the arms out to the sides armAngle degrees below
	 * horizontal. A bone's direction is the vector from it to its child (Spine -> Spine1, UpperArm -> Forearm,
	 * Hand -> Finger2, ...), since ET's Biped bones don't point along one fixed local axis. The head and the feet keep
	 * their orientation of the source pose; every other bone follows its parent.
	 * @param model model with the bones
	 * @param frame source pose, FRAME_BIND_POSE for the bind pose
	 * @param armAngle degrees the arms point below horizontal (0 = T-pose)
	 * @return the posed joints, in model space like Joint::frames
	 * @throws mt::mt_exception if the model has no Biped arms or the frame does not exist
	 */
	std::vector<Point> bipedPose(const SkeletalModel &model, int frame, float armAngle);

	/**
	 * Replace the frames with a T- or A-pose (bipedPose): the model gets one frame and no sequences, the export frame
	 * range is reset, and a model with a bind pose gets the pose as its bind pose too (the rest pose of exports)
	 * @param model model to change
	 * @param frame source pose, FRAME_BIND_POSE for the bind pose
	 * @param armAngle degrees the arms point below horizontal (0 = T-pose)
	 * @throws mt::mt_exception like bipedPose
	 */
	void applyBipedPose(SkeletalModel &model, int frame, float armAngle);
}
