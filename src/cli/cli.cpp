#include "cli.h"
#include "mt_version.h"
#include "filesystem.h"
#include "hitbox.h"
#include "lod.h"
#include "model.h"
#include "model_md3.h"
#include "morph_model.h"
#include "normals.h"
#include "weld.h"
#include "mesh_tools.h"
#include "mesh_optimize.h"
#include "texture_export.h"
#include "model_export.h"
#include "model_mdx.h"
#include "et_armature.h"
#include "scene_import.h"
#include "frame_edit.h"
#include "model_gltf_write.h"
#include "shader_script.h"
#include "player.h"
#include "et_character.h"
#include "skin.h"
#include "posed_model.h"
#include "skeletal_model.h"
#include "skeletal_tools.h"
#include "biped_pose.h"
#include "model_scripts.h"
#include "script_stream.h"

#include <filesystem>
#include <iomanip>
#include <map>

namespace mt::cli {

	namespace {

		/*! Usage error, reported with the usage text */
		struct UsageError : std::runtime_error {
			using std::runtime_error::runtime_error;
		};

		/*! Parsed command line */
		struct Options {
			std::string command{};
			std::vector<std::string> arguments{};					   ///< arguments of the command (files)
			std::vector<std::string> basePaths{};					   ///< --base
			std::vector<std::string> animations{};					   ///< --animation
			std::string hitboxes{};									   ///< --hitboxes
			std::string skin{};										   ///< --skin: write this skin's shaders into the model
			std::vector<std::string> removeMeshes{};				   ///< --remove-mesh name (repeatable)
			std::vector<std::pair<std::string, float>> torsoWeights{}; ///< --torso-weight bone=w (repeatable, in order)
			std::string torsoParent{};
			int sampleRate = 0;						  ///< --fps: glTF / FBX animation sampling
			std::string sequences{};				  ///< --sequences: glTF / FBX animation rates and frame numbers
			bool bindFrame = false;					  ///< --bind-frame								   ///< --torso-parent bone
			bool mergeMeshes = false;				  ///< --merge-meshes
			int mirror = -1;						  ///< --mirror x|y|z
			std::string saveHitboxes{};				  ///< --save-hitboxes
			bool hasFrames = false;					  ///< --frames was given
			int firstFrame = 0, lastFrame = -1;		  ///< --frames first:last
			float scale = 1.0f;						  ///< --scale
			glm::quat rotation{1, 0, 0, 0};			  ///< --rotate, all of them in order
			bool rotate = false;					  ///< --rotate was given
			glm::vec3 move{0.0f};					  ///< --move x,y,z
			bool hasMove = false;					  ///< --move was given
			std::string forward{};					  ///< --forward
			std::string up{};						  ///< --up
			std::string right{};					  ///< --right
			std::string normals{};					  ///< --normals smooth|seams|flat
			float weld = -1.0f;						  ///< --weld distance, negative for no welding
			bool weldMeshes = false;				  ///< --weld-meshes: weld across meshes too
			bool mergeDuplicates = false;			  ///< --merge-duplicates
			bool simplify = false;					  ///< --simplify was given
			model::SimplifyOptions simplifyOptions{}; ///< --simplify ratio[:error]
			bool optimizeMeshes = false;			  ///< --optimize-meshes
			model::TextureExportOptions textures{};	  ///< --textures folder, --texture-format, --all-shaders
			bool caseSensitive = false;				  ///< --case-sensitive
			float slideTolerance = 0.01f;			  ///< --slide-tolerance
			bool strict = false;					  ///< --strict: warnings about lost data are errors
			bool lod = false;						  ///< --lod
			bool pose = false;						  ///< --pose was given
			float poseArmAngle = 0.0f;				  ///< --pose t|a[:degrees]: degrees the arms point below horizontal
			bool help = false;						  ///< --help
			bool version = false;					  ///< --version
		};

		int parseInt(const std::string &text, const std::string &option)
		{
			try
			{
				size_t used = 0;
				int value = std::stoi(text, &used);
				if (used == text.size())
				{
					return value;
				}
			}
			catch (const std::exception &)
			{}
			throw UsageError("Invalid number for " + option + ": " + text);
		}

		float parseFloat(const std::string &text, const std::string &option)
		{
			try
			{
				size_t used = 0;
				float value = std::stof(text, &used);
				if (used == text.size())
				{
					return value;
				}
			}
			catch (const std::exception &)
			{}
			throw UsageError("Invalid number for " + option + ": " + text);
		}

		Options parse(const std::vector<std::string> &args)
		{
			Options options;
			for (size_t i = 0; i < args.size(); i++)
			{
				const std::string &arg = args[i];
				auto value = [&]() -> std::string {
					if (i + 1 >= args.size())
					{
						throw UsageError("Missing value for " + arg);
					}
					return args[++i];
				};

				if (arg == "--help" || arg == "-h")
				{
					options.help = true;
				}
				else if (arg == "--version")
				{
					options.version = true;
				}
				else if (arg == "--base")
				{
					options.basePaths.push_back(value());
				}
				else if (arg == "--animation")
				{
					options.animations.push_back(value());
				}
				else if (arg == "--remove-mesh")
				{
					options.removeMeshes.push_back(value());
				}
				else if (arg == "--torso-weight")
				{
					const std::string text = value();
					const size_t equals = text.rfind('=');
					if (equals == std::string::npos || equals == 0)
					{
						throw UsageError("Invalid torso weight, expected bone=weight (like mp40_*=0.5): " + text);
					}
					const float weight = parseFloat(text.substr(equals + 1), arg);
					if (!(weight >= 0.0f && weight <= 1.0f))
					{
						throw UsageError("A torso weight must be 0..1: " + text);
					}
					options.torsoWeights.emplace_back(text.substr(0, equals), weight);
				}
				else if (arg == "--torso-parent")
				{
					options.torsoParent = value();
				}
				else if (arg == "--fps")
				{
					const std::string text = value();
					try
					{
						size_t used = 0;
						options.sampleRate = std::stoi(text, &used);
						if (used != text.size())
						{
							throw std::invalid_argument(text);
						}
					}
					catch (const std::exception &)
					{
						throw UsageError("Invalid --fps: " + text);
					}
					if (options.sampleRate < 1 || options.sampleRate > 1000)
					{
						throw UsageError("--fps must be 1..1000");
					}
				}
				else if (arg == "--sequences")
				{
					options.sequences = value();
				}
				else if (arg == "--bind-frame")
				{
					options.bindFrame = true;
				}
				else if (arg == "--merge-meshes")
				{
					options.mergeMeshes = true;
				}
				else if (arg == "--mirror")
				{
					const std::string axis = tools::lowercase(value());
					if (axis != "x" && axis != "y" && axis != "z")
					{
						throw UsageError("Invalid mirror axis, expected x, y or z: " + axis);
					}
					options.mirror = axis[0] - 'x';
				}
				else if (arg == "--skin")
				{
					options.skin = value();
				}
				else if (arg == "--hitboxes")
				{
					options.hitboxes = value();
				}
				else if (arg == "--save-hitboxes")
				{
					options.saveHitboxes = value();
				}
				else if (arg == "--frames")
				{
					std::string range = value();
					auto colon = range.find(':');
					if (colon == std::string::npos)
					{
						throw UsageError("Invalid frame range, expected first:last: " + range);
					}
					options.hasFrames = true;
					options.firstFrame = parseInt(range.substr(0, colon), arg);
					options.lastFrame = parseInt(range.substr(colon + 1), arg);
					if (options.firstFrame < 0 || options.lastFrame < options.firstFrame)
					{
						throw UsageError("Invalid frame range: " + range);
					}
				}
				else if (arg == "--move")
				{
					const std::string text = value();
					std::vector<float> parts{};
					size_t start = 0;
					while (start <= text.size())
					{
						const size_t comma = std::min(text.find(',', start), text.size());
						parts.push_back(parseFloat(text.substr(start, comma - start), arg));
						start = comma + 1;
					}
					if (parts.size() != 3)
					{
						throw UsageError("--move needs x,y,z: " + text);
					}
					options.move += glm::vec3{parts[0], parts[1], parts[2]};
					options.hasMove = true;
				}
				else if (arg == "--scale")
				{
					options.scale = parseFloat(value(), arg);
					if (!(options.scale > 0))
					{
						throw UsageError("The scale must be larger than 0");
					}
				}
				else if (arg == "--rotate" || arg == "--forward" || arg == "--up" || arg == "--right")
				{
					const std::string text = value();
					try
					{
						if (arg == "--rotate")
						{
							options.rotation = glm::normalize(model::parseRotation(text) * options.rotation);
							options.rotate = true;
						}
						else
						{
							(void)model::parseAxis(text);
							(arg == "--forward" ? options.forward : arg == "--up" ? options.up : options.right) = text;
						}
					}
					catch (const mt_exception &ex)
					{
						throw UsageError(ex.what());
					}
				}
				else if (arg == "--weld")
				{
					const std::string text = value();
					char *end = nullptr;
					options.weld = std::strtof(text.c_str(), &end);
					if (end == text.c_str() || *end != '\0' || options.weld < 0.0f)
					{
						throw UsageError("Invalid weld distance: " + text);
					}
				}
				else if (arg == "--weld-meshes")
				{
					options.weldMeshes = true;
				}
				else if (arg == "--normals")
				{
					options.normals = value();
					if (options.normals != "smooth" && options.normals != "seams" && options.normals != "flat")
					{
						throw UsageError("Invalid normals mode, expected smooth, seams or flat: " + options.normals);
					}
				}
				else if (arg == "--case-sensitive")
				{
					options.caseSensitive = true;
				}
				else if (arg == "--strict")
				{
					options.strict = true;
				}
				else if (arg == "--slide-tolerance")
				{
					options.slideTolerance = parseFloat(value(), arg);
					if (!(options.slideTolerance >= 0))
					{
						throw UsageError("The slide tolerance can not be negative");
					}
				}
				else if (arg == "--merge-duplicates")
				{
					options.mergeDuplicates = true;
				}
				else if (arg == "--lod")
				{
					options.lod = true;
				}
				else if (arg == "--simplify")
				{
					const std::string text = value();
					const auto colon = text.find(':');
					options.simplifyOptions.ratio = parseFloat(text.substr(0, colon), arg);
					if (colon != std::string::npos)
					{
						options.simplifyOptions.error = parseFloat(text.substr(colon + 1), arg);
					}
					if (!(options.simplifyOptions.ratio >= 0.0f && options.simplifyOptions.ratio <= 1.0f)
						|| !(options.simplifyOptions.error >= 0.0f))
					{
						throw UsageError("Invalid simplification, expected ratio 0..1 and error 0 or more: " + text);
					}
					options.simplify = true;
				}
				else if (arg == "--optimize-meshes")
				{
					options.optimizeMeshes = true;
				}
				else if (arg == "--textures")
				{
					options.textures.folder = value();
					if (options.textures.folder.empty())
					{
						throw UsageError("--textures needs a folder, like models/mymodel");
					}
				}
				else if (arg == "--texture-format")
				{
					const std::string format = tools::lowercase(value());
					if (format != "tga" && format != "jpg")
					{
						throw UsageError("Invalid texture format, expected tga or jpg: " + format);
					}
					options.textures.format = format == "jpg" ? model::TextureFormat::JPG : model::TextureFormat::TGA;
				}
				else if (arg == "--all-shaders")
				{
					options.textures.allShaders = true;
				}
				else if (arg == "--pose")
				{
					const std::string pose = value();
					if (!model::skeletal::parseBipedPose(pose, options.poseArmAngle))
					{
						throw UsageError("Invalid pose, expected t, a or a:degrees: " + pose);
					}
					options.pose = true;
				}
				else if (arg.size() > 1 && arg[0] == '-')
				{
					throw UsageError("Unknown option: " + arg);
				}
				else if (options.command.empty())
				{
					options.command = arg;
				}
				else
				{
					options.arguments.push_back(arg);
				}
			}
			return options;
		}

		/*! Files from the base folders and pk3 files, or from the disk */
		class Files {
		  public:
			explicit Files(const std::vector<std::string> &basePaths, bool caseSensitive = false)
			{
				system.setCaseInsensitive(!caseSensitive);
				for (const auto &path : basePaths)
				{
					if (!system.addPath(path))
					{
						throw mt_ex("Base folder or pk3 file not found: " + path);
					}
				}
			}

			/**
			 * Path to load a file with: the path in the base folders, or the absolute path of a file on the disk
			 */
			std::string resolve(const std::string &path)
			{
				if (system.hasSources() && system.findFile(path))
				{
					return path;
				}
				std::error_code error;
				if (std::filesystem::is_regular_file(path, error))
				{
					return std::filesystem::absolute(path, error).lexically_normal().string();
				}
				throw mt_ex("File not found: " + path);
			}

			Ref<mt::io::MTFile> load(const std::string &path)
			{
				auto file = system.loadFile(resolve(path));
				if (!file)
				{
					throw mt_ex("Can not read: " + path);
				}
				return file;
			}

			mt::io::FileSystem system{};
		};

		std::unique_ptr<Model> loadModel(Files &files, const Options &options, std::ostream &err)
		{
			if (options.arguments.empty())
			{
				throw UsageError("Missing the model file");
			}

			const std::string path = files.resolve(options.arguments[0]);
			std::vector<model::import::SequenceEntry> layout{};
			if (!options.sequences.empty())
			{
				// .aninc: "name first length looping fps ..." lines; a head .anim: the game's 16 HD_* sequences
				const auto file = files.load(options.sequences);
				const std::string content(reinterpret_cast<const char *>(file->data->data()), file->len);
				std::vector<model::Animation> sequences{};
				if (model::io::normalizeExtension(options.sequences) == ".aninc")
				{
					ScriptStream stream(content);
					sequences = model::parseAnincLines(stream);
				}
				else
				{
					sequences = model::parseHeadAnimations(content);
				}
				for (const auto &sequence : sequences)
				{
					layout.push_back({sequence.name, sequence.startFrame, sequence.numFrames, sequence.fps, sequence.loop});
				}
			}
			const model::import::SequenceLayoutScope sequenceLayout(std::move(layout));
			std::unique_ptr<Model> loaded(model::io::loadModel(files.load(path)));

			if (auto *morph = dynamic_cast<model::morph::MorphModel *>(loaded.get()))
			{
				for (const auto &problem : model::loadMorphLods(*morph, files.system, path))
				{
					err << "Warning: " << problem << "\n";
				}
			}

			for (const auto &animation : options.animations)
			{
				model::io::loadAnimation(loaded.get(), files.load(animation));
			}

			if (!options.hitboxes.empty())
			{
				auto *hitboxes = loaded->getHitboxes();
				if (!hitboxes)
				{
					throw mt_ex("Only skeletal models have hitboxes");
				}
				hitboxes->clear();
				model::Hitbox::loadHitboxes(files.load(options.hitboxes), *hitboxes);
			}

			return loaded;
		}

		/*! A model of the converted file: the model itself, or a part of an ET character (body, head, accessory) */
		struct Part {
			std::unique_ptr<Model> model{};
			std::string name{}; ///< node name in glTF files
			std::string path{}; ///< file of the model
			int parent = -1;	///< -1 for the main model, else the index of an earlier attachment
			std::string tag{};	///< tag of the parent the model follows
		};

		/**
		 * Load an ET character (.char) like the game draws it: the body with its animation group and skin, the head and
		 * the accessories. The skins are baked into the materials. Part 0 is the body.
		 */
		std::vector<Part> loadCharacter(Files &files, const Options &options, std::ostream &out, std::ostream &err)
		{
			const std::string path = options.arguments[0];
			auto text = [&](const std::string &file) { return model::fileText(files.load(file)); };
			const auto def = model::parseCharacter(text(path));

			std::vector<Part> parts(1);
			parts[0].model.reset(model::io::loadModel(files.load(def.mesh)));
			parts[0].name = std::filesystem::path(path).stem().string();
			parts[0].path = def.mesh;
			auto *body = dynamic_cast<model::skeletal::SkeletalModel *>(parts[0].model.get());
			if (!body)
			{
				throw mt_ex("The character mesh is not a skeletal model: " + def.mesh);
			}
			if (!def.animationGroup.empty())
			{
				model::loadAnimationGroup(*body, model::parseAnimationGroup(text(def.animationGroup), text),
										  [&](const std::string &file) { return files.load(file); });
			}
			for (const auto &animation : options.animations)
			{
				model::io::loadAnimation(body, files.load(animation));
			}
			if (!options.hitboxes.empty())
			{
				body->hitboxes.clear();
				model::Hitbox::loadHitboxes(files.load(options.hitboxes), body->hitboxes);
			}

			const auto skin = model::loadSkin(files.load(def.skinPath()));
			model::bakeSkin(*body, skin);

			auto note = [&](const std::string &message) { out << message << "\n"; };
			int head = -1;
			for (const auto &attachment : model::characterAttachments(def, skin, false, note))
			{
				const bool isHead = attachment.name == "head" && attachment.parent < 0;
				try
				{
					Part part;
					part.model.reset(model::io::loadModel(files.load(attachment.model)));
					part.name = attachment.name;
					part.path = attachment.model;
					part.parent = attachment.parent < 0 ? -1 : head;
					part.tag = attachment.tag;
					if (!attachment.skin.empty() && (!attachment.optionalSkin || files.system.findFile(attachment.skin)))
					{
						model::bakeSkin(*part.model, model::loadSkin(files.load(attachment.skin)));
					}
					if (!attachment.animations.empty())
					{
						part.model->animations = model::parseHeadAnimations(text(attachment.animations));
					}
					parts.push_back(std::move(part));
					if (isHead)
					{
						head = int(parts.size()) - 2; // attachment index: parts without the body
					}
				}
				catch (const std::exception &ex)
				{
					if (isHead)
					{
						throw;
					}
					err << "Warning: accessory " << attachment.model << ": " << ex.what() << "\n";
				}
			}
			out << "Character " << path << ": " << def.mesh << ", " << body->numFrames() << " frames, " << parts.size() - 1
				<< " attached models\n";
			return parts;
		}

		std::string join(const std::vector<std::string> &list)
		{
			std::string text;
			for (const auto &item : list)
			{
				text += (text.empty() ? "" : " ") + item;
			}
			return text.empty() ? "-" : text;
		}

		std::string vec(const glm::vec3 &value)
		{
			std::ostringstream text;
			text << std::fixed << std::setprecision(2) << "(" << value.x << " " << value.y << " " << value.z << ")";
			return text.str();
		}

		int formatsCommand(std::ostream &out)
		{
			out << "Models:     " << join(model::io::modelExtensions()) << "\n";
			out << "Animations: " << join(model::io::animationExtensions()) << "\n";
			out << "Write models:     " << join(model::io::modelWriterExtensions()) << "\n";
			out << "Write animations: " << join(model::io::animationWriterExtensions()) << "\n";
			return EXIT_OK;
		}

		void printBounds(const Model &model, std::ostream &out)
		{
			model::PoseOptions pose;
			pose.bindPose = model.skeletalModel() && !model.hasFrames();
			model::PosedModel posed = model::poseModel(model, pose);

			bool any = false;
			Bounds bounds{};
			for (const auto &mesh : posed.meshes)
			{
				for (const auto &position : mesh.positions)
				{
					bounds.min = any ? glm::min(bounds.min, position) : position;
					bounds.max = any ? glm::max(bounds.max, position) : position;
					any = true;
				}
			}
			if (any)
			{
				out << "Mesh bounds (" << (pose.bindPose ? "bind pose" : "frame 0") << "): " << vec(bounds.min) << " " << vec(bounds.max)
					<< "\n";
			}
		}

		template<typename Mesh>
		void printMeshes(const std::vector<Mesh> &meshes, std::ostream &out)
		{
			out << "Meshes: " << meshes.size() << "\n";
			for (size_t i = 0; i < meshes.size(); i++)
			{
				const auto &mesh = meshes[i];
				size_t vertices = 0;
				if constexpr (std::is_same_v<Mesh, model::morph::Mesh>)
				{
					vertices = mesh.texCoords.size();
				}
				else
				{
					vertices = mesh.vertices.size();
				}
				out << "  " << i << ": " << mesh.name << "  vertices " << vertices << ", triangles " << mesh.tris.size() << ", material "
					<< (mesh.materialName.empty() ? "-" : mesh.materialName) << "\n";
			}
		}

		int playerInfo(Files &files, const std::string &path, std::ostream &out)
		{
			const std::string resolved = files.resolve(path);
			model::PlayerFiles player;
			if (!model::findPlayerFiles(files.system, resolved, player))
			{
				throw mt_ex("No player model (lower.md3, upper.md3 and head.md3) next to " + path);
			}
			auto config = model::parsePlayerConfig(model::fileText(files.load(resolved)));

			out << "Player: " << path << "\n";
			for (const auto &[part, file] : {std::pair{"Lower", player.lower}, {"Upper", player.upper}, {"Head", player.head}})
			{
				std::unique_ptr<Model> partModel(model::io::loadModel(files.load(file)));
				out << part << ": " << file << "  frames " << partModel->numFrames() << "\n";
			}
			out << "Skins: " << join(player.skins) << "\n";
			out << "Sex: " << config.sex << ", footsteps: " << config.footsteps << "\n";
			out << "Sequences: " << config.animations.size() << "\n";
			for (const auto &animation : config.animations)
			{
				const char *part = animation.part == model::PlayerPart::Both   ? "both"
								   : animation.part == model::PlayerPart::Legs ? "legs"
																			   : "torso";
				out << "  " << animation.name << "  " << part << " frames " << animation.firstFrame << "-"
					<< animation.firstFrame + animation.numFrames - 1 << ", " << animation.fps << " fps"
					<< (animation.loopFrames > 0 ? ", loops" : "") << (animation.reversed ? ", reversed" : "") << "\n";
			}
			return EXIT_OK;
		}

		int characterInfo(Files &files, const std::string &path, std::ostream &out)
		{
			auto text = [&](const std::string &file) { return model::fileText(files.load(file)); };
			const auto character = model::parseCharacter(text(path));

			out << "Character: " << path << "\n";
			out << "Mesh: " << character.mesh << "\n";
			std::unique_ptr<Model> body(model::io::loadModel(files.load(character.mesh)));
			auto *skeletal = dynamic_cast<model::skeletal::SkeletalModel *>(body.get());
			if (!skeletal)
			{
				throw mt_ex("The character mesh is not a skeletal model: " + character.mesh);
			}

			const auto skin = model::loadSkin(files.load(character.skinPath()));
			out << "Skin: " << character.skinPath() << "\n";
			if (!character.undressedCorpseModel.empty())
			{
				out << "Undressed corpse: " << character.undressedCorpseModel << ", skin " << character.corpseSkinPath() << "\n";
			}

			if (!character.hudHead.empty())
			{
				std::unique_ptr<Model> head(model::io::loadModel(files.load(character.hudHead)));
				out << "Head: " << character.hudHead << "  frames " << head->numFrames() << ", skin "
					<< (character.hudHeadSkin.empty() ? "-" : character.hudHeadSkin) << "\n";
				if (!character.hudHeadAnims.empty())
				{
					out << "Head sequences: " << model::parseHeadAnimations(text(character.hudHeadAnims)).size() << " ("
						<< character.hudHeadAnims << ")\n";
				}
			}

			const auto accessories = model::characterAccessories(skin);
			out << "Accessories: " << accessories.size() << "\n";
			for (const auto &accessory : accessories)
			{
				out << "  " << accessory.type << "  " << accessory.model << " on the " << (accessory.onHead ? "head" : "body") << "'s "
					<< accessory.tag << "\n";
			}

			if (!character.animationGroup.empty())
			{
				const auto group = model::parseAnimationGroup(text(character.animationGroup), text);
				model::loadAnimationGroup(*skeletal, group, [&](const std::string &file) { return files.load(file); });
				out << "Animation group: " << character.animationGroup << "  files " << group.size() << ", frames " << skeletal->numFrames()
					<< "\n";
				out << "Sequences: " << skeletal->animations.size() << "\n";
				for (const auto &animation : skeletal->animations)
				{
					out << "  " << animation.name << "  frames " << animation.startFrame << "-" << animation.lastFrame() << ", "
						<< animation.fps << " fps" << (animation.loop ? ", loops" : "") << (animation.reversed ? ", reversed" : "") << "\n";
				}
			}
			if (!character.animationScript.empty())
			{
				out << "Animation script: " << character.animationScript << " (not read)\n";
			}
			return EXIT_OK;
		}

		int infoCommand(const Options &options, std::ostream &out, std::ostream &err)
		{
			Files files(options.basePaths, options.caseSensitive);
			if (!options.arguments.empty() && model::io::normalizeExtension(options.arguments[0]) == ".cfg")
			{
				return playerInfo(files, options.arguments[0], out);
			}
			if (!options.arguments.empty() && model::io::normalizeExtension(options.arguments[0]) == ".char")
			{
				return characterInfo(files, options.arguments[0], out);
			}
			auto loaded = loadModel(files, options, err);
			const Model &model = *loaded;

			out << "File: " << options.arguments[0] << "\n";
			if (!model.name.empty())
			{
				out << "Name: " << model.name << "\n";
			}
			out << "Type: " << (model.skeletalModel() ? "skeletal (bone animated)" : "morph (vertex animated)") << "\n";
			out << "Frames: " << model.numFrames() << "\n";

			if (const auto *morph = dynamic_cast<const model::morph::MorphModel *>(&model))
			{
				printMeshes(morph->meshes, out);
				out << "Levels of detail: " << morph->lodCount() << "\n";
				out << "Tags: " << morph->tags.size() << "\n";
				for (const auto &tag : morph->tags)
				{
					out << "  " << tag.name << "\n";
				}
			}
			else if (const auto *skeletal = dynamic_cast<const model::skeletal::SkeletalModel *>(&model))
			{
				printMeshes(skeletal->meshes, out);
				out << "Bones: " << skeletal->joints.size() << "\n";
				for (size_t i = 0; i < skeletal->joints.size(); i++)
				{
					const auto &joint = skeletal->joints[i];
					const auto parent = joint.parentId >= 0 && joint.parentId < int(skeletal->joints.size())
											? skeletal->joints[joint.parentId].name
											: std::string("-");
					out << "  " << i << ": " << joint.name << "  parent " << parent;
					if (joint.parentId >= 0 && joint.parentId < int(skeletal->joints.size()))
					{
						// What MDX / MDS store as the bone's distance to its parent: the first frame's (or the bind pose's)
						const auto &up = skeletal->joints[size_t(joint.parentId)];
						const glm::vec3 a = joint.frames.empty() ? joint.location : joint.frames[0].location;
						const glm::vec3 b = up.frames.empty() ? up.location : up.frames[0].location;
						out << ", distance " << std::round(glm::distance(a, b) * 1000.0f) / 1000.0f;
					}
					if (joint.torsoWeight != 0.0f)
					{
						out << ", torso weight " << joint.torsoWeight;
					}
					out << (int(i) == skeletal->torsoParent ? ", torso parent" : "") << (joint.asTag ? ", tag" : "") << "\n";
				}
				out << "Tags: " << skeletal->tags.size() << "\n";
				for (const auto &tag : skeletal->tags)
				{
					const auto bone = tag.parentBone >= 0 && tag.parentBone < int(skeletal->joints.size())
										  ? skeletal->joints[tag.parentBone].name
										  : std::string("-");
					out << "  " << tag.name << "  bone " << bone << "\n";
				}
				out << "Hitboxes: " << skeletal->hitboxes.size() << "\n";
				for (const auto &hitbox : skeletal->hitboxes)
				{
					out << "  " << (hitbox.name.empty() ? "(no name)" : hitbox.name) << "  " << model::hitboxShapeName(hitbox.shape)
						<< "\n";
				}
			}

			out << "Animation sequences: " << model.animations.size() << "\n";
			for (const auto &animation : model.animations)
			{
				out << "  " << animation.name << "  frames " << animation.startFrame << "-" << animation.lastFrame() << ", "
					<< animation.fps << " fps" << (animation.loop ? ", loops" : "") << "\n";
			}

			printBounds(model, out);
			return EXIT_OK;
		}

		std::string meshNameAt(const Model &model, size_t index)
		{
			if (const auto *skeletal = dynamic_cast<const model::skeletal::SkeletalModel *>(&model))
			{
				return skeletal->meshes.at(index).name;
			}
			if (const auto *morph = dynamic_cast<const model::morph::MorphModel *>(&model))
			{
				return morph->meshes.at(index).name;
			}
			return {};
		}

		int convertCommand(const Options &options, std::ostream &out, std::ostream &err)
		{
			if (options.arguments.size() < 2 && options.saveHitboxes.empty())
			{
				throw UsageError("Missing the output file");
			}

			Files files(options.basePaths, options.caseSensitive);
			std::vector<Part> parts;
			if (!options.arguments.empty() && model::io::normalizeExtension(options.arguments[0]) == ".char")
			{
				parts = loadCharacter(files, options, out, err);
			}
			else
			{
				parts.resize(1);
				parts[0].model = loadModel(files, options, err);
				parts[0].name = std::filesystem::path(options.arguments[0]).stem().string();
				parts[0].path = options.arguments[0];
			}
			Model &model = *parts[0].model;

			if (options.hasFrames)
			{
				if (options.lastFrame >= model.numFrames())
				{
					throw mt_ex("The model has " + std::to_string(model.numFrames()) + " frames");
				}
				model.firstExportFrame = options.firstFrame;
				model.lastExportFrame = options.lastFrame;
			}

			if (options.bindFrame)
			{
				auto *skeletal = dynamic_cast<model::skeletal::SkeletalModel *>(&model);
				if (!skeletal)
				{
					throw mt_ex("--bind-frame needs a skeletal model");
				}
				// The --frames range for real, so the bind pose comes right after it
				if (options.hasFrames)
				{
					if (options.lastFrame + 1 < skeletal->numFrames())
					{
						model::skeletal::deleteFrames(*skeletal, options.lastFrame + 1, skeletal->numFrames() - 1);
					}
					if (options.firstFrame > 0)
					{
						model::skeletal::deleteFrames(*skeletal, 0, options.firstFrame - 1);
					}
					skeletal->firstExportFrame = 0;
					skeletal->lastExportFrame = -1;
				}
				const int frame = model::skeletal::appendBindPose(*skeletal);
				out << "Added the bind pose as frame " << frame << " (sequence bindpose)\n";
			}

			// Torso settings: the defaults and the file's, then these in order
			if (!options.torsoWeights.empty() || !options.torsoParent.empty())
			{
				auto *skeletal = dynamic_cast<model::skeletal::SkeletalModel *>(&model);
				if (!skeletal)
				{
					throw mt_ex("--torso-weight and --torso-parent need a skeletal model");
				}
				for (const auto &[pattern, weight] : options.torsoWeights)
				{
					const size_t bones = model::et::setTorsoWeight(*skeletal, pattern, weight);
					out << "Torso weight " << weight << " for " << bones << (bones == 1 ? " bone" : " bones") << " (" << pattern << ")\n";
				}
				if (!options.torsoParent.empty())
				{
					model::et::setTorsoParent(*skeletal, options.torsoParent);
					out << "Torso parent " << skeletal->joints[size_t(skeletal->torsoParent)].name << "\n";
				}
				const auto problems = model::et::checkTorso(*skeletal);
				if (!problems.empty())
				{
					throw mt_ex(problems.front());
				}
			}

			// The axes first, so a pose sees the model upright
			if (options.rotate || !options.forward.empty() || !options.up.empty() || !options.right.empty())
			{
				const glm::vec3 forward = options.forward.empty() ? glm::vec3(0) : model::parseAxis(options.forward);
				const glm::vec3 up = options.up.empty() ? glm::vec3(0) : model::parseAxis(options.up);
				const glm::vec3 right = options.right.empty() ? glm::vec3(0) : model::parseAxis(options.right);
				glm::quat rotation = model::modelAxesRotation(options.forward.empty() ? nullptr : &forward,
															  options.up.empty() ? nullptr : &up, options.right.empty() ? nullptr : &right);
				rotation = glm::normalize(options.rotation * rotation);
				model.transform.rotation = glm::normalize(rotation * model.transform.rotation);
				model.transform.location = rotation * model.transform.location;
				model::bakeTransform(model);
				const glm::vec3 angles = glm::degrees(glm::eulerAngles(rotation));
				out << "Rotated the model (x " << std::round(angles.x * 100) / 100 << ", y " << std::round(angles.y * 100) / 100 << ", z "
					<< std::round(angles.z * 100) / 100 << " degrees)\n";
			}

			// After the turn, so the move is in the game's axes; --scale does not change it
			if (options.hasMove)
			{
				model.transform.location += options.move;
				out << "Moved the model by (" << options.move.x << ", " << options.move.y << ", " << options.move.z << ")\n";
			}

			if (options.pose)
			{
				auto *skeletal = dynamic_cast<model::skeletal::SkeletalModel *>(&model);
				if (!skeletal)
				{
					throw mt_ex("--pose needs a skeletal model");
				}
				// From the first frame of --frames, the bind pose or frame 0
				const int source = options.hasFrames ? options.firstFrame : skeletal->numFrames() == 0 ? FRAME_BIND_POSE : 0;
				model::skeletal::applyBipedPose(*skeletal, source, options.poseArmAngle);
				out << (options.poseArmAngle == 0.0f ? "T-pose" : "A-pose") << " from "
					<< (source == FRAME_BIND_POSE ? std::string("the bind pose") : "frame " + std::to_string(source)) << "\n";
			}

			model.scale *= options.scale;

			if (!options.skin.empty())
			{
				const size_t baked = model::bakeSkin(model, model::loadSkin(files.load(options.skin)));
				out << "Baked the skin " << options.skin << " into " << baked << " meshes\n";
			}

			for (const auto &name : options.removeMeshes)
			{
				bool found = false;
				for (size_t i = 0; i < model::meshCount(model) && !found; i++)
				{
					const std::string meshName = meshNameAt(model, i);
					if (tools::lowercase(meshName) == tools::lowercase(name))
					{
						model::removeMesh(model, i);
						found = true;
					}
				}
				if (!found)
				{
					throw mt_ex("No mesh named " + name);
				}
				out << "Removed the mesh " << name << "\n";
			}

			if (options.mergeMeshes)
			{
				out << "Merged " << model::mergeMeshesByMaterial(model) << " meshes into others\n";
			}

			if (options.mirror >= 0)
			{
				model::mirrorModel(model, options.mirror);
				out << "Mirrored on " << char('X' + options.mirror) << "\n";
			}

			if (options.weld >= 0.0f || options.weldMeshes)
			{
				const auto welded
					= model::weldVertices(model, options.weld >= 0.0f ? options.weld : model::WELD_DISTANCE, options.weldMeshes);
				out << "Welded " << welded.groups << " vertex groups, moved " << welded.moved << " vertices";
				if (welded.reweighted > 0)
				{
					out << ", " << welded.reweighted << " took the weights of their group";
				}
				out << "\n";
			}

			if (options.simplify)
			{
				const auto simplified = model::simplifyMeshes(model, options.simplifyOptions);
				out << "Simplified " << simplified.trianglesBefore << " triangles to " << simplified.trianglesAfter << ", "
					<< simplified.verticesBefore << " vertices to " << simplified.verticesAfter << " (error " << std::setprecision(3)
					<< simplified.error * 100.0f << " %)\n";
			}

			if (!options.normals.empty())
			{
				auto mode = options.normals == "flat"	 ? model::NormalMode::Flat
							: options.normals == "seams" ? model::NormalMode::SmoothSeams
														 : model::NormalMode::Smooth;
				if (!model::calculateNormals(model, mode))
				{
					throw mt_ex("Normals can not be calculated for this model");
				}
			}

			if (options.mergeDuplicates)
			{
				out << "Removed " << model::mergeDuplicateVertices(model) << " duplicate vertices\n";
			}

			if (options.optimizeMeshes)
			{
				out << "Reordered " << model::optimizeMeshes(model) << " meshes for the vertex cache, overdraw and vertex fetch\n";
			}

			if (options.lod && !model::calculateLod(model))
			{
				throw mt_ex("The levels of detail can not be calculated for this model");
			}

			if (!options.textures.folder.empty())
			{
				// Under the first base folder, else the current folder
				std::string root = ".";
				for (const auto &base : options.basePaths)
				{
					std::error_code error;
					if (std::filesystem::is_directory(base, error))
					{
						root = base;
						break;
					}
				}
				size_t written = 0;
				for (auto &part : parts)
				{
					const auto textures = model::exportTextures(*part.model, options.textures);
					model::writeTextureFiles(root, textures);
					for (const auto &file : textures.files)
					{
						out << "Wrote " << (std::filesystem::path(root) / file.first).generic_string() << "\n";
					}
					written += textures.files.size();
				}
				if (written == 0)
				{
					out << "The model carries no textures to write\n";
				}
			}

			// MDX and MDS keep a bone's distance to its parent once: check before writing anything
			for (size_t i = 1; i < options.arguments.size(); i++)
			{
				const std::string ext = model::io::normalizeExtension(options.arguments[i]);
				if (ext == ".mdx" || ext == ".mds")
				{
					const auto slides = model::slidingBones(model, options.slideTolerance);
					for (const auto &slide : slides)
					{
						err << (options.strict ? "Error: " : "Warning: ") << model::slideWarning(slide) << "\n";
					}
					if (options.strict && !slides.empty())
					{
						throw mt_ex(std::to_string(slides.size()) + " bones would not move as they do (--strict)");
					}
					break;
				}
			}

			bool bodyOnlyNoted = false;
			for (size_t i = 1; i < options.arguments.size(); i++)
			{
				const std::string &output = options.arguments[i];
				// Animation only formats (like .md5anim or .aninc) use the animation writers
				const std::string ext = model::io::normalizeExtension(output);
				const auto modelWriters = model::io::modelWriterExtensions();
				const auto animationWriters = model::io::animationWriterExtensions();
				if (ext == ".glb" || ext == ".gltf")
				{
					// In meters, with the textures (through the shaders) of the base folders embedded
					model::ShaderLibrary shaders;
					shaders.load(files.system);
					std::vector<model::GltfPart> gltfParts;
					for (const auto &loaded : parts)
					{
						model::GltfPart part;
						part.model = loaded.model.get();
						part.name = loaded.name;
						part.path = loaded.path;
						if (gltfParts.size() > 0)
						{
							part.parent = loaded.parent + 1; // the main model is part 0
							part.attachPoint = loaded.tag;
						}
						gltfParts.push_back(part);
					}
					model::GltfOptions gltf;
					gltf.files = &files.system;
					gltf.shaders = &shaders;
					gltf.warn = [&](const std::string &message) { err << "Warning: " << message << "\n"; };
					model::writeGLTF(gltfParts, output, gltf);
				}
				else if (std::find(modelWriters.begin(), modelWriters.end(), ext) != modelWriters.end())
				{
					if (parts.size() > 1 && !bodyOnlyNoted)
					{
						bodyOnlyNoted = true;
						out << "Note: " << output
							<< " and the other non-glTF files get the body only, glTF (.glb, .gltf) has the head and accessories too\n";
					}
					model::io::writeModel(model, output);
				}
				else if (std::find(animationWriters.begin(), animationWriters.end(), ext) != animationWriters.end())
				{
					model::io::writeAnimation(model, output);
				}
				else
				{
					throw mt_ex("No writer for " + (ext.empty() ? output : ext) + ", see mt formats");
				}
				out << "Wrote " << output << "\n";
			}

			if (!options.saveHitboxes.empty())
			{
				auto *hitboxes = model.getHitboxes();
				if (!hitboxes)
				{
					throw mt_ex("Only skeletal models have hitboxes");
				}
				model::Hitbox::saveHitboxes(options.saveHitboxes, *hitboxes);
				out << "Wrote " << options.saveHitboxes << "\n";
			}
			return EXIT_OK;
		}

		void
		listFolder(mt::io::FileSystem &system, const std::string &folder, const std::vector<std::string> &extensions, std::ostream &out)
		{
			auto records = system.getFiles(folder);
			for (const auto &record : *records)
			{
				const std::string path = folder.empty() ? record.name : folder + "/" + record.name;
				if (record.isDirectory)
				{
					listFolder(system, path, extensions, out);
				}
				else if (std::find(extensions.begin(), extensions.end(), model::io::normalizeExtension(record.name)) != extensions.end())
				{
					out << path << "\n";
				}
			}
		}

		int listCommand(const Options &options, std::ostream &out)
		{
			if (options.basePaths.empty())
			{
				throw UsageError("list needs at least one --base folder or pk3 file");
			}
			Files files(options.basePaths, options.caseSensitive);

			std::string folder = options.arguments.empty() ? "" : options.arguments[0];
			while (!folder.empty() && folder.back() == '/')
			{
				folder.pop_back();
			}

			listFolder(files.system, folder, model::io::modelExtensions(), out);
			return EXIT_OK;
		}
	}

	std::string usage()
	{
		return "Usage: mt [--base folder]... <command> [options]\n"
			   "\n"
			   "Commands:\n"
			   "  formats                        list the readable and writable formats\n"
			   "  info <model>                   show the meshes, bones, tags, hitboxes and animation sequences;\n"
			   "                                 animation.cfg shows a player model (parts, skins, sequences),\n"
			   "                                 an ET .char file the character (mesh, skin, head, accessories,\n"
			   "                                 animation group)\n"
			   "  convert <model> <output>...    write the model, the format comes from the output extension;\n"
			   "                                 an ET .char file writes the character with its animation group\n"
			   "                                 and skins (glTF: with the head and accessories)\n"
			   "  list [folder]                  list the model files in the base folders and pk3 files\n"
			   "\n"
			   "Options:\n"
			   "  --base folder         base (mod) folder or pk3 file to load files from, repeatable;\n"
			   "                        files not found there are read from the disk\n"
			   "  --animation file      load an animation into the model (md5anim, mdx, aninc, ...), repeatable\n"
			   "  --hitboxes file       load hitboxes into the model (.hitboxes or .htx)\n"
			   "  --frames first:last   convert: frames to write (both included)\n"
			   "  --pose t|a[:degrees]  convert: replace the frames with a T- or A-pose (arms 40 degrees down, or the\n"
			   "                        given degrees) of a Biped skeleton, from the first --frames frame or frame 0\n"
			   "  --scale s             convert: scale the model\n"
			   "  --forward axis        convert: the direction the model faces as it loads (x, y, z, -x, -y, -z);\n"
			   "                        it is turned to face +X, the game's forward. Models from Blender face -y:\n"
			   "                        --forward -y (glTF and FBX are already Z up when they load)\n"
			   "  --up axis             convert: the model's up direction as it loads (default z); it is turned to +Z\n"
			   "  --right axis          convert: the model's right as it loads; it is turned to -Y. Any two of\n"
			   "                        --forward, --up and --right give the third; all three must agree (a model\n"
			   "                        built mirrored needs --mirror, which works in the game's axes after the turn)\n"
			   "  --rotate x:d,y:d,z:d  convert: turn the model around the X, Y and Z axes by degrees, in the given\n"
			   "                        order (repeatable, after --forward / --up), like --rotate z:90\n"
			   "  --move x,y,z          convert: move the model, in game units along the axes it has after the turns\n"
			   "                        (repeatable, they add up; --scale does not change it)\n"
			   "  --remove-mesh name    convert: remove a mesh (repeatable)\n"
			   "  --torso-weight b=w    convert: torso weight 0..1 of the bones b (a name or a pattern with * and ?, like\n"
			   "                        mp40_*=0.5; repeatable, later ones win). MDX / MDS: the bone takes that much of its\n"
			   "                        rotation from the torso animation. Biped bones get ET's weights, glTF joints\n"
			   "                        can carry \"torsoWeight\" in their extras (Blender: custom properties on the\n"
			   "                        pose bones, not the bone data, exported with Include > Custom Properties)\n"
			   "  --fps n               convert / info: sample glTF and FBX animations at n frames per second (by\n"
			   "                        default the rate --sequences or the file gives, else glTF: 24, FBX: the file's\n"
			   "                        rate). An animation gets every frame from its start to its end, both included\n"
			   "  --sequences file      convert / info: the sequences of a game animation file (.aninc, or a head .anim:\n"
			   "                        HD_IDLE1 ...) give each glTF / FBX animation of the same name (Blender's FBX\n"
			   "                        takes: Armature|name) its rate, looping and first frame: the frames go back to\n"
			   "                        the file's numbers (frames sequences share stay shared, an animation of another\n"
			   "                        length goes after the others). glTF animations from ModelTool carry this in\n"
			   "                        their extras (fps, firstFrame, frameCount, loop), others are sampled at their\n"
			   "                        keys when those are evenly spaced\n"
			   "  --bind-frame          convert: add the bind pose as a last frame, with a one frame sequence\n"
			   "                        \"bindpose\" (after --frames)\n"
			   "  --torso-parent bone   convert: the bone the torso bones turn around (glTF extras: \"torsoParent\": true)\n"
			   "  --merge-meshes        convert: merge the meshes that use the same material\n"
			   "  --mirror x|y|z        convert: mirror the model (bones and tags too) on an axis\n"
			   "  --slide-tolerance d   convert: MDX / MDS store a bone's distance to its parent once; a bone whose\n"
			   "                        distance changes more than d units (default 0.01) is reported\n"
			   "  --strict              convert: data the output can not hold (like those bones) is an error\n"
			   "  --skin file           convert: write the skin's shaders into the materials of the meshes it names\n"
			   "  --weld d              convert: close cracks and gaps: vertices of a mesh closer than d units move to\n"
			   "                        one place, in every frame. No vertex is removed and each keeps its texture\n"
			   "                        coordinates and normal; --merge-duplicates then removes the copies that\n"
			   "                        became exactly the same\n"
			   "  --weld-meshes         convert: weld vertices of different meshes too (like a head meeting the body);\n"
			   "                        without --weld the distance is 0.15\n"
			   "  --normals smooth|seams|flat convert: recalculate the normals (seams: smooth across texture seams too)\n"
			   "  --merge-duplicates    convert: merge vertices that are exactly the same (the shape stays the same)\n"
			   "  --simplify r[:e]      convert: simplify the meshes to r (0..1) of their triangles, unless the\n"
			   "                        deformation reaches e first (relative to the mesh size, default 0.01)\n"
			   "  --optimize-meshes     convert: reorder triangles and vertices for the vertex cache, overdraw and\n"
			   "                        vertex fetch (the shape stays the same)\n"
			   "  --lod                 convert: calculate the level of detail collapse maps\n"
			   "  --save-hitboxes file  convert: write the hitboxes\n"
			   "  --textures folder     convert: write the textures the model carries (glTF) as game textures in the\n"
			   "                        game folder (like models/mymodel) under the first --base folder (else the\n"
			   "                        current folder), point the materials at them, and write a shader script\n"
			   "                        (scripts/<folder name>.shader) for the two sided and alpha materials\n"
			   "  --texture-format tga|jpg  convert: format of --textures (default tga; images with alpha stay tga)\n"
			   "  --all-shaders         convert: with --textures a shader for every material\n"
			   "  --case-sensitive      only find files with the exact case of their names (the game ignores the case)\n"
			   "  --help, --version\n";
	}

	int runCli(const std::vector<std::string> &args, std::ostream &out, std::ostream &err)
	{
		try
		{
			Options options = parse(args);
			const model::import::SampleRateScope sampling(options.sampleRate);

			if (options.version)
			{
				out << "mt " << MT_VERSION << "\n";
				return EXIT_OK;
			}
			if (options.help || options.command.empty())
			{
				(options.help ? out : err) << usage();
				return options.help ? EXIT_OK : EXIT_USAGE;
			}

			if (options.command == "formats")
			{
				return formatsCommand(out);
			}
			if (options.command == "info")
			{
				return infoCommand(options, out, err);
			}
			if (options.command == "convert")
			{
				return convertCommand(options, out, err);
			}
			if (options.command == "list")
			{
				return listCommand(options, out);
			}
			throw UsageError("Unknown command: " + options.command);
		}
		catch (const UsageError &ex)
		{
			err << "Error: " << ex.what() << "\n\n" << usage();
			return EXIT_USAGE;
		}
		catch (const std::exception &ex)
		{
			err << "Error: " << ex.what() << "\n";
			return EXIT_FAILED;
		}
	}
}
