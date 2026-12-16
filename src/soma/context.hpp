#pragma once
#include "inventory.hpp"
#include "interop/sight_snapshot_v1.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <deque>
#include <map>
#include <optional>
#include <sstream>

namespace soma {
struct Observation {
	Family family;
	std::string channel, kind, text;
	uint64_t sequence = 0;
};
inline std::string bounded_string(const char *s, size_t max)
{
	if (!s)
		return {};
	size_t n = 0;
	while (n < max && s[n])
		++n;
	return n == max ? std::string{} : std::string(s, n);
}
inline uint32_t tracking_kind(const std::string &kind)
{
	if (kind == "face")
		return SIGHT_SNAPSHOT_FACE;
	if (kind == "body")
		return SIGHT_SNAPSHOT_BODY;
	if (kind == "hand")
		return SIGHT_SNAPSHOT_HAND;
	if (kind == "whole body")
		return SIGHT_SNAPSHOT_WHOLEBODY;
	return 0;
}
inline std::optional<Observation> read_observation(proc_handler_t *handler, Family family, const Endpoint &endpoint)
{
	if (!handler || !endpoint.enabled || endpoint.ambiguous || endpoint.channel.empty() ||
	    endpoint.channel.size() > 160)
		return std::nullopt;
	Observation result{family, endpoint.channel, endpoint.kind, {}, 0};
	calldata_t call{};
	calldata_set_string(&call, "channel", endpoint.channel.c_str());
	if (family == Family::Sound) {
		if (endpoint.kind != "transcript" && endpoint.kind != "classification") {
			calldata_free(&call);
			return std::nullopt;
		}
		calldata_set_string(&call, "stream", endpoint.kind == "transcript" ? "final" : "latest");
		calldata_set_string(&call, "category", "");
		if (proc_handler_call(handler, "sound_signal_read_v1", &call) && calldata_bool(&call, "available") &&
		    calldata_bool(&call, "connected") &&
		    bounded_string(calldata_string(&call, "kind"), 64) == endpoint.kind) {
			const auto seq = calldata_int(&call, "sequence");
			if (seq > 0) {
				result.sequence = static_cast<uint64_t>(seq);
				if (endpoint.kind == "transcript" && calldata_bool(&call, "final"))
					result.text = bounded_string(calldata_string(&call, "text"), 16385);
				else if (endpoint.kind == "classification") {
					const auto label = bounded_string(calldata_string(&call, "label"), 1025);
					const auto score = calldata_float(&call, "score");
					if (!label.empty() && std::isfinite(score) && score >= 0 && score <= 1) {
						std::ostringstream out;
						out << label << " (score " << score << ")";
						result.text = out.str();
					}
				}
			}
		}
	} else {
		sight_snapshot_v1 snapshot{};
		snapshot.abi_version = SIGHT_SNAPSHOT_ABI_V1;
		snapshot.struct_size = sizeof(snapshot);
		calldata_set_int(&call, "max_age_ms", 750);
		calldata_set_ptr(&call, "snapshot", &snapshot);
		const auto expected = tracking_kind(endpoint.kind);
		if (expected && proc_handler_call(handler, "sight_tracking_read_v1", &call) &&
		    calldata_bool(&call, "available") && snapshot.abi_version == SIGHT_SNAPSHOT_ABI_V1 &&
		    snapshot.struct_size == sizeof(snapshot) && snapshot.kind == expected && snapshot.sequence &&
		    snapshot.point_count <= SIGHT_SNAPSHOT_MAX_POINTS &&
		    snapshot.hands_count <= SIGHT_SNAPSHOT_MAX_HANDS &&
		    snapshot.blendshape_count <= SIGHT_SNAPSHOT_MAX_BLENDSHAPES && snapshot.source_width &&
		    snapshot.source_height) {
			// Preserve detection absence, topology and producer-reported gesture names.
			// Do not infer emotion, identity, or unseen objects from landmarks.
			const bool topology = !snapshot.point_count ||
					      (expected == SIGHT_SNAPSHOT_FACE &&
					       (snapshot.point_count == 468 || snapshot.point_count == 478)) ||
					      (expected == SIGHT_SNAPSHOT_BODY && snapshot.point_count == 33) ||
					      (expected == SIGHT_SNAPSHOT_HAND && snapshot.point_count == 21) ||
					      (expected == SIGHT_SNAPSHOT_WHOLEBODY && snapshot.point_count == 133);
			if (topology && (expected == SIGHT_SNAPSHOT_HAND || !snapshot.hands_count)) {
				result.sequence = snapshot.sequence;
				std::ostringstream out;
				out << endpoint.kind << ": " << snapshot.point_count << " landmarks";
				if (expected == SIGHT_SNAPSHOT_HAND) {
					out << ", " << snapshot.hands_count << " hands";
					for (uint32_t i = 0; i < snapshot.hands_count; ++i) {
						auto gesture = bounded_string(snapshot.gesture[i],
									      sizeof(snapshot.gesture[i]));
						auto handedness = bounded_string(snapshot.handedness[i],
										 sizeof(snapshot.handedness[i]));
						if (!gesture.empty() && std::isfinite(snapshot.gesture_score[i]) &&
						    snapshot.gesture_score[i] >= 0 && snapshot.gesture_score[i] <= 1)
							out << "; " << handedness << " " << gesture << " (score "
							    << snapshot.gesture_score[i] << ")";
					}
				}
				out << " [" << snapshot.source_width << "x" << snapshot.source_height << "]";
				result.text = out.str();
			}
		}
	}
	calldata_free(&call);
	if (!result.sequence || result.text.empty())
		return std::nullopt;
	return result;
}

// Resolve the exact selected channel and kind afresh. No fallback channel.
// Calls are synchronous metadata reads on the OBS control thread.
inline std::optional<Observation> read_selected(Family family, const Endpoint &selected)
{
	Providers providers;
	obs_enum_sources(collect_source, &providers);
	obs_enum_scenes(collect_source, &providers);
	const auto &sources = family == Family::Sight ? providers.sight : providers.sound;
	for (auto *source : sources) {
		if (obs_source_removed(source))
			continue;
		auto *handler = obs_source_get_proc_handler(source);
		auto inventory = read_inventory(handler, family);
		if (!inventory.valid)
			continue;
		for (const auto &row : inventory.rows)
			if (row.channel == selected.channel && row.kind == selected.kind)
				return read_observation(handler, family, row);
		// A valid inventory is global, not a per-source list.
		return std::nullopt;
	}
	return std::nullopt;
}

enum class Admission { Baseline, Duplicate, New, Reset, Rejected };
class ContextWindow {
public:
	using Clock = std::chrono::steady_clock;
	struct Entry {
		Observation observation;
		Clock::time_point observed_at;
	};
	Admission accept(const Observation &observation, Clock::time_point now)
	{
		expire(now);
		if (!observation.sequence || observation.channel.empty() || observation.channel.size() > 160 ||
		    observation.kind.size() > 64 || observation.text.empty() || observation.text.size() > 16384)
			return Admission::Rejected;
		auto key = std::make_pair(observation.family, observation.channel);
		auto it = sequences_.find(key);
		if (it == sequences_.end()) {
			if (sequences_.size() >= 8)
				return Admission::Rejected;
			sequences_.emplace(key, observation.sequence);
			return Admission::Baseline;
		}
		if (observation.sequence == it->second)
			return Admission::Duplicate;
		if (observation.sequence < it->second) {
			it->second = observation.sequence;
			entries_.erase(std::remove_if(entries_.begin(), entries_.end(),
						      [&](const Entry &entry) {
							      return entry.observation.family == observation.family &&
								     entry.observation.channel == observation.channel;
						      }),
				       entries_.end());
			return Admission::Reset;
		}
		it->second = observation.sequence;
		if (entries_.size() == 32)
			entries_.pop_front();
		entries_.push_back({observation, now});
		return Admission::New;
	}
	void disconnected(Family family, const std::string &channel)
	{
		sequences_.erase(std::make_pair(family, channel));
		entries_.erase(std::remove_if(entries_.begin(), entries_.end(),
					      [&](const Entry &entry) {
						      return entry.observation.family == family &&
							     entry.observation.channel == channel;
					      }),
			       entries_.end());
	}

	void clear()
	{
		sequences_.clear();
		entries_.clear();
	}
	const std::deque<Entry> &recent(Clock::time_point now)
	{
		expire(now);
		return entries_;
	}

private:
	void expire(Clock::time_point now)
	{
		while (!entries_.empty() && now - entries_.front().observed_at >= std::chrono::seconds(30))
			entries_.pop_front();
	}
	std::map<std::pair<Family, std::string>, uint64_t> sequences_;
	std::deque<Entry> entries_;
};
} // namespace soma
