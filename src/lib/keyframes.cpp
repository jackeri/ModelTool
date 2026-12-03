#include "keyframes.h"
#include "skeletal_tools.h"

namespace mt::model::skeletal {

	namespace {
		/*! A bone's local value as 7 numbers: location and rotation (w, x, y, z) */
		using Value = std::array<float, 7>;

		Value value(const Point &point)
		{
			return {point.location.x, point.location.y, point.location.z, point.rotation.w,
					point.rotation.x, point.rotation.y, point.rotation.z};
		}

		Point point(const Value &v)
		{
			Point out;
			out.location = {v[0], v[1], v[2]};
			out.rotation = glm::normalize(glm::quat{v[3], v[4], v[5], v[6]});
			return out;
		}

		/**
		 * A bone's curve through its keys in one part of the frames: Catmull-Rom tangents, cubic Hermite between keys.
		 * The key rotations are put in one hemisphere one after the other, so the curve takes the short way
		 */
		class Curve {
		  public:
			Curve(const std::vector<int> &frames, std::vector<Value> values) : times(frames), values(std::move(values))
			{
				for (size_t i = 1; i < this->values.size(); i++)
				{
					float dot = 0.0f;
					for (int c = 3; c < 7; c++)
					{
						dot += this->values[i][size_t(c)] * this->values[i - 1][size_t(c)];
					}
					if (dot < 0.0f)
					{
						for (int c = 3; c < 7; c++)
						{
							this->values[i][size_t(c)] = -this->values[i][size_t(c)];
						}
					}
				}
			}

			/*! Value at a frame between the first and the last key */
			[[nodiscard]] Value at(int frame) const
			{
				const auto next = std::upper_bound(times.begin(), times.end(), frame);
				if (next == times.begin())
				{
					return values.front();
				}
				if (next == times.end())
				{
					return values.back();
				}
				const size_t i = size_t(next - times.begin()) - 1;
				const float h = float(times[i + 1] - times[i]);
				const float s = float(frame - times[i]) / h;
				const float s2 = s * s, s3 = s2 * s;
				const float h00 = 2 * s3 - 3 * s2 + 1, h10 = s3 - 2 * s2 + s, h01 = -2 * s3 + 3 * s2, h11 = s3 - s2;
				const Value m0 = tangent(i), m1 = tangent(i + 1);
				Value out{};
				for (size_t c = 0; c < 7; c++)
				{
					out[c] = h00 * values[i][c] + h10 * h * m0[c] + h01 * values[i + 1][c] + h11 * h * m1[c];
				}
				return out;
			}

		  private:
			[[nodiscard]] Value tangent(size_t i) const
			{
				const size_t a = i > 0 ? i - 1 : i;
				const size_t b = i + 1 < times.size() ? i + 1 : i;
				Value out{};
				if (a == b)
				{
					return out;
				}
				const float span = float(times[b] - times[a]);
				for (size_t c = 0; c < 7; c++)
				{
					out[c] = (values[b][c] - values[a][c]) / span;
				}
				return out;
			}

			std::vector<int> times;
			std::vector<Value> values;
		};

		/*! How far a value is off, relative to the tolerance (1 = at the limit) */
		float error(const Point &baked, const Point &fitted, const KeyOptions &options)
		{
			const float dot = std::min(std::abs(glm::dot(baked.rotation, fitted.rotation)), 1.0f);
			const float angle = glm::degrees(2.0f * std::acos(dot));
			const float distance = glm::distance(baked.location, fitted.location);
			return std::max(angle / std::max(options.angle, 1e-4f), distance / std::max(options.distance, 1e-6f));
		}

		/*! The part of the frames a frame is in */
		std::pair<int, int> segmentOf(const std::vector<std::pair<int, int>> &segments, int frame)
		{
			for (const auto &segment : segments)
			{
				if (frame >= segment.first && frame <= segment.second)
				{
					return segment;
				}
			}
			return {frame, frame};
		}

		/*! A bone's keys in a part of the frames */
		std::vector<int> keysIn(const Joint &joint, int first, int last)
		{
			std::vector<int> out;
			for (int key : joint.keys)
			{
				if (key >= first && key <= last)
				{
					out.push_back(key);
				}
			}
			return out;
		}

		void insertKey(Joint &joint, int frame)
		{
			const auto at = std::lower_bound(joint.keys.begin(), joint.keys.end(), frame);
			if (at == joint.keys.end() || *at != frame)
			{
				joint.keys.insert(at, frame);
			}
		}

		void checkBone(const SkeletalModel &model, int bone, int frame)
		{
			if (bone < 0 || bone >= int(model.joints.size()))
			{
				throw mt_ex("Invalid bone: " + std::to_string(bone));
			}
			if (frame < 0 || frame >= model.numFrames())
			{
				throw mt_ex("The model has no frame " + std::to_string(frame));
			}
		}
	}

	std::vector<std::pair<int, int>> keySegments(const SkeletalModel &model)
	{
		const int frames = model.numFrames();
		std::vector<int> cuts{0, frames};
		for (const auto &animation : model.animations)
		{
			const int lo = std::min(animation.startFrame, animation.lastFrame());
			const int hi = std::max(animation.startFrame, animation.lastFrame());
			cuts.push_back(std::clamp(lo, 0, frames));
			cuts.push_back(std::clamp(hi + 1, 0, frames));
		}
		std::sort(cuts.begin(), cuts.end());
		cuts.erase(std::unique(cuts.begin(), cuts.end()), cuts.end());
		std::vector<std::pair<int, int>> segments;
		for (size_t i = 0; i + 1 < cuts.size(); i++)
		{
			segments.emplace_back(cuts[i], cuts[i + 1] - 1);
		}
		return segments;
	}

	void createAnimation(SkeletalModel &model, int count, int fps, const std::string &name)
	{
		if (model.joints.empty())
		{
			throw mt_ex("The model has no bones to animate");
		}
		if (model.numFrames() > 0)
		{
			throw mt_ex("The model has frames already");
		}
		if (count < 1)
		{
			throw mt_ex("An animation needs at least one frame");
		}
		for (auto &joint : model.joints)
		{
			joint.frames.assign(size_t(count), static_cast<const Point &>(joint));
			joint.keys = count > 1 ? std::vector<int>{0, count - 1} : std::vector<int>{0};
		}
		Animation animation;
		animation.name = name.empty() ? std::string("animation") : name;
		animation.startFrame = 0;
		animation.numFrames = count;
		animation.fps = std::max(fps, 1);
		animation.loop = true;
		model.animations.push_back(animation);
		model.firstExportFrame = 0;
		model.lastExportFrame = -1;
		model.currentFrame = 0;
		calculateBounds(model);
	}

	size_t findKeys(SkeletalModel &model, const KeyOptions &options)
	{
		const int frames = model.numFrames();
		if (frames == 0)
		{
			return 0;
		}
		// Every frame in the parents' spaces, once
		std::vector<Pose> local;
		local.reserve(size_t(frames));
		for (int frame = 0; frame < frames; frame++)
		{
			local.push_back(localPose(model, framePose(model, frame)));
		}

		size_t total = 0;
		const auto segments = keySegments(model);
		for (size_t bone = 0; bone < model.joints.size(); bone++)
		{
			std::vector<int> keys;
			for (const auto &[first, last] : segments)
			{
				std::vector<int> segmentKeys{first};
				if (last > first)
				{
					segmentKeys.push_back(last);
				}
				// Add a key where the curve is the farthest off, until it is close enough everywhere
				for (;;)
				{
					std::vector<Value> values;
					for (int key : segmentKeys)
					{
						values.push_back(value(local[size_t(key)][bone]));
					}
					const Curve curve(segmentKeys, values);
					float worst = 1.0f;
					int worstFrame = -1;
					for (int frame = first; frame <= last; frame++)
					{
						const float off = error(local[size_t(frame)][bone], point(curve.at(frame)), options);
						if (off > worst)
						{
							worst = off;
							worstFrame = frame;
						}
					}
					if (worstFrame < 0 || std::binary_search(segmentKeys.begin(), segmentKeys.end(), worstFrame))
					{
						break;
					}
					segmentKeys.insert(std::lower_bound(segmentKeys.begin(), segmentKeys.end(), worstFrame), worstFrame);
				}
				keys.insert(keys.end(), segmentKeys.begin(), segmentKeys.end());
			}
			total += keys.size();
			model.joints[bone].keys = std::move(keys);
		}
		return total;
	}

	void clearKeys(SkeletalModel &model)
	{
		for (auto &joint : model.joints)
		{
			joint.keys.clear();
		}
	}

	bool hasKeys(const SkeletalModel &model)
	{
		return std::any_of(model.joints.begin(), model.joints.end(), [](const Joint &joint) { return !joint.keys.empty(); });
	}

	std::vector<int> keyFrames(const SkeletalModel &model, int bone)
	{
		if (bone >= 0 && bone < int(model.joints.size()))
		{
			return model.joints[size_t(bone)].keys;
		}
		std::vector<int> out;
		for (const auto &joint : model.joints)
		{
			out.insert(out.end(), joint.keys.begin(), joint.keys.end());
		}
		std::sort(out.begin(), out.end());
		out.erase(std::unique(out.begin(), out.end()), out.end());
		return out;
	}

	void addKey(SkeletalModel &model, int bone, int frame)
	{
		checkBone(model, bone, frame);
		auto &joint = model.joints[size_t(bone)];
		const auto [first, last] = segmentOf(keySegments(model), frame);
		if (keysIn(joint, first, last).empty())
		{
			insertKey(joint, first);
			insertKey(joint, last);
		}
		insertKey(joint, frame);
	}

	void removeKey(SkeletalModel &model, int bone, int frame)
	{
		checkBone(model, bone, frame);
		auto &keys = model.joints[size_t(bone)].keys;
		const auto at = std::lower_bound(keys.begin(), keys.end(), frame);
		if (at == keys.end() || *at != frame)
		{
			return;
		}
		keys.erase(at);
		interpolateAround(model, {bone}, frame);
	}

	void interpolateKeys(SkeletalModel &model, const std::vector<int> &bones, int first, int last)
	{
		first = std::max(first, 0);
		last = std::min(last, model.numFrames() - 1);
		if (last < first)
		{
			return;
		}
		std::vector<int> used = bones;
		if (used.empty())
		{
			for (int bone = 0; bone < int(model.joints.size()); bone++)
			{
				used.push_back(bone);
			}
		}
		const auto segments = keySegments(model);
		const auto order = bonesParentsFirst(model);

		// The local poses of the key frames are read before any frame changes
		struct BoneCurves {
			int bone;
			std::vector<std::pair<std::pair<int, int>, Curve>> curves; ///< part -> curve
		};
		std::vector<BoneCurves> curves;
		std::map<int, Pose> keyPoses;
		auto keyPose = [&](int frame) -> const Pose & {
			auto found = keyPoses.find(frame);
			if (found == keyPoses.end())
			{
				found = keyPoses.emplace(frame, localPose(model, framePose(model, frame))).first;
			}
			return found->second;
		};
		for (int bone : used)
		{
			if (bone < 0 || bone >= int(model.joints.size()) || model.joints[size_t(bone)].keys.empty())
			{
				continue;
			}
			BoneCurves entry{bone, {}};
			for (const auto &segment : segments)
			{
				if (segment.second < first || segment.first > last)
				{
					continue;
				}
				const auto keys = keysIn(model.joints[size_t(bone)], segment.first, segment.second);
				if (keys.size() < 2)
				{
					continue;
				}
				std::vector<Value> values;
				for (int key : keys)
				{
					values.push_back(value(keyPose(key)[size_t(bone)]));
				}
				entry.curves.emplace_back(segment, Curve(keys, values));
			}
			curves.push_back(std::move(entry));
		}

		for (int frame = first; frame <= last; frame++)
		{
			Pose local = localPose(model, framePose(model, frame));
			bool changed = false;
			for (const auto &entry : curves)
			{
				const auto &keys = model.joints[size_t(entry.bone)].keys;
				if (std::binary_search(keys.begin(), keys.end(), frame))
				{
					continue;
				}
				for (const auto &[segment, curve] : entry.curves)
				{
					const auto inside = keysIn(model.joints[size_t(entry.bone)], segment.first, segment.second);
					if (frame > inside.front() && frame < inside.back())
					{
						local[size_t(entry.bone)] = point(curve.at(frame));
						changed = true;
					}
				}
			}
			if (changed)
			{
				const Pose pose = modelPose(model, local, order);
				for (size_t bone = 0; bone < pose.size(); bone++)
				{
					model.joints[bone].frames[size_t(frame)] = pose[bone];
				}
			}
		}
	}

	void interpolateAround(SkeletalModel &model, const std::vector<int> &bones, int frame)
	{
		const auto [segmentFirst, segmentLast] = segmentOf(keySegments(model), frame);
		int first = frame, last = frame;
		for (int bone : bones)
		{
			if (bone < 0 || bone >= int(model.joints.size()))
			{
				continue;
			}
			const auto keys = keysIn(model.joints[size_t(bone)], segmentFirst, segmentLast);
			// The key before the frame and the one after it; a curve also bends one key further out
			auto after = std::upper_bound(keys.begin(), keys.end(), frame);
			auto before = std::lower_bound(keys.begin(), keys.end(), frame);
			if (before != keys.begin())
			{
				--before;
				first = std::min(first, before != keys.begin() ? *std::prev(before) : *before);
			}
			if (after != keys.end())
			{
				last = std::max(last, std::next(after) != keys.end() ? *std::next(after) : *after);
			}
		}
		interpolateKeys(model, bones, first, last);
	}
}
