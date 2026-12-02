#include "model_history.h"
#include "morph_model.h"
#include "skeletal_model.h"

namespace mt::model {

	std::unique_ptr<Model> copyModel(const Model &model)
	{
		if (const auto *skeletal = dynamic_cast<const skeletal::SkeletalModel *>(&model))
		{
			return std::make_unique<skeletal::SkeletalModel>(*skeletal);
		}
		if (const auto *morph = dynamic_cast<const morph::MorphModel *>(&model))
		{
			return std::make_unique<morph::MorphModel>(*morph);
		}
		throw mt_ex("Unknown model kind, it can not be copied");
	}

	void History::restore(Model &model, const Model &state)
	{
		const int frame = model.currentFrame;
		if (auto *skeletal = dynamic_cast<skeletal::SkeletalModel *>(&model))
		{
			*skeletal = dynamic_cast<const skeletal::SkeletalModel &>(state);
		}
		else if (auto *morph = dynamic_cast<morph::MorphModel *>(&model))
		{
			*morph = dynamic_cast<const morph::MorphModel &>(state);
		}
		else
		{
			throw mt_ex("Unknown model kind, it can not be restored");
		}
		model.currentFrame = frame == FRAME_BIND_POSE ? frame : std::clamp(frame, 0, std::max(model.numFrames() - 1, 0));
	}

	void History::begin(const Model &model)
	{
		if (!pending)
		{
			pending = copyModel(model);
			pendingLabel.clear();
		}
	}

	void History::changed(const std::string &label)
	{
		if (pending && pendingLabel.empty())
		{
			pendingLabel = label.empty() ? std::string("Edit") : label;
		}
	}

	bool History::end()
	{
		if (!pending)
		{
			return false;
		}
		const bool step = !pendingLabel.empty();
		if (step)
		{
			undoSteps.push_back({std::move(pending), pendingLabel});
			while (undoSteps.size() > limit)
			{
				undoSteps.pop_front();
			}
			redoSteps.clear();
		}
		pending.reset();
		pendingLabel.clear();
		return step;
	}

	void History::record(const Model &model, const std::string &label)
	{
		begin(model);
		changed(label);
	}

	bool History::undo(Model &model)
	{
		// An interaction going on would else become a step after the undo
		end();
		if (undoSteps.empty())
		{
			return false;
		}
		Step step = std::move(undoSteps.back());
		undoSteps.pop_back();
		redoSteps.push_back({copyModel(model), step.label});
		restore(model, *step.model);
		return true;
	}

	bool History::redo(Model &model)
	{
		pending.reset();
		pendingLabel.clear();
		if (redoSteps.empty())
		{
			return false;
		}
		Step step = std::move(redoSteps.back());
		redoSteps.pop_back();
		undoSteps.push_back({copyModel(model), step.label});
		restore(model, *step.model);
		return true;
	}

	void History::clear()
	{
		undoSteps.clear();
		redoSteps.clear();
		pending.reset();
		pendingLabel.clear();
	}
}
