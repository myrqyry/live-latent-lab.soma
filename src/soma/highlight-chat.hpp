#pragma once
#include <QJsonArray>
#include <QJsonObject>
#include <QJsonDocument>
#include <QFileInfo>
#include <QDateTime>
#include <QSet>
#include <optional>

namespace soma {
// Frozen private journal records, not media contents. Only the redacted
// projection goes to the language model. H1..H8 are attachment-local IDs.
inline QJsonObject highlight_chat_record(const QJsonObject &entry)
{
	const QFileInfo file(entry.value("path").toString());
	const bool available = file.isFile() && file.size() > 0 &&
			       QString::number(file.size()) == entry.value("bytes").toString();
	return {{"entry", entry},
		{"available", available},
		{"mtime", QString::number(file.lastModified().toMSecsSinceEpoch())}};
}
inline QJsonArray highlight_chat_rows(const QJsonArray &snapshot)
{
	QJsonArray rows;
	for (int i = 0; i < snapshot.size(); ++i) {
		const auto clip = snapshot[i].toObject();
		const auto entry = clip.value("entry").toObject();
		rows.append(QJsonObject{{"id", QString("H%1").arg(i + 1)},
					{"filename", QFileInfo(entry.value("path").toString()).fileName().left(160)},
					{"saved_utc", entry.value("observed_utc")},
					{"note", entry.value("note")},
					{"available", clip.value("available")}});
	}
	return rows;
}
inline QStringList highlight_chat_paths(const QJsonArray &snapshot, const QJsonArray &ids)
{
	if (ids.size() < 2 || ids.size() > 8 || snapshot.size() > 8)
		return {};
	QStringList paths;
	QSet<QString> canonical;
	for (const auto &id : ids) {
		int index = -1;
		for (int i = 0; i < snapshot.size(); ++i)
			if (id.isString() && id.toString() == QString("H%1").arg(i + 1)) {
				index = i;
				break;
			}
		if (index < 0)
			return {};
		const auto clip = snapshot[index].toObject();
		if (!clip.value("available").toBool())
			return {};
		const auto path = clip.value("entry").toObject().value("path").toString();
		const QFileInfo file(path);
		const auto key = file.canonicalFilePath();
		if (key.isEmpty() || canonical.contains(key))
			return {};
		canonical.insert(key);
		paths.append(path);
	}
	return paths;
}
struct HighlightChatReply {
	QString text;
	QJsonArray clips;
};
inline std::optional<HighlightChatReply> highlight_chat_reply(const QString &text, const QJsonArray &snapshot)
{
	if (text.toUtf8().size() > 16384)
		return {};
	QJsonParseError error{};
	const auto doc = QJsonDocument::fromJson(text.toUtf8(), &error);
	if (error.error != QJsonParseError::NoError || !doc.isObject())
		return {};
	const auto obj = doc.object();
	const auto answer = obj.value("text").toString();
	if (answer.trimmed().isEmpty() || answer.contains(QChar(0)) || answer.toUtf8().size() > 8192 ||
	    (obj.size() != 1 && obj.size() != 2) || (obj.size() == 2 && !obj.contains("clips")))
		return {};
	if (!obj.contains("clips"))
		return HighlightChatReply{answer, {}};
	if (!obj.value("clips").isArray())
		return {};
	const auto ids = obj.value("clips").toArray();
	if (highlight_chat_paths(snapshot, ids).isEmpty())
		return {};
	return HighlightChatReply{answer, ids};
}
} // namespace soma
