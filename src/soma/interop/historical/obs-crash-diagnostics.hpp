#pragma once
// SPDX-License-Identifier: GPL-3.0-only
// Canonical historical diagnostics SDK in Soma; keep consumer snapshots identical.
#include <QJsonArray>
#include <QJsonObject>
#include <QRegularExpression>
#include <QStringList>
#include <QFile>
#include <QFileInfo>

namespace synapse {

// Fixed component classes, never arbitrary module names or symbols.
// Classification identifies a location in a saved report, not culpability.
inline QString obs_crash_component(QString module)
{
	module.replace('\\', '/');
	module = module.section('/', -1).toLower();
	if (QStringList{"obs-browser.dll", "libcef.dll"}.contains(module))
		return "browser";
	if (QStringList{"nvwgf2umx.dll", "nvldumdx.dll", "atidxx64.dll", "amdxx64.dll", "igd10iumd64.dll",
			"igd12umd64.dll", "igc64.dll"}
		    .contains(module))
		return "graphics_driver";
	if (QStringList{"d3d11.dll", "d3d12.dll", "dxgi.dll", "libobs-d3d11.dll", "libobs-opengl.dll"}.contains(module))
		return "graphics_runtime";
	if (QStringList{"obs-nvenc.dll", "obs-qsv11.dll", "obs-amf.dll", "nvencodeapi64.dll", "amfrt64.dll"}.contains(
		    module))
		return "encoder";
	if (QStringList{"obs-ffmpeg.dll", "avcodec-61.dll", "avformat-61.dll"}.contains(module))
		return "media";
	if (QStringList{"obs.dll", "libobs.dll", "obs64.exe", "obs.exe", "obs-frontend-api.dll"}.contains(module))
		return "obs_core";
	if (QStringList{"qt6core.dll", "qt6gui.dll", "qt6widgets.dll"}.contains(module))
		return "qt";
	if (QStringList{"ntdll.dll", "kernel32.dll", "kernelbase.dll", "ucrtbase.dll", "vcruntime140.dll"}.contains(
		    module))
		return "system_runtime";
	return "other_or_unknown";
}

inline QJsonObject analyze_obs_crash(const QString &text)
{
	const QJsonObject unrecognized{{"status", "unrecognized"}, {"kind", "obs_windows_crash"}};
	if (text.size() > 262144)
		return {{"status", "too_large"}, {"kind", "obs_windows_crash"}};
	static const QRegularExpression exception(R"(^Unhandled exception: ([0-9a-fA-F]{1,8})$)");
	static const QRegularExpression version(R"(^libobs version: [0-9]+\.[0-9]+\.[0-9]+[^\r\n]*$)");
	static const QRegularExpression fault(R"(^Fault address: [0-9a-fA-F]+ \((.+)\)$)");
	static const QRegularExpression thread(R"(^Thread [0-9a-fA-F]+(?::)?(?:[ \t].*)?$)");
	static const QRegularExpression frame(R"(^(?:[0-9a-fA-F]{1,16}[ \t]+){6}([^!\r\n]+)!.+$)");
	QString category, faultComponent;
	bool obsVersion = false, inCrashed = false, header = false, sawThread = false;
	int crashedThreads = 0, frames = 0;
	QStringList components;
	const auto lines = text.split('\n');
	if (lines.isEmpty())
		return unrecognized;
	const auto first = exception.match(lines.first().trimmed());
	if (!first.hasMatch())
		return unrecognized;
	const auto code = first.captured(1).toLower();
	category = code == "c0000005"   ? "access_violation"
		   : code == "c00000fd" ? "stack_overflow"
		   : code == "80000003" ? "breakpoint"
		   : code == "e06d7363" ? "cpp_exception"
		   : code == "c000001d" ? "illegal_instruction"
					: "other_exception";
	for (const auto &raw : lines) {
		const auto line = raw.trimmed();
		if (thread.match(line).hasMatch()) {
			sawThread = true;
			inCrashed = line.endsWith("(Crashed)");
			header = false;
			if (inCrashed && ++crashedThreads > 1)
				return unrecognized;
			continue;
		}
		if (!sawThread) {
			obsVersion |= version.match(line).hasMatch();
			const auto m = fault.match(line);
			if (m.hasMatch())
				faultComponent = obs_crash_component(m.captured(1));
			continue;
		}
		if (!inCrashed)
			continue;
		if (line.simplified() == "Stack EIP Arg0 Arg1 Arg2 Arg3 Address") {
			header = true;
			continue;
		}
		if (!header)
			continue;
		const auto m = frame.match(line);
		if (m.hasMatch()) {
			++frames;
			const auto component = obs_crash_component(m.captured(1).trimmed());
			if (!components.contains(component))
				components.append(component);
		} else if (!line.isEmpty()) {
			// Do not interpret a later report section as stack frames.
			header = false;
		}
	}
	if (!obsVersion || crashedThreads != 1)
		return unrecognized;
	QJsonArray list;
	for (const auto &c : components)
		list.append(c);
	QJsonObject report{{"status", "analyzed"},
			   {"kind", "obs_windows_crash"},
			   {"exception_category", category},
			   {"crashed_thread_frames", frames},
			   {"crashed_thread_components", list}};
	if (!faultComponent.isEmpty())
		report["fault_component"] = faultComponent;
	return report;
}

inline QJsonObject analyze_obs_crash_file(const QString &path)
{
	auto error = [](const char *status) {
		return QJsonObject{{"status", status}, {"kind", "obs_windows_crash"}};
	};
	const QFileInfo info(path);
	if (!info.isAbsolute() || !info.isFile() || info.isSymLink())
		return error("unreadable");
	QFile file(path);
	if (!file.open(QIODevice::ReadOnly))
		return error("unreadable");
	if (file.size() > 1048576)
		return error("too_large");
	const auto bytes = file.read(1048577);
	if (file.error() != QFileDevice::NoError)
		return error("unreadable");
	if (bytes.size() > 1048576 || !file.atEnd())
		return error("too_large");
	if (bytes.contains('\0'))
		return error("unrecognized");
	auto text = QString::fromUtf8(bytes);
	if (!text.isEmpty() && text.front() == QChar(0xfeff))
		text.remove(0, 1);
	return analyze_obs_crash(text);
}

inline QString obs_crash_review(const QJsonObject &report)
{
	const auto status = report.value("status").toString();
	if (status == "too_large")
		return "Crash report exceeds the 1 MiB / 262,144 character limit.";
	if (status == "unreadable")
		return "Selected crash report could not be read as a regular file.";
	if (status != "analyzed")
		return "Unrecognized OBS Windows crash report. Linux core dumps and macOS reports are not supported by this parser.";
	auto label = [](QString value) {
		return value.replace('_', ' ');
	};
	QString out = "Historical OBS Windows crash report\nException category: " +
		      label(report.value("exception_category").toString()) + "\n";
	out += "Reported fault component: " + label(report.value("fault_component").toString("unknown")) + "\n";
	out += QString("Recognized crashed-thread stack frames: %1\n")
		       .arg(report.value("crashed_thread_frames").toInt());
	QStringList names;
	for (const auto &v : report.value("crashed_thread_components").toArray())
		names.append(label(v.toString()));
	out += "Components observed in crashed thread: " + (names.isEmpty() ? QString("unknown") : names.join(", ")) +
	       "\n";
	return out +
	       "Historical location evidence, not a root-cause verdict. Check the original report, matching OBS/session log and component versions locally. No raw stack, addresses, paths or thread names are included.";
}

} // namespace synapse
