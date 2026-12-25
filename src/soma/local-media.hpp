#pragma once
#include <QJsonObject>
#include <QJsonArray>
#include <QList>
#include <QByteArray>
#include <QString>
namespace soma {
// Caller-owned local bytes only. The existing JSON transport is capped at
// 256 KiB; no URL, path or arbitrary structured messages are accepted.
inline QJsonObject local_media_part(const QString &mime, const QByteArray &bytes)
{
	if (bytes.isEmpty() || bytes.size() > 180000)
		return {};
	QJsonObject part;
	if ((mime == "image/png" && bytes.startsWith(QByteArray::fromHex("89504e470d0a1a0a"))) ||
	    (mime == "image/jpeg" && bytes.startsWith(QByteArray::fromHex("ffd8ff")))) {
		part = {{"type", "image_url"},
			{"image_url",
			 QJsonObject{{"url", "data:" + mime + ";base64," + QString::fromLatin1(bytes.toBase64())}}}};
	} else if (mime == "audio/wav" && bytes.size() >= 44 && bytes.startsWith("RIFF") && bytes.mid(8, 4) == "WAVE") {
		part = {{"type", "input_audio"},
			{"input_audio",
			 QJsonObject{{"format", "wav"}, {"data", QString::fromLatin1(bytes.toBase64())}}}};
	} else
		return {};
	return part;
}
inline QString local_media_mime(const QByteArray &bytes)
{
	if (bytes.startsWith(QByteArray::fromHex("89504e470d0a1a0a")))
		return "image/png";
	if (bytes.startsWith(QByteArray::fromHex("ffd8ff")))
		return "image/jpeg";
	if (bytes.size() >= 44 && bytes.startsWith("RIFF") && bytes.mid(8, 4) == "WAVE")
		return "audio/wav";
	return {};
}
struct LocalMedia {
	QString mime;
	QByteArray bytes;
};
// Runtime declarations are not semantic qualification. Missing metadata
// preserves the legacy explicit projector path; explicit negatives block.
struct MediaCapabilities {
	bool known = false, image = false, audio = false, video = false, speech = false;
	static MediaCapabilities fromModel(const QJsonObject &model)
	{
		const auto architecture = model.value("architecture").toObject();
		const auto value = architecture.value("input_modalities");
		if (!value.isArray())
			return {};
		auto rows = value.toArray();
		if (rows.isEmpty() || rows.size() > 32)
			return {};
		MediaCapabilities c;
		bool text = false;
		for (const auto v : rows) {
			if (!v.isString() || v.toString().size() > 64)
				return {};
			auto s = v.toString();
			text |= s == "text";
			c.image |= s == "image";
			c.audio |= s == "audio";
			c.video |= s == "video";
		}
		c.known = text;
		// Speech is an explicit output declaration; audio input is insufficient.
		const auto output = architecture.value("output_modalities");
		if (output.isArray() && !output.toArray().isEmpty() && output.toArray().size() <= 32) {
			bool valid = true, speech = false;
			for (const auto v : output.toArray()) {
				valid &= v.isString() && v.toString().size() <= 64;
				speech |= v.toString() == "audio";
			}
			c.speech = valid && speech;
		}
		return c.known ? c : MediaCapabilities{};
	}
	bool permits(const QString &mime) const
	{
		if (!known)
			return true;
		return mime == "audio/wav" ? audio : (mime == "image/png" || mime == "image/jpeg") && image;
	}
	QString label() const
	{
		if (!known)
			return "media capabilities unreported";
		return QString("runtime declares: text") + (image ? ", image" : "") + (audio ? ", audio" : "") +
		       (video ? ", video" : "") + (speech ? "; speech output" : "");
	}
};
// At most four items, total raw budget 180000 bytes, stable ordering
// within each modality. Images before question, audio after (Gemma guidance).
inline QJsonArray local_media_message(const QString &prompt, const QList<LocalMedia> &media)
{
	if (media.isEmpty() || media.size() > 4 || prompt.trimmed().isEmpty() || prompt.contains(QChar(0)) ||
	    prompt.toUtf8().size() > 8192)
		return {};
	QJsonArray images, audio;
	qsizetype total = 0;
	for (const auto &m : media) {
		if (m.bytes.size() > 180000 - total)
			return {};
		total += m.bytes.size();
		auto part = local_media_part(m.mime, m.bytes);
		if (part.isEmpty())
			return {};
		if (m.mime == "audio/wav")
			audio.append(part);
		else
			images.append(part);
	}
	images.append(QJsonObject{{"type", "text"}, {"text", prompt}});
	for (const auto v : audio)
		images.append(v);
	return images;
}
} // namespace soma
