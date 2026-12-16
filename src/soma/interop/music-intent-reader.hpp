#pragma once
#include "music_intent_v1.h"
#include <obs.h>
#include <util/platform.h>
#include <optional>

namespace soma {
// Control thread only; Timeline reader is a nonblocking snapshot copy.
// Resolve on each call so a missing optional module never leaves a cached pointer.
inline std::optional<synapse_music_intent_v1> read_music_intent()
{
	if (!obs_initialized())
		return {};
	auto *module = obs_get_module("timeline");
	if (!module)
		return {};
	auto reader = reinterpret_cast<synapse_music_intent_reader_v1>(
		os_dlsym(obs_get_module_lib(module), "timeline_music_intent_v1"));
	synapse_music_intent_v1 frame{};
	if (!reader || !reader(&frame, sizeof(frame)) || !synapse_music_intent_valid(&frame, os_gettime_ns()))
		return {};
	return frame;
}
} // namespace soma
