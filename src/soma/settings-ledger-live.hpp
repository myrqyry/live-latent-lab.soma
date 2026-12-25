#pragma once
#include "settings-ledger.hpp"
#include <QCryptographicHash>
#include <QFile>
#include <QJsonArray>
#include <QJsonObject>
#include <QSysInfo>
#include <QThread>
#include <cmath>

namespace soma {
// Stable, non-secret facts for the settings ledger. Host identity is hashed
// so stored snapshots do not expose the machine hostname.
struct LiveLedgerMachine {
	QString host;
	QString architecture;
	QString cpu;
	int logicalProcessors = 0;
	double ramGiB = 0;
	QJsonArray gpus;
};

// Control-thread OBS configuration observations. Live show state, counters,
// logs and explicitly selected diagnostics are deliberately not included.
struct LiveLedgerObs {
	QString version;
	QString profile;
	QString sceneCollection;
	QJsonObject video;
	QJsonObject audio;
	QJsonArray scenes;
};

namespace live_detail {
inline QByteArray read_bounded_local_file(const QString &path, qint64 maxBytes)
{
	QFile file(path);
	if (!file.open(QIODevice::ReadOnly))
		return {};
	return file.read(maxBytes);
}

inline QString linux_cpu_model()
{
	for (const auto &line : read_bounded_local_file(QStringLiteral("/proc/cpuinfo"), 65536).split('\n')) {
		if (!line.startsWith("model name"))
			continue;
		const int colon = line.indexOf(':');
		if (colon < 0)
			continue;
		const auto value = QString::fromUtf8(line.mid(colon + 1)).trimmed();
		if (!value.isEmpty() && value.size() <= 128)
			return value;
	}
	return {};
}

inline double linux_ram_gib()
{
	for (const auto &line : read_bounded_local_file(QStringLiteral("/proc/meminfo"), 16384).split('\n')) {
		if (!line.startsWith("MemTotal:"))
			continue;
		const auto fields = line.simplified().split(' ');
		bool ok = false;
		const double kilobytes = fields.value(1).toDouble(&ok);
		if (!ok || kilobytes <= 0 || !std::isfinite(kilobytes))
			return 0;
		const double gib = kilobytes / 1024.0 / 1024.0;
		return std::round(gib * 10.0) / 10.0;
	}
	return 0;
}

inline QString hashed_host_identity()
{
	auto raw = QSysInfo::machineUniqueId();
	if (raw.isEmpty())
		raw = QSysInfo::machineHostName().toUtf8();
	if (raw.isEmpty())
		return QStringLiteral("host-unknown");
	const auto digest = QCryptographicHash::hash(raw, QCryptographicHash::Sha256).toHex();
	return QStringLiteral("host-") + QString::fromLatin1(digest.left(16));
}
} // namespace live_detail

inline QJsonObject live_ledger_machine_json(const LiveLedgerMachine &machine)
{
	QJsonObject out;
	if (!machine.host.isEmpty())
		out.insert(QStringLiteral("host"), machine.host);
	out.insert(QStringLiteral("architecture"), machine.architecture);
	out.insert(QStringLiteral("cpu"), machine.cpu);
	out.insert(QStringLiteral("logicalProcessors"), machine.logicalProcessors);
	if (std::isfinite(machine.ramGiB) && machine.ramGiB > 0)
		out.insert(QStringLiteral("ramGiB"), machine.ramGiB);
	out.insert(QStringLiteral("gpus"), machine.gpus);
	return out;
}

inline QJsonObject live_ledger_obs_json(const LiveLedgerObs &obs)
{
	QJsonObject out;
	if (!obs.version.isEmpty())
		out.insert(QStringLiteral("version"), obs.version);
	if (!obs.profile.isEmpty())
		out.insert(QStringLiteral("profile"), obs.profile);
	if (!obs.sceneCollection.isEmpty())
		out.insert(QStringLiteral("scene_collection"), obs.sceneCollection);
	out.insert(QStringLiteral("video"), obs.video);
	out.insert(QStringLiteral("audio"), obs.audio);
	out.insert(QStringLiteral("scenes"), obs.scenes);
	return out;
}

// Stable ledger content for a live OBS session. Only audio input routing/gain
// settings are taken from the production snapshot; broadcast activity,
// performance, logs, recording health and media probes are diagnostics and
// excluded by construction.
inline QJsonObject build_live_ledger_inventory(const QJsonObject &productionSnapshot, const LiveLedgerMachine &machine,
					       const LiveLedgerObs &obs)
{
	QJsonObject inventory;
	inventory.insert(QStringLiteral("machine"), live_ledger_machine_json(machine));
	inventory.insert(QStringLiteral("obs"), live_ledger_obs_json(obs));
	if (productionSnapshot.value(QStringLiteral("audio_inputs")).isArray())
		inventory.insert(QStringLiteral("audio_inputs"),
				 productionSnapshot.value(QStringLiteral("audio_inputs")));
	return inventory;
}

inline LiveLedgerMachine collect_live_ledger_machine()
{
	LiveLedgerMachine machine;
	machine.host = live_detail::hashed_host_identity();
	machine.architecture = QSysInfo::currentCpuArchitecture();
	if (machine.architecture.isEmpty())
		machine.architecture = QStringLiteral("unknown");
	machine.cpu = live_detail::linux_cpu_model();
	if (machine.cpu.isEmpty())
		machine.cpu = machine.architecture;
	machine.logicalProcessors = qMax(1, QThread::idealThreadCount());
	machine.ramGiB = live_detail::linux_ram_gib();
	return machine;
}
} // namespace soma
