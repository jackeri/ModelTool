#pragma once

#include "frame_edit.h"
#include "pose_edit.h"

namespace mt::model::skeletal {

	/**
	 * Bones of an IK chain that ends at a bone: the bones above it, from the top of the chain down to the bone
	 * @param model skeletal model
	 * @param end last bone (the hand or foot)
	 * @param length bones that bend: 2 for an arm or a leg (upper arm and forearm), more for a spine
	 * @return length + 1 bones, the chain's top first
	 * @throws mt::mt_exception if the bone has not that many bones above it
	 */
	std::vector<int> ikChain(const SkeletalModel &model, int end, int length);

	/**
	 * Bend a chain so its last bone reaches a place. Two bending bones are solved exactly, keeping the plane of the
	 * bend (the knee or elbow keeps pointing where it did); longer chains use FABRIK. Each bone turns with every bone
	 * under it, so the bone lengths stay. A place out of reach stretches the chain towards it
	 * @param model model the pose is of (for the bone tree)
	 * @param pose pose to change (model space, one point per bone)
	 * @param chain bones from ikChain
	 * @param target model space place for the last bone
	 * @param keepEndRotation the last bone keeps its model space rotation (a foot stays flat)
	 */
	void
	solveIk(const SkeletalModel &model, Pose &pose, const std::vector<int> &chain, const glm::vec3 &target, bool keepEndRotation = true);

	/**
	 * Move a bone with IK in the frames of a range: in each frame the bone goes offset (model space) from where it is,
	 * ease frames take their share of the offset; the chain above it bends
	 * @param model model to change
	 * @param bone the moved bone (hand, foot, head)
	 * @param length bending bones above it (see ikChain)
	 * @param offset model space offset
	 * @param range frames
	 * @throws mt::mt_exception for a bone without the chain
	 */
	void reachBone(SkeletalModel &model, int bone, int length, const glm::vec3 &offset, const FrameRange &range);

	/**
	 * Pin a bone where it is in a reference frame, over a range of frames: it keeps that place and rotation (a planted
	 * foot), the chain above it bends; ease frames blend from their own place to the pinned one
	 * @param model model to change
	 * @param bone pinned bone
	 * @param length bending bones above it (see ikChain)
	 * @param reference frame the place is taken from
	 * @param range frames
	 * @throws mt::mt_exception for a bone without the chain or an invalid reference frame
	 */
	void pinBone(SkeletalModel &model, int bone, int length, int reference, const FrameRange &range);
}
