#include "gtest/gtest.h"
#include "cli.h"
#include "filesystem.h"
#include "model.h"
#include "morph_model.h"
#include "skeletal_model.h"

#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <sstream>

using namespace mt;

namespace {
	struct Result {
		int code = 0;
		std::string out{};
		std::string err{};
	};

	Result run(const std::vector<std::string> &args)
	{
		std::ostringstream out, err;
		Result result;
		result.code = cli::runCli(args, out, err);
		result.out = out.str();
		result.err = err.str();
		return result;
	}

	bool contains(const std::string &text, const std::string &part)
	{
		return text.find(part) != std::string::npos;
	}
}

TEST(CliTest, Usage)
{
	auto none = run({});
	EXPECT_EQ(none.code, cli::EXIT_USAGE);
	EXPECT_TRUE(contains(none.err, "Usage: mt"));

	auto help = run({"--help"});
	EXPECT_EQ(help.code, cli::EXIT_OK);
	EXPECT_TRUE(contains(help.out, "convert <model> <output>"));

	EXPECT_EQ(run({"--version"}).code, cli::EXIT_OK);
	EXPECT_EQ(run({"nothing"}).code, cli::EXIT_USAGE);
	EXPECT_EQ(run({"info", "--what"}).code, cli::EXIT_USAGE);
	EXPECT_EQ(run({"info"}).code, cli::EXIT_USAGE);
	EXPECT_EQ(run({"convert", "data/models/md3/tube.md3", "--frames", "3"}).code, cli::EXIT_USAGE);
	EXPECT_EQ(run({"convert", "data/models/md3/tube.md3", "out.md3", "--scale", "-1"}).code, cli::EXIT_USAGE);
	EXPECT_EQ(run({"convert", "data/models/md3/tube.md3", "out.md3", "--normals", "round"}).code, cli::EXIT_USAGE);
	EXPECT_EQ(run({"convert", "data/models/md3/tube.md3", "out.md3", "--weld", "near"}).code, cli::EXIT_USAGE);
	EXPECT_EQ(run({"convert", "data/models/md3/tube.md3", "out.md3", "--mirror", "w"}).code, cli::EXIT_USAGE);
	EXPECT_EQ(run({"convert", "data/models/md3/tube.md3", "out.md3", "--weld", "-1"}).code, cli::EXIT_USAGE);
	EXPECT_EQ(run({"list"}).code, cli::EXIT_USAGE);
}

TEST(CliTest, Formats)
{
	auto result = run({"formats"});
	EXPECT_EQ(result.code, cli::EXIT_OK);
	EXPECT_TRUE(contains(result.out, ".md3"));
	EXPECT_TRUE(contains(result.out, ".md5anim"));
}

TEST(CliTest, Info)
{
	auto morph = run({"info", "data/models/md3/tube.md3"});
	ASSERT_EQ(morph.code, cli::EXIT_OK) << morph.err;
	EXPECT_TRUE(contains(morph.out, "Type: morph"));
	EXPECT_TRUE(contains(morph.out, "w_tube  vertices 152, triangles 120"));
	EXPECT_TRUE(contains(morph.out, "tag_flash"));

	// From a base folder, with animations
	auto skeletal = run({"--base", "data", "info", "models/mdm/mannequin.mdm", "--animation", "models/mdm/mannequin.mdx", "--animation",
						 "models/mdm/mannequin.aninc"});
	ASSERT_EQ(skeletal.code, cli::EXIT_OK) << skeletal.err;
	EXPECT_TRUE(contains(skeletal.out, "Type: skeletal"));
	EXPECT_TRUE(contains(skeletal.out, "Bones: 53"));
	EXPECT_TRUE(contains(skeletal.out, "tag_torso  bone Bip01 Spine"));
	EXPECT_TRUE(contains(skeletal.out, "Frames: 116"));
	EXPECT_TRUE(contains(skeletal.out, "  run  frames 44-59, 20 fps, loops"));
	EXPECT_TRUE(contains(skeletal.out, "Mesh bounds"));

	// Levels of detail next to the model are loaded like in the game
	auto lods = run({"--base", "data", "info", "models/players/robot/head.md3"});
	ASSERT_EQ(lods.code, cli::EXIT_OK) << lods.err;
	EXPECT_TRUE(contains(lods.out, "Levels of detail: 3"));

	auto player = run({"--base", "data", "info", "models/players/robot/animation.cfg"});
	ASSERT_EQ(player.code, cli::EXIT_OK) << player.err;
	EXPECT_TRUE(contains(player.out, "Upper: models/players/robot/upper.md3"));
	EXPECT_TRUE(contains(player.out, "Skins: default blue red stripe"));
	EXPECT_TRUE(contains(player.out, "LEGS_WALKCR  legs frames 30-37, 20 fps, loops"));
	EXPECT_TRUE(contains(player.out, "Sex: n, footsteps: mech"));
	EXPECT_EQ(run({"info", "data/models/md5/animation.cfg"}).code, cli::EXIT_FAILED);

	auto character = run({"--base", "data", "info", "characters/mannequin/soldier.char"});
	ASSERT_EQ(character.code, cli::EXIT_OK) << character.err;
	EXPECT_TRUE(contains(character.out, "Skin: models/mdm/mannequin_soldier.skin"));
	EXPECT_TRUE(contains(character.out, "md3_hat  models/players/mannequin/helmet.md3 on the head's tag_mouth"));
	EXPECT_TRUE(contains(character.out, "Animation group: animations/mannequin.anim  files 2, frames 136"));
	EXPECT_TRUE(contains(character.out, "  salute  frames 116-135, 20 fps"));
	EXPECT_TRUE(contains(character.out, "Head sequences: 16"));

	auto missing = run({"info", "data/models/missing.md3"});
	EXPECT_EQ(missing.code, cli::EXIT_FAILED);
	EXPECT_TRUE(contains(missing.err, "File not found"));
}

TEST(CliTest, Convert)
{
	std::filesystem::create_directories("tmp/cli");

	auto result = run({"convert", "data/models/md5/bob_lamp_update_export.md5mesh", "tmp/cli/bob.md3", "tmp/cli/bob.md5anim", "--animation",
					   "data/models/md5/bob_lamp_update_export.md5anim", "--frames", "2:5", "--scale", "2", "--normals", "flat"});
	ASSERT_EQ(result.code, cli::EXIT_OK) << result.err;
	EXPECT_TRUE(contains(result.out, "Wrote tmp/cli/bob.md3"));

	io::FileSystem disk;
	std::unique_ptr<Model> md3(model::io::loadModel(disk.loadFile(std::filesystem::absolute("tmp/cli/bob.md3").string())));
	ASSERT_TRUE(md3);
	EXPECT_EQ(md3->numFrames(), 4);

	// The scale is baked into the written model
	auto original = run({"info", "data/models/md5/bob_lamp_update_export.md5mesh"});
	auto scaled = run({"info", "tmp/cli/bob.md3"});
	EXPECT_TRUE(contains(original.out, "Mesh bounds"));
	EXPECT_NE(original.out.substr(original.out.find("Mesh bounds")), scaled.out.substr(scaled.out.find("Mesh bounds")));

	EXPECT_TRUE(std::filesystem::exists("tmp/cli/bob.md5anim"));

	// Hitboxes in and out
	auto hitboxes = run({"convert", "data/models/mdm/mannequin.mdm", "--animation", "data/models/mdm/mannequin.mdx", "--hitboxes",
						 "data/test/test.hitbox", "--save-hitboxes", "tmp/cli/mannequin.hitboxes", "--optimize"});
	ASSERT_EQ(hitboxes.code, cli::EXIT_OK) << hitboxes.err;
	EXPECT_TRUE(std::filesystem::exists("tmp/cli/mannequin.hitboxes"));
	auto info = run({"info", "data/models/mdm/mannequin.mdm", "--hitboxes", "tmp/cli/mannequin.hitboxes"});
	EXPECT_TRUE(contains(info.out, "Hitboxes: 3"));

	// A skin written into the model
	auto skinned = run({"convert", "data/models/players/robot/lower.md3", "tmp/cli/lower.md3", "--skin",
						"models/players/robot/lower_red.skin", "--base", "data"});
	ASSERT_EQ(skinned.code, cli::EXIT_OK) << skinned.err;
	EXPECT_TRUE(contains(skinned.out, "into 1 meshes"));
	EXPECT_TRUE(contains(run({"info", "tmp/cli/lower.md3"}).out, "material models/players/robot/red.tga"));
	EXPECT_EQ(run({"convert", "data/models/players/robot/lower.md3", "tmp/cli/lower.md3", "--skin", "missing.skin"}).code,
			  cli::EXIT_FAILED);

	// Mesh operations
	auto meshes = run({"convert", "data/models/mdm/mannequin.mdm", "tmp/cli/mirrored.mdm", "--animation", "data/models/mdm/mannequin.mdx",
					   "--remove-mesh", "U_LFTHAND", "--merge-meshes", "--mirror", "y"});
	ASSERT_EQ(meshes.code, cli::EXIT_OK) << meshes.err;
	EXPECT_TRUE(contains(meshes.out, "Removed the mesh U_LFTHAND"));
	EXPECT_TRUE(contains(meshes.out, "Mirrored on Y"));
	EXPECT_TRUE(contains(run({"info", "tmp/cli/mirrored.mdm"}).out, "Meshes: 3"));
	EXPECT_EQ(run({"convert", "data/models/md3/tube.md3", "tmp/cli/tube.md3", "--remove-mesh", "nothing"}).code, cli::EXIT_FAILED);

	// Welding, then the normals across the seams
	auto welded = run({"convert", "data/models/md3/tube.md3", "tmp/cli/tube.md3", "--weld", "0.2", "--weld-meshes", "--normals", "seams"});
	ASSERT_EQ(welded.code, cli::EXIT_OK) << welded.err;
	EXPECT_TRUE(contains(welded.out, "Welded "));

	// Simplified and reordered on the way (meshoptimizer)
	auto simplified = run({"convert", "data/models/mdm/mannequin.mdm", "tmp/cli/simple.mdm", "tmp/cli/simple.md5mesh", "--animation",
						   "data/models/mdm/mannequin.mdx", "--simplify", "0.5:0.05", "--optimize-meshes"});
	ASSERT_EQ(simplified.code, cli::EXIT_OK) << simplified.err;
	EXPECT_TRUE(contains(simplified.out, "Simplified 1144 triangles to "));
	EXPECT_TRUE(contains(simplified.out, "Reordered 4 meshes"));
	EXPECT_FALSE(contains(run({"info", "tmp/cli/simple.mdm"}).out, "triangles 320"));
	EXPECT_EQ(run({"convert", "data/models/md3/tube.md3", "tmp/cli/tube.md3", "--simplify", "2"}).code, cli::EXIT_USAGE);
	EXPECT_EQ(run({"convert", "data/models/md3/tube.md3", "tmp/cli/tube.md3", "--simplify", "0.5:x"}).code, cli::EXIT_USAGE);

	// Embedded textures (a glb with the robot's texture) written as game textures for an MD3
	ASSERT_EQ(run({"--base", "data", "convert", "models/players/robot/lower.md3", "tmp/cli/robot.glb", "--skin",
				   "models/players/robot/lower_red.skin"})
				  .code,
			  cli::EXIT_OK);
	std::filesystem::create_directories("tmp/cli/base");
	auto textured = run({"--base", "tmp/cli/base", "convert", "tmp/cli/robot.glb", "tmp/cli/robot.md3", "--textures", "models/robot2"});
	ASSERT_EQ(textured.code, cli::EXIT_OK) << textured.err;
	EXPECT_TRUE(contains(textured.out, "Wrote tmp/cli/base/models/robot2/"));
	EXPECT_TRUE(contains(run({"info", "tmp/cli/robot.md3"}).out, "material models/robot2/"));
	bool tga = false;
	for (const auto &entry : std::filesystem::directory_iterator("tmp/cli/base/models/robot2"))
	{
		tga = tga || entry.path().extension() == ".tga";
	}
	EXPECT_TRUE(tga);
	EXPECT_TRUE(
		contains(run({"convert", "data/models/md3/tube.md3", "tmp/cli/tube.md3", "--textures", "models/t"}).out, "carries no textures"));
	EXPECT_EQ(run({"convert", "data/models/md3/tube.md3", "tmp/cli/tube.md3", "--texture-format", "png"}).code, cli::EXIT_USAGE);

	// Errors
	EXPECT_EQ(run({"convert", "data/models/md3/tube.md3", "tmp/cli/tube.xyz"}).code, cli::EXIT_FAILED);
	EXPECT_EQ(run({"convert", "data/models/md3/tube.md3", "tmp/cli/tube.md3", "--frames", "0:5"}).code, cli::EXIT_FAILED);
	EXPECT_EQ(run({"convert", "data/models/md3/tube.md3", "tmp/cli/tube.md3", "--optimize"}).code, cli::EXIT_FAILED);
	EXPECT_EQ(run({"convert", "data/models/md3/tube.md3", "--save-hitboxes", "tmp/cli/tube.hitboxes"}).code, cli::EXIT_FAILED);

	std::filesystem::remove_all("tmp");
}

TEST(CliTest, ConvertCharacter)
{
	std::filesystem::create_directories("tmp/cli");

	// The body with its animation group, the head and the accessories (glTF), in an A-pose
	auto result = run({"--base", "data", "convert", "characters/mannequin/soldier.char", "tmp/cli/soldier.glb", "tmp/cli/soldier.mdm",
					   "tmp/cli/soldier.mdx", "--pose", "a", "--frames", "5:5"});
	ASSERT_EQ(result.code, cli::EXIT_OK) << result.err;
	EXPECT_TRUE(contains(result.out, "136 frames, 4 attached models"));
	EXPECT_TRUE(contains(result.out, "A-pose from frame 5"));
	EXPECT_TRUE(contains(result.out, "get the body only"));

	io::FileSystem disk;
	std::unique_ptr<Model> glb(model::io::loadModel(disk.loadFile(std::filesystem::absolute("tmp/cli/soldier.glb").string())));
	ASSERT_TRUE(glb);
	EXPECT_TRUE(contains(run({"info", "tmp/cli/soldier.mdm", "--animation", "tmp/cli/soldier.mdx"}).out, "Frames: 1\n"));

	// The frame range of a character
	auto frames = run({"--base", "data", "convert", "characters/mannequin/soldier.char", "tmp/cli/soldier.md5anim", "--frames", "0:40"});
	ASSERT_EQ(frames.code, cli::EXIT_OK) << frames.err;
	std::ifstream anim("tmp/cli/soldier.md5anim");
	std::string text((std::istreambuf_iterator<char>(anim)), std::istreambuf_iterator<char>());
	anim.close();
	EXPECT_TRUE(contains(text, "numFrames 41"));

	// Errors
	EXPECT_EQ(run({"convert", "data/models/md3/tube.md3", "tmp/cli/tube.md3", "--pose", "x"}).code, cli::EXIT_USAGE);
	EXPECT_EQ(run({"convert", "data/models/md3/tube.md3", "tmp/cli/tube.md3", "--pose", "t"}).code, cli::EXIT_FAILED);
	EXPECT_EQ(run({"convert", "data/models/md5/bob_lamp_update_export.md5mesh", "tmp/cli/bob.md5mesh", "--pose", "t"}).code,
			  cli::EXIT_FAILED);

	std::filesystem::remove_all("tmp");
}

TEST(CliTest, List)
{
	auto all = run({"--base", "data", "list"});
	ASSERT_EQ(all.code, cli::EXIT_OK) << all.err;
	EXPECT_TRUE(contains(all.out, "models/md3/tube.md3\n"));
	EXPECT_TRUE(contains(all.out, "models/mdm/mannequin.mdx\n"));
	EXPECT_FALSE(contains(all.out, ".tga"));

	auto folder = run({"--base", "data", "list", "models/md5/"});
	EXPECT_EQ(folder.out, "models/md5/bob_lamp_update_export.md5mesh\n");

	EXPECT_EQ(run({"--base", "data/missing", "list"}).code, cli::EXIT_FAILED);
}

TEST(CliTest, CaseSensitive)
{
	auto any = run({"--base", "data", "info", "MODELS/MD3/TUBE.md3"});
	EXPECT_EQ(any.code, cli::EXIT_OK) << any.err;

	auto exact = run({"--base", "data", "--case-sensitive", "info", "MODELS/MD3/TUBE.md3"});
	EXPECT_EQ(exact.code, cli::EXIT_FAILED);
}

TEST(CliTest, ConvertAxes)
{
	std::filesystem::create_directories("tmp/cli_axes");
	io::FileSystem disk;
	auto load = [&](const std::string &path) {
		return std::unique_ptr<Model>(model::io::loadModel(disk.loadFile(std::filesystem::absolute(path).string())));
	};

	// A model facing -Y (like one from Blender) turned to face +X: -Y goes to +X, +X to +Y, Z stays
	auto result = run({"convert", "data/models/md3/tube.md3", "tmp/cli_axes/tube.md3", "--forward", "-y"});
	ASSERT_EQ(result.code, cli::EXIT_OK) << result.err;
	EXPECT_TRUE(contains(result.out, "Rotated the model"));
	auto before = load("data/models/md3/tube.md3");
	auto after = load("tmp/cli_axes/tube.md3");
	const auto &a = dynamic_cast<model::morph::MorphModel &>(*before).meshes[0].frames[0];
	const auto &b = dynamic_cast<model::morph::MorphModel &>(*after).meshes[0].frames[0];
	ASSERT_EQ(a.size(), b.size());
	for (size_t v = 0; v < a.size(); v++)
	{
		const glm::vec3 expected{-a[v].pos.y, a[v].pos.x, a[v].pos.z};
		EXPECT_NEAR(glm::distance(b[v].pos, expected), 0.0f, 0.02f) << v; // MD3 stores 1/64 units
	}

	// Y up (like an unconverted export) to Z up, then --rotate after it; bones and frames turn along
	result = run({"convert", "data/models/mdm/mannequin.mdm", "tmp/cli_axes/m.mdm", "tmp/cli_axes/m.mdx", "--animation",
				  "data/models/mdm/mannequin.mdx", "--up", "y", "--rotate", "z:90"});
	ASSERT_EQ(result.code, cli::EXIT_OK) << result.err;
	auto original = load("data/models/mdm/mannequin.mdm");
	model::io::loadAnimation(original.get(), disk.loadFile(std::filesystem::absolute("data/models/mdm/mannequin.mdx").string()));
	auto turned = load("tmp/cli_axes/m.mdm");
	model::io::loadAnimation(turned.get(), disk.loadFile(std::filesystem::absolute("tmp/cli_axes/m.mdx").string()));
	const auto &bones = dynamic_cast<model::skeletal::SkeletalModel &>(*original).joints;
	const auto &turnedBones = dynamic_cast<model::skeletal::SkeletalModel &>(*turned).joints;
	// Up y: +Y goes to +Z (90 degrees around X), then 90 degrees around Z
	const glm::quat expected
		= glm::angleAxis(glm::radians(90.0f), glm::vec3(0, 0, 1)) * glm::angleAxis(glm::radians(90.0f), glm::vec3(1, 0, 0));
	for (size_t bone = 0; bone < bones.size(); bone++)
	{
		EXPECT_NEAR(glm::distance(turnedBones[bone].frames[3].location, expected * bones[bone].frames[3].location), 0.0f, 0.05f) << bone;
	}

	// --move after the turn, in game units, not scaled: (-y, x, z) * 2 + (1, -2, 0.5)
	result = run({"convert", "data/models/md3/tube.md3", "tmp/cli_axes/moved.md3", "--forward", "-y", "--scale", "2", "--move", "1,-2,0",
				  "--move", "0,0,0.5"});
	ASSERT_EQ(result.code, cli::EXIT_OK) << result.err;
	EXPECT_TRUE(contains(result.out, "Moved the model by (1, -2, 0.5)"));
	auto moved = load("tmp/cli_axes/moved.md3");
	const auto &m = dynamic_cast<model::morph::MorphModel &>(*moved).meshes[0].frames[0];
	ASSERT_EQ(m.size(), a.size());
	for (size_t v = 0; v < a.size(); v++)
	{
		const glm::vec3 expected = glm::vec3{-a[v].pos.y, a[v].pos.x, a[v].pos.z} * 2.0f + glm::vec3{1, -2, 0.5f};
		EXPECT_NEAR(glm::distance(m[v].pos, expected), 0.0f, 0.04f) << v;
	}
	EXPECT_EQ(run({"convert", "data/models/md3/tube.md3", "tmp/cli_axes/x.md3", "--move", "1,2"}).code, cli::EXIT_USAGE);
	EXPECT_EQ(run({"convert", "data/models/md3/tube.md3", "tmp/cli_axes/x.md3", "--move", "1,a,2"}).code, cli::EXIT_USAGE);

	// Errors
	EXPECT_EQ(run({"convert", "data/models/md3/tube.md3", "tmp/cli_axes/x.md3", "--forward", "q"}).code, cli::EXIT_USAGE);
	EXPECT_EQ(run({"convert", "data/models/md3/tube.md3", "tmp/cli_axes/x.md3", "--rotate", "z"}).code, cli::EXIT_USAGE);
	EXPECT_EQ(run({"convert", "data/models/md3/tube.md3", "tmp/cli_axes/x.md3", "--rotate", "w:90"}).code, cli::EXIT_USAGE);
	EXPECT_EQ(run({"convert", "data/models/md3/tube.md3", "tmp/cli_axes/x.md3", "--forward", "x", "--up", "-x"}).code, cli::EXIT_FAILED);
	// Right given with forward: the same turn as forward and up; a mirrored right is refused
	EXPECT_EQ(run({"convert", "data/models/md3/tube.md3", "tmp/cli_axes/r.md3", "--forward", "-y", "--right", "-x"}).code, cli::EXIT_OK);
	auto right = load("tmp/cli_axes/r.md3");
	EXPECT_NEAR(glm::distance(dynamic_cast<model::morph::MorphModel &>(*right).meshes[0].frames[0][0].pos, b[0].pos), 0.0f, 0.02f);
	result = run({"convert", "data/models/md3/tube.md3", "tmp/cli_axes/x.md3", "--forward", "-y", "--up", "z", "--right", "x"});
	EXPECT_EQ(result.code, cli::EXIT_FAILED);
	EXPECT_TRUE(contains(result.err, "--mirror"));
	std::filesystem::remove_all("tmp/cli_axes");
}

TEST(CliTest, ConvertSlidingBones)
{
	// A bone that moves away from its parent (MD5 keeps it, MDX can not)
	std::filesystem::create_directories("tmp/cli_slide");
	auto result = run({"convert", "data/models/md5/bob_lamp_update_export.md5mesh", "tmp/cli_slide/bob.mdm", "tmp/cli_slide/bob.mdx",
					   "--animation", "data/models/md5/bob_lamp_update_export.md5anim"});
	ASSERT_EQ(result.code, cli::EXIT_OK) << result.err;
	// Whatever bob does, a tolerance of 1000 units hides it; the strict run fails only when something slides
	const bool slides = contains(result.err, "changes its distance to");
	EXPECT_EQ(slides, contains(result.err, "Warning: bone"));
	result = run({"convert", "data/models/md5/bob_lamp_update_export.md5mesh", "tmp/cli_slide/bob2.mdx", "--animation",
				  "data/models/md5/bob_lamp_update_export.md5anim", "--slide-tolerance", "1000", "--strict"});
	EXPECT_EQ(result.code, cli::EXIT_OK) << result.err;
	EXPECT_FALSE(contains(result.err, "changes its distance"));
	result = run({"convert", "data/models/md5/bob_lamp_update_export.md5mesh", "tmp/cli_slide/bob3.mdx", "--animation",
				  "data/models/md5/bob_lamp_update_export.md5anim", "--slide-tolerance", "0", "--strict"});
	EXPECT_EQ(result.code, cli::EXIT_FAILED);
	EXPECT_TRUE(contains(result.err, "Error: bone"));
	EXPECT_FALSE(std::filesystem::exists("tmp/cli_slide/bob3.mdx"));
	EXPECT_EQ(run({"convert", "data/models/md5/bob_lamp_update_export.md5mesh", "tmp/cli_slide/x.mdx", "--slide-tolerance", "-1"}).code,
			  cli::EXIT_USAGE);
	std::filesystem::remove_all("tmp/cli_slide");
}

TEST(CliTest, ConvertTorsoSettings)
{
	std::filesystem::create_directories("tmp/cli_torso");
	const std::string bob = "data/models/md5/bob_lamp_update_export.md5mesh";
	const std::string walk = "data/models/md5/bob_lamp_update_export.md5anim";

	// Set on the command line, kept in the glTF extras, read back from them into the MDX
	auto result = run({"convert", bob, "tmp/cli_torso/bob.glb", "--animation", walk, "--torso-weight", "upperarm*=0.5", "--torso-weight",
					   "upperarm.R=0.75", "--torso-parent", "spine"});
	ASSERT_EQ(result.code, cli::EXIT_OK) << result.err;
	EXPECT_TRUE(contains(result.out, "Torso weight 0.5 for 2 bones (upperarm*)"));
	EXPECT_TRUE(contains(result.out, "Torso parent spine"));
	result = run({"convert", "tmp/cli_torso/bob.glb", "tmp/cli_torso/bob.mdm", "tmp/cli_torso/bob.mdx"});
	ASSERT_EQ(result.code, cli::EXIT_OK) << result.err;

	io::FileSystem disk;
	std::unique_ptr<Model> mdx(model::io::loadModel(disk.loadFile(std::filesystem::absolute("tmp/cli_torso/bob.mdm").string())));
	model::io::loadAnimation(mdx.get(), disk.loadFile(std::filesystem::absolute("tmp/cli_torso/bob.mdx").string()));
	const auto &skeletal = dynamic_cast<model::skeletal::SkeletalModel &>(*mdx);
	std::map<std::string, float> weights;
	for (const auto &joint : skeletal.joints)
	{
		weights[joint.name] = joint.torsoWeight;
	}
	EXPECT_EQ(weights["upperarm.L"], 0.5f);
	EXPECT_EQ(weights["upperarm.R"], 0.75f);
	EXPECT_EQ(weights["spine"], 0.0f);
	ASSERT_GE(skeletal.torsoParent, 0);
	EXPECT_EQ(skeletal.joints[size_t(skeletal.torsoParent)].name, "spine");

	// mt info shows them
	result = run({"info", "tmp/cli_torso/bob.glb"});
	EXPECT_TRUE(contains(result.out, "upperarm.R  parent")) << result.out;
	EXPECT_TRUE(contains(result.out, "torso weight 0.75"));
	EXPECT_TRUE(contains(result.out, ", torso parent"));

	// Errors: a weight outside 0..1, no bone matching, a torso parent with a weight of its own
	EXPECT_EQ(run({"convert", bob, "tmp/cli_torso/x.mdm", "--torso-weight", "spine=2"}).code, cli::EXIT_USAGE);
	EXPECT_EQ(run({"convert", bob, "tmp/cli_torso/x.mdm", "--torso-weight", "spine"}).code, cli::EXIT_USAGE);
	EXPECT_EQ(run({"convert", bob, "tmp/cli_torso/x.mdm", "--torso-weight", "nothing*=0.5"}).code, cli::EXIT_FAILED);
	result = run({"convert", bob, "tmp/cli_torso/x.mdm", "--torso-weight", "spine=0.5", "--torso-parent", "spine"});
	EXPECT_EQ(result.code, cli::EXIT_FAILED);
	EXPECT_TRUE(contains(result.err, "has a torso weight itself"));
	std::filesystem::remove_all("tmp/cli_torso");
}

TEST(CliTest, ConvertSampleRateAndBindFrame)
{
	std::filesystem::create_directories("tmp/cli_fps");
	auto result = run({"convert", "data/models/md5/bob_lamp_update_export.md5mesh", "tmp/cli_fps/bob.glb", "--animation",
					   "data/models/md5/bob_lamp_update_export.md5anim"});
	ASSERT_EQ(result.code, cli::EXIT_OK) << result.err;

	// glTF: the keys' own rate (the writer's 15 fps here) gives back every frame; --fps resamples from start to end,
	// both included
	auto frames = [](const std::string &info) {
		const size_t at = info.find("Frames: ");
		return at == std::string::npos ? -1 : std::stoi(info.substr(at + 8));
	};
	const int exact = frames(run({"info", "tmp/cli_fps/bob.glb"}).out);
	EXPECT_EQ(exact, 141);
	result = run({"info", "tmp/cli_fps/bob.glb", "--fps", "12"});
	const int at12 = frames(result.out);
	EXPECT_EQ((exact - 1) * 12, (at12 - 1) * 15);
	EXPECT_TRUE(contains(result.out, "12 fps"));
	// The rate is only for that run
	EXPECT_EQ(frames(run({"info", "tmp/cli_fps/bob.glb"}).out), exact);
	EXPECT_EQ(run({"info", "tmp/cli_fps/bob.glb", "--fps", "0"}).code, cli::EXIT_USAGE);
	EXPECT_EQ(run({"info", "tmp/cli_fps/bob.glb", "--fps", "x"}).code, cli::EXIT_USAGE);

	// The bind pose after the --frames range, with its own sequence
	result = run({"convert", "tmp/cli_fps/bob.glb", "tmp/cli_fps/b.mdm", "tmp/cli_fps/b.mdx", "tmp/cli_fps/b.aninc", "--frames", "10:19",
				  "--bind-frame"});
	ASSERT_EQ(result.code, cli::EXIT_OK) << result.err;
	EXPECT_TRUE(contains(result.out, "Added the bind pose as frame 10"));
	std::string aninc;
	{
		std::ifstream file("tmp/cli_fps/b.aninc");
		aninc.assign(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
	}
	EXPECT_TRUE(contains(aninc, "bindpose\t10\t1\t0")) << aninc;
	result = run({"info", "tmp/cli_fps/b.mdm", "--animation", "tmp/cli_fps/b.mdx"});
	EXPECT_EQ(frames(result.out), 11);

	// An MDX has no bind pose
	EXPECT_EQ(run({"convert", "data/models/mdm/mannequin.mdm", "tmp/cli_fps/x.mdx", "--animation", "data/models/mdm/mannequin.mdx",
				   "--bind-frame"})
				  .code,
			  cli::EXIT_FAILED);
	std::filesystem::remove_all("tmp/cli_fps");
}
