#pragma once
#include "managed-model.hpp"
#include <QLibrary>
#include <QCryptographicHash>
#include <QProcessEnvironment>
#include <cmath>

namespace soma {
struct GpuCapacity {
	QString uuid, driver;
	qint64 totalMiB = 0, freeMiB = 0;
	bool valid() const
	{
		return uuid.startsWith("GPU-") && !driver.isEmpty() && totalMiB > 0 && freeMiB >= 0 &&
		       freeMiB <= totalMiB;
	}
};

// Single physical NVIDIA device only. No inference of device placement from
// requested layer count, no external process, no polling or hot-path call.
inline GpuCapacity readGpuCapacity()
{
	QLibrary nvml;
#ifdef Q_OS_LINUX
	nvml.setFileNameAndVersion("nvidia-ml", 1);
#elif defined(Q_OS_WIN)
	nvml.setFileName("nvml");
#else
	return {};
#endif
	using Device = void *;
	struct Memory {
		unsigned long long total, free, used;
	};
	const auto init = reinterpret_cast<int (*)()>(nvml.resolve("nvmlInit_v2"));
	const auto close = reinterpret_cast<int (*)()>(nvml.resolve("nvmlShutdown"));
	const auto count = reinterpret_cast<int (*)(unsigned *)>(nvml.resolve("nvmlDeviceGetCount_v2"));
	const auto handle =
		reinterpret_cast<int (*)(unsigned, Device *)>(nvml.resolve("nvmlDeviceGetHandleByIndex_v2"));
	const auto memory = reinterpret_cast<int (*)(Device, Memory *)>(nvml.resolve("nvmlDeviceGetMemoryInfo"));
	const auto uuid = reinterpret_cast<int (*)(Device, char *, unsigned)>(nvml.resolve("nvmlDeviceGetUUID"));
	const auto driver = reinterpret_cast<int (*)(char *, unsigned)>(nvml.resolve("nvmlSystemGetDriverVersion"));
	if (!init || !close || !count || !handle || !memory || !uuid || !driver || init() != 0)
		return {};
	unsigned n = 0;
	Device dev = nullptr;
	Memory bytes{};
	char id[128]{}, version[128]{};
	GpuCapacity result;
	if (count(&n) == 0 && n == 1 && handle(0, &dev) == 0 && dev && memory(dev, &bytes) == 0 &&
	    uuid(dev, id, sizeof id) == 0 && driver(version, sizeof version) == 0 && bytes.free <= bytes.total) {
		result = {QString::fromLatin1(id, qstrnlen(id, sizeof id)),
			  QString::fromLatin1(version, qstrnlen(version, sizeof version)),
			  qint64(bytes.total / 1048576), qint64(bytes.free / 1048576)};
	}
	close();
	return result.valid() ? result : GpuCapacity{};
}

inline QJsonObject costBinding(const ManagedModel::Config &c, const GpuCapacity &gpu)
{
	if (!gpu.valid() || c.embedding || !c.noThinking || !c.projectorPath.isEmpty() || !c.mtpDraftPath.isEmpty() ||
	    c.imageMaxTokens != 0)
		return {};
	const auto stamp = [](const QString &p) {
		const auto f = ArtifactStamp::read(p);
		if (f.canonical.isEmpty() || f.size <= 0 || f.modified < 0)
			return QJsonObject{};
		return QJsonObject{{"path", f.canonical},
				   {"size", double(f.size)},
				   {"modified_ms", double(f.modified)}};
	};
	const auto executable = stamp(c.executable), model = stamp(c.modelPath);
	if (executable.isEmpty() || model.isEmpty())
		return {};
	// Capture device/backend-related inherited settings without storing their
	// values. This is a compatibility stamp, not a cryptographic artifact audit.
	QJsonObject environment;
	const auto env = QProcessEnvironment::systemEnvironment();
	for (const auto &key : env.keys())
		if (key.startsWith("CUDA_") || key.startsWith("GGML_") || key.startsWith("LD_LIBRARY_") ||
		    key == "LD_PRELOAD" || key == "HIP_VISIBLE_DEVICES")
			environment[key] = env.value(key);
	const auto envHash = QCryptographicHash::hash(QJsonDocument(environment).toJson(QJsonDocument::Compact),
						      QCryptographicHash::Sha256)
				     .toHex();
	return {{"version", 1},          {"executable", executable},
		{"model", model},        {"gpu_uuid", gpu.uuid},
		{"driver", gpu.driver},  {"total_mib", double(gpu.totalMiB)},
		{"layers", c.gpuLayers}, {"context", c.context},
		{"threads", c.threads},  {"environment_sha256", QString::fromLatin1(envHash)}};
}

// Provisional broadcast policy, not an empirically measured safety bound.
inline constexpr qint64 protectedGpuHeadroomMiB = 1024;

struct MemoryGate {
	bool matched = false, denied = false;
	QString reason;
};

inline QByteArray readCostReceipt(const QString &path)
{
	if (path.isEmpty())
		return {};
	QFile file(path);
	if (!file.open(QIODevice::ReadOnly) || file.size() > 65536)
		return {};
	const auto bytes = file.read(65537);
	return bytes.size() <= 65536 ? bytes : QByteArray{};
}

inline MemoryGate calibratedMemoryGate(const QByteArray &bytes, const ManagedModel::Config &config,
				       const GpuCapacity &capacity, qint64 reserveMiB = protectedGpuHeadroomMiB)
{
	if (!capacity.valid() || bytes.isEmpty() || bytes.size() > 65536)
		return {};
	const auto receipt = QJsonDocument::fromJson(bytes).object();
	const auto binding = costBinding(config, capacity);
	if (binding.isEmpty() || receipt.value("admission_binding").toObject() != binding)
		return {};
	const auto memory = receipt.value("gpu_compute_memory").toObject();
	const double peak = memory.value("sampled_peak_mib").toDouble(-1);
	const double count = memory.value("observed_queries").toDouble(-1);
	if (!std::isfinite(peak) || peak <= 0 || peak > capacity.totalMiB || std::floor(peak) != peak ||
	    !std::isfinite(count) || count < 1 || std::floor(count) != count)
		return {};
	// A sampled peak is only a lower bound. Protect additional capacity
	// for broadcast workloads. Subtraction avoids an overflowing sum.
	if (reserveMiB < 0 || reserveMiB > capacity.totalMiB)
		return {true, true, "Invalid protected GPU memory reserve."};
	if (capacity.freeMiB < reserveMiB || capacity.freeMiB - reserveMiB < qint64(peak))
		return {true, true,
			QString("Calibrated model observed %1 MiB GPU memory; preserve %2 MiB broadcast headroom. Only %3 MiB free. Retry after freeing memory.")
				.arg(qint64(peak))
				.arg(reserveMiB)
				.arg(capacity.freeMiB)};
	return {true, false, {}};
}
inline MemoryGate calibratedMemoryGate(const QString &path, const ManagedModel::Config &config,
				       const GpuCapacity &capacity, qint64 reserveMiB = protectedGpuHeadroomMiB)
{
	return calibratedMemoryGate(readCostReceipt(path), config, capacity, reserveMiB);
}
} // namespace soma
