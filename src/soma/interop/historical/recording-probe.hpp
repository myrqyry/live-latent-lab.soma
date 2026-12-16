#pragma once
// SPDX-License-Identifier: GPL-3.0-only
// Canonical historical diagnostics SDK in Soma; keep consumer snapshots identical.

#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QStandardPaths>
#include <QTimer>
#include <cmath>
#include <functional>

namespace synapse {

// Accept only typed, bounded observations. Neither ffprobe diagnostics nor
// arbitrary media metadata, labels, paths or tags leave the local process.
inline QJsonObject recording_probe_report(const QByteArray &json)
{
	const QJsonObject invalid{{"status", "invalid_metadata"}};
	if (json.size() > 65536)
		return invalid;
	const auto doc = QJsonDocument::fromJson(json);
	if (!doc.isObject())
		return invalid;
	const auto obj = doc.object(), format = obj.value("format").toObject();
	const auto name = format.value("format_name").toString();
	QString container;
	if (name == "matroska,webm")
		container = "matroska/webm";
	else if (name == "mov,mp4,m4a,3gp,3g2,mj2")
		container = "mov/mp4";
	else if (name == "flv" || name == "mpegts")
		container = name;
	else
		return invalid;
	const auto streams = obj.value("streams").toArray();
	if (streams.isEmpty() || streams.size() > 32)
		return invalid;
	int video = 0, audio = 0, other = 0;
	QJsonArray details;
	const QStringList codecs{"h264", "hevc",   "av1", "vp8",  "vp9",       "mpeg2video", "aac",
				 "opus", "vorbis", "mp3", "flac", "pcm_s16le", "pcm_s24le",  "pcm_f32le"};
	for (const auto &v : streams) {
		if (!v.isObject())
			return invalid;
		const auto s = v.toObject();
		const auto type = s.value("codec_type").toString();
		if (type == "video")
			++video;
		else if (type == "audio")
			++audio;
		else {
			++other;
			continue;
		}
		const auto codec = s.value("codec_name").toString();
		QJsonObject row{{"type", type}, {"codec", codecs.contains(codec) ? codec : QString("other")}};
		for (auto key : {"width", "height", "channels"}) {
			const int n = s.value(key).toInt(-1);
			if (n > 0 && n <= 65536 &&
			    (type == "video" ? QString(key) != "channels" : QString(key) == "channels"))
				row[key] = n;
		}
		details.append(row);
	}
	QJsonObject result{{"status", "probed"},     {"container", container}, {"video_streams", video},
			   {"audio_streams", audio}, {"other_streams", other}, {"streams", details}};
	bool ok = false;
	const double duration = format.value("duration").toString().toDouble(&ok);
	if (ok && std::isfinite(duration) && duration >= 0)
		result["duration_seconds"] = duration;
	return result;
}

inline QString recording_probe_review(const QJsonObject &report)
{
	QString out = "Recording media probe — selected file at capture time\n";
	if (report.value("selection") == "obs_last_reported")
		out += "Last recording reported by OBS at selection time.\n";
	else if (report.value("selection") == "selected_file")
		out += "Manually selected recording (not necessarily the last recording).\n";
	const auto status = report.value("status").toString();
	if (status == "probed") {
		out += "Recognized container: " + report.value("container").toString() + "\n";
		out += QString("Video streams: %1 · Audio streams: %2 · Other: %3\n")
			       .arg(report.value("video_streams").toInt())
			       .arg(report.value("audio_streams").toInt())
			       .arg(report.value("other_streams").toInt());
		out += report.contains("duration_seconds")
			       ? QString("Reported duration: %1 seconds\n")
					 .arg(report.value("duration_seconds").toDouble(), 0, 'f', 3)
			       : QString("Reported duration: unknown\n");
		for (const auto &v : report.value("streams").toArray()) {
			const auto s = v.toObject();
			out += s.value("type").toString() + ": " + s.value("codec").toString();
			if (s.contains("width") && s.contains("height"))
				out += QString(" · %1 × %2")
					       .arg(s.value("width").toInt())
					       .arg(s.value("height").toInt());
			if (s.contains("channels"))
				out += QString(" · %1 channels").arg(s.value("channels").toInt());
			out += "\n";
		}
	} else if (status == "missing_tool")
		out += "Local ffprobe not found. Install FFmpeg or use filesystem-only preflight.\n";
	else if (status == "invalid_file")
		out += "Select a nonempty regular MKV, WebM, MP4, MOV, FLV or TS file.\n";
	else if (status == "timeout")
		out += "Media probe timed out.\n";
	else if (status == "changed")
		out += "File metadata changed during inspection; result discarded.\n";
	else if (status == "cancelled")
		out += "Media probe cancelled.\n";
	else
		out += "Media probe failed or metadata was unsupported. This does not establish corruption.\n";
	return out + "Header/stream metadata only, not a full decode or playback verification.";
}

class RecordingMediaProbe final : public QObject {
public:
	explicit RecordingMediaProbe(QObject *parent = nullptr) : QObject(parent)
	{
		deadline_.setSingleShot(true);
		connect(&deadline_, &QTimer::timeout, this, [this] { abort("timeout"); });
		connect(&process_, &QProcess::readyReadStandardOutput, this, [this] { collect(); });
		connect(&process_, &QProcess::readyReadStandardError, this, [this] {
			if (!process_.readAllStandardError().isEmpty())
				hadErrors_ = true;
		});
		connect(&process_, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
			if (busy_ && error == QProcess::FailedToStart)
				finish({{"status", abort_.isEmpty() ? QString("probe_failed") : abort_}});
		});
		connect(&process_, qOverload<int, QProcess::ExitStatus>(&QProcess::finished), this,
			[this](int code, QProcess::ExitStatus exit) {
				if (!busy_)
					return;
				collect();
				hadErrors_ |= !process_.readAllStandardError().isEmpty();
				if (!abort_.isEmpty())
					finish({{"status", abort_}});
				else if (code != 0 || exit != QProcess::NormalExit || hadErrors_)
					finish({{"status", "probe_failed"}});
				else {
					const QFileInfo now(path_);
					if (!now.isFile() || now.isSymLink() || now.canonicalFilePath() != path_ ||
					    now.size() != size_ || now.lastModified() != modified_)
						finish({{"status", "changed"}});
					else
						finish(recording_probe_report(output_));
				}
			});
	}
	~RecordingMediaProbe() override
	{
		disconnect(&process_, nullptr, this, nullptr);
		deadline_.stop();
		if (process_.state() != QProcess::NotRunning)
			process_.kill();
	}
	bool busy() const { return busy_; }
	std::function<void(const QJsonObject &)> onFinished;
	void cancel()
	{
		if (busy_)
			abort("cancelled");
	}
	bool start(const QString &path)
	{
		if (busy_ || process_.state() != QProcess::NotRunning)
			return false;
		const QFileInfo info(path);
		const QStringList extensions{"mkv", "webm", "mp4", "mov", "flv", "ts"};
		const auto canonical = info.canonicalFilePath();
		if (!info.isAbsolute() || !info.isFile() || info.isSymLink() || info.size() <= 0 ||
		    canonical.isEmpty() || canonical.startsWith("//") ||
		    !extensions.contains(info.suffix().toLower())) {
			finish({{"status", "invalid_file"}});
			return false;
		}
		const auto program = QStandardPaths::findExecutable("ffprobe");
		if (program.isEmpty()) {
			finish({{"status", "missing_tool"}});
			return false;
		}
		path_ = canonical;
		size_ = info.size();
		modified_ = info.lastModified();
		busy_ = true;
		hadErrors_ = false;
		abort_.clear();
		output_.clear();
		deadline_.start(15000);
		process_.start(program,
			       {"-v", "error", "-protocol_whitelist", "file", "-format_whitelist",
				"matroska,mov,flv,mpegts", "-probesize", "5000000", "-analyzeduration", "5000000",
				"-show_entries",
				"format=format_name,duration:stream=codec_type,codec_name,width,height,channels", "-of",
				"json", "-i", path_},
			       QIODevice::ReadOnly);
		return true;
	}

private:
	void collect()
	{
		const auto chunk = process_.readAllStandardOutput();
		if (chunk.size() > 65536 - output_.size()) {
			if (abort_.isEmpty())
				abort_ = "invalid_metadata";
			if (process_.state() != QProcess::NotRunning)
				process_.kill();
			return;
		}
		output_ += chunk;
	}
	void abort(const QString &reason)
	{
		if (abort_.isEmpty())
			abort_ = reason;
		if (process_.state() != QProcess::NotRunning)
			process_.kill();
	}
	void finish(const QJsonObject &report)
	{
		deadline_.stop();
		busy_ = false;
		path_.clear();
		output_.clear();
		abort_.clear();
		if (onFinished)
			onFinished(report);
	}
	QProcess process_;
	QTimer deadline_;
	QByteArray output_;
	QString path_, abort_;
	QDateTime modified_;
	qint64 size_ = 0;
	bool busy_ = false, hadErrors_ = false;
};

} // namespace synapse
