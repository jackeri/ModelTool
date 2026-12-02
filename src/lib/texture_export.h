#pragma once

#include "library.h"
#include "model.h"

namespace mt::model {

	/*! Image format of written textures */
	enum class TextureFormat
	{
		TGA, ///< lossless, keeps alpha, read by every ET version
		JPG	 ///< smaller; images with alpha are written as TGA anyway
	};

	/*! How to write the images a model carries */
	struct TextureExportOptions {
		std::string folder{};					   ///< game path of the textures, like models/mymodel
		TextureFormat format = TextureFormat::TGA; ///< image format
		int jpgQuality = 90;					   ///< 1..100
		bool allShaders = false;				   ///< a shader for every material, not only the two sided and alpha ones
		std::string shaderFile{};				   ///< game path of the shader script, empty: scripts/<last folder name>.shader
	};

	/*! Files to write (game paths, relative to a base folder) and what changed in the model */
	struct TextureExport {
		std::vector<std::pair<std::string, std::vector<byte>>> files{}; ///< game path -> file data, textures then the shader script
		std::map<std::string, std::string> renamed{};					///< old material name -> new one
		size_t shaders = 0;												///< shaders in the script
	};

	/**
	 * Turn the images a model carries (Model::images, from glTF) into game textures: each image becomes
	 * <folder>/<name>.tga (or .jpg), the meshes using it get the material <folder>/<name> (no extension, the way the game
	 * finds textures), and the carried images and material settings move to the new names. Names are made game safe:
	 * lowercase, letters, digits, '_' and '-' only, the path within MAX_QPATH, unique. A shader script is made for the
	 * materials that need one: two sided (cull none), alpha masked (alphaFunc) or blended (blendFunc blend), or for every
	 * material with allShaders. Without images nothing changes.
	 * @param model model to change
	 * @param options folder and formats
	 * @return the files, for the caller to write under a base folder
	 * @throws mt::mt_exception for an invalid folder or an image that does not decode
	 */
	TextureExport exportTextures(Model &model, const TextureExportOptions &options);

	/**
	 * Write the files of exportTextures under a folder on the disk, making the folders
	 * @param root base folder
	 * @param files files with their game paths
	 * @throws mt::mt_exception if a file can not be written
	 */
	void writeTextureFiles(const std::string &root, const TextureExport &files);
}
