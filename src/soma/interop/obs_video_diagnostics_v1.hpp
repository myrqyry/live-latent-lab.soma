#pragma once
#include "render_pressure_v1.hpp"
#include <cmath>

namespace synapse {
// Control-thread observation of the primary OBS video pipeline. No module
// dependency, storage, actions, locks of our own, or per-frame callbacks.
// Counters are cumulative uint32_t host observations, not atomic as a group;
// consumers own interval/reset/wrap policy and must serialize video teardown.
struct ObsVideoCountersV1 {
	std::uint32_t total = 0, skipped = 0;
};
struct ObsVideoDiagnosticsV1 {
	std::uint32_t canvas_width = 0, canvas_height = 0, output_width = 0, output_height = 0;
	std::uint32_t fps_num = 0, fps_den = 0, render_total = 0, render_lagged = 0;
	std::uint64_t average_render_ns = 0;
	std::optional<double> active_fps;
	std::optional<ObsVideoCountersV1> video_counters;
	std::optional<double> configured_fps() const
	{
		if (!fps_num || !fps_den)
			return std::nullopt;
		return double(fps_num) / fps_den;
	}
	std::optional<RenderPressure> render_pressure() const
	{
		return RenderPressure::from(average_render_ns, fps_num, fps_den);
	}
};
inline std::optional<ObsVideoDiagnosticsV1> read_obs_video_diagnostics_v1()
{
	if (!obs_initialized())
		return std::nullopt;
	obs_video_info info{};
	if (!obs_get_video_info(&info))
		return std::nullopt;
	ObsVideoDiagnosticsV1 sample;
	sample.canvas_width = info.base_width;
	sample.canvas_height = info.base_height;
	sample.output_width = info.output_width;
	sample.output_height = info.output_height;
	sample.fps_num = info.fps_num;
	sample.fps_den = info.fps_den;
	const auto fps = obs_get_active_fps();
	if (std::isfinite(fps) && fps >= 0)
		sample.active_fps = fps;
	sample.average_render_ns = obs_get_average_frame_time_ns();
	sample.render_total = obs_get_total_frames();
	sample.render_lagged = obs_get_lagged_frames();
	if (auto *video = obs_get_video())
		sample.video_counters = ObsVideoCountersV1{video_output_get_total_frames(video),
							   video_output_get_skipped_frames(video)};
	return sample;
}
} // namespace synapse
