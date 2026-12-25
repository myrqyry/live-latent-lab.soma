#pragma once
#include <QJsonObject>
#include <QString>
#include <QStringList>

namespace soma {
// OBS outputs that make profile, encoder or audio-routing mutation unsafe.
// Ordinary scene/source actions remain allowed while outputs are live.
struct OutputActivity {
	bool recording = false;
	bool streaming = false;
	bool replayBuffer = false;
	bool virtualCamera = false;
};

inline bool output_active(const QJsonObject &broadcast, const QString &flagKey, const QString &objectKey)
{
	bool active = broadcast.value(flagKey).toBool(false);
	const auto object = broadcast.value(objectKey).toObject();
	if (!object.isEmpty()) {
		// OBS may report an unavailable output (for example WebSocket 604)
		// while the frontend flag lingers. An absent output is idle, not unsafe.
		if (object.contains(QStringLiteral("available")) &&
		    !object.value(QStringLiteral("available")).toBool(false))
			active = false;
		else if (object.value(QStringLiteral("active")).toBool(false))
			active = true;
	}
	return active;
}

inline OutputActivity output_activity(const QJsonObject &broadcast)
{
	OutputActivity activity;
	activity.recording = output_active(broadcast, QStringLiteral("recording"), QStringLiteral("record_output"));
	activity.streaming = output_active(broadcast, QStringLiteral("streaming"), QStringLiteral("stream_output"));
	activity.replayBuffer = broadcast.value(QStringLiteral("replay_buffer")).toBool(false);
	activity.virtualCamera = broadcast.value(QStringLiteral("virtual_camera")).toBool(false);
	return activity;
}

inline QStringList active_outputs(const OutputActivity &activity)
{
	QStringList active;
	if (activity.recording)
		active.append(QStringLiteral("recording"));
	if (activity.streaming)
		active.append(QStringLiteral("streaming"));
	if (activity.replayBuffer)
		active.append(QStringLiteral("replayBuffer"));
	if (activity.virtualCamera)
		active.append(QStringLiteral("virtualCamera"));
	return active;
}

inline bool outputs_idle(const QJsonObject &broadcast, QString *reason = nullptr)
{
	const auto active = active_outputs(output_activity(broadcast));
	if (active.isEmpty()) {
		if (reason)
			reason->clear();
		return true;
	}
	if (reason)
		*reason = QStringLiteral("Refusing profile mutation while outputs are active: ") + active.join(", ");
	return false;
}
} // namespace soma
