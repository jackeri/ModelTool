#include "texture_export.h"
#include "idtech.h"
#include "image.h"
#include "morph_model.h"
#include "skeletal_model.h"

#include <filesystem>
#include <fstream>

namespace mt::model {

	namespace {
		/*! Lowercase, and every character other than a letter, digit, '_' or '-' made '_' */
		std::string safeName(const std::string &text)
		{
			std::string out;
			for (char c : text)
			{
				const auto lower = char(std::tolower(static_cast<unsigned char>(c)));
				out += (lower >= 'a' && lower <= 'z') || (lower >= '0' && lower <= '9') || lower == '_' || lower == '-' ? lower : '_';
			}
			return out;
		}

		std::string gameFolder(const std::string &folder)
		{
			std::string out;
			std::string part;
			std::stringstream parts(folder);
			while (std::getline(parts, part, '/'))
			{
				std::stringstream pieces(part);
				for (std::string piece; std::getline(pieces, piece, '\\');)
				{
					if (piece.empty() || piece == ".")
					{
						continue;
					}
					if (piece == ".." || piece.find(':') != std::string::npos)
					{
						throw mt_ex("The texture folder must be a game path inside the base folder, like models/mymodel: " + folder);
					}
					out += (out.empty() ? "" : "/") + safeName(piece);
				}
			}
			if (out.empty())
			{
				throw mt_ex("The texture folder is empty");
			}
			return out;
		}

		/*! The name part of a material: its last path part, without an image extension */
		std::string baseName(const std::string &material)
		{
			std::string name = material.substr(material.find_last_of("/\\") == std::string::npos ? 0 : material.find_last_of("/\\") + 1);
			const auto dot = name.find_last_of('.');
			if (dot != std::string::npos)
			{
				const std::string ext = tools::lowercase(name.substr(dot));
				if (ext == ".tga" || ext == ".jpg" || ext == ".jpeg" || ext == ".png" || ext == ".bmp")
				{
					name.erase(dot);
				}
			}
			name = safeName(name);
			return name.empty() ? "texture" : name;
		}

		/*! A shader with the material's settings */
		std::string shaderText(const std::string &shader, const std::string &image, const MaterialSettings &settings)
		{
			std::string text = shader + "\n{\n";
			if (settings.twoSided)
			{
				text += "\tcull none\n";
			}
			text += "\t{\n\t\tmap " + image + "\n";
			if (settings.alpha == MaterialSettings::Alpha::Mask)
			{
				text += settings.alphaCutoff <= 0.0f ? "\t\talphaFunc GT0\n" : "\t\talphaFunc GE128\n";
			}
			else if (settings.alpha == MaterialSettings::Alpha::Blend)
			{
				text += "\t\tblendFunc blend\n";
			}
			text += "\t\trgbGen lightingDiffuse\n\t}\n}\n";
			return text;
		}

		void renameMaterials(Model &model, const std::map<std::string, std::string> &renamed)
		{
			auto rename = [&](std::string &material) {
				if (auto found = renamed.find(material); found != renamed.end())
				{
					material = found->second;
				}
			};
			if (auto *morph = dynamic_cast<morph::MorphModel *>(&model))
			{
				for (int level = 0; level < morph->lodCount(); level++)
				{
					for (auto &mesh : morph->lod(level))
					{
						rename(mesh.materialName);
					}
				}
			}
			else if (auto *skeletal = dynamic_cast<skeletal::SkeletalModel *>(&model))
			{
				for (auto &mesh : skeletal->meshes)
				{
					rename(mesh.materialName);
				}
			}
		}
	}

	TextureExport exportTextures(Model &model, const TextureExportOptions &options)
	{
		TextureExport result;
		if (model.images.empty())
		{
			return result;
		}

		const std::string folder = gameFolder(options.folder);
		// <folder>/<name>.tga has to fit in a game path with its terminating null
		const int room = idtech::MAX_QPATH - 1 - int(folder.size()) - 1 - 4;
		if (room < 1)
		{
			throw mt_ex("The texture folder is too long for game paths (" + std::to_string(idtech::MAX_QPATH - 1)
						+ " characters): " + folder);
		}

		std::set<std::string> used;
		std::string shaders;
		std::vector<std::pair<std::string, std::vector<byte>>> images;
		for (const auto &[material, data] : model.images)
		{
			// A unique name that fits
			std::string name = baseName(material).substr(0, size_t(room));
			for (int n = 2; used.count(name); n++)
			{
				const std::string suffix = "_" + std::to_string(n);
				name = baseName(material).substr(0, size_t(std::max(room - int(suffix.size()), 1))) + suffix;
			}
			used.insert(name);

			mt::io::Image pixels;
			if (!mt::io::decodeImage(data.data(), data.size(), pixels))
			{
				throw mt_ex("The image of the material " + material + " does not decode");
			}
			const bool alpha = mt::io::hasAlpha(pixels);
			const bool jpg = options.format == TextureFormat::JPG && !alpha;
			std::vector<byte> file;
			if (jpg)
			{
				// A JPEG stays as it was
				file = mt::io::imageMimeType(data.data(), data.size()) == "image/jpeg" ? data
																					   : mt::io::encodeJPG(pixels, options.jpgQuality);
			}
			else
			{
				file = mt::io::encodeTGA(pixels);
			}

			const std::string shader = folder + "/" + name;
			const std::string path = shader + (jpg ? ".jpg" : ".tga");
			images.emplace_back(path, std::move(file));
			result.renamed[material] = shader;

			const auto settings = model.materialSettings.find(material);
			if (options.allShaders || settings != model.materialSettings.end())
			{
				shaders += (shaders.empty() ? "" : "\n")
						   + shaderText(shader, path, settings != model.materialSettings.end() ? settings->second : MaterialSettings{});
				result.shaders++;
			}
		}
		result.files = std::move(images);

		if (!shaders.empty())
		{
			std::string script = options.shaderFile;
			if (script.empty())
			{
				script = "scripts/" + folder.substr(folder.find_last_of('/') == std::string::npos ? 0 : folder.find_last_of('/') + 1)
						 + ".shader";
			}
			const std::string text = "// Shaders for the textures in " + folder + ", made by ModelTool\n\n" + shaders;
			result.files.emplace_back(script, std::vector<byte>(text.begin(), text.end()));
		}

		// The model uses the new names, and keeps its images and settings under them
		renameMaterials(model, result.renamed);
		std::map<std::string, std::vector<byte>> images2;
		std::map<std::string, MaterialSettings> settings2;
		for (auto &[material, data] : model.images)
		{
			images2[result.renamed.at(material)] = std::move(data);
		}
		for (const auto &[material, settings] : model.materialSettings)
		{
			const auto found = result.renamed.find(material);
			settings2[found != result.renamed.end() ? found->second : material] = settings;
		}
		model.images.swap(images2);
		model.materialSettings.swap(settings2);
		return result;
	}

	void writeTextureFiles(const std::string &root, const TextureExport &files)
	{
		for (const auto &[path, data] : files.files)
		{
			const std::filesystem::path target = std::filesystem::path(root) / path;
			std::error_code error;
			std::filesystem::create_directories(target.parent_path(), error);
			{
				std::ofstream out(target, std::ios::binary);
				out.write(reinterpret_cast<const char *>(data.data()), std::streamsize(data.size()));
				if (!out)
				{
					throw mt_ex("Could not write " + target.string());
				}
			}
		}
	}
}
