#include "gtest/gtest.h"
#include "texture_export.h"
#include "image.h"
#include "idtech.h"
#include "morph_model.h"
#include "shader_script.h"

#include <filesystem>

using namespace mt;
using namespace mt::model;

namespace {
	mt::io::Image pixels(int width, int height, byte alpha)
	{
		mt::io::Image image;
		image.width = width;
		image.height = height;
		for (int p = 0; p < width * height; p++)
		{
			image.pixels.insert(image.pixels.end(), {byte(10 * p), 100, 200, alpha});
		}
		return image;
	}

	/*! A morph model with one mesh per material, carrying an image for each */
	morph::MorphModel withImages(const std::vector<std::pair<std::string, std::vector<byte>>> &images)
	{
		morph::MorphModel model;
		model.frames.resize(1);
		for (const auto &[material, data] : images)
		{
			morph::Mesh mesh;
			mesh.name = "mesh" + std::to_string(model.meshes.size());
			mesh.materialName = material;
			model.meshes.push_back(mesh);
			model.images[material] = data;
		}
		return model;
	}

	const std::vector<byte> &file(const TextureExport &result, const std::string &path)
	{
		for (const auto &item : result.files)
		{
			if (item.first == path)
			{
				return item.second;
			}
		}
		static const std::vector<byte> none;
		ADD_FAILURE() << "no file " << path;
		return none;
	}
}

TEST(TextureExportTest, TexturesShadersAndNames)
{
	const auto opaque = mt::io::encodePNG(pixels(2, 2, 255));
	const auto alpha = mt::io::encodePNG(pixels(2, 1, 128));
	const auto jpeg = mt::io::encodeJPG(pixels(4, 4, 255));
	auto model = withImages({{"Material.001", opaque}, {"models/players/body.png", alpha}, {"Leaf", jpeg}});
	model.materialSettings["Leaf"] = {true, MaterialSettings::Alpha::Mask, 0.5f};
	model.materialSettings["models/players/body.png"] = {false, MaterialSettings::Alpha::Blend, 0.5f};

	TextureExportOptions options;
	options.folder = "Models\\My Model/";
	options.format = TextureFormat::JPG;
	const auto result = exportTextures(model, options);

	// Game safe names in the folder; JPG unless the image has alpha; a JPEG stays as it was
	EXPECT_EQ(result.renamed.at("Material.001"), "models/my_model/material_001");
	EXPECT_EQ(result.renamed.at("models/players/body.png"), "models/my_model/body");
	EXPECT_EQ(result.renamed.at("Leaf"), "models/my_model/leaf");
	EXPECT_EQ(mt::io::imageMimeType(file(result, "models/my_model/material_001.jpg").data(), 4), "image/jpeg");
	EXPECT_EQ(file(result, "models/my_model/leaf.jpg"), jpeg);
	mt::io::Image tga;
	const auto &body = file(result, "models/my_model/body.tga");
	ASSERT_TRUE(mt::io::decodeImage(body.data(), body.size(), tga));
	EXPECT_EQ(tga.pixels, pixels(2, 1, 128).pixels);

	// The meshes use the new names, and the model keeps its images and settings under them
	EXPECT_EQ(model.meshes[0].materialName, "models/my_model/material_001");
	EXPECT_EQ(model.meshes[2].materialName, "models/my_model/leaf");
	EXPECT_EQ(model.images.count("models/my_model/body"), 1);
	EXPECT_EQ(model.images.count("Leaf"), 0);
	EXPECT_EQ(model.materialSettings.at("models/my_model/leaf").alpha, MaterialSettings::Alpha::Mask);

	// Shaders only for the materials that need one, and our parser reads them
	EXPECT_EQ(result.shaders, 2);
	const auto &script = file(result, "scripts/my_model.shader");
	const auto shaders = parseShaderScript(std::string(script.begin(), script.end()));
	ASSERT_EQ(shaders.size(), 2);
	const auto find = [&](const std::string &name) {
		return *std::find_if(shaders.begin(), shaders.end(), [&](const auto &shader) { return shader.name == name; });
	};
	const auto leaf = find("models/my_model/leaf");
	EXPECT_EQ(leaf.cull, ShaderCull::None);
	EXPECT_EQ(leaf.alphaFunc, AlphaFunc::GE128);
	EXPECT_EQ(leaf.texture, "models/my_model/leaf.jpg");
	const auto blended = find("models/my_model/body");
	EXPECT_TRUE(blended.blend);
	EXPECT_EQ(blended.cull, ShaderCull::Front);
	EXPECT_EQ(blended.texture, "models/my_model/body.tga");
}

TEST(TextureExportTest, UniqueShortNamesAndOptions)
{
	const auto png = mt::io::encodePNG(pixels(1, 1, 255));
	const std::string longName(100, 'x');
	auto model = withImages({{"a.png", png}, {"A.jpg", png}, {longName, png}, {longName + "y", png}});
	TextureExportOptions options;
	options.folder = "models/m";
	options.allShaders = true;
	options.shaderFile = "scripts/custom.shader";
	const auto result = exportTextures(model, options);

	EXPECT_EQ(result.renamed.at("A.jpg"), "models/m/a");
	EXPECT_EQ(result.renamed.at("a.png"), "models/m/a_2");
	for (const auto &[path, data] : result.files)
	{
		EXPECT_LT(path.size(), size_t(idtech::MAX_QPATH)) << path;
	}
	EXPECT_NE(result.renamed.at(longName), result.renamed.at(longName + "y"));
	EXPECT_EQ(result.shaders, 4); // every material
	EXPECT_FALSE(file(result, "scripts/custom.shader").empty());
	EXPECT_FALSE(file(result, "models/m/a.tga").empty()); // TGA by default

	// Nothing carried: nothing to do
	morph::MorphModel plain;
	EXPECT_TRUE(exportTextures(plain, options).files.empty());

	// Folders outside the base folder, empty or too long
	for (const std::string &folder : std::vector<std::string>{"../x", "", "/", "c:/x", std::string(70, 'f')})
	{
		auto copy = withImages({{"a", png}});
		options.folder = folder;
		EXPECT_THROW(exportTextures(copy, options), mt_exception) << folder;
	}
}

TEST(TextureExportTest, WriteFiles)
{
	TextureExport files;
	files.files.emplace_back("models/w/a.tga", std::vector<byte>{1, 2, 3});
	files.files.emplace_back("scripts/w.shader", std::vector<byte>{'x'});
	writeTextureFiles("tmp/texture_export", files);
	EXPECT_EQ(std::filesystem::file_size("tmp/texture_export/models/w/a.tga"), 3);
	EXPECT_TRUE(std::filesystem::exists("tmp/texture_export/scripts/w.shader"));
	std::filesystem::remove_all("tmp/texture_export");
}
