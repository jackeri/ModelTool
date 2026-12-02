#include "timeline_panel.h"
#include "state.h"
#include "frame_edit.h"
#include "ik.h"
#include "skeletal_tools.h"
#include "icons_font_awesome.h"
#include "imgui_internal.h"

#include <functional>

namespace mt {

	using model::skeletal::SkeletalModel;

	namespace {
		/*! Frames lo..hi of a sequence, whichever way it plays */
		std::pair<int, int> span(const model::Animation &animation)
		{
			return {std::min(animation.startFrame, animation.lastFrame()), std::max(animation.startFrame, animation.lastFrame())};
		}

		/*! The selected frames, else the shown frame */
		std::pair<int, int> targetFrames(const State &state)
		{
			if (state.view.selectionFirst >= 0)
			{
				return {state.view.selectionFirst, state.view.selectionLast};
			}
			return {state.model->currentFrame, state.model->currentFrame};
		}

		ImU32 sequenceColor(size_t index, float alpha)
		{
			const float hue = std::fmod(float(index) * 0.618034f, 1.0f);
			float r = 0, g = 0, b = 0;
			ImGui::ColorConvertHSVtoRGB(hue, 0.45f, 0.75f, r, g, b);
			return ImGui::ColorConvertFloat4ToU32({r, g, b, alpha});
		}
	}

	void TimelinePanel::render()
	{
		// Docked with the log under the scene the first time (also with a saved layout from before the timeline)
		if (ImGuiWindow *log = ImGui::FindWindowByName("Log"); log && log->DockId != 0)
		{
			ImGui::SetNextWindowDockID(log->DockId, ImGuiCond_FirstUseEver);
		}
		if (!ImGui::Begin("Timeline"))
		{
			ImGui::End();
			return;
		}

		auto &state = singleton<State>();
		auto *skeletal = dynamic_cast<SkeletalModel *>(state.model.get());
		if (!skeletal || !skeletal->hasFrames())
		{
			ImGui::TextDisabled("The timeline edits the frames of skeletal models (MDX, MD5, glTF, FBX, ...)");
			ImGui::End();
			return;
		}

		drawToolbar();
		drawTrack();
		ImGui::End();
	}

	void TimelinePanel::change(const char *label, const std::function<void()> &operation, const model::skeletal::FrameRange *posed)
	{
		auto &state = singleton<State>();
		state.edited(label);
		try
		{
			operation();
			// New poses: the frame bounds follow
			auto *skeletal = dynamic_cast<SkeletalModel *>(state.model.get());
			if (posed && skeletal && skeletal->bounds.size() == size_t(skeletal->numFrames()))
			{
				model::skeletal::calculateBounds(*skeletal, 1.0f, std::max(posed->first - posed->easeIn, 0),
												 std::min(posed->last + posed->easeOut + 1, skeletal->numFrames()));
			}
		}
		catch (const std::exception &ex)
		{
			spdlog::get(MT_LOGGER)->error("{} failed: {}", label, ex.what());
		}
		state.framesChanged();
	}

	void TimelinePanel::drawToolbar()
	{
		auto &state = singleton<State>();
		auto &view = state.view;
		auto &model = dynamic_cast<SkeletalModel &>(*state.model);
		auto &playback = state.playback;
		const int lastFrame = model.numFrames() - 1;
		const bool bindPose = model.currentFrame < 0;
		const int shown = std::max(model.currentFrame, 0);

		auto button = [](const char *text, const char *tooltip, bool enabled = true) {
			ImGui::BeginDisabled(!enabled);
			const bool clicked = ImGui::Button(text);
			ImGui::EndDisabled();
			ImGui::SetItemTooltip("%s", tooltip);
			ImGui::SameLine();
			return clicked;
		};

		// Playback
		const int playedFirst = std::min(playback.first(), playback.last());
		const int playedLast = std::max(playback.first(), playback.last());
		if (button(ICON_FA_FAST_BACKWARD, "First frame of the played range"))
		{
			state.showFrame(playedFirst);
		}
		if (button(ICON_FA_STEP_BACKWARD, "Previous frame"))
		{
			state.showFrame(shown - 1);
		}
		if (button(playback.isPlaying() ? ICON_FA_PAUSE : ICON_FA_PLAY, "Play / pause (Space)"))
		{
			if (playback.isPlaying())
			{
				playback.pause();
			}
			else
			{
				model.currentFrame = shown;
				playback.seek(shown);
				playback.play();
			}
		}
		if (button(ICON_FA_STEP_FORWARD, "Next frame"))
		{
			state.showFrame(shown + 1);
		}
		if (button(ICON_FA_FAST_FORWARD, "Last frame of the played range"))
		{
			state.showFrame(playedLast);
		}

		int frame = shown;
		ImGui::SetNextItemWidth(ImGui::GetFontSize() * 6.0f);
		if (ImGui::InputInt("##frame", &frame, 0, 0))
		{
			state.showFrame(frame);
		}
		ImGui::SetItemTooltip("Shown frame (%d frames)", model.numFrames());
		ImGui::SameLine();

		// Selection
		if (view.selectionFirst >= 0)
		{
			ImGui::Text("Selected %d-%d", view.selectionFirst, view.selectionLast);
			ImGui::SameLine();
			if (ImGui::SmallButton(ICON_FA_TIMES "##clear"))
			{
				view.selectionFirst = view.selectionLast = -1;
			}
			ImGui::SetItemTooltip("Clear the selection");
		}
		else
		{
			ImGui::TextDisabled("No selection (Shift+drag)");
		}
		ImGui::SameLine();
		ImGui::TextDisabled("|");
		ImGui::SameLine();

		// Frame operations on the selection, else on the shown frame
		const auto [first, last] = targetFrames(state);
		const bool canEdit = !bindPose && !playback.isPlaying();
		const std::string what = view.selectionFirst >= 0 ? "the selected frames" : "the shown frame";
		if (button(ICON_FA_PLUS, "Insert a copy of the shown frame after it", canEdit))
		{
			change("Insert frame", [&] {
				model::skeletal::insertFrames(model, shown + 1, 1, shown);
				model.currentFrame = shown + 1;
			});
		}
		if (button(ICON_FA_CLONE, ("Duplicate " + what + " (the copies come right after)").c_str(), canEdit))
		{
			change("Duplicate frames", [&, first = first, last = last] {
				model::skeletal::duplicateFrames(model, first, last);
				view.selectionFirst = last + 1;
				view.selectionLast = last + 1 + (last - first);
				model.currentFrame = last + 1;
			});
		}
		if (button(ICON_FA_TRASH, ("Delete " + what).c_str(), canEdit && last - first + 1 < model.numFrames()))
		{
			change("Delete frames", [&, first = first, last = last] {
				model::skeletal::deleteFrames(model, first, last);
				view.selectionFirst = view.selectionLast = -1;
				model.currentFrame = std::min(first, model.numFrames() - 1);
			});
		}
		if (button(ICON_FA_EXCHANGE, "Reverse the selected frames", canEdit && view.selectionFirst >= 0 && last > first))
		{
			change("Reverse frames", [&, first = first, last = last] { model::skeletal::reverseFrames(model, first, last); });
		}
		ImGui::TextDisabled("|");
		ImGui::SameLine();

		// Pose operations, eased like the gizmo
		const model::skeletal::FrameRange range{first, last, view.poseEase, view.poseEase};
		if (button(ICON_FA_FILES_O " Copy pose", "Copy the pose of the shown frame", !bindPose))
		{
			state.copiedPose = model::skeletal::framePose(model, shown);
		}
		const bool canPaste = canEdit && state.copiedPose && state.copiedPose->size() == model.joints.size();
		if (button(ICON_FA_CLIPBOARD " Paste", ("Paste the copied pose into " + what + ", blended over the ease frames").c_str(), canPaste))
		{
			change("Paste pose", [&] { model::skeletal::pastePose(model, *state.copiedPose, range); }, &range);
		}
		if (button(ICON_FA_ARROWS_H " Mirror", ("Mirror the pose of " + what + " left to right").c_str(), canEdit))
		{
			change("Mirror pose", [&] { model::skeletal::mirrorPose(model, range); }, &range);
		}
		const bool boneSelected
			= view.editTarget == EditTarget::Bone && view.selectedBone >= 0 && view.selectedBone < int(model.joints.size());
		const std::string pinTip = boneSelected
									   ? "Pin " + model.joints[size_t(view.selectedBone)].name + " where it is in the shown frame over "
											 + what + ": the bones above it bend (IK chain " + std::to_string(view.ikLength)
											 + ", set in the gizmo toolbar), for feet that slide"
									   : std::string("Select a bone (a foot or a hand) to pin it");
		if (button(ICON_FA_THUMB_TACK " Pin", pinTip.c_str(), canEdit && boneSelected))
		{
			change("Pin bone", [&] { model::skeletal::pinBone(model, view.selectedBone, view.ikLength, shown, range); }, &range);
		}
		ImGui::SetNextItemWidth(ImGui::GetFontSize() * 6.0f);
		ImGui::SliderInt("Ease", &view.poseEase, 0, 30);
		ImGui::SetItemTooltip("Frames before and after that blend paste, mirror and bone posing in and out");
		ImGui::SameLine();
		ImGui::SetNextItemWidth(ImGui::GetFontSize() * 6.0f);
		ImGui::SliderFloat(ICON_FA_SEARCH_PLUS, &frameWidth, 1.0f, 40.0f, "%.0f px", ImGuiSliderFlags_Logarithmic);
		ImGui::SetItemTooltip("Zoom: pixels per frame (Ctrl+wheel over the timeline)");
		(void)lastFrame;
	}

	void TimelinePanel::drawTrack()
	{
		auto &state = singleton<State>();
		auto &view = state.view;
		auto &model = *state.model;
		auto &playback = state.playback;
		const int frames = model.numFrames();

		// Sequences in lanes, so overlapping ones are not drawn over each other
		std::vector<int> lane(model.animations.size(), 0);
		std::vector<int> laneEnd;
		std::vector<size_t> order(model.animations.size());
		for (size_t i = 0; i < order.size(); i++)
		{
			order[i] = i;
		}
		std::sort(order.begin(), order.end(),
				  [&](size_t a, size_t b) { return span(model.animations[a]).first < span(model.animations[b]).first; });
		for (size_t i : order)
		{
			const auto [lo, hi] = span(model.animations[i]);
			size_t at = 0;
			while (at < laneEnd.size() && laneEnd[at] >= lo)
			{
				at++;
			}
			if (at == laneEnd.size())
			{
				laneEnd.push_back(hi);
			}
			laneEnd[at] = hi;
			lane[i] = int(at);
		}

		const float line = ImGui::GetTextLineHeight();
		const float rulerHeight = line * 1.6f;
		const float laneHeight = line * 1.3f;
		const float height = rulerHeight + std::max(float(laneEnd.size()), 1.0f) * laneHeight + 4.0f;

		ImGui::BeginChild("track", ImVec2(0, 0), ImGuiChildFlags_None, ImGuiWindowFlags_HorizontalScrollbar);
		const float margin = 8.0f;
		const ImVec2 origin = ImGui::GetCursorScreenPos();
		const float width = float(frames) * frameWidth + 2.0f * margin;
		ImGui::InvisibleButton("ruler", ImVec2(width, height));
		const bool hovered = ImGui::IsItemHovered();
		const bool active = ImGui::IsItemActive();

		auto frameAt = [&](float x) { return std::clamp(int(std::floor((x - origin.x - margin) / frameWidth)), 0, frames - 1); };
		auto frameX = [&](int frame) { return origin.x + margin + float(frame) * frameWidth; };
		const float mouseX = ImGui::GetMousePos().x;
		const float mouseY = ImGui::GetMousePos().y;

		// The sequence under the mouse
		int hoveredSequence = -1;
		if (hovered && mouseY > origin.y + rulerHeight)
		{
			const int mouseLane = int((mouseY - origin.y - rulerHeight) / laneHeight);
			const int mouseFrame = frameAt(mouseX);
			for (size_t i = 0; i < model.animations.size(); i++)
			{
				const auto [lo, hi] = span(model.animations[i]);
				if (lane[i] == mouseLane && mouseFrame >= lo && mouseFrame <= hi)
				{
					hoveredSequence = int(i);
				}
			}
		}

		// Mouse: click / drag shows frames, Shift+drag selects, a click on a sequence selects and plays its frames
		if (ImGui::IsItemClicked(ImGuiMouseButton_Left))
		{
			const int clicked = frameAt(mouseX);
			if (ImGui::GetIO().KeyShift)
			{
				dragAnchor = clicked;
				view.selectionFirst = view.selectionLast = clicked;
			}
			else if (hoveredSequence >= 0)
			{
				const auto &animation = model.animations[size_t(hoveredSequence)];
				const auto [lo, hi] = span(animation);
				view.selectionFirst = lo;
				view.selectionLast = hi;
				playback.setAnimation(animation);
				playback.pause();
				model.currentFrame = playback.frame();
			}
			else
			{
				scrubbing = true;
			}
		}
		if (active && dragAnchor >= 0)
		{
			const int at = frameAt(mouseX);
			view.selectionFirst = std::min(dragAnchor, at);
			view.selectionLast = std::max(dragAnchor, at);
		}
		else if (active && scrubbing)
		{
			state.showFrame(frameAt(mouseX));
		}
		if (!active)
		{
			dragAnchor = -1;
			scrubbing = false;
		}
		if (hovered && ImGui::GetIO().KeyCtrl && ImGui::GetIO().MouseWheel != 0.0f)
		{
			frameWidth = std::clamp(frameWidth * (ImGui::GetIO().MouseWheel > 0 ? 1.25f : 0.8f), 1.0f, 40.0f);
		}
		if (hoveredSequence >= 0 && !active)
		{
			const auto &animation = model.animations[size_t(hoveredSequence)];
			const auto [lo, hi] = span(animation);
			ImGui::SetTooltip("%s\nframes %d-%d (%d)%s, %d fps%s\nclick: select and play its frames", animation.name.c_str(), lo, hi,
							  animation.numFrames, animation.reversed ? ", backwards" : "", animation.fps,
							  animation.loop ? ", looping" : "");
		}

		// Drawing
		ImDrawList *draw = ImGui::GetWindowDrawList();
		const ImU32 text = ImGui::GetColorU32(ImGuiCol_Text);
		const ImU32 dim = ImGui::GetColorU32(ImGuiCol_TextDisabled);
		draw->AddRectFilled(origin, {origin.x + width, origin.y + rulerHeight}, ImGui::GetColorU32(ImGuiCol_FrameBg));

		// The played range
		const int playedFirst = std::min(playback.first(), playback.last());
		const int playedLast = std::max(playback.first(), playback.last());
		draw->AddRectFilled({frameX(playedFirst), origin.y + rulerHeight - 3.0f}, {frameX(playedLast + 1), origin.y + rulerHeight},
							ImGui::GetColorU32(ImGuiCol_PlotHistogram));

		// Ticks with labels at least 50 pixels apart
		int step = 1;
		for (int candidate : {1, 2, 5, 10, 20, 50, 100, 200, 500, 1000, 2000, 5000})
		{
			step = candidate;
			if (float(candidate) * frameWidth >= 50.0f)
			{
				break;
			}
		}
		const int minor = std::max(step / 5, 1);
		// The visible part, in screen space like origin (which moves with the scrolling)
		const float left = ImGui::GetWindowPos().x;
		const float right = left + ImGui::GetWindowWidth();
		for (int tick = std::max(frameAt(left) / minor * minor, 0); tick < frames && frameX(tick) <= right; tick += minor)
		{
			const float x = frameX(tick);
			const bool major = tick % step == 0;
			draw->AddLine({x, origin.y + rulerHeight - (major ? line * 0.6f : line * 0.3f)}, {x, origin.y + rulerHeight},
						  major ? text : dim);
			if (major)
			{
				draw->AddText({x + 2.0f, origin.y + 1.0f}, dim, std::to_string(tick).c_str());
			}
		}

		// Sequences
		for (size_t i = 0; i < model.animations.size(); i++)
		{
			const auto &animation = model.animations[i];
			const auto [lo, hi] = span(animation);
			const ImVec2 a{frameX(lo), origin.y + rulerHeight + 2.0f + float(lane[i]) * laneHeight};
			const ImVec2 b{frameX(hi + 1) - 1.0f, a.y + laneHeight - 2.0f};
			if (b.x < left || a.x > right)
			{
				continue;
			}
			const bool played = lo == playedFirst && hi == playedLast;
			draw->AddRectFilled(a, b, sequenceColor(i, int(i) == hoveredSequence ? 0.95f : 0.7f), 3.0f);
			if (played)
			{
				draw->AddRect(a, b, text, 3.0f, 0, 1.5f);
			}
			draw->PushClipRect(a, b, true);
			const std::string label = animation.name + (animation.reversed ? " " ICON_FA_BACKWARD : "");
			draw->AddText({a.x + 3.0f, a.y + (laneHeight - 2.0f - line) * 0.5f}, IM_COL32(20, 20, 20, 255), label.c_str());
			draw->PopClipRect();
		}

		// Selection and shown frame
		if (view.selectionFirst >= 0)
		{
			draw->AddRectFilled({frameX(view.selectionFirst), origin.y}, {frameX(view.selectionLast + 1), origin.y + height},
								ImGui::GetColorU32(ImGuiCol_TextSelectedBg));
		}
		if (model.currentFrame >= 0)
		{
			const float x = frameX(model.currentFrame) + frameWidth * 0.5f;
			const ImU32 cursor = IM_COL32(255, 90, 60, 255);
			draw->AddLine({x, origin.y}, {x, origin.y + height}, cursor, 2.0f);
			const std::string number = std::to_string(model.currentFrame);
			const ImVec2 size = ImGui::CalcTextSize(number.c_str());
			draw->AddRectFilled({x - size.x * 0.5f - 3.0f, origin.y}, {x + size.x * 0.5f + 3.0f, origin.y + line + 2.0f}, cursor, 3.0f);
			draw->AddText({x - size.x * 0.5f, origin.y + 1.0f}, IM_COL32(255, 255, 255, 255), number.c_str());

			// Keep the shown frame in view when it changes (playing, another sequence, a frame number)
			if (model.currentFrame != followFrame && !scrubbing)
			{
				followFrame = model.currentFrame;
				const float local = x - ImGui::GetWindowPos().x;
				if (local < 0.0f || local > ImGui::GetWindowWidth())
				{
					ImGui::SetScrollX(std::max(ImGui::GetScrollX() + local - ImGui::GetWindowWidth() * 0.1f, 0.0f));
				}
			}
		}
		ImGui::EndChild();
	}
}
