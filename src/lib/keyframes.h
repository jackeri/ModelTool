#pragma once

#include "frame_edit.h"

namespace mt::model::skeletal {

	/**
	 * Key frames over the baked frames of a skeletal model. The formats store a pose for every frame; editing works
	 * like in an animation program: each bone has key frames (Joint::keys) and the frames between them are interpolated
	 * (each bone in its parent's space, a cubic curve through the keys: Catmull-Rom, rotations as aligned quaternions).
	 * findKeys finds keys that give back the baked frames within a tolerance; after a key frame is changed the frames
	 * around it are interpolated again. Interpolation never crosses a sequence boundary (keySegments)
	 */

	/*! How close the interpolated frames must stay to the baked ones */
	struct KeyOptions {
		float angle = 0.5f;		///< largest rotation difference of a bone, degrees
		float distance = 0.05f; ///< largest location difference of a bone (in its parent's space), units
	};

	/**
	 * Parts of the frames interpolated on their own: cut at the first frame of every sequence and after its last one
	 * @return first..last frame of each part, in order
	 */
	std::vector<std::pair<int, int>> keySegments(const SkeletalModel &model);

	/**
	 * Start animating a model that has a skeleton but no frames: count frames of the bind pose, a looping sequence over
	 * them, and keys on the first and the last frame of every bone
	 * @param model model with bones and no frames
	 * @param count frames
	 * @param fps frames per second of the sequence
	 * @param name sequence name
	 * @throws mt::mt_exception without bones, with frames already or for a count under 1
	 */
	void createAnimation(SkeletalModel &model, int count, int fps, const std::string &name);

	/**
	 * Find key frames for every bone: as few as give the baked frames back within the tolerance; every part
	 * (keySegments) starts and ends with a key. Replaces the keys there were
	 * @return number of keys of all bones
	 */
	size_t findKeys(SkeletalModel &model, const KeyOptions &options = {});

	/*! Remove every bone's keys (the frames stay) */
	void clearKeys(SkeletalModel &model);

	/*! @return true if some bone has keys */
	bool hasKeys(const SkeletalModel &model);

	/**
	 * Frames that are keys
	 * @param model model
	 * @param bone bone, -1 for the frames that are a key of any bone
	 * @return sorted frames
	 */
	std::vector<int> keyFrames(const SkeletalModel &model, int bone);

	/**
	 * Make a frame a key of a bone (its pose there stays as it is). A bone without keys in that part of the frames gets
	 * keys on the part's ends too, so the frames around keep their poses
	 */
	void addKey(SkeletalModel &model, int bone, int frame);

	/**
	 * Remove a key of a bone and interpolate the frames between the keys before and after it
	 */
	void removeKey(SkeletalModel &model, int bone, int frame);

	/**
	 * Interpolate frames from the keys: for the given bones (empty: every bone with keys), each frame of first..last
	 * between two keys of a bone gets that bone's interpolated value; key frames and frames outside the keys stay
	 */
	void interpolateKeys(SkeletalModel &model, const std::vector<int> &bones, int first, int last);

	/**
	 * Interpolate the frames between the keys before and after a frame (after the key frame was changed)
	 * @param model model to change
	 * @param bones bones whose key changed
	 * @param frame the changed frame
	 */
	void interpolateAround(SkeletalModel &model, const std::vector<int> &bones, int frame);
}
