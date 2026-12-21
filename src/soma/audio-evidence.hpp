#pragma once
#include "obs-inspection.hpp"
#include <array>
#include <atomic>
#include <algorithm>
#include <cmath>
#include <QtEndian>
namespace soma {
// One explicit two-second capture, mono 16 kHz PCM. The source callback
// serializes producers. The GUI reads only after callback removal drains it.
// No allocation, I/O, inference or blocking lock in the callback.
// OBS delivers mixer-format AUDIO_FORMAT_FLOAT_PLANAR planes to source
// capture callbacks, so a->data[0..channels-1] are per-channel float planes.
class AudioEvidence {
public:
	static constexpr unsigned count = 32000;
	~AudioEvidence() { stop(); }
	AudioEvidence() = default;
	AudioEvidence(const AudioEvidence &) = delete;
	AudioEvidence &operator=(const AudioEvidence &) = delete;
	bool running() const { return bool(source_); }
	bool complete() const { return written_.load(std::memory_order_acquire) == count; }
	bool failed() const { return failed_.load(std::memory_order_acquire); }
	bool start(const InspectionTarget &target)
	{
		stop();
		if (!target.owner.isEmpty())
			return false;
		auto source = inspection_resolve(target, inspection_catalog());
		obs_audio_info info{};
		if (!source || !(obs_source_get_output_flags(source.get()) & OBS_SOURCE_AUDIO) ||
		    obs_source_muted(source.get()) || !obs_source_enabled(source.get()) || !obs_get_audio_info(&info) ||
		    info.samples_per_sec < 16000 || info.samples_per_sec > 192000)
			return false;
		rate_ = info.samples_per_sec;
		channels_ = get_audio_channels(info.speakers);
		if (!channels_ || channels_ > MAX_AUDIO_CHANNELS)
			return false;
		phase_ = 0;
		sum_ = 0;
		group_ = 0;
		nextTimestamp_ = 0;
		failed_.store(false, std::memory_order_relaxed);
		written_.store(0, std::memory_order_relaxed);
		source_ = std::move(source);
		obs_source_add_audio_capture_callback(source_.get(), receive, this);
		return true;
	}
	void stop()
	{
		detach();
		written_.store(0, std::memory_order_relaxed);
		failed_.store(false, std::memory_order_relaxed);
		samples_.fill(0);
	}
	QByteArray take()
	{
		obs_audio_info info{};
		if (!obs_get_audio_info(&info) || info.samples_per_sec != rate_ ||
		    get_audio_channels(info.speakers) != channels_ || !complete() || failed() || !source_ ||
		    obs_source_removed(source_.get()) || obs_source_muted(source_.get()) ||
		    !obs_source_enabled(source_.get())) {
			stop();
			return {};
		}
		detach();
		QByteArray wav(44 + count * 2, 0);
		auto write16 = [&](int i, quint16 n) {
			qToLittleEndian(n, reinterpret_cast<uchar *>(wav.data() + i));
		};
		auto write32 = [&](int i, quint32 n) {
			qToLittleEndian(n, reinterpret_cast<uchar *>(wav.data() + i));
		};
		wav.replace(0, 4, "RIFF");
		write32(4, wav.size() - 8);
		wav.replace(8, 8, "WAVEfmt ");
		write32(16, 16);
		write16(20, 1);
		write16(22, 1);
		write32(24, 16000);
		write32(28, 32000);
		write16(32, 2);
		write16(34, 16);
		wav.replace(36, 4, "data");
		write32(40, count * 2);
		for (unsigned i = 0; i < count; ++i)
			write16(44 + 2 * i, quint16(samples_[i]));
		stop();
		return wav;
	}

private:
	void detach()
	{
		if (source_) {
			obs_source_remove_audio_capture_callback(source_.get(), receive, this);
			source_.reset();
		}
	}
	static void receive(void *opaque, obs_source_t *, const audio_data *a, bool muted)
	{
		auto &s = *static_cast<AudioEvidence *>(opaque);
		unsigned pos = s.written_.load(std::memory_order_relaxed);
		if (pos == count || s.failed_.load(std::memory_order_relaxed))
			return;
		if (muted || !a || !a->data[0] || !a->frames || a->frames > 8192) {
			s.failed_.store(true, std::memory_order_release);
			return;
		}
		if (s.nextTimestamp_ && (a->timestamp > s.nextTimestamp_ + 100000000ULL ||
					 a->timestamp + 100000000ULL < s.nextTimestamp_)) {
			s.failed_.store(true, std::memory_order_release);
			return;
		}
		s.nextTimestamp_ = a->timestamp + uint64_t(a->frames) * 1000000000ULL / s.rate_;
		// First two channels only, average downsample with rational accumulator.
		// A lightweight box filter, not a high-fidelity audio resampler.
		auto *l = reinterpret_cast<const float *>(a->data[0]);
		auto *r = s.channels_ >= 2 ? reinterpret_cast<const float *>(a->data[1]) : nullptr;
		for (unsigned i = 0; i < a->frames && pos < count; ++i) {
			float x = l[i];
			if (r)
				x = (x + r[i]) * .5f;
			s.sum_ += std::isfinite(x) ? std::clamp(x, -1.f, 1.f) : 0.f;
			++s.group_;
			s.phase_ += 16000;
			if (s.phase_ >= s.rate_) {
				s.phase_ -= s.rate_;
				s.samples_[pos++] =
					int16_t(std::lround(std::clamp(s.sum_ / s.group_, -1.f, 1.f) * 32767.f));
				s.sum_ = 0;
				s.group_ = 0;
			}
		}
		s.written_.store(pos, std::memory_order_release);
	}
	InspectionRef source_{nullptr, obs_source_release};
	std::array<int16_t, count> samples_{};
	std::atomic<unsigned> written_{0};
	std::atomic<bool> failed_{false};
	unsigned rate_ = 0, channels_ = 0, phase_ = 0, group_ = 0;
	uint64_t nextTimestamp_ = 0;
	float sum_ = 0;
};
} // namespace soma
