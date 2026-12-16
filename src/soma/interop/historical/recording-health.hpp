#pragma once
// SPDX-License-Identifier: GPL-3.0-only
// Canonical historical diagnostics SDK in Soma; keep consumer snapshots identical.

#include <QDir>
#include <QFileInfo>
#include <QJsonObject>
#include <QStorageInfo>
#include <QStringList>

namespace synapse {

// Explicit metadata-only inspection. Paths never enter the returned report.
inline QJsonObject recording_health(const QString &destination, const QString &lastPath, bool active)
{
	QJsonObject dest{{"state", "unknown"}};
	QJsonObject last{{"state", active ? "deferred_active" : "unknown"}};
	if (!destination.isEmpty() && QDir::isAbsolutePath(destination)) {
		const QFileInfo info(destination);
		if (!info.exists())
			dest["state"] = "missing";
		else if (!info.isDir())
			dest["state"] = "not_directory";
		else {
			dest["state"] = "directory";
			dest["reports_writable"] = info.isWritable();
			const QStorageInfo disk(info.absoluteFilePath());
			if (disk.isValid() && disk.isReady()) {
				dest["read_only_volume"] = disk.isReadOnly();
				if (disk.bytesAvailable() >= 0)
					dest["available_bytes"] = disk.bytesAvailable();
				if (disk.bytesTotal() > 0)
					dest["total_bytes"] = disk.bytesTotal();
			}
		}
	}
	if (!active && !lastPath.isEmpty() && QDir::isAbsolutePath(lastPath)) {
		const QFileInfo info(lastPath);
		if (info.isSymLink())
			last["state"] = "not_regular";
		else if (!info.exists())
			last["state"] = "missing";
		else if (!info.isFile())
			last["state"] = "not_regular";
		else {
			last["state"] = info.size() == 0 ? "empty" : "nonempty";
			last["bytes"] = info.size();
			last["reports_readable"] = info.isReadable();
			const auto extension = info.suffix().toLower();
			const QStringList known{"mkv", "mp4", "mov", "flv", "ts", "m3u8", "avi", "webm"};
			last["extension"] = known.contains(extension) ? extension : QString("other");
		}
	}
	return {{"destination", dest}, {"last_file", last}};
}

inline QString recording_health_review(const QJsonObject &report)
{
	const auto dest = report.value("destination").toObject();
	const auto last = report.value("last_file").toObject();
	const auto d = dest.value("state").toString(), f = last.value("state").toString();
	QString out = "Recording health — filesystem metadata only\n";
	out += "Configured destination: ";
	if (d == "directory") {
		out += "directory exists";
		if (dest.value("reports_writable").isBool())
			out += dest.value("reports_writable").toBool() ? " (reports writable)"
								       : " (not reported writable)";
		if (dest.value("read_only_volume").toBool())
			out += " — read-only volume";
		out += "\n";
		if (dest.value("available_bytes").isDouble())
			out += QString("Available storage: %1 GiB\n")
				       .arg(dest.value("available_bytes").toDouble() / 1073741824.0, 0, 'f', 2);
		else
			out += "Available storage: unknown\n";
	} else {
		out += (d == "missing" ? "missing" : d == "not_directory" ? "not a directory" : "unknown");
		out += "\n";
	}
	out += "Last recording reported by OBS: ";
	if (f == "nonempty" || f == "empty") {
		out += QString("%1 bytes (%2 extension)")
			       .arg(last.value("bytes").toInteger())
			       .arg(last.value("extension").toString());
		if (!last.value("reports_readable").toBool())
			out += " — not reported readable";
		if (f == "empty")
			out += " — empty file";
	} else {
		out += f == "deferred_active" ? "check deferred while recording is active"
		       : f == "missing"       ? "file missing"
		       : f == "not_regular"   ? "not a regular file"
					      : "unknown";
	}
	return out + "\nFile content not verified playable; storage metadata is not a write test or guarantee.";
}

} // namespace synapse
