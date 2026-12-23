#pragma once
#include <QObject>
#include <QProcess>
#include <QTimer>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>
#include <QStorageInfo>
#include <QStandardPaths>
#include <QJsonDocument>
#include <QJsonArray>
#include <QJsonObject>
#include <QDateTime>
#include <QSet>
#include <functional>
#include <memory>
#include <limits>

namespace soma {
// Explicit, local stream-copy assembly. No capture, decoding or encoding
// in the OBS process. Restrict inputs to compatible OBS-style files.
class HighlightMontage final : public QObject {
public:
	Q_DISABLE_COPY_MOVE(HighlightMontage);
	explicit HighlightMontage(QObject *parent = nullptr) : QObject(parent)
	{
		deadline.setSingleShot(true);
		connect(&deadline, &QTimer::timeout, this, [this] { abort("Media tool timed out."); });
		connect(&process, &QProcess::readyReadStandardOutput, this, [this] {
			const auto chunk = process.readAllStandardOutput();
			if (chunk.size() > maxProbeBytes - output.size()) {
				abort("Media metadata exceeds limit.");
				return;
			}
			output += chunk;
		});
		connect(&process, &QProcess::readyReadStandardError, this, [this] {
			const auto chunk = process.readAllStandardError();
			if (errorText.size() < 4096)
				errorText += chunk.left(4096 - errorText.size());
		});
		connect(&process, &QProcess::errorOccurred, this, [this](QProcess::ProcessError e) {
			if (e == QProcess::FailedToStart && running)
				complete(false, "Unable to start local media tool.");
		});
		connect(&process, qOverload<int, QProcess::ExitStatus>(&QProcess::finished), this,
			[this](int code, QProcess::ExitStatus exit) {
				deadline.stop();
				if (!running)
					return;
				if (!abortReason.isEmpty()) {
					complete(false, abortReason);
					return;
				}
				output += process.readAllStandardOutput();
				errorText += process.readAllStandardError().left(4096);
				if (code != 0 || exit != QProcess::NormalExit || output.size() > maxProbeBytes ||
				    !errorText.isEmpty()) {
					complete(false, "Media tool failed; no montage published.");
					return;
				}
				if (index < inputs.size()) {
					const auto signature = streamSignature(output);
					if (signature.isEmpty() || (index > 0 && signature != expected)) {
						complete(
							false,
							"Selected clips do not have matching supported video/audio streams.");
						return;
					}
					expected = signature;
					++index;
					if (index < inputs.size())
						probe();
					else
						assemble();
				} else {
					const auto part = work->filePath("montage.mkv");
					if (!unchanged() || !QFileInfo(part).isFile() || QFileInfo(part).size() <= 0 ||
					    QFileInfo::exists(destination) || QFileInfo(destination).isSymLink() ||
					    !QFile::rename(part, destination)) {
						complete(
							false,
							"Source changed, output invalid, or destination unavailable; no montage published.");
						return;
					}
					complete(true, "Montage saved: " + destination);
				}
			});
	}
	~HighlightMontage() override
	{
		disconnect(&process, nullptr, this, nullptr);
		if (process.state() != QProcess::NotRunning) {
			process.kill();
			process.waitForFinished(1000);
		}
	}
	bool busy() const { return running; }
	QString lastError() const { return failure; }
	std::function<void(bool, const QString &)> onFinished;
	void cancel()
	{
		if (running)
			abort("Montage cancelled.");
	}

	bool start(const QStringList &paths, const QString &target)
	{
		if (running)
			return false;
		failure.clear();
		inputs.clear();
		expected = {};
		index = 0;
		abortReason.clear();
		auto refuse = [this](const QString &reason) {
			failure = reason;
			return false;
		};
		if (paths.size() < 2 || paths.size() > 32)
			return refuse("Select 2–32 completed clips.");
		const QFileInfo dest(target);
		if (!dest.isAbsolute() || dest.suffix().compare("mkv", Qt::CaseInsensitive) != 0 || dest.exists() ||
		    dest.isSymLink() || !QFileInfo(dest.absolutePath()).isDir())
			return refuse("Choose a new MKV filename.");
		ffmpeg = QStandardPaths::findExecutable("ffmpeg");
		ffprobe = QStandardPaths::findExecutable("ffprobe");
		if (ffmpeg.isEmpty() || ffprobe.isEmpty())
			return refuse("Install local FFmpeg and ffprobe first.");
		QSet<QString> seen;
		qint64 total = 0;
		for (const auto &path : paths) {
			const QFileInfo f(path);
			const auto canonical = f.canonicalFilePath();
			const auto suffix = f.suffix().toLower();
			if (!f.isAbsolute() || !f.isFile() || f.size() <= 0 || canonical.isEmpty() ||
			    canonical.contains('\n') || canonical.contains('\r') || canonical.contains(QChar(0)) ||
			    seen.contains(canonical) || (suffix != "mkv" && suffix != "mp4") ||
			    f.size() > std::numeric_limits<qint64>::max() - total)
				return refuse("Select distinct, existing local MKV/MP4 clips.");
			seen.insert(canonical);
			total += f.size();
			inputs.append({canonical, f.size(), f.lastModified()});
		}
		const QStorageInfo disk(dest.absolutePath());
		if (!disk.isValid() || !disk.isReady() || disk.bytesAvailable() < 16 * 1024 * 1024 ||
		    total > disk.bytesAvailable() - 16 * 1024 * 1024)
			return refuse("Not enough available destination space for the selected clips.");
		destination = dest.absoluteFilePath();
		work = std::make_unique<QTemporaryDir>(dest.absolutePath() + "/.soma-montage-XXXXXX");
		if (!work->isValid()) {
			work.reset();
			return refuse("Cannot create temporary output directory.");
		}
		running = true;
		probe();
		return true;
	}

private:
	struct Input {
		QString path;
		qint64 bytes;
		QDateTime modified;
	};
	static constexpr qsizetype maxProbeBytes = 256 * 1024;
	static QJsonArray streamSignature(const QByteArray &json)
	{
		const auto doc = QJsonDocument::fromJson(json);
		if (!doc.isObject())
			return {};
		const auto streams = doc.object().value("streams").toArray();
		if (streams.isEmpty() || streams.size() > 7)
			return {};
		QJsonArray result;
		int video = 0;
		for (const auto value : streams) {
			const auto s = value.toObject();
			const auto type = s.value("codec_type").toString(), codec = s.value("codec_name").toString();
			if (s.value("time_base").toString().isEmpty() ||
			    !s.value("extradata_hash").toString().startsWith("SHA256:"))
				return {};
			QStringList keys{"codec_type", "codec_name", "profile", "time_base", "extradata_hash"};
			if (type == "video") {
				if (++video != 1 || (codec != "h264" && codec != "hevc" && codec != "av1") ||
				    s.value("width").toInt() <= 0 || s.value("height").toInt() <= 0 ||
				    s.value("pix_fmt").toString().isEmpty() ||
				    s.value("r_frame_rate").toString().isEmpty() ||
				    s.value("r_frame_rate").toString() == "0/0")
					return {};
				keys += QStringList{
					"width",          "height",          "pix_fmt",        "sample_aspect_ratio",
					"r_frame_rate",   "field_order",     "color_range",    "color_space",
					"color_transfer", "color_primaries", "chroma_location"};
			} else if (type == "audio") {
				if ((codec != "aac" && codec != "opus") ||
				    s.value("sample_rate").toString().toInt() <= 0 ||
				    s.value("channels").toInt() <= 0 || s.value("channel_layout").toString().isEmpty())
					return {};
				keys += QStringList{"sample_rate", "channels", "channel_layout", "sample_fmt"};
			} else
				return {};
			QJsonObject row;
			for (const auto &key : keys)
				if (s.contains(key))
					row.insert(key, s.value(key));
			result.append(row);
		}
		return video == 1 ? result : QJsonArray{};
	}
	bool unchanged() const
	{
		for (const auto &input : inputs) {
			const QFileInfo f(input.path);
			if (!f.isFile() || f.canonicalFilePath() != input.path || f.size() != input.bytes ||
			    f.lastModified() != input.modified)
				return false;
		}
		return true;
	}
	void launch(const QString &program, const QStringList &args, int ms)
	{
		output.clear();
		errorText.clear();
		process.setProgram(program);
		process.setArguments(args);
		process.setWorkingDirectory(work->path());
		deadline.start(ms);
		process.start();
	}
	void probe()
	{
		launch(ffprobe,
		       {"-v", "error", "-protocol_whitelist", "file", "-format_whitelist", "matroska,mov",
			"-show_streams", "-show_data_hash", "sha256", "-of", "json", inputs[index].path},
		       15000);
	}
	void assemble()
	{
		if (!unchanged()) {
			complete(false, "A selected clip changed during inspection.");
			return;
		}
		QByteArray manifest = "ffconcat version 1.0\n";
		for (const auto &input : inputs) {
			QString escaped = input.path;
			escaped.replace("'", "'\\''");
			manifest += "file '" + escaped.toUtf8() + "'\n";
		}
		const auto list = work->filePath("clips.ffconcat");
		QFile f(list);
		if (!f.open(QIODevice::WriteOnly | QIODevice::NewOnly) || f.write(manifest) != manifest.size() ||
		    !f.flush()) {
			complete(false, "Cannot write temporary clip sequence.");
			return;
		}
		f.close();
		launch(ffmpeg,
		       {"-nostdin",
			"-v",
			"error",
			"-xerror",
			"-protocol_whitelist",
			"file",
			"-format_whitelist",
			"concat,matroska,mov",
			"-f",
			"concat",
			"-safe",
			"0",
			"-i",
			list,
			"-map",
			"0",
			"-c",
			"copy",
			"-f",
			"matroska",
			"-n",
			work->filePath("montage.mkv")},
		       300000);
	}
	void abort(const QString &reason)
	{
		if (!running)
			return;
		abortReason = reason;
		if (process.state() != QProcess::NotRunning)
			process.kill();
		else
			complete(false, reason);
	}
	void complete(bool ok, const QString &reason)
	{
		deadline.stop();
		running = false;
		work.reset();
		failure = ok ? QString() : reason;
		if (onFinished)
			onFinished(ok, reason);
	}
	QList<Input> inputs;
	QJsonArray expected;
	qsizetype index = 0;
	bool running = false;
	QString destination, ffmpeg, ffprobe, failure, abortReason;
	QByteArray output, errorText;
	std::unique_ptr<QTemporaryDir> work;
	QProcess process;
	QTimer deadline;
};
} // namespace soma
