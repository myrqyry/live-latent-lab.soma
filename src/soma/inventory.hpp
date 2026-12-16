#pragma once

#include <obs.h>
#include <callback/proc.h>
#include <cstring>
#include <string>
#include <vector>

namespace soma {
enum class Family { Sight, Sound };

struct Endpoint {
	std::string channel, label, kind;
	bool enabled = false, ambiguous = false;
};
struct Inventory {
	bool valid = false;
	std::vector<Endpoint> rows;
};

inline Inventory read_inventory(proc_handler_t *handler, Family family)
{
	Inventory result;
	if (!handler)
		return result;
	auto *data = obs_data_create();
	calldata_t call{};
	calldata_set_ptr(&call, "inventory", data);
	const bool called = proc_handler_call(
		handler, family == Family::Sight ? "sight_tracking_list_v1" : "sound_signal_list_v1", &call);
	calldata_free(&call);
	auto *rows = called && obs_data_get_int(data, "version") == 1 ? obs_data_get_array(data, "channels") : nullptr;
	if (rows && obs_data_array_count(rows) <= 256) {
		result.valid = true;
		for (size_t i = 0; i < obs_data_array_count(rows); ++i) {
			auto *row = obs_data_array_item(rows, i);
			const auto *channel = obs_data_get_string(row, "channel");
			const auto *label = obs_data_get_string(row, "label");
			const auto *kind = obs_data_get_string(row, "kind");
			if (family == Family::Sight) {
				switch (obs_data_get_int(row, "kind")) {
				case 1:
					kind = "face";
					break;
				case 2:
					kind = "body";
					break;
				case 3:
					kind = "hand";
					break;
				case 4:
					kind = "whole body";
					break;
				default:
					kind = "";
					break;
				}
			}
			const bool known = family == Family::Sight
						   ? *kind
						   : !strcmp(kind, "transcript") || !strcmp(kind, "classification") ||
							     !strcmp(kind, "speech");
			if (!*channel || strlen(channel) > 160 || strlen(label) > 1024 || !known) {
				result.valid = false;
			} else {
				for (const auto &prior : result.rows)
					if (prior.channel == channel)
						result.valid = false;
				result.rows.push_back({channel, label, kind, obs_data_get_bool(row, "enabled"),
						       obs_data_get_bool(row, "ambiguous")});
			}
			obs_data_release(row);
		}
	}
	if (rows)
		obs_data_array_release(rows);
	obs_data_release(data);
	if (!result.valid)
		result.rows.clear();
	return result;
}

// Enumerate first, then call provider procedures outside enumeration callbacks.
// A successful discovery is not evidence of a live snapshot or model readiness.
struct Providers {
	std::vector<obs_source_t *> sight, sound;
	Providers() = default;
	Providers(const Providers &) = delete;
	Providers &operator=(const Providers &) = delete;
	~Providers()
	{
		for (auto *s : sight)
			obs_source_release(s);
		for (auto *s : sound)
			obs_source_release(s);
	}
};
inline void collect(obs_source_t *source, Providers &providers)
{
	if (!source || obs_source_removed(source))
		return;
	const auto *id = obs_source_get_unversioned_id(source);
	if (!id)
		return;
	auto *list = !strcmp(id, "lll.sight.tracking_receiver_filter") ? &providers.sight
		     : (!strcmp(id, "lll.sound.stt_filter") || !strcmp(id, "lll.sound.yamnet_classifier_source") ||
			!strcmp(id, "lll.sound.tts_source") || !strcmp(id, "lll.sound.micro_vad"))
			     ? &providers.sound
			     : nullptr;
	if (!list || list->size() >= 256)
		return;
	if (auto *ref = obs_source_get_ref(source))
		list->push_back(ref);
}
inline void collect_filter(obs_source_t *, obs_source_t *filter, void *opaque)
{
	collect(filter, *static_cast<Providers *>(opaque));
}
inline bool collect_source(void *opaque, obs_source_t *source)
{
	collect(source, *static_cast<Providers *>(opaque));
	obs_source_enum_filters(source, collect_filter, opaque);
	return true;
}
struct Perception {
	Inventory sight, sound;
};
inline Perception discover()
{
	Providers providers;
	obs_enum_sources(collect_source, &providers);
	obs_enum_scenes(collect_source, &providers);
	Perception result;
	for (auto *source : providers.sight) {
		if (obs_source_removed(source))
			continue;
		result.sight = read_inventory(obs_source_get_proc_handler(source), Family::Sight);
		if (result.sight.valid)
			break;
	}
	for (auto *source : providers.sound) {
		if (obs_source_removed(source))
			continue;
		result.sound = read_inventory(obs_source_get_proc_handler(source), Family::Sound);
		if (result.sound.valid)
			break;
	}
	return result;
}
} // namespace soma
