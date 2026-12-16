#pragma once
#include <QByteArray>
#include <QJsonObject>
#include <QProcess>
#include <QSet>
#include <QStandardPaths>
#include <QTimer>
#include <optional>
#include <functional>
#include <limits>

namespace profile {
// Sum only the selected PID's reported compute allocations across distinct
// GPUs. Missing rows, partial data or ambiguous duplicate rows are unknown.
inline std::optional<quint64> computeMemoryMiB(const QByteArray &csv, qint64 pid)
{
	if (pid <= 0)
		return {};
	QSet<QByteArray> devices;
	quint64 sum = 0;
	for (const auto &line : csv.split('\n')) {
		if (line.trimmed().isEmpty())
			continue;
		const auto fields = line.split(',');
		if (fields.size() != 3)
			return {};
		bool pidOk = false;
		const auto rowPid = fields[0].trimmed().toLongLong(&pidOk);
		if (!pidOk || rowPid <= 0)
			return {};
		if (rowPid != pid)
			continue;
		bool memoryOk = false;
		const auto gpu = fields[1].trimmed(), value = fields[2].trimmed();
		const auto memory = value.toULongLong(&memoryOk);
		if (!memoryOk || value.startsWith('-') || !gpu.startsWith("GPU-") || devices.contains(gpu) ||
		    memory > std::numeric_limits<quint64>::max() - sum)
			return {};
		devices.insert(gpu);
		sum += memory;
	}
	return devices.isEmpty() ? std::nullopt : std::optional<quint64>(sum);
}

// Test executable only. Asynchronous, bounded, read-only queries; never
// launched in OBS or from a render/audio callback. No process enumeration
// beyond the vendor query and no unrelated process rows retained.
class GpuMemorySampler final : public QObject {
public:
	explicit GpuMemorySampler(std::function<qint64()> pid) : pid_(std::move(pid))
	{
		poll_.setInterval(250);
		deadline_.setSingleShot(true);
		connect(&poll_, &QTimer::timeout, this, [this] { sample(); });
		connect(&deadline_, &QTimer::timeout, this, [this] {
			expired_ = true;
			query_.kill();
		});
		connect(&query_, &QProcess::errorOccurred, this, [this](QProcess::ProcessError e) {
			if (e == QProcess::FailedToStart) {
				deadline_.stop();
				poll_.stop();
			}
		});
		connect(&query_, qOverload<int, QProcess::ExitStatus>(&QProcess::finished), this,
			[this](int code, QProcess::ExitStatus status) {
				deadline_.stop();
				const auto bytes = query_.readAllStandardOutput();
				query_.readAllStandardError();
				if (expired_ || code != 0 || status != QProcess::NormalExit || pid_() != sampledPid_)
					return;
				++successful_;
				if (const auto memory = computeMemoryMiB(bytes, sampledPid_)) {
					++observed_;
					if (!peak_ || *memory > *peak_)
						peak_ = memory;
				}
			});
		executable_ = QStandardPaths::findExecutable("nvidia-smi");
		if (!executable_.isEmpty())
			poll_.start();
	}
	~GpuMemorySampler() override { stop(); }
	void stop()
	{
		poll_.stop();
		deadline_.stop();
		expired_ = true;
		if (query_.state() != QProcess::NotRunning) {
			query_.kill();
			query_.waitForFinished(1000); // explicit CLI teardown only
		}
	}
	QJsonObject receipt() const
	{
		QJsonObject result{{"source", "nvidia-smi compute-apps, owned PID only"},
				   {"interval_ms", poll_.interval()},
				   {"successful_queries", successful_},
				   {"observed_queries", observed_}};
		if (peak_)
			result["sampled_peak_mib"] = double(*peak_);
		return result;
	}

private:
	void sample()
	{
		if (query_.state() != QProcess::NotRunning || (sampledPid_ = pid_()) <= 0)
			return;
		expired_ = false;
		query_.start(executable_,
			     {"--query-compute-apps=pid,gpu_uuid,used_memory", "--format=csv,noheader,nounits"});
		deadline_.start(2000);
	}
	std::function<qint64()> pid_;
	QProcess query_;
	QTimer poll_, deadline_;
	QString executable_;
	qint64 sampledPid_ = 0;
	int successful_ = 0, observed_ = 0;
	bool expired_ = false;
	std::optional<quint64> peak_;
};
} // namespace profile
