#include "soma/synapse.hpp"
#include <QCoreApplication>
#include <QEventLoop>
#include <QTimer>
#include <QTcpServer>
#include <cstdio>
#include <QTemporaryFile>
#include <QDir>

int main(int argc, char **argv)
{
	QCoreApplication app(argc, argv);
	int reads = 0;
	soma::Synapse runtime([&](soma::Family family, const soma::Endpoint &endpoint) {
		return std::optional<soma::Observation>{
			{family, endpoint.channel, endpoint.kind, "fixture speech", static_cast<uint64_t>(++reads)}};
	});
	if (argc == 3) {
		QEventLoop loop;
		QString response, error;
		QTimer timer;
		timer.setSingleShot(true);
		QObject::connect(&timer, &QTimer::timeout, &loop, &QEventLoop::quit);
		if (!runtime.chat(
			    QString::fromUtf8(argv[1]).toUShort(), QString::fromUtf8(argv[2]), "Reply with Hello.",
			    [&](QString text, QString failure) {
				    response = text;
				    error = failure;
				    loop.quit();
			    },
			    qEnvironmentVariable("SOMA_TEST_GENERATION_KEY")))
			return 9;
		timer.start(90000);
		loop.exec();
		fprintf(stderr, "Independent Synapse model response: %s; error: %s\n", qPrintable(response),
			qPrintable(error));
		return timer.isActive() && error.isEmpty() && response.contains("hello", Qt::CaseInsensitive) ? 0 : 10;
	}
	soma::Endpoint mic{"mic", "Microphone", "transcript", true, false};
	if (runtime.running() || reads || !runtime.evidence().isEmpty())
		return 1;
	if (!runtime.startPerception({}, mic) || reads != 1 || !runtime.evidence().isEmpty())
		return 2;
	QEventLoop loop;
	QTimer::singleShot(1300, &loop, &QEventLoop::quit);
	loop.exec();
	if (reads < 2 || runtime.evidence().isEmpty() ||
	    runtime.evidence().first().toObject().value("text") != "fixture speech")
		return 3;
	auto revision = runtime.contextRevision();
	runtime.stopPerception();
	if (runtime.running() || !runtime.evidence().isEmpty() || runtime.contextRevision() == revision)
		return 4;
	{
		const auto prior = reads;
		const auto discover = [&] {
			soma::Perception inventory;
			inventory.sound = {true,
					   {mic,
					    {"disabled", "Disabled", "transcript", false, false},
					    {"ambiguous", "Ambiguous", "classification", true, true}}};
			inventory.sight = {true, {{"hand", "Camera", "hand", true, false}}};
			return inventory;
		};
		const auto result = runtime.readPerception("Sound", discover);
		const auto rows = result.value("observations").toArray();
		if (runtime.running() || reads != prior + 1 || rows.size() != 1 ||
		    rows.first().toObject().value("channel") != "mic" || result.value("status") != "received" ||
		    !runtime.evidence().isEmpty())
			return 90;
		const auto both = runtime.readPerception("Both", discover);
		if (both.value("observations").toArray().size() != 2 || reads != prior + 3 || runtime.running())
			return 91;
		if (runtime.readPerception("Visual", discover).value("status") != "unavailable")
			return 92;
		int visualReads = 0;
		runtime.setVisualReader([&] {
			++visualReads;
			return QJsonObject{{"family", "Visual"},
					   {"status", "received"},
					   {"rgb", QJsonArray{255, 0, 0}}};
		});
		const auto visual = runtime.readPerception("Visual", discover);
		if (visual.value("rgb").toArray() != QJsonArray{255, 0, 0} || visualReads != 1 || reads != prior + 3)
			return 93;
		runtime.readPerception("Both", discover);
		if (visualReads != 1)
			return 94;
		const auto beforeVisual = runtime.contextRevision();
		runtime.visualSelectionChanged();
		if (runtime.contextRevision() == beforeVisual)
			return 95;
		runtime.setVisualReader({});
	}
	QTcpServer server;
	if (!server.listen(QHostAddress::LocalHost))
		return 5;
	bool called = false;
	if (!runtime.chat(server.serverPort(), "fixture", "hello", [&](QString, QString) { called = true; }, {}) ||
	    !runtime.chatBusy() || runtime.chat(server.serverPort(), "fixture", "second", [](QString, QString) {}, {}))
		return 6;
	if (!runtime.startPerception({}, mic) ||
	    !runtime.retrieve(server.serverPort(), "fixture", "notes", "query",
			      [&](QJsonObject, QString) { called = true; }) ||
	    !runtime.search(server.serverPort(), "fixture", "notes", "query",
			    [&](QJsonObject, QString) { called = true; }) ||
	    !runtime.retrievalBusy() || !runtime.memoryBusy())
		return 7;
	runtime.cancelChat();
	if (!runtime.chatStream(server.serverPort(), "fixture", "hello", {}, [&](QString, QString) { called = true; },
				{}) ||
	    !runtime.chatBusy() || runtime.chat(server.serverPort(), "fixture", "second", [](QString, QString) {}, {}))
		return 11;
	if (!runtime.configurePeer(server.serverPort(), "fixture", "fixture") || !runtime.submitPeer("peer").isEmpty())
		return 12;
	runtime.cancelChat();
	QTemporaryFile model;
	if (!model.open() || model.write("GGUF", 4) != 4 || !model.flush())
		return 13;
	auto fixture = QDir(QCoreApplication::applicationDirPath()).filePath("soma-managed-test");
#ifdef Q_OS_WIN
	fixture += ".exe";
#endif
#ifdef __linux__
	QTemporaryDir gpuLockDir;
	if (!gpuLockDir.isValid())
		return 40;
	qputenv("LLL_GPU_INIT_LOCK_DIR", gpuLockDir.path().toUtf8());
#endif
	soma::ManagedModel::Config config{fixture, model.fileName(), 1, 1024, 2, false};
	if (!runtime.startManaged(config))
		return 14;
	config.embedding = true;
	if (runtime.startManaged(config))
		return 15;
	config.gpuLayers = 0;
	if (!runtime.startManaged(config))
		return 16;
	QElapsedTimer readyDeadline;
	readyDeadline.start();
	while (!runtime.embeddingModel().ready() && readyDeadline.elapsed() < 5000) {
		QTimer::singleShot(20, &loop, &QEventLoop::quit);
		loop.exec();
	}
	if (!runtime.embeddingModel().ready())
		return 17;
	bool embedded = false;
	if (!runtime.embedManaged("hello", [&](QJsonObject result, QString error) {
		    embedded = error.isEmpty() &&
			       result.value("data").toArray().first().toObject().value("embedding").toArray().size() ==
				       3;
		    loop.quit();
	    }))
		return 18;
	QTimer::singleShot(3000, &loop, &QEventLoop::quit);
	loop.exec();
	if (!embedded)
		return 19;
	runtime.shutdown();
	if (runtime.embeddingModel().running() || runtime.managed().running())
		return 20;
	const auto stopped = reads;
	QTimer::singleShot(1200, &loop, &QEventLoop::quit);
	loop.exec();
	if (called || runtime.chatBusy() || runtime.retrievalBusy() || runtime.memoryBusy() || runtime.running() ||
	    reads != stopped || !runtime.evidence().isEmpty() || runtime.startPerception({}, mic) ||
	    runtime.chat(server.serverPort(), "fixture", "hello", [](QString, QString) {}, {}))
		return 8;
	puts("Synapse: no-widget perception, bounded admission and shutdown PASS");
	return 0;
}
