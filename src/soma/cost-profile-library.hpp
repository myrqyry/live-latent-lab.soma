#pragma once
#include "calibrated-memory.hpp"
#include <QDir>
#include <QLockFile>
#include <QSaveFile>
#include <algorithm>

namespace soma {
// Bounded local library. The old single-receipt file is accepted unchanged
// and migrated atomically only on a successful import.
class CostProfileLibrary {
public:
	static constexpr int maxProfiles = 32;
	static constexpr qint64 maxBytes = 32 * 65536 + 4096;
	explicit CostProfileLibrary(QString path) : path_(std::move(path)) {}
	bool exists() const { return !path_.isEmpty() && QFileInfo::exists(path_); }
	int count() const
	{
		QJsonArray rows;
		return load(rows) ? int(rows.size()) : -1;
	}
	MemoryGate gate(const ManagedModel::Config &config, const GpuCapacity &capacity) const
	{
		QJsonArray rows;
		if (!load(rows))
			return {};
		MemoryGate best;
		for (const auto row : rows) {
			auto result = calibratedMemoryGate(QJsonDocument(row.toObject()).toJson(QJsonDocument::Compact),
							   config, capacity);
			if (result.matched && (!best.matched || result.denied))
				best = std::move(result);
		}
		return best;
	}
	struct Alternative {
		ManagedModel::Config config;
		qint64 sampledPeakMiB;
	};
	// Only offer exact measured reductions for the selected weights/runtime.
	// No quality or throughput inference from requested GPU layer counts.
	QVector<Alternative> alternatives(const ManagedModel::Config &selected, const GpuCapacity &capacity,
					  bool otherGpuRunning = false) const
	{
		QVector<Alternative> result;
		QJsonArray rows;
		if (!capacity.valid() || !load(rows) || !gate(selected, capacity).denied)
			return result;
		for (const auto entry : rows) {
			const auto row = entry.toObject();
			const auto binding = row.value("admission_binding").toObject();
			auto candidate = selected;
			candidate.context = binding.value("context").toInt(-1);
			candidate.gpuLayers = binding.value("layers").toInt(-1);
			if (candidate.context < 512 || candidate.context > selected.context ||
			    candidate.gpuLayers < 0 || candidate.gpuLayers > selected.gpuLayers ||
			    (candidate.context == selected.context && candidate.gpuLayers == selected.gpuLayers) ||
			    (otherGpuRunning && candidate.gpuLayers > 0))
				continue;
			const auto gate = calibratedMemoryGate(QJsonDocument(row).toJson(QJsonDocument::Compact),
							       candidate, capacity);
			if (gate.matched && !gate.denied)
				result.append({candidate, qint64(peak(row))});
		}
		// Preserve context first, then requested offload. These are preference
		// ordering rules, not measured model quality or performance rankings.
		std::sort(result.begin(), result.end(), [](const Alternative &a, const Alternative &b) {
			if (a.config.context != b.config.context)
				return a.config.context > b.config.context;
			return a.config.gpuLayers > b.config.gpuLayers;
		});
		return result;
	}
	QString importReceipt(const QByteArray &bytes, const ManagedModel::Config &config, const GpuCapacity &capacity)
	{
		if (path_.isEmpty())
			return "Calibration storage unavailable.";
		if (!calibratedMemoryGate(bytes, config, capacity).matched)
			return "Calibration does not match this model, runtime, settings and GPU, or memory evidence is unavailable.";
		const auto incoming = QJsonDocument::fromJson(bytes).object();
		if (!QDir().mkpath(QFileInfo(path_).absolutePath()))
			return "Cannot create calibration directory.";
		QLockFile lock(path_ + ".lock");
		if (!lock.tryLock(0))
			return "Calibration library is busy.";
		QJsonArray rows;
		if (!load(rows))
			return "Invalid calibration library; original preserved.";
		for (qsizetype i = 0; i < rows.size(); ++i) {
			const auto old = rows[i].toObject();
			if (old.value("admission_binding") != incoming.value("admission_binding"))
				continue;
			// Never reduce the recorded maximum on a repeat import.
			// Keep the entire receipt that supplied the larger observation.
			if (peak(old) >= peak(incoming))
				return {};
			rows[i] = incoming;
			return save(rows);
		}
		if (rows.size() >= maxProfiles)
			return "Calibration library is full (32 configurations).";
		rows.append(incoming);
		return save(rows);
	}
	bool clear()
	{
		if (!exists())
			return true;
		QLockFile lock(path_ + ".lock");
		return lock.tryLock(0) && (!exists() || QFile::remove(path_));
	}

private:
	static double peak(const QJsonObject &row)
	{
		return row.value("gpu_compute_memory").toObject().value("sampled_peak_mib").toDouble(-1);
	}
	static bool validRow(const QJsonObject &row)
	{
		const auto binding = row.value("admission_binding").toObject();
		const auto n = peak(row);
		const auto observed = row.value("gpu_compute_memory").toObject().value("observed_queries").toDouble(-1);
		const auto total = binding.value("total_mib").toDouble(-1);
		return binding.value("version").toInt() == 1 && std::isfinite(n) && n > 0 && n <= total &&
		       std::floor(n) == n && std::isfinite(observed) && observed >= 1 &&
		       std::floor(observed) == observed &&
		       QJsonDocument(row).toJson(QJsonDocument::Compact).size() <= 65536;
	}
	bool load(QJsonArray &rows) const
	{
		if (!exists())
			return true;
		if (QFileInfo(path_).isSymLink())
			return false;
		QFile f(path_);
		if (!f.open(QIODevice::ReadOnly) || f.size() > maxBytes)
			return false;
		const auto bytes = f.read(maxBytes + 1);
		if (bytes.size() > maxBytes)
			return false;
		QJsonParseError error;
		const auto doc = QJsonDocument::fromJson(bytes, &error);
		if (error.error != QJsonParseError::NoError || !doc.isObject())
			return false;
		const auto obj = doc.object();
		if (obj.contains("profiles")) {
			if (obj.value("library_version").toInt() != 1 || !obj.value("profiles").isArray())
				return false;
			rows = obj.value("profiles").toArray();
		} else {
			rows.append(obj);
		}
		if (rows.size() > maxProfiles)
			return false;
		for (qsizetype i = 0; i < rows.size(); ++i) {
			const auto row = rows[i].toObject();
			if (!validRow(row))
				return false;
			for (qsizetype j = 0; j < i; ++j)
				if (rows[j].toObject().value("admission_binding") == row.value("admission_binding"))
					return false;
		}
		return true;
	}
	QString save(const QJsonArray &rows)
	{
		const auto bytes = QJsonDocument(QJsonObject{{"library_version", 1}, {"profiles", rows}})
					   .toJson(QJsonDocument::Compact);
		QSaveFile file(path_);
		if (bytes.size() > maxBytes || !file.open(QIODevice::WriteOnly) ||
		    !file.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner) ||
		    file.write(bytes) != bytes.size() ||
		    !file.commit())
			return "Could not save calibration library.";
		return {};
	}
	QString path_;
};
} // namespace soma
