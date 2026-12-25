#pragma once
#include <QDateTime>
#include <QJsonArray>
#include <QJsonObject>
#include <QJsonValue>
#include <QRegularExpression>
#include <QString>
#include <QStringList>
#include <cmath>

namespace soma {
namespace canary_detail {
inline QString bounded_token(const QJsonValue &value)
{
	if (!value.isString())
		return QStringLiteral("other");
	const auto text = value.toString();
	static const QRegularExpression allowed(QStringLiteral("^[A-Za-z0-9_.:/-]{1,32}$"));
	if (text.isEmpty() || text.size() > 32 || !allowed.match(text).hasMatch())
		return QStringLiteral("other");
	return text;
}

inline int bounded_int(const QJsonValue &value, int fallback = -1)
{
	if (value.isDouble()) {
		const double number = value.toDouble();
		if (std::isfinite(number) && number == std::floor(number) && number >= -1 && number <= 65536)
			return int(number);
	}
	if (value.isString()) {
		bool ok = false;
		const int number = value.toString().toInt(&ok);
		if (ok && number >= -1 && number <= 65536)
			return number;
	}
	return fallback;
}

inline QString binding_token(const QString &value, int maxLength = 128)
{
	static const QRegularExpression allowed(QStringLiteral("^[A-Za-z0-9_-]{1,128}$"));
	return value.size() <= maxLength && allowed.match(value).hasMatch() ? value : QString();
}

inline double parse_fps(const QJsonValue &value)
{
	if (value.isDouble())
		return value.toDouble();
	if (!value.isString())
		return 0;
	const auto parts = value.toString().split(QLatin1Char('/'));
	bool numeratorOk = false, denominatorOk = false;
	const double numerator = parts.value(0).toDouble(&numeratorOk);
	if (!numeratorOk)
		return 0;
	if (parts.size() == 1)
		return numerator;
	const double denominator = parts.value(1).toDouble(&denominatorOk);
	if (!denominatorOk || denominator == 0)
		return 0;
	return numerator / denominator;
}

struct ExpectedProbe {
	QString codec, colorRange, colorSpace, colorTransfer, colorPrimaries;
	int width = 0, height = 0, bitDepth = 0;
	double fps = 0;
	bool valid = false;
};

inline ExpectedProbe parse_expected(const QJsonObject &expected)
{
	ExpectedProbe value;
	value.codec = bounded_token(expected.value(QStringLiteral("codec")));
	value.width = bounded_int(expected.value(QStringLiteral("width")));
	value.height = bounded_int(expected.value(QStringLiteral("height")));
	value.fps = parse_fps(expected.value(QStringLiteral("fps")));
	value.bitDepth = bounded_int(expected.value(QStringLiteral("bitDepth")));
	value.colorRange = bounded_token(expected.value(QStringLiteral("colorRange")));
	value.colorSpace = bounded_token(expected.value(QStringLiteral("colorSpace")));
	value.colorTransfer = bounded_token(expected.value(QStringLiteral("colorTransfer")));
	value.colorPrimaries = bounded_token(expected.value(QStringLiteral("colorPrimaries")));
	value.valid = value.codec != QLatin1String("other") && value.width > 0 && value.height > 0 &&
		      std::isfinite(value.fps) && value.fps > 0 && value.fps <= 1000 && value.bitDepth > 0 &&
		      value.colorRange != QLatin1String("other") && value.colorSpace != QLatin1String("other") &&
		      value.colorTransfer != QLatin1String("other") && value.colorPrimaries != QLatin1String("other");
	return value;
}

inline bool extract_actual(const QJsonObject &probe, QJsonObject &actual)
{
	const auto streams = probe.value(QStringLiteral("streams")).toArray();
	if (streams.isEmpty() || streams.size() > 32)
		return false;
	QJsonObject video;
	bool foundVideo = false;
	int audioStreams = 0;
	for (const auto &raw : streams) {
		if (!raw.isObject())
			return false;
		const auto stream = raw.toObject();
		const auto type = stream.value(QStringLiteral("codec_type")).toString();
		if (type == QLatin1String("video")) {
			if (!foundVideo) {
				video = stream;
				foundVideo = true;
			}
		} else if (type == QLatin1String("audio")) {
			++audioStreams;
		}
	}
	if (!foundVideo)
		return false;
	const int width = bounded_int(video.value(QStringLiteral("width")));
	const int height = bounded_int(video.value(QStringLiteral("height")));
	if (width <= 0 || height <= 0 || width > 65536 || height > 65536)
		return false;
	double fps = parse_fps(video.value(QStringLiteral("avg_frame_rate")));
	if (!std::isfinite(fps) || fps <= 0)
		fps = parse_fps(video.value(QStringLiteral("r_frame_rate")));
	if (!std::isfinite(fps) || fps <= 0 || fps > 1000)
		return false;
	const auto pixelFormat = bounded_token(video.value(QStringLiteral("pix_fmt")));
	int bitDepth = bounded_int(video.value(QStringLiteral("bits_per_raw_sample")));
	if (bitDepth <= 0)
		bitDepth = pixelFormat.contains(QLatin1String("10")) ? 10 : 8;
	actual = QJsonObject{
		{QStringLiteral("codec"), bounded_token(video.value(QStringLiteral("codec_name")))},
		{QStringLiteral("width"), width},
		{QStringLiteral("height"), height},
		{QStringLiteral("fps"), fps},
		{QStringLiteral("bitDepth"), bitDepth},
		{QStringLiteral("pixelFormat"), pixelFormat},
		{QStringLiteral("colorRange"), bounded_token(video.value(QStringLiteral("color_range")))},
		{QStringLiteral("colorSpace"), bounded_token(video.value(QStringLiteral("color_space")))},
		{QStringLiteral("colorTransfer"), bounded_token(video.value(QStringLiteral("color_transfer")))},
		{QStringLiteral("colorPrimaries"), bounded_token(video.value(QStringLiteral("color_primaries")))},
		{QStringLiteral("audioStreams"), audioStreams}};
	return true;
}
} // namespace canary_detail

// Pure qualification over already-captured probe/log/frame observations.
// It never launches recording or ffprobe; callers own those explicit actions.
inline QJsonObject evaluate_recording_canary(const QJsonObject &probe, const QJsonObject &expected,
					     const QString &logSegment, int renderSkippedDelta, int outputSkippedDelta,
					     bool requireMicrophone, bool microphoneHealthy, int durationSeconds = 0,
					     const QString &completedAt = {}, const QString &machineKey = {},
					     const QString &settingsHash = {})
{
	const auto expectedProbe = canary_detail::parse_expected(expected);
	QJsonObject actual;
	const bool actualValid = canary_detail::extract_actual(probe, actual);
	const bool validMetadata = expectedProbe.valid && actualValid;

	const QString boundedLog = logSegment.left(2 * 1024 * 1024);
	static const QRegularExpression failurePattern(
		QStringLiteral("NVENC Error|Failed to start recording|encoder.*failed|output.*failed|"
			       "WASAPI.*failed|Failed to enumerate device"),
		QRegularExpression::CaseInsensitiveOption);
	int encoderErrorCount = 0;
	for (const auto &line : boundedLog.split(QLatin1Char('\n')))
		if (!line.isEmpty() && failurePattern.match(line).hasMatch())
			++encoderErrorCount;

	const auto actualString = [&](const char *key) {
		return actual.value(QString::fromLatin1(key)).toString();
	};
	const auto actualInt = [&](const char *key) {
		return actual.value(QString::fromLatin1(key)).toInt();
	};
	const auto actualDouble = [&](const char *key) {
		return actual.value(QString::fromLatin1(key)).toDouble();
	};
	const bool codecOk = validMetadata && actualString("codec") == expectedProbe.codec;
	const bool dimensionsOk = validMetadata && actualInt("width") == expectedProbe.width &&
				  actualInt("height") == expectedProbe.height;
	const bool fpsOk = validMetadata && std::isfinite(actualDouble("fps")) &&
			   std::fabs(actualDouble("fps") - expectedProbe.fps) < 0.01;
	const bool bitDepthOk = validMetadata && actualInt("bitDepth") >= expectedProbe.bitDepth;
	const bool colorRangeOk = validMetadata && actualString("colorRange") == expectedProbe.colorRange;
	const bool colorSpaceOk = validMetadata && actualString("colorSpace") == expectedProbe.colorSpace;
	const bool colorTransferOk = validMetadata && actualString("colorTransfer") == expectedProbe.colorTransfer;
	const bool colorPrimariesOk = validMetadata && actualString("colorPrimaries") == expectedProbe.colorPrimaries;
	const bool primaryMicrophoneOk = !requireMicrophone || microphoneHealthy;
	const bool encoderErrorsOk = encoderErrorCount == 0;
	const bool outputSkippedOk = outputSkippedDelta <= 0;
	const bool renderSkippedOk = renderSkippedDelta <= 2;

	const QJsonObject checks{{QStringLiteral("validMetadata"), validMetadata},
				 {QStringLiteral("codec"), codecOk},
				 {QStringLiteral("dimensions"), dimensionsOk},
				 {QStringLiteral("fps"), fpsOk},
				 {QStringLiteral("bitDepth"), bitDepthOk},
				 {QStringLiteral("colorRange"), colorRangeOk},
				 {QStringLiteral("colorSpace"), colorSpaceOk},
				 {QStringLiteral("colorTransfer"), colorTransferOk},
				 {QStringLiteral("colorPrimaries"), colorPrimariesOk},
				 {QStringLiteral("primaryMicrophone"), primaryMicrophoneOk},
				 {QStringLiteral("encoderErrors"), encoderErrorsOk},
				 {QStringLiteral("outputSkippedFrames"), outputSkippedOk},
				 {QStringLiteral("renderSkippedFrames"), renderSkippedOk}};
	bool ok = true;
	for (auto it = checks.begin(); it != checks.end(); ++it)
		if (!it.value().toBool(false)) {
			ok = false;
			break;
		}

	QJsonObject expectedSummary{{QStringLiteral("codec"), expectedProbe.codec},
				    {QStringLiteral("width"), expectedProbe.width},
				    {QStringLiteral("height"), expectedProbe.height},
				    {QStringLiteral("fps"), expectedProbe.fps},
				    {QStringLiteral("bitDepth"), expectedProbe.bitDepth},
				    {QStringLiteral("colorRange"), expectedProbe.colorRange},
				    {QStringLiteral("colorSpace"), expectedProbe.colorSpace},
				    {QStringLiteral("colorTransfer"), expectedProbe.colorTransfer},
				    {QStringLiteral("colorPrimaries"), expectedProbe.colorPrimaries}};
	QJsonObject payload{
		{QStringLiteral("kind"), QStringLiteral("soma-canary-receipt")},
		{QStringLiteral("version"), 2},
		{QStringLiteral("command"), QStringLiteral("record:canary")},
		{QStringLiteral("ok"), ok},
		{QStringLiteral("classification"), ok ? QStringLiteral("WORKS") : QStringLiteral("BLOCKED")},
		{QStringLiteral("completedAt"),
		 completedAt.isEmpty() ? QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs) : completedAt},
		{QStringLiteral("machineKey"), canary_detail::binding_token(machineKey)},
		{QStringLiteral("settingsHash"), canary_detail::binding_token(settingsHash)},
		{QStringLiteral("expected"), expectedSummary},
		{QStringLiteral("actual"), actual},
		{QStringLiteral("checks"), checks},
		{QStringLiteral("frameDeltas"), QJsonObject{{QStringLiteral("renderSkipped"), renderSkippedDelta},
							    {QStringLiteral("outputSkipped"), outputSkippedDelta}}},
		{QStringLiteral("encoderErrorCount"), encoderErrorCount},
		{QStringLiteral("requirements"),
		 QJsonObject{{QStringLiteral("primaryMicrophone"), requireMicrophone}}}};
	if (durationSeconds >= 3 && durationSeconds <= 30)
		payload.insert(QStringLiteral("durationSeconds"), durationSeconds);
	if (!validMetadata)
		payload.insert(QStringLiteral("error"), QStringLiteral("invalid_metadata"));
	return payload;
}
} // namespace soma
