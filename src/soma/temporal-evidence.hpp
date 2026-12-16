#pragma once
#include "local-media.hpp"
#include <optional>
#include <algorithm>
namespace soma {
// Monotonic completion timestamps for the retained image/sequence and audio.
// -1 means nothing retained; zero means at least one retained item expired.
// Updating one modality never renews the other.
class EvidenceReviewWindow {
public:
	static constexpr qint64 duration = 30000;
	void completed(bool image, qint64 now) { (image ? image_ : audio_) = now; }
	void discard(bool image) { (image ? image_ : audio_).reset(); }
	void clear()
	{
		image_.reset();
		audio_.reset();
	}
	qint64 remainingMs(qint64 now) const
	{
		if (!image_ && !audio_)
			return -1;
		const auto oldest = image_ && audio_ ? std::min(*image_, *audio_) : image_ ? *image_ : *audio_;
		return qBound<qint64>(0, duration - (now - oldest), duration);
	}

private:
	std::optional<qint64> image_, audio_;
};

// Three chronological control-lane frame observations. No continuous
// capture, no encoded video, no source-clock synchronization claim.
class TemporalEvidence {
public:
	static constexpr int count = 3;
	static constexpr qint64 spacing = 1000;
	static constexpr qint64 deadline = 7000;
	// Bound the three retained JPEG samples, independently of the contact sheet.
	static constexpr qsizetype frameBudget = 38000;
	bool append(const QByteArray &jpeg, qint64 elapsed)
	{
		if (complete() || elapsed < 0 || elapsed > deadline || jpeg.size() > frameBudget ||
		    local_media_mime(jpeg) != "image/jpeg" || (!times_.isEmpty() && elapsed - times_.last() < spacing))
			return false;
		frames_.append(jpeg);
		times_.append(elapsed);
		return true;
	}
	void clear()
	{
		frames_.clear();
		times_.clear();
	}
	int size() const { return frames_.size(); }
	bool complete() const { return size() == count; }
	qint64 lastTime() const { return times_.isEmpty() ? -spacing : times_.last(); }
	const QList<QByteArray> &frames() const { return frames_; }
	QList<LocalMedia> media(const QByteArray &sheet, const QByteArray &wav = {}) const
	{
		if (!complete() || sheet.size() > 100000 || local_media_mime(sheet) != "image/jpeg" ||
		    (!wav.isEmpty() && (wav.size() > 64044 || local_media_mime(wav) != "audio/wav")))
			return {};
		QList<LocalMedia> out;
		out.append({"image/jpeg", sheet});
		if (!wav.isEmpty())
			out.append({"audio/wav", wav});
		return out;
	}
	QString prompt(const QString &question) const
	{
		if (!complete() || question.trimmed().isEmpty())
			return {};
		return QString("The image is a three-panel contact sheet from one OBS source. LEFT is frame 1 (earliest), CENTER is frame 2, RIGHT is frame 3 (latest). Relative capture completion observations: %1 ms, %2 ms, %3 ms. These are sparse samples, not continuous video; any audio was captured separately and is not synchronized. Answer the user's question using panels from left to right.\nQuestion: %4")
			.arg(times_[0])
			.arg(times_[1])
			.arg(times_[2])
			.arg(question);
	}

private:
	QList<QByteArray> frames_;
	QList<qint64> times_;
};
} // namespace soma
