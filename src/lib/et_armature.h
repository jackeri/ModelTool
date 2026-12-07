#pragma once

#include "library.h"
#include "skeletal_model.h"

namespace mt::model::et {
	using skeletal::SkeletalModel;

	/*! Bone of the default ET player armature */
	struct DefaultBone {
		const char *name;  ///< bone name
		float torsoWeight; ///< default torso weight
		int parentId;	   ///< parent bone in the default armature
	};

	/**
	 * @return the default ET player armature (Biped from 3ds Max, 53 bones)
	 */
	const std::vector<DefaultBone> &defaultArmature();

	/**
	 * Index of the torso parent bone in the default armature
	 */
	const int DEFAULT_TORSO_PARENT = 1;

	/**
	 * Set the torso weights and the torso parent of bones that are found in the default armature (by name, case
	 * insensitive). If the torso parent bone is not found, the first root bone is used.
	 * @param model model to update
	 */
	void applyDefaultJointInformation(SkeletalModel &model);

	/**
	 * Does a bone name match a pattern: '*' any characters, '?' one, case ignored
	 */
	bool matchesBoneName(const std::string &name, const std::string &pattern);

	/**
	 * Set the torso weight of the bones matching a pattern (matchesBoneName). In the game a bone with a weight takes
	 * that much of its rotation from the torso animation, turned around the torso parent
	 * @param model model to change
	 * @param pattern bone name or pattern like "mp40_*"
	 * @param weight 0..1
	 * @return number of bones changed
	 * @throws mt::mt_exception for a weight outside 0..1 or when no bone matches
	 */
	size_t setTorsoWeight(SkeletalModel &model, const std::string &pattern, float weight);

	/**
	 * Set the torso parent: the bone the torso bones turn around
	 * @throws mt::mt_exception if there is no bone with the name (case ignored)
	 */
	void setTorsoParent(SkeletalModel &model, const std::string &name);

	/**
	 * Check the torso settings the way the game uses them: weights 0..1, a torso parent that exists and has no weight
	 * itself (its place is the pivot before the torso bones turn)
	 * @return human readable problems, empty if fine
	 */
	std::vector<std::string> checkTorso(const SkeletalModel &model);

	/**
	 * Mark bones without children (or tags) that are named "tag_*" as tags
	 * @param model model to update
	 */
	void markTagBones(SkeletalModel &model);

	/**
	 * Compare the armature with the default ET armature
	 * @param model model to check
	 * @return human readable list of differences, empty if the armature matches
	 */
	std::vector<std::string> checkArmature(const SkeletalModel &model);

	/**
	 * Reorder the bones to the default armature order: the default bones that are found (by name) first, the other
	 * bones (like tag bones) after them in their current order. The bone hierarchy is kept as it is.
	 * @param model model to change
	 * @return number of bones that moved
	 * @throws mt::mt_exception if the order would put a bone before its parent (a default bone under a custom bone)
	 */
	int reorganizeArmature(SkeletalModel &model);
}
