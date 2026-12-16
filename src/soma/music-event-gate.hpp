#pragma once
#include "interop/music_intent_v1.h"
#include <QJsonObject>
#include <array>
#include <optional>
#include <cmath>

namespace soma {
// Structural cues only: no beat-by-beat inference. Start, pause, seek,
// invalid/stale observations and gaps establish a new baseline.
class MusicEventGate {
public:
	void clear()
	{
		last_.reset();
		latched_.fill(false);
		discontinuous_ = recovering_ = false;
	}
	bool discontinuous() const { return discontinuous_; }
	std::optional<QJsonObject> observe(std::optional<synapse_music_intent_v1> frame, uint64_t now)
	{
		discontinuous_ = false;
		if (!frame || !synapse_music_intent_valid(&*frame, now)) {
			discontinuous_ = last_.has_value();
			last_.reset();
			latched_.fill(false);
			recovering_ = false;
			return {};
		}
		if (last_ && frame->timestamp_ns == last_->timestamp_ns)
			return {};
		const auto dt = last_ && frame->timestamp_ns > last_->timestamp_ns
					? double(frame->timestamp_ns - last_->timestamp_ns) / 1e6
					: 0.0;
		const auto dp = last_ ? frame->position_ms - last_->position_ms : 0.0;
		const bool continuous = last_ && dt > 0 && dt <= 750 && dp > 0 && std::abs(dp - dt) <= 500;
		discontinuous_ = last_.has_value() && !continuous;
		last_ = *frame;
		// With a frozen playhead, wait for the next advancing sample to
		// establish a baseline, not a new edge.
		if (discontinuous_) {
			recovering_ = true;
			latched_.fill(false);
			return {};
		}
		const bool baseline = !continuous || recovering_;
		recovering_ = false;
		int best = -1;
		float strength = 0;
		for (size_t i = 0; i < kinds_.size(); ++i) {
			const float level = frame->levels[kinds_[i]];
			if (baseline) {
				latched_[i] = level > .15f;
				continue;
			}
			if (level <= .15f)
				latched_[i] = false;
			else if (!latched_[i] && level >= .65f) {
				latched_[i] = true;
				if (level > strength) {
					best = int(i);
					strength = level;
				}
			}
		}
		if (best < 0)
			return {};
		return QJsonObject{{"family", "Music"},
				   {"kind", labels_[size_t(best)]},
				   {"position_ms", frame->position_ms},
				   {"strength", double(strength)}};
	}

private:
	static constexpr std::array<int, 4> kinds_{SYNAPSE_CHORUS_POWER, SYNAPSE_BREAKDOWN_RELIEF,
						   SYNAPSE_TRANSITION_FILL, SYNAPSE_SILENCE_TENSION};
	static constexpr std::array<const char *, 4> labels_{"chorus power", "breakdown relief", "transition fill",
							     "silence tension"};
	std::optional<synapse_music_intent_v1> last_;
	std::array<bool, kinds_.size()> latched_{};
	bool discontinuous_ = false, recovering_ = false;
};
} // namespace soma
