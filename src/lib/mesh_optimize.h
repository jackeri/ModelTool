#pragma once

#include "library.h"
#include "model.h"

namespace mt::model {

	constexpr float SIMPLIFY_ERROR = 0.01f; ///< default largest deformation of a simplification, relative to the mesh size

	/*! How to simplify */
	struct SimplifyOptions {
		float ratio = 0.5f;			  ///< fraction of the triangles to keep (0..1)
		float error = SIMPLIFY_ERROR; ///< largest deformation relative to the mesh size (0.01 = 1 %); stops earlier than ratio
		bool lockBorder = false;	  ///< keep the open edges of each mesh where they are (meshes that meet another mesh)
		int mesh = -1;				  ///< index of the mesh to simplify, -1 for every mesh
	};

	/*! What a simplification did */
	struct SimplifyResult {
		size_t trianglesBefore = 0;
		size_t trianglesAfter = 0;
		size_t verticesBefore = 0;
		size_t verticesAfter = 0;
		float error = 0.0f; ///< largest deformation of the meshes, relative to their size
	};

	/**
	 * Simplify meshes with meshoptimizer: fewer triangles, as many as the ratio keeps unless the error limit is reached
	 * first, and the vertices no triangle uses any more removed. The deformation is measured in one pose (morph models:
	 * the first frame; skeletal models: the bind pose, else the first frame) with the texture coordinates (and the
	 * normals of morph models), so texture seams hold. Every frame keeps the remaining vertices. Morph models' extra
	 * levels of detail are left as they are; the changed meshes lose their collapse maps (calculate the LOD again).
	 * @param model morph or skeletal model to change
	 * @param options how much
	 * @return counts before and after
	 * @throws mt::mt_exception for an invalid ratio, error or mesh index
	 */
	SimplifyResult simplifyMeshes(Model &model, const SimplifyOptions &options);

	/**
	 * Reorder the triangles and vertices of meshes for the GPU with meshoptimizer: vertex cache, then overdraw (keeps the
	 * vertex cache within 5 %), then vertex fetch order. The shape stays the same; vertices no triangle uses are removed.
	 * The changed meshes lose their collapse maps (calculate the LOD again).
	 * @param model morph or skeletal model to change
	 * @param mesh index of the mesh, -1 for every mesh (morph models: the extra levels of detail too)
	 * @return number of reordered meshes
	 * @throws mt::mt_exception for an invalid mesh index
	 */
	size_t optimizeMeshes(Model &model, int mesh = -1);
}
