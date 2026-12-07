#pragma once

#include "mt.h"
#include "pose_edit.h"
#include "keyframes.h"

#include <functional>

namespace mt {

	/**
	 * Timeline of a skeletal model under the scene: a frame ruler with the sequences, the shown frame and the selected
	 * frames, the playback buttons, and the frame and pose operations (insert, duplicate, delete, reverse, copy / paste
	 * pose, mirror pose). Click or drag on the ruler to show a frame, Shift+drag to select frames, click a sequence to
	 * select and play its frames
	 */
	class TimelinePanel {
	  public:
		/**
		 * Draw the panel
		 */
		void render();

	  private:
		/**
		 * The toolbar: playback, frame number, selection, frame and pose operations
		 */
		void drawToolbar();

		/**
		 * A model with bones and no frames: start an animation
		 */
		void drawStart();

		/**
		 * The ruler with the sequences, the selection and the shown frame
		 */
		void drawTrack();

		/**
		 * Run a frame or pose change of the main model as one undo step
		 * @param label what changes
		 * @param operation the change
		 * @param posed frames whose pose changed (their bounds are calculated again), nullptr for none
		 */
		static void change(const char *label, const std::function<void()> &operation, const model::skeletal::FrameRange *posed = nullptr);

		float frameWidth = 8.0f;							///< pixels per frame
		int insertCount = 1;								///< frames the insert button adds
		model::skeletal::KeyOptions keyOptions{1.0f, 0.1f}; ///< tolerance of Find keys
		int dragAnchor = -1;								///< frame a Shift+drag selection started at
		bool scrubbing = false;								///< the shown frame follows the mouse
		int followFrame = -1;								///< frame the view last scrolled to
	};
}
