#pragma once
#include <QCryptographicHash>
#include <QDateTime>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QVector>
#include <functional>
namespace soma {
struct ArtifactStamp {
	QString path, canonical;
	qint64 size = -1, modified = -1;
	static ArtifactStamp read(const QString &path)
	{
		QFileInfo info(path);
		if (!info.isAbsolute() || !info.isFile() || !info.isReadable())
			return {};
		return {path, info.canonicalFilePath(), info.size(), info.lastModified().toMSecsSinceEpoch()};
	}
	bool current() const
	{
		auto now = read(path);
		return !canonical.isEmpty() && size >= 0 && now.canonical == canonical && now.size == size &&
		       now.modified == modified;
	}
};
struct EmbeddingSpace {
	QVector<ArtifactStamp> files;
	QString options;
	bool current() const
	{
		if (files.isEmpty() || options.isEmpty())
			return false;
		for (const auto &f : files)
			if (!f.current())
				return false;
		return true;
	}
	// Full content hashes are computed only on a worker or explicit probe.
	// Capture-time file metadata is rechecked; this is not a defense against
	// hostile in-place mutations with preserved timestamps or external libs.
	QString fingerprint(std::function<bool()> cancelled = {}) const
	{
		if (!current())
			return {};
		QJsonArray hashes;
		for (const auto &stamp : files) {
			QFile f(stamp.canonical);
			if (!f.open(QIODevice::ReadOnly))
				return {};
			QCryptographicHash hash(QCryptographicHash::Sha256);
			qint64 total = 0;
			while (!f.atEnd()) {
				if (cancelled && cancelled())
					return {};
				auto chunk = f.read(1024 * 1024);
				if (chunk.isEmpty())
					return {};
				total += chunk.size();
				hash.addData(chunk);
			}
			if (total != stamp.size || !stamp.current())
				return {};
			hashes.append(QString::fromLatin1(hash.result().toHex()));
		}
		if (!current() || (cancelled && cancelled()))
			return {};
		auto bytes = QJsonDocument(QJsonObject{{"version", 1}, {"options", options}, {"artifacts", hashes}})
				     .toJson(QJsonDocument::Compact);
		return QString::fromLatin1(QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex());
	}
};
} // namespace soma
