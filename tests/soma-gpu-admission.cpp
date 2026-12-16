#include "soma/managed-model.hpp"
#include "soma/interop/gpu-init-admission.hpp"
#include <QCoreApplication>
#include <QEventLoop>
#include <QTemporaryDir>
#include <QTemporaryFile>
#include <QTimer>
#include <QProcess>
#include <cstdio>
using namespace lll_gpu_init;
template<class F> static bool waitFor(F condition, int timeout)
{
	QElapsedTimer age;
	age.start();
	while (!condition() && age.elapsed() < timeout) {
		QEventLoop loop;
		QTimer::singleShot(20, &loop, &QEventLoop::quit);
		loop.exec();
	}
	return condition();
}
int main(int argc, char **argv)
{
	QCoreApplication app(argc, argv);
	if (argc != 2)
		return 1;
	QTemporaryDir dir;
	if (!dir.isValid())
		return 2;
	qputenv("LLL_GPU_INIT_LOCK_DIR", dir.path().toUtf8());
	QTemporaryFile model;
	if (!model.open() || model.write("GGUF") != 4 || !model.flush())
		return 3;
	// Another process owns the actual shared inode.
	QProcess rival;
	rival.start("flock", {"-x", dir.filePath("lll-gpu-init-v1.lock"), "sh", "-c", "echo locked; read line"});
	if (!rival.waitForReadyRead(3000) || !rival.readAllStandardOutput().contains("locked"))
		return 4;
	QFile::setPermissions(dir.filePath("lll-gpu-init-v1.lock"), QFileDevice::ReadOwner | QFileDevice::WriteOwner);
	soma::ManagedModel managed;
	soma::ManagedModel::Config cfg{QString::fromUtf8(argv[1]), model.fileName(), 1, 1024, 2, true};
	if (managed.start(cfg) || managed.running() || !managed.status().contains("busy", Qt::CaseInsensitive))
		return 5;
	cfg.gpuLayers = 0;
	if (!managed.start(cfg) || !waitFor([&] { return managed.ready(); }, 5000))
		return 6;
	managed.stop();
	if (!waitFor([&] { return !managed.running(); }, 5000))
		return 7;
	rival.write("done\n");
	rival.closeWriteChannel();
	if (!rival.waitForFinished(3000))
		return 8;
	cfg.gpuLayers = 1;
	if (!managed.start(cfg))
		return 9;
	Lease probe;
	if (probe.try_acquire() != Admission::busy)
		return 10;
	if (!waitFor([&] { return managed.ready(); }, 5000) || probe.try_acquire() != Admission::acquired)
		return 11;
	managed.stop();
	if (!waitFor([&] { return !managed.running(); }, 5000))
		return 12;
	probe.release();
	// Resource observation must run inside the existing cold-start lease,
	// not race with another plugin between a free-memory check and launch.
	int checks = 0;
	const auto gate = [&]() -> QString {
		++checks;
		Lease contender;
		if (contender.try_acquire() != Admission::busy)
			return "Missing cold admission";
		return "Measured memory insufficient";
	};
	if (probe.try_acquire() != Admission::acquired)
		return 22;
	if (managed.start(cfg, gate) || checks != 0 || managed.running())
		return 23;
	probe.release();
	if (managed.start(cfg, gate) || checks != 1 || managed.running() ||
	    managed.status() != "Measured memory insufficient")
		return 24;
	if (probe.try_acquire() != Admission::acquired)
		return 25;
	probe.release();
	cfg.gpuLayers = 0;
	if (managed.start(cfg, gate, true) || checks != 2 || managed.running() ||
	    managed.status() != "Measured memory insufficient")
		return 26;
	if (probe.try_acquire() != Admission::acquired)
		return 27;
	probe.release();
	cfg.gpuLayers = 1;
	// Read-only observers can coexist, but an exclusive loader cannot
	// acquire until both release. The existing on-disk protocol is unchanged.
	Lease firstObserver, secondObserver, loader;
	if (firstObserver.try_observe_initialization() != Admission::acquired ||
	    secondObserver.try_observe_initialization() != Admission::acquired ||
	    loader.try_acquire() != Admission::busy)
		return 18;
	// Re-requesting another mode on an already-held lease must fail,
	// not report exclusive admission on a shared observation lock.
	if (firstObserver.try_acquire() != Admission::unavailable ||
	    firstObserver.try_pressure(true) != Admission::unavailable ||
	    firstObserver.try_observe_initialization() != Admission::acquired)
		return 28;
	firstObserver.release();
	if (loader.try_acquire() != Admission::busy)
		return 19;
	secondObserver.release();
	if (loader.try_acquire() != Admission::acquired ||
	    firstObserver.try_observe_initialization() != Admission::busy)
		return 20;
	loader.release();
	if (firstObserver.try_observe_initialization() != Admission::acquired)
		return 21;
	firstObserver.release();
	Lease pressure;
	if (pressure.try_pressure() != Admission::acquired)
		return 13;
	if (managed.start(cfg) || managed.running() || !managed.status().contains("audio", Qt::CaseInsensitive))
		return 14;
	pressure.release();
	if (!managed.start(cfg))
		return 15;
	managed.shutdown();
	if (managed.running() || probe.try_acquire() != Admission::acquired)
		return 16;
	probe.release();
	soma::ManagedModel invalid;
	qputenv("LLL_GPU_INIT_LOCK_DIR", dir.filePath("absent").toUtf8());
	if (invalid.start(cfg) || invalid.running() || !invalid.status().contains("unavailable", Qt::CaseInsensitive))
		return 17;
	puts("Shared GPU cold admission: cross-process busy, CPU independence, readiness release, audio pressure, shutdown and unavailable refusal PASS");
}
