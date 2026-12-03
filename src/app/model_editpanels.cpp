#include "model_propertypanel.h"
#include "state.h"
#include "skeletal_model.h"
#include "skeletal_tools.h"
#include "et_armature.h"
#include "mesh_tools.h"
#include "morph_model.h"
#include "ui_widgets.h"
#include "icons_font_awesome.h"

#include <functional>

using namespace mt::model;
using namespace mt::model::skeletal;
using namespace mt::ui;

namespace mt {

	void ModelPropertyPanel::drawModelBasics()
	{
		auto &state = singleton<State>();
		Model &model = *state.model;
		auto *skeletal = dynamic_cast<SkeletalModel *>(&model);

		ImGui::InputText("Name", &model.name);
		undoable("Rename model");

		if (!model.hasFrames())
		{
			ImGui::TextDisabled("No animation frames");
			if (skeletal && !skeletal->joints.empty())
			{
				ImGui::TextDisabled("Start an animation in the Timeline (next to the log)");
			}
			return;
		}

		const int lastFrame = model.numFrames() - 1;
		const bool hasBindPose = skeletal && skeletal->hasBindPose;

		if (hasBindPose)
		{
			bool bindPose = model.currentFrame == FRAME_BIND_POSE;
			if (ImGui::Checkbox("Show bind pose", &bindPose))
			{
				state.playback.pause();
				model.currentFrame = bindPose ? FRAME_BIND_POSE : std::clamp(state.playback.frame(), 0, lastFrame);
			}
		}

		if (model.currentFrame != FRAME_BIND_POSE || !hasBindPose)
		{
			int frame = std::max(model.currentFrame, 0);
			if (ImGui::SliderInt("Frame", &frame, 0, lastFrame))
			{
				model.currentFrame = frame;
				state.playback.pause();
				state.playback.seek(frame);
			}
		}

		int first = model.firstExportFrame;
		int last = model.lastExportFrame < 0 ? lastFrame : model.lastExportFrame;
		if (undoable(ImGui::DragIntRange2("Export frames", &first, &last, 1, 0, lastFrame), "Export frames"))
		{
			model.firstExportFrame = std::clamp(first, 0, lastFrame);
			model.lastExportFrame = std::clamp(last, model.firstExportFrame, lastFrame);
		}

		if (skeletal)
		{
			ImGui::Checkbox("Flip bone tags", &skeletal->flipBoneTags);
			undoable("Flip bone tags");
			ImGui::SameLine();
			ImGui::TextDisabled("(?)");
			if (ImGui::IsItemHovered())
			{
				ImGui::SetTooltip("Turns the tags made from bones (needed for MS3D models)");
			}

			if (model.currentFrame >= 0)
			{
				if (undoable(ImGui::Button(ICON_FA_CHECK " Bake pose"), "Bake pose"))
				{
					bakeBindPose(*skeletal, model.currentFrame);
					spdlog::get(MT_LOGGER)->info("Frame {} is now the bind pose", model.currentFrame);
				}
				if (ImGui::IsItemHovered())
				{
					ImGui::SetTooltip("Make this frame the bind pose");
				}
			}
		}
	}

	void ModelPropertyPanel::drawTransformMenu()
	{
		Model &model = *singleton<State>().model;

		ImGui::DragFloat("Scale", &model.scale, 0.01f, 0.001f, 1000.0f, "%.3f", ImGuiSliderFlags_Logarithmic);
		undoable("Scale");
		undoable(editRotation("Rotation", model.transform.rotation), "Rotation");
		ImGui::DragFloat3("Translation", glm::value_ptr(model.transform.location), 0.1f);
		undoable("Translation");

		if (undoable(ImGui::Button(ICON_FA_UNDO " Reset transform"), "Reset transform"))
		{
			model.scale = 1.0f;
			model.transform = Point{};
		}
		ImGui::TextDisabled("The transform is applied when exporting");
	}

	void ModelPropertyPanel::drawMeshesMenu()
	{
		auto &state = singleton<State>();

		// The shader of a mesh (the skin's one when the skin names the mesh), as the game reads it
		auto shaderInfo = [&](const std::string &name, const std::string &material) {
			const std::string skinned = state.skin.shader(name);
			const std::string used = skinned.empty() ? material : skinned;
			if (!skinned.empty())
			{
				ImGui::TextDisabled("Skin: %s", skinned.c_str());
			}
			const model::ShaderDef *shader = state.textures.shader(used);
			if (!shader)
			{
				ImGui::TextDisabled("No shader, the image is named like the material");
				return;
			}

			static const char *cullNames[] = {"front", "back", "none (two sided)"};
			static const char *alphaNames[] = {"", "GT0", "LT128", "GE128"};
			ImGui::TextDisabled("Shader in %s", shader->file.c_str());
			ImGui::TextDisabled("Image: %s", shader->image().empty() ? "-" : shader->image().c_str());
			std::string details = std::string("Cull ") + cullNames[int(shader->cull)];
			if (shader->alphaFunc != model::AlphaFunc::None)
			{
				details += ", alphaFunc " + std::string(alphaNames[int(shader->alphaFunc)]);
			}
			if (shader->blend)
			{
				details += ", blended";
			}
			if (!shader->animFrames.empty())
			{
				details += ", animMap " + std::to_string(shader->animFrames.size()) + " frames";
			}
			if (shader->environment)
			{
				details += ", environment map";
			}
			ImGui::TextDisabled("%s", details.c_str());
		};

		// Mesh operations change the mesh list, so they run after the list is drawn
		std::function<void()> action;
		auto meshRow = [&](int index, std::string &name, std::string &material, int &minLod, size_t vertices, size_t tris) {
			ImGui::PushID(index);
			if (ImGui::TreeNode("mesh", "%s", name.empty() ? "(unnamed)" : name.c_str()))
			{
				ImGui::InputText("Name", &name);
				undoable("Rename mesh");
				ImGui::InputText("Material", &material);
				undoable("Material");
				shaderInfo(name, material);
				ImGui::Text("%zu vertices, %zu triangles", vertices, tris);
				ImGui::SliderInt("Minimum LOD", &minLod, 0, int(vertices));
				undoable("Minimum LOD");

				Model &model = *state.model;
				if (undoable(ImGui::SmallButton("Flip normals"), "Flip normals"))
				{
					action = [&model, index] { model::flipNormals(model, index); };
				}
				ImGui::SameLine();
				if (undoable(ImGui::SmallButton("Reverse winding"), "Reverse winding"))
				{
					action = [&model, index] { model::reverseWinding(model, index); };
				}
				ImGui::SetItemTooltip("Turn the triangles around (which side is the front)");
				ImGui::SameLine();
				if (undoable(ImGui::SmallButton("Flip U"), "Flip U"))
				{
					action = [&model, index] { model::flipTexCoords(model, index, true, false); };
				}
				ImGui::SameLine();
				if (undoable(ImGui::SmallButton("Flip V"), "Flip V"))
				{
					action = [&model, index] { model::flipTexCoords(model, index, false, true); };
				}
				ImGui::SetItemTooltip("v = 1 - v, for textures that are upside down");
				if (undoable(ImGui::SmallButton(ICON_FA_TRASH " Remove mesh"), "Remove mesh"))
				{
					action = [&model, index] { model::removeMesh(model, size_t(index)); };
				}
				ImGui::TreePop();
			}
			ImGui::PopID();
		};

		if (auto *skeletal = dynamic_cast<SkeletalModel *>(state.model.get()))
		{
			ImGui::Text("Meshes: %zu", skeletal->meshes.size());
			for (size_t i = 0; i < skeletal->meshes.size(); i++)
			{
				auto &mesh = skeletal->meshes[i];
				meshRow(int(i), mesh.name, mesh.materialName, mesh.minLod, mesh.vertices.size(), mesh.tris.size());
			}
		}
		else if (auto *morph = dynamic_cast<morph::MorphModel *>(state.model.get()))
		{
			ImGui::Text("Meshes: %zu", morph->meshes.size());
			for (size_t i = 0; i < morph->meshes.size(); i++)
			{
				auto &mesh = morph->meshes[i];
				meshRow(int(i), mesh.name, mesh.materialName, mesh.minLod, mesh.numVertices(), mesh.tris.size());
			}
		}

		if (action)
		{
			try
			{
				action();
			}
			catch (const std::exception &ex)
			{
				spdlog::get(MT_LOGGER)->error("Mesh change failed: {}", ex.what());
			}
		}
	}

	void ModelPropertyPanel::drawTagsMenu()
	{
		auto &state = singleton<State>();
		// Clicking the selected tag again hides the gizmo
		auto selectTag = [&](int index) {
			auto &view = state.view;
			const bool again = view.editTarget == EditTarget::Tag && view.selectedTag == index;
			view.editTarget = again ? EditTarget::None : EditTarget::Tag;
			view.selectedTag = again ? -1 : index;
		};

		if (auto *skeletal = dynamic_cast<SkeletalModel *>(state.model.get()))
		{
			ImGui::Text("Tags: %zu", skeletal->tags.size());
			ImGui::SameLine();
			if (undoable(ImGui::SmallButton(ICON_FA_PLUS " Add") && !skeletal->joints.empty(), "Add tag"))
			{
				BoneTag tag;
				tag.name = "tag_new";
				tag.parentBone = 0;
				skeletal->tags.push_back(tag);
			}

			for (size_t i = 0; i < skeletal->tags.size(); i++)
			{
				auto &tag = skeletal->tags[i];
				ImGui::PushID(int(i));
				const bool tagSelected = state.view.editTarget == EditTarget::Tag && state.view.selectedTag == int(i);
				const bool open = ImGui::TreeNodeEx("tag", ImGuiTreeNodeFlags_OpenOnArrow | (tagSelected ? ImGuiTreeNodeFlags_Selected : 0),
													"%s", tag.name.c_str());
				if (ImGui::IsItemClicked() && !ImGui::IsItemToggledOpen())
				{
					selectTag(int(i));
				}
				ImGui::SetItemTooltip("Click to move and rotate the tag with the gizmo in the scene");
				if (open)
				{
					ImGui::InputText("Name", &tag.name);
					undoable("Rename tag");
					undoable(boneCombo("Bone", skeletal->joints, tag.parentBone, false), "Tag bone");
					ImGui::DragFloat3("Location", glm::value_ptr(tag.location), 0.1f);
					undoable("Move tag");
					undoable(editRotation("Rotation", tag.rotation), "Rotate tag");
					ui::attachButton(-1, tag.name);
					ImGui::SameLine();
					if (undoable(ImGui::Button(ICON_FA_TRASH " Remove tag"), "Remove tag"))
					{
						skeletal->tags.erase(skeletal->tags.begin() + long(i));
						ImGui::TreePop();
						ImGui::PopID();
						break;
					}
					ImGui::TreePop();
				}
				ImGui::PopID();
			}
		}
		else if (auto *morph = dynamic_cast<morph::MorphModel *>(state.model.get()))
		{
			ImGui::Text("Tags: %zu", morph->tags.size());
			for (size_t i = 0; i < morph->tags.size(); i++)
			{
				auto &tag = morph->tags[i];
				ImGui::PushID(int(i));
				const bool tagSelected = state.view.editTarget == EditTarget::Tag && state.view.selectedTag == int(i);
				if (tagSelected)
				{
					ImGui::PushStyleColor(ImGuiCol_Button, ImGui::GetStyleColorVec4(ImGuiCol_ButtonActive));
				}
				if (ImGui::SmallButton(ICON_FA_ARROWS "##gizmo"))
				{
					selectTag(int(i));
				}
				if (tagSelected)
				{
					ImGui::PopStyleColor();
				}
				ImGui::SetItemTooltip("Move and rotate the tag with the gizmo in the scene");
				ImGui::SameLine();
				ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x * 0.4f);
				ImGui::InputText("##name", &tag.name);
				undoable("Rename tag");
				ImGui::SameLine();
				ui::attachButton(-1, tag.name);
				ImGui::SameLine();
				if (undoable(ImGui::SmallButton(ICON_FA_TRASH " Remove"), "Remove tag"))
				{
					morph->tags.erase(morph->tags.begin() + long(i));
					ImGui::PopID();
					break;
				}
				ImGui::PopID();
			}
		}
	}

	void ModelPropertyPanel::drawBonesMenu()
	{
		auto &state = singleton<State>();
		auto *model = dynamic_cast<SkeletalModel *>(state.model.get());

		ImGui::Text("Bones: %zu", model->joints.size());
		ImGui::SameLine();
		ImGui::TextDisabled("(?)");
		ImGui::SetItemTooltip("Click a bone, or its joint in the scene, to pose it with the gizmo in the shown frame\n"
							  "(R rotates, G moves; the toolbar picks the frames the change goes to). Ctrl+Z undoes.");
		undoable(boneCombo("Torso parent", model->joints, model->torsoParent, true), "Torso parent");
		ImGui::SameLine();
		ImGui::TextDisabled("(?)");
		ImGui::SetItemTooltip("MDX / MDS: a bone with a torso weight takes that much of its rotation from the torso\n"
							  "animation (the upper body's own animation), turned around the torso parent.\n"
							  "The torso parent itself has no weight. MDM keeps neither");
		for (const auto &problem : model::et::checkTorso(*model))
		{
			ImGui::TextColored(ImVec4(1.0f, 0.6f, 0.3f, 1.0f), ICON_FA_EXCLAMATION_TRIANGLE " %s", problem.c_str());
		}

		if (undoable(ImGui::Button(ICON_FA_CHECK " Bake tags"), "Bake tags"))
		{
			int count = bakeTags(*model);
			spdlog::get(MT_LOGGER)->info("Baked {} bones into tags", count);
		}
		if (ImGui::IsItemHovered())
		{
			ImGui::SetTooltip("Turn the bones used as tags into tags on their parent bones");
		}

		ImGui::InputText("Filter", &boneFilter);
		ImGui::SetItemTooltip("Part of a bone name, or a pattern with * and ? (like mp40_*); the case is ignored");
		// A filter with * or ? is a whole name pattern, else a part of the name
		const bool pattern = boneFilter.find_first_of("*?") != std::string::npos;
		auto listed = [&](const std::string &name) {
			return boneFilter.empty() || model::et::matchesBoneName(name, pattern ? boneFilter : "*" + boneFilter + "*");
		};
		if (!boneFilter.empty())
		{
			ImGui::SetNextItemWidth(ImGui::GetFontSize() * 8.0f);
			ImGui::SliderFloat("##filterWeight", &filterTorsoWeight, 0.0f, 1.0f, "torso weight %.2f");
			ImGui::SameLine();
			if (undoable(ImGui::Button("Set for the listed bones"), "Torso weight"))
			{
				size_t count = 0;
				for (auto &joint : model->joints)
				{
					if (listed(joint.name))
					{
						joint.torsoWeight = filterTorsoWeight;
						count++;
					}
				}
				spdlog::get(MT_LOGGER)->info("Torso weight {} for {} bones", filterTorsoWeight, count);
			}
		}

		for (size_t i = 0; i < model->joints.size(); i++)
		{
			auto &joint = model->joints[i];
			if (!listed(joint.name))
			{
				continue;
			}

			ImGui::PushID(int(i));
			const bool boneSelected = state.view.editTarget == EditTarget::Bone && state.view.selectedBone == int(i);
			// The torso settings show in the list, so a rig can be checked at a glance
			std::string torso;
			if (int(i) == model->torsoParent)
			{
				torso = "  [torso parent]";
			}
			else if (joint.torsoWeight > 0.0f)
			{
				char weight[32];
				std::snprintf(weight, sizeof(weight), "  [torso %.2f]", double(joint.torsoWeight));
				torso = weight;
			}
			const bool open = ImGui::TreeNodeEx("bone", ImGuiTreeNodeFlags_OpenOnArrow | (boneSelected ? ImGuiTreeNodeFlags_Selected : 0),
												"%zu: %s%s%s", i, joint.name.c_str(), joint.asTag ? " (tag)" : "", torso.c_str());
			if (ImGui::IsItemClicked() && !ImGui::IsItemToggledOpen())
			{
				state.selectBone(boneSelected ? -1 : int(i));
			}
			if (open)
			{
				ImGui::InputText("Name", &joint.name);
				undoable("Rename bone");
				ImGui::Text("Parent: %s", joint.parentId >= 0 ? model->joints[joint.parentId].name.c_str() : "(none)");
				if (joint.parentId >= 0)
				{
					// What MDX / MDS store: the distance in the first frame (or the bind pose)
					const auto &parent = model->joints[size_t(joint.parentId)];
					const glm::vec3 a = joint.frames.empty() ? joint.location : joint.frames[0].location;
					const glm::vec3 b = parent.frames.empty() ? parent.location : parent.frames[0].location;
					ImGui::SameLine();
					ImGui::TextDisabled("distance %.3f", double(glm::distance(a, b)));
					ImGui::SetItemTooltip("MDX / MDS store this distance once; each frame keeps only the direction from the parent");
				}

				if (joint.asTag || canBeTag(*model, int(i)))
				{
					ImGui::Checkbox("Use as tag", &joint.asTag);
					undoable("Use bone as tag");
				}
				else
				{
					ImGui::TextDisabled("Can not be a tag (has children, weights, tags or hitboxes)");
				}

				ImGui::SliderFloat("Torso weight", &joint.torsoWeight, 0.0f, 1.0f);
				undoable("Torso weight");
				ui::attachButton(-1, joint.name);
				ImGui::TreePop();
			}
			ImGui::PopID();
		}
	}

	void ModelPropertyPanel::drawSequencesMenu()
	{
		auto &state = singleton<State>();
		Model &model = *state.model;

		ImGui::Text("Sequences: %zu", model.animations.size());
		ImGui::SameLine();
		if (undoable(ImGui::SmallButton(ICON_FA_PLUS " Add"), "Add sequence"))
		{
			Animation animation;
			animation.name = "new_animation";
			animation.startFrame = std::max(model.currentFrame, 0);
			animation.numFrames = 1;
			animation.fps = 20;
			model.animations.push_back(animation);
		}

		ImGui::InputText("Filter", &sequenceFilter);

		for (size_t i = 0; i < model.animations.size(); i++)
		{
			auto &animation = model.animations[i];
			if (!sequenceFilter.empty() && animation.name.find(sequenceFilter) == std::string::npos)
			{
				continue;
			}

			ImGui::PushID(int(i));
			if (ImGui::SmallButton(ICON_FA_PLAY " Play"))
			{
				state.playback.setAnimation(animation);
				model.currentFrame = state.playback.frame();
				state.playback.play();
			}
			ImGui::SameLine();

			if (ImGui::TreeNode("sequence", "%s  %d-%d", animation.name.c_str(), animation.startFrame, animation.lastFrame()))
			{
				ImGui::InputText("Name", &animation.name);
				undoable("Rename sequence");
				ImGui::InputInt("First frame", &animation.startFrame);
				undoable("Sequence frames");
				ImGui::InputInt("Frames", &animation.numFrames);
				undoable("Sequence frames");
				ImGui::InputInt("FPS", &animation.fps);
				undoable("Sequence FPS");
				ImGui::Checkbox("Looping", &animation.loop);
				undoable("Sequence looping");
				ImGui::SameLine();
				ImGui::Checkbox("Reversed", &animation.reversed);
				undoable("Sequence reversed");
				ImGui::InputInt("Move speed", &animation.moveSpeed);
				undoable("Move speed");
				ImGui::InputInt("Transition (ms)", &animation.transition);
				undoable("Transition");

				animation.startFrame = std::clamp(animation.startFrame, 0, std::max(model.numFrames() - 1, 0));
				animation.numFrames = std::max(animation.numFrames, 1);
				animation.fps = std::max(animation.fps, 1);

				if (undoable(ImGui::Button(ICON_FA_TRASH " Delete"), "Delete sequence"))
				{
					model.animations.erase(model.animations.begin() + long(i));
					ImGui::TreePop();
					ImGui::PopID();
					break;
				}
				ImGui::TreePop();
			}
			ImGui::PopID();
		}
	}
}
