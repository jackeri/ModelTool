#pragma once

#include "pose_edit.h"
#include "skeletal_model.h"

namespace mt::model::skeletal {

	/*! Every bone's location and rotation (model space) in one frame */
	using Pose = std::vector<Point>;

	/**
	 * Insert copies of a frame. Sequences after the place move on, a sequence the frames go into grows; the export
	 * frames and the frame bounds follow
	 * @param model model to change
	 * @param at frame number the copies get (0..numFrames)
	 * @param count number of copies
	 * @param source frame copied (numbered as before the insert)
	 * @throws mt::mt_exception for an invalid place, count or source
	 */
	void insertFrames(SkeletalModel &model, int at, int count, int source);

	/**
	 * Insert a copy of the frames first..last right after them (the sequences follow like insertFrames)
	 * @throws mt::mt_exception for an invalid range
	 */
	void duplicateFrames(SkeletalModel &model, int first, int last);

	/**
	 * Remove the frames first..last. Sequences shrink by the frames they lose and move back; a sequence that loses
	 * all its frames is removed
	 * @throws mt::mt_exception for an invalid range or when no frame would be left
	 */
	void deleteFrames(SkeletalModel &model, int first, int last);

	/**
	 * Play the frames first..last the other way around (the sequences stay)
	 * @throws mt::mt_exception for an invalid range
	 */
	void reverseFrames(SkeletalModel &model, int first, int last);

	/**
	 * @return the bones of a frame
	 * @throws mt::mt_exception for an invalid frame
	 */
	Pose framePose(const SkeletalModel &model, int frame);

	/**
	 * Put a pose into the frames of a range; frames with a weight under 1 (the ease frames) blend to it, each bone in
	 * its parent's space, so the bones keep their lengths
	 * @param model model to change
	 * @param pose pose with one point per bone
	 * @param range frames to change (clamped to the model)
	 * @throws mt::mt_exception if the pose does not match the bones
	 */
	void pastePose(SkeletalModel &model, const Pose &pose, const FrameRange &range);

	/**
	 * Bone that mirrors a bone: the same name with left and right swapped (" L " / " R ", "Left" / "Right", ".L" / ".R",
	 * "_L" / "_R", either case), else the bone itself
	 * @return bone index
	 */
	int mirrorBone(const SkeletalModel &model, int bone);

	/**
	 * Mirror the pose of the frames left to right (across the XZ plane through the root bone of each frame): left
	 * bones take the mirrored pose of the right ones and back. The bones' own axes are matched from a reference pose
	 * taken as symmetric (the bind pose, else the most symmetric frame), so rigs with any axis convention mirror
	 * properly. Ease frames blend like pastePose
	 * @param model model to change
	 * @param range frames to mirror
	 */
	void mirrorPose(SkeletalModel &model, const FrameRange &range);

	/**
	 * Add the bind pose as a frame after the last one, with a one frame sequence over it (not looping)
	 * @param model model with a bind pose
	 * @param name sequence name
	 * @return the new frame
	 * @throws mt::mt_exception without bones or without a bind pose
	 */
	int appendBindPose(SkeletalModel &model, const std::string &name = "bindpose");

	/**
	 * @return bone indices with every parent before its children
	 */
	std::vector<int> bonesParentsFirst(const SkeletalModel &model);

	/**
	 * @return a model space pose with every bone in its parent's space (root bones stay in model space)
	 */
	Pose localPose(const SkeletalModel &model, const Pose &pose);

	/**
	 * @param order bonesParentsFirst
	 * @return a pose from localPose back in model space
	 */
	Pose modelPose(const SkeletalModel &model, const Pose &local, const std::vector<int> &order);
}
