#pragma once

#include "library.h"
#include "model.h"
#include "files.h"

namespace mt::model {

	/**
	 * Load an IQM (Inter-Quake Model, version 2) model with its skeleton, animation frames and animation sequences.
	 * Joint scaling is not supported and ignored.
	 * @param file file to parse
	 * @return loaded skeletal model, owned by the caller
	 * @throws mt::mt_exception if the data is invalid
	 */
	Model *loadIQM(const Ref<mt::io::MTFile> &file);

	/*! IQM writer settings */
	struct IqmOptions {
		bool floatWeights = false; ///< float blend weights (exact) instead of bytes (sum 255, what every IQM reader takes)
	};

	/**
	 * Encode a skeletal model as an IQM (version 2) file. The transform and the export frames are applied. Without a bind
	 * pose the first frame is the bind pose. Joints are the bones and then the bone tags (games find IQM tags by joint
	 * name); poses are every frame quantized to 16 bits per changing channel; the sequences are the animations; frame
	 * bounds are written. At most 4 weights a vertex (the strongest), byte joint indices (at most 256 joints; ioquake3-style
	 * game loaders take 128 and 1024 vertices a mesh). Meshes without triangles are left out.
	 * @param model model to encode
	 * @param options writer settings
	 * @return file data
	 * @throws mt::mt_exception if the model is not skeletal, has nothing to use as the bind pose or too many joints
	 */
	std::vector<byte> encodeIQM(const Model &model, const IqmOptions &options = {});

	void writeIQM(const Model &model, const std::string &path);
}
