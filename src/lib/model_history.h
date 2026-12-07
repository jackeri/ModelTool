#pragma once

#include "library.h"
#include "model.h"

#include <deque>
#include <memory>

namespace mt::model {

	/**
	 * A copy of a model of any kind (skeletal or morph)
	 * @param model model to copy
	 * @return the copy
	 * @throws mt::mt_exception for an unknown model kind
	 */
	std::unique_ptr<Model> copyModel(const Model &model);

	/**
	 * Undo and redo of model changes with whole model copies. An interaction (a click, a drag, a text edit) starts with
	 * begin(), which copies the model; the edits it makes call changed(); end() keeps the copy as one undo step if
	 * something changed, else drops it. record() is begin() and changed() at once, for a change made right away.
	 * undo() and redo() change the model in place (the same object, so pointers to it stay valid) and keep its
	 * current frame.
	 */
	class History {
	  public:
		/**
		 * @param limit most undo steps kept, the oldest go first
		 */
		explicit History(size_t limit = 64) : limit(limit) {}

		/**
		 * Copy the model as the state before an interaction (nothing if an interaction is already going on)
		 * @param model model before the change
		 */
		void begin(const Model &model);

		/**
		 * The model was changed by the interaction going on
		 * @param label what changed, shown as "Undo <label>"
		 */
		void changed(const std::string &label);

		/**
		 * End the interaction: an undo step if it changed the model
		 * @return true if a step was added
		 */
		bool end();

		/**
		 * The model is about to change right away: begin, changed and keep the step at the next end()
		 * @param model model before the change
		 * @param label what changes
		 */
		void record(const Model &model, const std::string &label);

		/**
		 * @return true while an interaction keeps a copy
		 */
		[[nodiscard]] bool active() const
		{
			return pending != nullptr;
		}

		/**
		 * Undo the last step (an interaction going on is dropped first)
		 * @param model model to change back, must be the model the steps were made on
		 * @return false if there is nothing to undo
		 */
		bool undo(Model &model);

		/**
		 * Redo the last undone step
		 * @param model model to change
		 * @return false if there is nothing to redo
		 */
		bool redo(Model &model);

		/**
		 * Forget every step (another model was loaded)
		 */
		void clear();

		[[nodiscard]] bool canUndo() const
		{
			return !undoSteps.empty();
		}

		[[nodiscard]] bool canRedo() const
		{
			return !redoSteps.empty();
		}

		/*! @return label of the step undo() takes back, empty if none */
		[[nodiscard]] std::string undoLabel() const
		{
			return undoSteps.empty() ? "" : undoSteps.back().label;
		}

		/*! @return label of the step redo() makes again, empty if none */
		[[nodiscard]] std::string redoLabel() const
		{
			return redoSteps.empty() ? "" : redoSteps.back().label;
		}

	  private:
		struct Step {
			std::unique_ptr<Model> model; ///< the model before (undo) or after (redo) the step
			std::string label;
		};

		/*! Put a step's model into the model, keeping the current frame */
		static void restore(Model &model, const Model &state);

		size_t limit;
		std::deque<Step> undoSteps{};
		std::deque<Step> redoSteps{};
		std::unique_ptr<Model> pending{}; ///< copy taken by begin()
		std::string pendingLabel{};		  ///< label given to changed(), empty: nothing changed
	};
}
