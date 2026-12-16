#pragma once
// SPDX-License-Identifier: GPL-3.0-only
// Canonical historical diagnostics SDK in Soma; keep consumer snapshots identical.

#include <QJsonArray>
#include <QJsonObject>
#include <QRegularExpression>
#include <QStringList>
#include <QFile>
#include <QFileInfo>
#include <QDir>
#include <QDirIterator>
#include <QDateTime>
#include <cmath>

namespace synapse {

// Selected diagnostic signatures adapted from OBS Helper, MIT, copyright
// (c) 2026 OBS Helper. MIT notice accompanies the source and binary distributions.
/*
MIT License

Copyright (c) 2026 OBS Helper

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
*/
// Only fixed labels and counts leave this parser; never forward raw log lines.
inline QJsonObject analyze_obs_log(const QString &text)
{
	if (text.size() > 262144)
		return {{"status", "too_large"}};
	struct Rule {
		const char *id, *label, *check;
		QStringList patterns;
	};
	const Rule rules[] = {
		{"module_load",
		 "Plugin module load or initialization failure",
		 "Check plugin version, dependencies and the original matching log line.",
		 {"failed to load module file", "failed to initialize module", "compiled with newer libobs"}},
		{"encoder_failure",
		 "Encoder error",
		 "Check the selected encoder, driver compatibility and available encoder capacity.",
		 {"nvenc error", "nvenc.openfailed", "amf error", "encoding overloaded", "encode overloaded"}},
		{"audio_device",
		 "Audio device open or initialization failure",
		 "Check device availability, permissions and OBS audio settings.",
		 {"failed to open audio", "failed to initialize audio"}},
		{"graphics_failure",
		 "Graphics device or texture creation failure",
		 "Check graphics driver and render resource availability.",
		 {"d3d device lost", "failed to create texture", "dxgi_error_device_removed"}},
		{"connection_failure",
		 "Connection failure",
		 "Check the affected output, endpoint and network; the log alone does not identify the cause.",
		 {"connection timed out", "connection refused", "failed to connect", "low upload bandwidth"}},
		{"source_failure",
		 "Source creation failure",
		 "Check the affected source type and whether its provider loaded.",
		 {"failed to create source"}},
		{"file_write",
		 "File write failure",
		 "Check the affected destination, available space and write permissions.",
		 {"error while writing", "failed to write file"}},
		{"unclean_exit",
		 "Previous unclean shutdown reported",
		 "Inspect the prior session log and crash report, if available.",
		 {"unclean shutdown detected"}},
		{"allocation_failure",
		 "Allocation failure reported",
		 "Check memory pressure and the component reporting the error.",
		 {"out of memory", "bad_alloc"}},
	};
	struct Count {
		int lines = 0, first = 0;
	};
	Count counts[sizeof(rules) / sizeof(rules[0])]{};
	static const QRegularExpression timestamp(QStringLiteral(R"(^\d{2}:\d{2}:\d{2}\.\d{3}: )"));
	// Match OBS's actual output-stop and video-stop summaries. Never sum
	// across output names or sessions: the same frames can be counted twice.
	static const QRegularExpression renderPattern(QStringLiteral(
		R"(^Output '.+': Number of lagged frames due to rendering lag/stalls: ([0-9]+) \(([0-9]+(?:\.[0-9]+)?)%\)$)"));
	static const QRegularExpression networkPattern(QStringLiteral(
		R"(^Output '.+': Number of dropped frames due to insufficient bandwidth/connection stalls: ([0-9]+) \(([0-9]+(?:\.[0-9]+)?)%\)$)"));
	static const QRegularExpression encodingPattern(QStringLiteral(
		R"(^Video stopped, number of skipped frames due to encoding lag: ([0-9]+)/([0-9]+) \(([0-9]+(?:\.[0-9]+)?)%\)$)"));
	QJsonObject metrics;
	int invalidMetrics = 0;
	const auto collect = [&](const QString &body, const QRegularExpression &pattern, const char *id, bool hasTotal,
				 int line) {
		const auto m = pattern.match(body);
		if (!m.hasMatch())
			return;
		bool countOk = false, percentOk = false, totalOk = false;
		const auto count = m.captured(1).toLongLong(&countOk);
		const auto percent = m.captured(hasTotal ? 3 : 2).toDouble(&percentOk);
		const auto total = hasTotal ? m.captured(2).toLongLong(&totalOk) : 0;
		if (!countOk || count < 0 || count > 9007199254740991LL || !percentOk || !std::isfinite(percent) ||
		    percent < 0 || percent > 100 || (count == 0 && percent != 0) ||
		    (hasTotal && (!totalOk || total <= 0 || total > 9007199254740991LL || count > total ||
				  std::abs(100.0 * double(count) / double(total) - percent) > 0.051))) {
			++invalidMetrics;
			return;
		}
		auto current = metrics.value(id).toObject();
		const int samples = current.value("samples").toInt() + 1;
		if (current.isEmpty() || percent > current.value("reported_percent").toDouble()) {
			current = {{"frames", count}, {"reported_percent", percent}, {"line", line}};
			if (hasTotal)
				current["total_frames"] = total;
		}
		current["samples"] = samples;
		metrics[id] = current;
	};
	const auto lines = text.split(QLatin1Char('\n'));
	int timestamped = 0;
	for (qsizetype i = 0; i < lines.size(); ++i) {
		const auto &line = lines.at(i);
		if (!timestamp.match(line).hasMatch())
			continue;
		++timestamped;
		const auto body = line.mid(14).trimmed();
		collect(body, renderPattern, "render_lag", false, int(i + 1));
		collect(body, encodingPattern, "encoding_lag", true, int(i + 1));
		collect(body, networkPattern, "network_drop", false, int(i + 1));
		for (size_t j = 0; j < sizeof(rules) / sizeof(rules[0]); ++j) {
			for (const auto &pattern : rules[j].patterns) {
				if (!line.contains(pattern, Qt::CaseInsensitive))
					continue;
				if (!counts[j].lines++)
					counts[j].first = int(i + 1);
				break;
			}
		}
	}
	if (!timestamped)
		return {{"status", "unrecognized"}};
	QJsonArray findings;
	for (size_t j = 0; j < sizeof(rules) / sizeof(rules[0]); ++j) {
		if (counts[j].lines)
			findings.append(QJsonObject{{"id", rules[j].id},
						    {"label", rules[j].label},
						    {"next_check", rules[j].check},
						    {"matched_lines", counts[j].lines},
						    {"first_line", counts[j].first}});
	}
	return {{"status", "analyzed"},
		{"timestamped_lines", timestamped},
		{"findings", findings},
		{"frame_metrics", metrics},
		{"invalid_frame_metrics", invalidMetrics}};
}

inline QJsonObject analyze_obs_log_file(const QString &path)
{
	constexpr qint64 maxBytes = 1048576;
	const QFileInfo info(path);
	if (!info.isFile() || info.isSymLink())
		return {{"status", "unreadable"}};
	QFile file(path);
	if (!file.open(QIODevice::ReadOnly))
		return {{"status", "unreadable"}};
	if (file.size() > maxBytes)
		return {{"status", "too_large"}};
	const auto bytes = file.read(maxBytes + 1);
	if (file.error() != QFileDevice::NoError)
		return {{"status", "unreadable"}};
	if (bytes.size() > maxBytes || !file.atEnd())
		return {{"status", "too_large"}};
	if (bytes.contains('\0'))
		return {{"status", "unrecognized"}};
	auto text = QString::fromUtf8(bytes);
	if (!text.isEmpty() && text.front() == QChar(0xfeff))
		text.remove(0, 1);
	return analyze_obs_log(text);
}

// Derive the sibling logs directory from OBS's own module config path,
// not the platform's default config directory (portable/isolated hosts).
inline QString obs_log_directory(const QString &moduleConfigFile)
{
	if (moduleConfigFile.isEmpty() || !QDir::isAbsolutePath(moduleConfigFile))
		return {};
	const auto moduleDir = QFileInfo(QDir::cleanPath(moduleConfigFile)).absolutePath();
	const auto pluginDir = QFileInfo(moduleDir).absolutePath();
	if (QFileInfo(pluginDir).fileName() != "plugin_config")
		return {};
	return QDir(QFileInfo(pluginDir).absolutePath()).filePath("logs");
}

// OBS does not expose the running log identity through the frontend SDK.
// Order canonical log filenames by session-start time, never by mtime.
inline QJsonObject analyze_obs_saved_log(const QString &directory, bool previous)
{
	if (directory.isEmpty() || !QDir::isAbsolutePath(directory) || !QDir(directory).exists())
		return {{"status", "unavailable"}};
	QDirIterator entries(directory, {"*.txt"}, QDir::Files | QDir::NoSymLinks);
	static const QRegularExpression pattern(
		QStringLiteral(R"(^([0-9]{4}-[0-9]{2}-[0-9]{2}) ([0-9]{2}-[0-9]{2}-[0-9]{2})\.txt$)"));
	QString newest, second;
	int examined = 0;
	while (entries.hasNext()) {
		entries.next();
		if (++examined > 4096)
			return {{"status", "unavailable"}};
		const auto name = entries.fileName();
		const auto m = pattern.match(name);
		if (!m.hasMatch() || !QDate::fromString(m.captured(1), "yyyy-MM-dd").isValid() ||
		    !QTime::fromString(m.captured(2), "HH-mm-ss").isValid())
			continue;
		if (name > newest) {
			second = newest;
			newest = name;
		} else if (name > second) {
			second = name;
		}
	}
	const auto name = previous ? second : newest;
	if (name.isEmpty())
		return {{"status", "unavailable"}};
	auto report = analyze_obs_log_file(QDir(directory).filePath(name));
	if (report.value("status") == "analyzed")
		report["selection"] = previous ? "previous_saved" : "latest_saved";
	return report;
}

inline QString obs_log_review(const QJsonObject &report)
{
	if (report.value("status") == "unavailable")
		return "Requested saved OBS log unavailable. Select a file or paste an excerpt instead.";
	if (report.value("status") == "too_large")
		return "Log exceeds 262,144 characters or the 1 MiB file limit. Use a smaller excerpt.";
	if (report.value("status") == "unreadable")
		return "Selected log could not be read as a regular file.";
	if (report.value("status") != "analyzed")
		return "No timestamped OBS log lines recognized.";
	const auto findings = report.value("findings").toArray();
	QString out = QString("Historical log — %1 timestamped lines checked\n")
			      .arg(report.value("timestamped_lines").toInt());
	if (report.value("selection") == "latest_saved" || report.value("selection") == "previous_saved")
		out += QString("%1 saved log by session filename; not verified as the running session.\n")
			       .arg(report.value("selection") == "latest_saved" ? "Latest" : "Previous");
	if (findings.isEmpty())
		out += "No known failure signatures matched. This does not establish health.\n";
	for (const auto &v : findings) {
		const auto f = v.toObject();
		out += QString("%1 — %2 matching lines (first line %3)\n  %4\n")
			       .arg(f.value("label").toString())
			       .arg(f.value("matched_lines").toInt())
			       .arg(f.value("first_line").toInt())
			       .arg(f.value("next_check").toString());
	}
	const auto metrics = report.value("frame_metrics").toObject();
	if (!metrics.isEmpty()) {
		out += "\nFrame-loss summaries (highest reported percentage per category; not summed)\n";
		for (const auto &entry :
		     QList<QPair<QString, QString>>{{"render_lag", "Rendering lag/stalls"},
						    {"encoding_lag", "Encoding lag"},
						    {"network_drop", "Bandwidth/connection drops"}}) {
			const auto m = metrics.value(entry.first).toObject();
			if (m.isEmpty())
				continue;
			out += QString("%1: %2 frames").arg(entry.second).arg(m.value("frames").toInteger());
			if (m.contains("total_frames"))
				out += QString(" / %1").arg(m.value("total_frames").toInteger());
			out += QString(" (%1%), line %2, %3 report(s)\n")
				       .arg(m.value("reported_percent").toDouble(), 0, 'f', 1)
				       .arg(m.value("line").toInt())
				       .arg(m.value("samples").toInt());
		}
	}
	if (report.value("invalid_frame_metrics").toInt())
		out += QString("%1 inconsistent frame-loss reports ignored.\n")
			       .arg(report.value("invalid_frame_metrics").toInt());
	return out + "Heuristic historical evidence, not a root-cause verdict or current OBS state. "
		     "Raw log text is not included.";
}
} // namespace synapse
