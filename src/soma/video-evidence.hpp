#pragma once
#include "obs-inspection.hpp"
#include <graphics/graphics.h>
#include <graphics/vec4.h>
#include <QImage>
#include <QBuffer>
#include <array>
#include <atomic>
#include <cstring>
namespace soma {
// One explicit low-resolution readback, on OBS's graphics lane. Stage/map
// can wait for GPU completion; do not schedule this in the continuous loop.
class VideoEvidence {
public:
	~VideoEvidence() { stop(); }
	VideoEvidence() = default;
	VideoEvidence(const VideoEvidence &) = delete;
	VideoEvidence &operator=(const VideoEvidence &) = delete;
	bool running() const { return bool(source_); }
	bool complete() const { return state_.load(std::memory_order_acquire) != 0; }
	bool start(const InspectionTarget &target)
	{
		stop();
		if (!target.owner.isEmpty())
			return false;
		auto s = inspection_resolve(target, inspection_catalog());
		obs_video_info info{};
		if (!s || !obs_get_video_info(&info) || !(obs_source_get_output_flags(s.get()) & OBS_SOURCE_VIDEO) ||
		    !obs_source_enabled(s.get()) || !obs_source_showing(s.get()))
			return false;
		sw_ = obs_source_get_width(s.get());
		sh_ = obs_source_get_height(s.get());
		if (!sw_ || !sh_)
			return false;
		const auto d = std::max(sw_, sh_);
		w_ = std::max(1u, unsigned(uint64_t(sw_) * 256 / d));
		h_ = std::max(1u, unsigned(uint64_t(sh_) * 256 / d));
		source_ = std::move(s);
		state_.store(0, std::memory_order_relaxed);
		obs_add_main_render_callback(draw, this);
		return true;
	}
	void stop()
	{
		detach();
		state_.store(0, std::memory_order_relaxed);
		pixels_.fill(0);
	}
	QImage take()
	{
		if (!source_ || state_.load(std::memory_order_acquire) != 1 || obs_source_removed(source_.get()) ||
		    !obs_source_enabled(source_.get()) || !obs_source_showing(source_.get())) {
			stop();
			return {};
		}
		detach();
		QImage image(pixels_.data(), int(w_), int(h_), int(w_ * 4), QImage::Format_RGBA8888);
		auto copy = image.copy();
		stop();
		return copy;
	}
	static QByteArray encode(const QImage &image)
	{
		QByteArray out;
		QBuffer buffer(&out);
		if (image.isNull() || !buffer.open(QIODevice::WriteOnly) || !image.save(&buffer, "JPEG", 80) ||
		    out.size() > 100000)
			return {};
		return out;
	}

private:
	void detach()
	{
		if (source_) {
			obs_remove_main_render_callback(draw, this);
			source_.reset();
		}
	}
	static void draw(void *opaque, uint32_t, uint32_t)
	{
		auto &s = *static_cast<VideoEvidence *>(opaque);
		if (s.state_.load(std::memory_order_relaxed))
			return;
		auto *source = s.source_.get();
		if (obs_source_removed(source) || !obs_source_enabled(source) || !obs_source_showing(source) ||
		    obs_source_get_width(source) != s.sw_ || obs_source_get_height(source) != s.sh_) {
			s.state_.store(-1, std::memory_order_release);
			return;
		}
		auto *target = gs_texrender_create(GS_RGBA, GS_ZS_NONE);
		auto *stage = gs_stagesurface_create(s.w_, s.h_, GS_RGBA);
		bool ok = false;
		if (target && stage && gs_texrender_begin(target, s.w_, s.h_)) {
			gs_projection_push();
			gs_matrix_push();
			gs_blend_state_push();
			gs_matrix_identity();
			gs_ortho(0, float(s.sw_), 0, float(s.sh_), -100, 100);
			vec4 black;
			vec4_set(&black, 0, 0, 0, 1);
			gs_clear(GS_CLEAR_COLOR, &black, 0, 0);
			if (obs_source_get_output_flags(source) & OBS_SOURCE_CUSTOM_DRAW)
				obs_source_video_render(source);
			else if (auto *effect = obs_get_base_effect(OBS_EFFECT_DEFAULT))
				while (gs_effect_loop(effect, "Draw"))
					obs_source_video_render(source);
			gs_blend_state_pop();
			gs_matrix_pop();
			gs_projection_pop();
			gs_texrender_end(target);
			if (auto *texture = gs_texrender_get_texture(target)) {
				gs_stage_texture(stage, texture);
				uint8_t *data = nullptr;
				uint32_t stride = 0;
				if (gs_stagesurface_map(stage, &data, &stride)) {
					if (data && stride >= s.w_ * 4) {
						for (unsigned y = 0; y < s.h_; ++y)
							std::memcpy(s.pixels_.data() + y * s.w_ * 4, data + y * stride,
								    s.w_ * 4);
						ok = true;
					}
					gs_stagesurface_unmap(stage);
				}
			}
		}
		if (stage)
			gs_stagesurface_destroy(stage);
		if (target)
			gs_texrender_destroy(target);
		s.state_.store(ok ? 1 : -1, std::memory_order_release);
	}
	InspectionRef source_{nullptr, obs_source_release};
	std::array<uint8_t, 256 * 256 * 4> pixels_{};
	unsigned sw_ = 0, sh_ = 0, w_ = 0, h_ = 0;
	std::atomic<int> state_{0};
};
} // namespace soma
