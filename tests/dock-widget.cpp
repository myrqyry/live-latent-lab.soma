#include <QListWidget>
#include <QAction>
#include "native-dock-widget.hpp"
#include "agent-memory-fixture.hpp"
#include "workspace-navigation.hpp"
#include <QApplication>
#include <QDockWidget>
#include <QMainWindow>
#include <QPalette>
#include <QFontMetrics>
#include <QKeyEvent>
#include <QClipboard>
#include <QSplitter>
#include <QDoubleSpinBox>
#include <QToolButton>
#include <QScrollArea>
#include <QEventLoop>
#include <QDir>
#include <QTemporaryFile>
#include <QTemporaryDir>
#include <QTcpServer>
#include <QTcpSocket>
#include <QThread>
#include <cstdio>
#include "test-diagnostics.hpp"

int main(int argc, char **argv)
{
	if (argc == 6 && QString::fromUtf8(argv[1]) == "--managed-omni")
		QApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
	QApplication app(argc, argv);
	// Real managed GPU provider, disposable Qt host and actual file dialogs.
	// No OBS stream, audio playback, live profile mutation or model download.
	if (argc == 6 && QString::fromUtf8(argv[1]) == "--managed-omni") {
		QTemporaryDir dir;
		if (!dir.isValid())
			return 1;
		auto runtime =
			std::make_shared<soma::Synapse>(SomaPerceptionWidget::Read{}, dir.filePath("profiles.json"));
		SomaDockWidget dock(
			"Current scene", "No scene", "Refresh", [] { return QString(); }, [] { return QString(); }, {},
			{}, runtime);
		dock.resize(460, 720);
		dock.show();
		auto wait = [&](std::function<bool()> ready, int ms) {
			QElapsedTimer age;
			age.start();
			while (!ready() && age.elapsed() < ms) {
				QEventLoop loop;
				QTimer::singleShot(25, &loop, &QEventLoop::quit);
				loop.exec();
			}
			return ready();
		};
		soma::ManagedModel::Config config{argv[2], argv[3], 99, 4096, 4, true, false, argv[4]};
		if (!runtime->startManaged(config) || !wait([&] { return runtime->managed().ready(); }, 60000)) {
			fprintf(stderr, "Omni startup: %s\n", qPrintable(runtime->managed().status()));
			return 2;
		}
		auto *tabs = dock.findChild<QTabWidget *>("soma-workspaces");
		auto *composer = dock.findChild<QPlainTextEdit *>("soma-copilot-composer");
		auto *send = dock.findChild<QPushButton *>("soma-copilot-send");
		auto *tools = dock.findChild<QCheckBox *>("soma-copilot-tools");
		if (!tabs || !composer || !send || !tools || !runtime->managed().target()->media.speech) {
			fprintf(stderr, "Omni widgets/capabilities missing: %d %d %d %d %d\n", bool(tabs),
				bool(composer), bool(send), bool(tools), runtime->managed().target()->media.speech);
			return 3;
		}
		tools->setChecked(false);
		if (!somaSelectView(tabs, "Soma Stagehand")) {
			fprintf(stderr, "Omni Copilot workspace not found\n");
			return 15;
		}
		composer->setPlainText("Reply exactly: The violet robot drinks tea.");
		if (!wait([&] { return send->isEnabled(); }, 3000))
			return 4;
		send->click();
		if (!composer->toPlainText().isEmpty()) {
			fprintf(stderr, "Omni send not admitted: %s\n", qPrintable(send->text()));
			return 4;
		}
		fprintf(stderr, "Omni text request admitted\n");
		if (!wait(
			    [&] {
				    return !runtime->chatBusy() &&
					   dock.findChild<QPushButton *>("soma-copilot-save-voice");
			    },
			    90000)) {
			for (auto *label : dock.findChildren<QLabel *>("soma-copilot-message"))
				fprintf(stderr, "Omni reply: %s\n", qPrintable(label->text()));
			return 5;
		}
		auto *voice = dock.findChild<QPushButton *>("soma-copilot-save-voice");
		if (!voice->isVisible() || !voice->isEnabled())
			return 6;
		const auto destination = QDir(QString::fromUtf8(argv[5])).filePath("copilot-actual-voice.wav");
		if (QFileInfo::exists(destination))
			return 7;
		QTimer dialog;
		dialog.setInterval(50);
		QObject::connect(&dialog, &QTimer::timeout, &dock, [&] {
			if (auto *file = qobject_cast<QFileDialog *>(QApplication::activeModalWidget())) {
				file->selectFile(destination);
				QMetaObject::invokeMethod(file, "accept", Qt::QueuedConnection);
				dialog.stop();
			}
		});
		QTimer::singleShot(5000, &dialog, [&] {
			if (!dialog.isActive())
				return;
			if (auto *file = qobject_cast<QFileDialog *>(QApplication::activeModalWidget()))
				file->reject();
		});
		dialog.start();
		voice->click();
		dialog.stop();
		if (!wait([&] { return !runtime->chatBusy() && QFileInfo::exists(destination); }, 90000)) {
			fprintf(stderr, "Voice UI: %s\n", qPrintable(voice->text()));
			return 8;
		}
		QFile wav(destination);
		if (!wav.open(QIODevice::ReadOnly) || !soma::valid_speech_wav(wav.readAll()))
			return 9;
		if (!somaSelectView(tabs, "Generate"))
			return 10;
		auto *managed = dock.findChild<QCheckBox *>("soma-use-managed");
		if (!managed)
			return 11;
		managed->setChecked(true);
		auto *transcribe = dock.findChild<QPushButton *>("soma-transcribe-media");
		auto *response = dock.findChild<QPlainTextEdit *>("soma-generation-result");
		if (!transcribe || !response || !wait([&] { return transcribe->isEnabled(); }, 3000))
			return 11;
		const auto mango = QDir(QString::fromUtf8(argv[5])).filePath("mango.wav");
		if (!QFileInfo::exists(mango))
			return 12;
		QTimer open;
		open.setInterval(50);
		QObject::connect(&open, &QTimer::timeout, &dock, [&] {
			if (auto *file = qobject_cast<QFileDialog *>(QApplication::activeModalWidget())) {
				file->selectFile(mango);
				QMetaObject::invokeMethod(file, "accept", Qt::QueuedConnection);
				open.stop();
			}
		});
		QTimer::singleShot(5000, &open, [&] {
			if (auto *file = qobject_cast<QFileDialog *>(QApplication::activeModalWidget()))
				file->reject();
		});
		open.start();
		transcribe->click();
		open.stop();
		if (!wait(
			    [&] {
				    return !runtime->chatBusy() &&
					   response->toPlainText().contains("mango", Qt::CaseInsensitive);
			    },
			    90000)) {
			fprintf(stderr, "ASR UI: %s\n", qPrintable(response->toPlainText()));
			return 13;
		}
		runtime->stopManaged();
		const auto stopped = wait([&] { return !runtime->managed().running(); }, 5000);
		fprintf(stderr, "REAL_OMNI_DOCK voice_bytes=%lld ASR=%s stopped=%d\n",
			static_cast<long long>(QFileInfo(destination).size()), qPrintable(response->toPlainText()),
			stopped);
		return stopped ? 0 : 14;
	}

	// Opt-in actual loopback provider test: disposable Qt dock/runtime,
	// synthetic text only, no OBS session, no model start or download.
	if (argc == 4 && QString::fromUtf8(argv[1]) == "--external-chat") {
		QTemporaryDir dir;
		if (!dir.isValid())
			return 1;
		auto runtime = std::make_shared<soma::Synapse>(
			SomaPerceptionWidget::Read{}, dir.filePath("profiles.json"), dir.filePath("agents.json"));
		SomaDockWidget dock(
			"Current scene", "No scene", "Refresh", [] { return QString(); }, [] { return QString(); }, {},
			{}, runtime);
		dock.resize(350, 550);
		dock.show();
		app.processEvents();
		auto *tabs = dock.findChild<QTabWidget *>("soma-workspaces");
		auto *port = dock.findChild<QSpinBox *>("soma-generation-port");
		auto *model = dock.findChild<QLineEdit *>("soma-generation-model");
		auto *handoff = dock.findChild<QPushButton *>("soma-server-external");
		auto *provider = dock.findChild<QComboBox *>("soma-copilot-provider");
		auto *composer = dock.findChild<QPlainTextEdit *>("soma-copilot-composer");
		auto *send = dock.findChild<QPushButton *>("soma-copilot-send");
		if (!tabs || !port || !model || !handoff || !provider || !composer || !send ||
		    !somaSelectView(tabs, "Connections"))
			return 2;
		const auto requestedPort = QString::fromUtf8(argv[2]).toUShort();
		if (!requestedPort)
			return 3;
		port->setValue(requestedPort);
		model->setText(QString::fromUtf8(argv[3]));
		if (!handoff->isEnabled())
			return 4;
		handoff->click();
		composer->setPlainText("Reply with exactly the single word MARIGOLD, without punctuation.");
		if (tabs->currentIndex() != 0 || provider->currentIndex() != 1 || !send->isEnabled() ||
		    runtime->managed().running())
			return 5;
		send->click();
		QElapsedTimer elapsed;
		elapsed.start();
		while (runtime->chatBusy() && elapsed.elapsed() < 95000) {
			QEventLoop loop;
			QTimer::singleShot(25, &loop, &QEventLoop::quit);
			loop.exec();
		}
		const auto labels = dock.findChildren<QLabel *>("soma-copilot-message");
		const auto answer = labels.size() >= 2 ? labels.last()->text() : QString();
		const bool ok = !runtime->chatBusy() &&
				answer.trimmed().compare("MARIGOLD", Qt::CaseInsensitive) == 0 &&
				!runtime->managed().running();
		fprintf(stderr, "REAL_COPILOT external=%d model=%s elapsed_ms=%lld reply=%s PASS=%d\n",
			provider->currentIndex() == 1, qPrintable(model->text()),
			static_cast<long long>(elapsed.elapsed()), qPrintable(answer), ok);
		return ok ? 0 : 6;
	}

	{
		QWidget parent;
		QPlainTextEdit raw(&parent);
		raw.setPlainText("{}");
		SomaMcpFields fields(&raw, &parent);
		fields.setSchema(QJsonDocument::fromJson(R"({
			"type":"object","required":["text"],
			"properties":{
				"text":{"type":"string"},
				"count":{"type":"integer"},
				"ratio":{"type":"number"},
				"enabled":{"type":"boolean"},
				"mode":{"type":"string","enum":["fast","slow"]},
				"nested":{"type":"object"},
				"union":{"type":["string","null"]}
			}})")
					 .object());
		auto *count = fields.findChild<QLineEdit *>("soma-mcp-field-count");
		auto *countSet = fields.findChild<QCheckBox *>("soma-mcp-include-count");
		auto *enabled = fields.findChild<QComboBox *>("soma-mcp-field-enabled");
		auto *enabledSet = fields.findChild<QCheckBox *>("soma-mcp-include-enabled");
		auto *mode = fields.findChild<QComboBox *>("soma-mcp-field-mode");
		auto *modeSet = fields.findChild<QCheckBox *>("soma-mcp-include-mode");
		auto *ratio = fields.findChild<QLineEdit *>("soma-mcp-field-ratio");
		auto *ratioSet = fields.findChild<QCheckBox *>("soma-mcp-include-ratio");
		if (!count || !countSet || !enabled || !enabledSet || !mode || !modeSet || !ratio || !ratioSet ||
		    fields.findChild<QWidget *>("soma-mcp-field-nested") ||
		    fields.findChild<QWidget *>("soma-mcp-field-union"))
			SOMA_TEST_FAIL(202);
		raw.setPlainText(R"({"nested":{"keep":true},"text":"original"})");
		countSet->setChecked(true);
		count->setText("2.5");
		if (fields.validInput() ||
		    QJsonDocument::fromJson(raw.toPlainText().toUtf8()).object().contains("count"))
			SOMA_TEST_FAIL(203);
		count->setText("12");
		if (!fields.validInput())
			SOMA_TEST_FAIL(204);
		enabledSet->setChecked(true);
		enabled->setCurrentIndex(enabled->findData(false));
		modeSet->setChecked(true);
		mode->setCurrentIndex(mode->findData("slow"));
		ratioSet->setChecked(true);
		ratio->setText("-0.125");
		auto object = QJsonDocument::fromJson(raw.toPlainText().toUtf8()).object();
		if (object.value("count") != 12 || object.value("ratio") != -0.125 ||
		    object.value("enabled") != false || object.value("mode") != "slow" ||
		    object.value("nested").toObject().value("keep") != true)
			SOMA_TEST_FAIL(205);
		raw.setPlainText(R"({"count":7,"mode":"fast","nested":{"keep":true}})");
		if (count->text() != "7" || mode->currentData() != "fast" || enabledSet->isChecked())
			SOMA_TEST_FAIL(206);
		countSet->setChecked(false);
		object = QJsonDocument::fromJson(raw.toPlainText().toUtf8()).object();
		if (object.contains("count") || !object.contains("nested"))
			SOMA_TEST_FAIL(207);
		raw.setPlainText("{");
		if (mode->isEnabled() || countSet->isEnabled())
			SOMA_TEST_FAIL(208);
	}
	const auto pressEnter = [](QLineEdit *field) {
		QKeyEvent key(QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier);
		QApplication::sendEvent(field, &key);
	};
	QMainWindow main;
	QString value;
	QString inputs = "<b>Perception endpoint</b>";
	uint64_t reads = 0;
	std::string soundClass = "Music (score 0.7)";
	auto discover = [] {
		soma::Perception result;
		result.sound.valid = true;
		result.sound.rows.push_back({"mic", "Microphone", "transcript", true, false});
		return result;
	};
	auto read = [&](soma::Family family, const soma::Endpoint &endpoint) -> std::optional<soma::Observation> {
		return soma::Observation{family, endpoint.channel, endpoint.kind,
					 endpoint.kind == "classification" ? soundClass : "<b>spoken</b>", ++reads};
	};
	auto *content = new SomaDockWidget(
		"Current scene", "No scene", "Refresh", [&] { return value; }, [&] { return inputs; }, discover, read);
	auto *dock = new QDockWidget("Scene inspector", &main);
	dock->setWidget(content);
	main.addDockWidget(Qt::RightDockWidgetArea, dock);
	main.resize(500, 300);
	main.show();
	app.processEvents();
	auto *label = content->findChild<QLabel *>("soma-current-scene");
	auto *refresh = content->findChild<QPushButton *>("soma-refresh");
	if (!label || !refresh || label->text() != "No scene")
		SOMA_TEST_FAIL(1);
	value = "<b>Literal scene name, not HTML</b>";
	refresh->click();
	auto *perception = content->findChild<QPlainTextEdit *>("soma-perception-inputs");
	if (!perception || !perception->isReadOnly() || perception->toPlainText() != inputs)
		SOMA_TEST_FAIL(8);
	if (label->text() != value || label->textFormat() != Qt::PlainText || !label->wordWrap())
		SOMA_TEST_FAIL(2);
	auto *tabs = content->findChild<QTabWidget *>();
	if (!tabs || tabs->count() != 5 || tabs->tabText(0) != "Stagehand" || tabs->tabText(1) != "Workflows" ||
	    tabs->tabText(2) != "Create" || tabs->tabText(3) != "Context & Tools" || tabs->tabText(4) != "Setup")
		SOMA_TEST_FAIL(9);
	auto *stagehandTitle = content->findChild<QLabel *>("soma-stagehand-title");
	auto *stagehandGreeting = content->findChild<QLabel *>("soma-stagehand-greeting");
	if (!stagehandTitle || stagehandTitle->text() != "Soma" || !stagehandGreeting ||
	    stagehandGreeting->text() != "Soma Stagehand" || stagehandTitle->toolTip() != "Soma Stagehand" ||
	    somaCurrentView(tabs) != "Soma Stagehand" || tabs->tabToolTip(0) != "Soma Stagehand")
		SOMA_TEST_FAIL(361);
	// Cold-start navigation stays anchored and offers a direct setup route.
	auto *setupBanner = content->findChild<QPushButton *>("soma-copilot-banner-setup");
	if (!setupBanner || !setupBanner->isVisible() || !setupBanner->isEnabled())
		SOMA_TEST_FAIL(301);
	const auto chatY = tabs->geometry().y();
	setupBanner->click();
	app.processEvents();
	if (tabs->currentIndex() != 4 || somaCurrentView(tabs) != "Models" || tabs->geometry().y() != chatY)
		SOMA_TEST_FAIL(302);
	auto *emptyStart = content->findChild<QPushButton *>("soma-model-start");
	if (!emptyStart || emptyStart->isEnabled())
		SOMA_TEST_FAIL(303);
	auto *startHint = content->findChild<QLabel *>("soma-model-start-hint");
	auto *emptyExe = content->findChild<QLineEdit *>("soma-model-executable");
	auto *emptyModel = content->findChild<QLineEdit *>("soma-model-path");
	if (!startHint || !emptyExe || !emptyModel || !startHint->isVisible() ||
	    !startHint->text().contains("llama-server") || !startHint->text().contains("GGUF") ||
	    startHint->textFormat() != Qt::PlainText || !startHint->wordWrap())
		SOMA_TEST_FAIL(350);
	emptyExe->setText("placeholder-executable");
	app.processEvents();
	if (emptyStart->isEnabled() || !startHint->text().contains("GGUF") ||
	    !startHint->text().contains("Choose a local"))
		SOMA_TEST_FAIL(351);
	emptyExe->clear();
	app.processEvents();
	if (emptyStart->isEnabled() || !startHint->isVisible() || !startHint->text().contains("llama-server") ||
	    !startHint->text().contains("GGUF"))
		SOMA_TEST_FAIL(352);
	auto *reasoningHint = content->findChild<QLabel *>("soma-reasoning-hint");
	auto *noThinkingBox = content->findChild<QCheckBox *>("soma-model-no-thinking");
	if (!reasoningHint || !noThinkingBox || noThinkingBox->isChecked() ||
	    !reasoningHint->text().contains("reasoning") || !reasoningHint->text().contains("output budget") ||
	    !noThinkingBox->toolTip().contains("reasoning"))
		SOMA_TEST_FAIL(356);
	if (somaEmbeddingMediaStartReason(false, false, false, false, false, "") != "Soma is shutting down." ||
	    somaEmbeddingMediaStartReason(true, false, false, false, false, "") !=
		    "Start an embedding model in Models first." ||
	    somaEmbeddingMediaStartReason(true, false, true, false, false, "image/png") !=
		    "The selected embedding model has no multimodal projector." ||
	    somaEmbeddingMediaStartReason(true, true, true, true, true, "image/png") !=
		    "Wait for the current embedding request." ||
	    somaEmbeddingMediaStartReason(true, false, true, true, false, "") !=
		    "Choose a readable PNG, JPEG or WAV file." ||
	    somaEmbeddingMediaStartReason(true, false, true, true, false, "image/png") !=
		    "This embedding model does not declare support for that media type." ||
	    !somaEmbeddingMediaStartReason(true, false, true, true, true, "image/png").isEmpty() ||
	    !somaEmbeddingMediaStartReason(true, false, true, true, false, "", false).isEmpty())
		SOMA_TEST_FAIL(360);
	auto *savedProfiles = content->findChild<QToolButton *>("soma-profiles-toggle");
	auto *attach = content->findChild<QToolButton *>("soma-copilot-transcript");
	auto *sceneAttach = content->findChild<QToolButton *>("soma-copilot-capture");
	if (!attach || !attach->findChild<QAction *>("soma-copilot-log"))
		SOMA_TEST_FAIL(309);
	if (!savedProfiles || savedProfiles->isChecked() || !attach || !sceneAttach ||
	    attach->parentWidget() != sceneAttach->parentWidget())
		SOMA_TEST_FAIL(308);
	tabs->setCurrentIndex(0);
	app.processEvents();
	// The perception inventory belongs to its own view, not every workspace.
	if (perception->isVisible())
		SOMA_TEST_FAIL(101);
	const QStringList views{"Soma Stagehand", "Assistant",    "Generate", "Agents", "Overlay Kit",  "Media",
				"Highlights",     "Audio graphs", "Datamosh", "Memory", "Local memory", "Perception",
				"Evidence",       "Inspect",      "MCP",      "Models", "Connections"};
	int count = 0;
	for (int i = 0; i < tabs->count(); ++i) {
		auto *stack = tabs->widget(i)->findChild<QStackedWidget *>("soma-workspace-stack");
		auto *selector = tabs->widget(i)->findChild<QComboBox *>("soma-workspace-view");
		if (!stack || !selector || stack->count() != selector->count())
			SOMA_TEST_FAIL(102);
		count += stack->count();
		for (int j = 0; j < stack->count(); ++j) {
			if (selector->itemText(j) == "Soma Stagehand") {
				if (stack->widget(j)->objectName() != "soma-copilot")
					return 102;
				continue;
			}
			auto *scroll = qobject_cast<QScrollArea *>(stack->widget(j));
			if (!scroll || !scroll->widgetResizable() || !scroll->widget())
				SOMA_TEST_FAIL(102);
		}
	}
	if (count != views.size())
		SOMA_TEST_FAIL(102);
	for (const auto &view : views)
		if (!somaSelectView(tabs, view) || somaCurrentView(tabs) != view)
			SOMA_TEST_FAIL(102);
	for (const auto &entry : {std::pair<QString, QString>{"Audio graphs", "soma-graph-prerequisite"},
				  {"Datamosh", "soma-instrument-prerequisite"},
				  {"Media", "soma-creative-prerequisite"}}) {
		if (!somaSelectView(tabs, entry.first))
			SOMA_TEST_FAIL(309);
		auto *notice = content->findChild<QLabel *>(entry.second);
		if (!notice || !notice->isVisible() || notice->text().isEmpty())
			SOMA_TEST_FAIL(310);
	}
	if (!somaSelectView(tabs, "Generate"))
		SOMA_TEST_FAIL(357);
	auto *streaming = content->findChild<QCheckBox *>("soma-stream-response");
	auto *maxTokens = content->findChild<QSpinBox *>("soma-generation-max-tokens");
	if (!streaming || !maxTokens || streaming->isChecked() || maxTokens->value() != 256 ||
	    !streaming->toolTip().contains("fallback") || !maxTokens->toolTip().contains("reasoning"))
		SOMA_TEST_FAIL(358);
	if (!somaSelectView(tabs, "Models"))
		SOMA_TEST_FAIL(359);
	if (!somaSelectView(tabs, "Connections") ||
	    !content->findChild<QLineEdit *>("soma-generation-model")->isVisible() ||
	    content->findChild<QLineEdit *>("soma-question")->isVisible())
		SOMA_TEST_FAIL(189);
	auto *serverTestHint = content->findChild<QLabel *>("soma-server-test-hint");
	auto *serverTest = content->findChild<QPushButton *>("soma-server-test-model");
	if (!serverTestHint || !serverTest || !serverTestHint->isVisible() ||
	    !serverTestHint->text().contains("short prompt") ||
	    !serverTestHint->text().contains("No OBS or chat data") || serverTestHint->textFormat() != Qt::PlainText ||
	    !serverTestHint->wordWrap() || serverTest->isEnabled())
		SOMA_TEST_FAIL(354);
	{
		auto *probe = content->findChild<QPushButton *>("soma-server-discover");
		auto *use = content->findChild<QPushButton *>("soma-server-use-model");
		auto *list = content->findChild<QComboBox *>("soma-server-models");
		auto *status = content->findChild<QLabel *>("soma-server-status");
		auto *preset = content->findChild<QComboBox *>("soma-server-preset");
		auto *port = content->findChild<QSpinBox *>("soma-generation-port");
		auto *model = content->findChild<QLineEdit *>("soma-generation-model");
		auto *key = content->findChild<QLineEdit *>("soma-generation-key");
		if (!probe || !use || !list || !status || !preset || !port || !model || !key)
			SOMA_TEST_FAIL(218);
		QTcpServer server;
		if (!server.listen(QHostAddress::LocalHost))
			SOMA_TEST_FAIL(219);
		int requests = 0;
		QObject::connect(&server, &QTcpServer::newConnection, &server, [&] {
			auto *socket = server.nextPendingConnection();
			QObject::connect(socket, &QTcpSocket::readyRead, socket, [&, socket] {
				auto bytes = socket->property("request").toByteArray() + socket->readAll();
				socket->setProperty("request", bytes);
				if (!bytes.contains("\r\n\r\n"))
					return;
				++requests;
				QByteArray body = R"({"data":[{"id":"fixture-model"},{"id":"other-model"}]})";
				socket->write("HTTP/1.1 200 OK\r\nConnection: close\r\nContent-Length: " +
					      QByteArray::number(body.size()) + "\r\n\r\n" + body);
				socket->disconnectFromHost();
			});
		});
		port->setValue(server.serverPort());
		model->setText("manual-choice");
		key->setText("fixture-key");
		if (requests || use->isEnabled())
			SOMA_TEST_FAIL(220);
		probe->click();
		QElapsedTimer deadline;
		deadline.start();
		while (list->count() != 2 && deadline.elapsed() < 5000) {
			app.processEvents(QEventLoop::AllEvents, 20);
			QThread::msleep(5);
		}
		if (requests != 1 || list->count() != 2 || model->text() != "manual-choice" || !use->isEnabled() ||
		    !status->text().contains("2"))
			SOMA_TEST_FAIL(221);
		list->setCurrentIndex(1);
		use->click();
		if (model->text() != "other-model")
			SOMA_TEST_FAIL(222);
		auto *handoff = content->findChild<QPushButton *>("soma-server-external");
		auto *chatProvider = content->findChild<QComboBox *>("soma-copilot-provider");
		auto *chatComposer = content->findChild<QPlainTextEdit *>("soma-copilot-composer");
		auto *chatSend = content->findChild<QPushButton *>("soma-copilot-send");
		if (!handoff || !handoff->isEnabled() || !chatProvider || !chatComposer || !chatSend)
			SOMA_TEST_FAIL(304);
		handoff->click();
		chatComposer->setPlainText("Retain draft");
		app.processEvents();
		if (tabs->currentIndex() != 0 || chatProvider->currentIndex() != 1 || !chatSend->isEnabled() ||
		    requests != 1)
			SOMA_TEST_FAIL(305);
		chatProvider->setCurrentIndex(0);
		if (chatComposer->toPlainText() != "Retain draft")
			SOMA_TEST_FAIL(306);
		chatComposer->clear();
		if (!somaSelectView(tabs, "Connections"))
			SOMA_TEST_FAIL(307);
		key->setText("changed");
		if (list->count() || use->isEnabled())
			SOMA_TEST_FAIL(223);
		preset->setCurrentIndex(2);
		if (port->value() != 11434 || !key->text().isEmpty() || requests != 1)
			SOMA_TEST_FAIL(224);
		port->setValue(8080);
		model->clear();
		key->clear();
	}
	if (!somaSelectView(tabs, "Overlay Kit") ||
	    !content->findChild<QLineEdit *>("soma-overlay-question")->isVisible() ||
	    content->findChild<QLineEdit *>("soma-creative-prompt")->isVisible())
		SOMA_TEST_FAIL(190);
	{
		auto *view = content->findChild<QComboBox *>("soma-overlay-view");
		auto *raw = content->findChild<QPlainTextEdit *>("soma-overlay-settings");
		auto *advanced = content->findChild<QToolButton *>("soma-overlay-advanced");
		auto *validation = content->findChild<QLabel *>("soma-overlay-validation");
		if (!view || !raw || !advanced || !validation || advanced->isChecked() || raw->isVisible())
			SOMA_TEST_FAIL(191);
		// Every manifest option has a native field in the relevant view.
		for (const auto &name : {"chat", "wall"}) {
			view->setCurrentIndex(view->findData(name));
			if (raw->toPlainText() != "{}")
				SOMA_TEST_FAIL(193);
			QJsonObject expected;
			for (const auto entry : soma::overlay_options(name)) {
				const auto def = entry.toObject();
				const auto key = def.value("key").toString();
				const auto kind = def.value("kind").toString();
				auto *field = content->findChild<QWidget *>("soma-overlay-field-" + key);
				if (!field || field->accessibleName().contains(QChar(1)) ||
				    field->accessibleName().contains(QChar(2)))
					SOMA_TEST_FAIL(192);
				if (kind == "range") {
					auto *spin = qobject_cast<QDoubleSpinBox *>(field);
					auto *include = content->findChild<QCheckBox *>("soma-overlay-include-" + key);
					if (!spin || !include || spin->minimum() != def.value("min").toDouble() ||
					    spin->maximum() != def.value("max").toDouble() ||
					    spin->singleStep() != def.value("step").toDouble())
						SOMA_TEST_FAIL(199);
					include->setChecked(true);
					spin->setValue(spin->maximum());
					expected.insert(key, spin->maximum());
				} else {
					auto *combo = qobject_cast<QComboBox *>(field);
					if (!combo ||
					    combo->count() !=
						    (kind == "toggle" ? 3 : def.value("choices").toArray().size() + 1))
						SOMA_TEST_FAIL(200);
					combo->setCurrentIndex(combo->count() - 1);
					expected.insert(key, QJsonValue::fromVariant(combo->currentData()));
				}
			}
			auto all = soma::overlay_draft(name, raw->toPlainText());
			if (!all || all->settings != expected)
				SOMA_TEST_FAIL(201);
			raw->setPlainText("{}");
		}
		auto *style = content->findChild<QComboBox *>("soma-overlay-field-wallStyle");
		auto *size = content->findChild<QDoubleSpinBox *>("soma-overlay-field-wallSize");
		auto *includeSize = content->findChild<QCheckBox *>("soma-overlay-include-wallSize");
		auto *safe = content->findChild<QComboBox *>("soma-overlay-field-wallSafeZone");
		if (!style || !size || !includeSize || !safe || size->isEnabled() || !style->isVisible())
			SOMA_TEST_FAIL(194);
		style->setCurrentIndex(style->findData("ink-wash"));
		includeSize->setChecked(true);
		size->setValue(72);
		safe->setCurrentIndex(safe->findData(false));
		auto draft = soma::overlay_draft("wall", raw->toPlainText());
		if (!draft || draft->settings.size() != 3 || draft->settings.value("wallSize") != 72 ||
		    draft->settings.value("wallStyle") != "ink-wash" || draft->settings.value("wallSafeZone") != false)
			SOMA_TEST_FAIL(195);
		raw->setPlainText(R"({"wallSize":48,"motion":"orbit"})");
		if (size->value() != 48 || !includeSize->isChecked() || style->currentIndex() != 0)
			SOMA_TEST_FAIL(196);
		raw->setPlainText(R"({"wallSize":48.5})");
		if (size->isEnabled() || !validation->text().contains("wallSize"))
			SOMA_TEST_FAIL(197);
		raw->setPlainText(R"({"wallSize":48,"motion":"orbit"})");
		includeSize->setChecked(false);
		draft = soma::overlay_draft("wall", raw->toPlainText());
		if (!draft || draft->settings.size() != 1 || draft->settings.value("motion") != "orbit")
			SOMA_TEST_FAIL(198);
	}
	somaSelectView(tabs, "Perception");
	app.processEvents();
	auto *perceptionTabs = content->findChild<QTabWidget *>("soma-perception-views");
	if (!perceptionTabs || perceptionTabs->count() != 2 || perceptionTabs->tabText(1) != "Visual")
		return 250;
	if (!perception->isVisible())
		SOMA_TEST_FAIL(103);
	somaSelectView(tabs, "Generate");
	main.resize(320, 300);
	app.processEvents();
	const int hostFontSlack = QFontMetrics(QApplication::font()).height();
	if (main.width() > 320 || main.height() > 300 + hostFontSlack)
		SOMA_TEST_FAIL(104);
	{
		// Role changes preserve separate draft configuration; no start or save.
		somaSelectView(tabs, "Models");
		auto *connections = content->findChild<QPushButton *>("soma-setup-external");
		auto *workflows = content->findChild<QPushButton *>("soma-setup-workflows");
		if (!connections || !workflows)
			SOMA_TEST_FAIL(225);
		connections->click();
		if (somaCurrentView(tabs) != "Connections")
			SOMA_TEST_FAIL(226);
		somaSelectView(tabs, "Models");
		workflows->click();
		if (somaCurrentView(tabs) != "Assistant" ||
		    !content->findChild<QToolButton *>("soma-workflow-toggle")->isChecked())
			SOMA_TEST_FAIL(227);
		somaSelectView(tabs, "Models");
		auto *role = content->findChild<QComboBox *>("soma-model-role");
		auto *exe = content->findChild<QLineEdit *>("soma-model-executable");
		auto *weights = content->findChild<QLineEdit *>("soma-model-path");
		auto *layers = content->findChild<QSpinBox *>("soma-model-gpu-layers");
		auto *projector = content->findChild<QLineEdit *>("soma-model-projector");
		if (!role || !exe || !weights || !layers || !projector)
			SOMA_TEST_FAIL(80);
		auto *advanced = content->findChild<QToolButton *>("soma-model-advanced");
		auto *device = content->findChild<QComboBox *>("soma-model-device");
		auto *pathHint = content->findChild<QPushButton *>("soma-model-path-server");
		auto *folder = content->findChild<QLineEdit *>("soma-model-discovery-folder");
		auto *scan = content->findChild<QPushButton *>("soma-model-discovery-scan");
		auto *candidates = content->findChild<QComboBox *>("soma-model-candidates");
		auto *use = content->findChild<QPushButton *>("soma-model-use-candidate");
		auto *pair = content->findChild<QPushButton *>("soma-model-use-projector");
		auto *mtp = content->findChild<QLineEdit *>("soma-model-mtp");
		auto *mtpMax = content->findChild<QSpinBox *>("soma-model-mtp-max");
		auto *selfSpec = content->findChild<QCheckBox *>("soma-model-self-spec");
		if (!advanced || !device || !pathHint || !folder || !scan || !candidates || !use || !pair || !mtp ||
		    !mtpMax || !selfSpec || mtpMax->value() != 3 || selfSpec->isChecked() || advanced->isChecked() ||
		    layers->isVisible())
			SOMA_TEST_FAIL(211);
		QTemporaryDir models;
		for (auto name : {"Tiny-VL-Q4_K_M.gguf", "mmproj-Tiny-VL-F16.gguf", "Tiny-VL-MTP-Q8_0.gguf"}) {
			QFile f(models.filePath(name));
			if (!f.open(QIODevice::WriteOnly) || f.write("GGUF") != 4)
				SOMA_TEST_FAIL(212);
		}
		folder->setText(models.path());
		scan->click();
		if (candidates->count() != 1 || !candidates->currentText().contains("Tiny-VL") ||
		    !weights->text().isEmpty() || !projector->text().isEmpty())
			SOMA_TEST_FAIL(213);
		use->click();
		if (weights->text() != models.filePath("Tiny-VL-Q4_K_M.gguf") || !projector->text().isEmpty() ||
		    !pair->isEnabled())
			SOMA_TEST_FAIL(214);
		pair->click();
		if (projector->text() != models.filePath("mmproj-Tiny-VL-F16.gguf"))
			SOMA_TEST_FAIL(215);
		device->setCurrentIndex(1);
		if (layers->value() != 999)
			SOMA_TEST_FAIL(216);
		advanced->setChecked(true);
		layers->setValue(17);
		if (!layers->isVisible() || device->currentIndex() != 2)
			SOMA_TEST_FAIL(217);
		projector->clear();
		advanced->setChecked(false);
		exe->setText("/fixture/generation-server");
		weights->setText("/fixture/generation.gguf");
		layers->setValue(99);
		mtp->setText("/fixture/mtp.gguf");
		mtpMax->setValue(5);
		selfSpec->setChecked(true);
		role->setCurrentIndex(1);
		if (!weights->text().isEmpty() || layers->value() != 0)
			SOMA_TEST_FAIL(81);
		if (mtpMax->isEnabled() || mtp->isEnabled() || selfSpec->isEnabled() || selfSpec->isChecked())
			SOMA_TEST_FAIL(320);
		projector->setText("/fixture/mmproj.gguf");
		exe->setText("/fixture/embedding-server");
		weights->setText("/fixture/embedding.gguf");
		layers->setValue(3);
		role->setCurrentIndex(0);
		if (!projector->text().isEmpty())
			SOMA_TEST_FAIL(84);
		if (exe->text() != "/fixture/generation-server" || weights->text() != "/fixture/generation.gguf" ||
		    layers->value() != 99 || mtp->text() != "/fixture/mtp.gguf" || mtpMax->value() != 5 ||
		    !mtpMax->isEnabled() || !selfSpec->isChecked() || !selfSpec->isEnabled())
			SOMA_TEST_FAIL(82);
		role->setCurrentIndex(1);
		if (projector->text() != "/fixture/mmproj.gguf")
			SOMA_TEST_FAIL(85);
		if (exe->text() != "/fixture/embedding-server" || weights->text() != "/fixture/embedding.gguf" ||
		    layers->value() != 3)
			SOMA_TEST_FAIL(83);
		role->setCurrentIndex(0);
	}
	somaSelectView(tabs, "Memory");
	auto *memorySearch = content->findChild<QPushButton *>("soma-memory-search");
	auto *memoryResult = content->findChild<QPlainTextEdit *>("soma-memory-result");
	if (!memorySearch || !memoryResult || !memoryResult->isReadOnly())
		SOMA_TEST_FAIL(10);
	if (memorySearch->isEnabled() || !memorySearch->toolTip().contains("API key"))
		SOMA_TEST_FAIL(11);
	auto *memoryKey = content->findChild<QLineEdit *>("soma-memory-key");
	auto *memoryCollection = content->findChild<QLineEdit *>("soma-memory-collection");
	auto *memoryInput = content->findChild<QPlainTextEdit *>("soma-memory-input");
	if (!memoryKey || !memoryCollection || !memoryInput)
		SOMA_TEST_FAIL(311);
	memoryKey->setText("fixture-key");
	memoryCollection->setText("fixture");
	if (memorySearch->isEnabled())
		return 312;
	memoryInput->setPlainText("query");
	if (!memorySearch->isEnabled())
		return 313;
	memoryCollection->setText("invalid collection");
	if (memorySearch->isEnabled())
		return 314;
	memoryKey->clear();
	memoryCollection->clear();
	memoryInput->clear();
	somaSelectView(tabs, "Perception");
	auto *sound = content->findChild<QComboBox *>("soma-sound-channel");
	auto *start = content->findChild<QPushButton *>("soma-perception-start");
	auto *stop = content->findChild<QPushButton *>("soma-perception-stop");
	auto *preview = content->findChild<QPlainTextEdit *>("soma-context-preview");
	if (!sound || !start || !stop || !preview || reads || sound->count() != 2)
		SOMA_TEST_FAIL(12);
	sound->setCurrentIndex(1);
	start->click();
	if (reads != 1 || preview->toPlainText().contains("<b>spoken</b>"))
		SOMA_TEST_FAIL(13);
	QEventLoop loop;
	QTimer::singleShot(1400, &loop, &QEventLoop::quit);
	loop.exec();
	if (reads < 2 || !preview->toPlainText().contains("<b>spoken</b>"))
		SOMA_TEST_FAIL(14);
	somaSelectView(tabs, "Generate");
	auto *question = content->findChild<QLineEdit *>("soma-question");
	auto *include = content->findChild<QCheckBox *>("soma-use-perception");
	auto *prepare = content->findChild<QPushButton *>("soma-prepare-context");
	auto *generate = content->findChild<QPushButton *>("soma-generate");
	auto *promptPreview = content->findChild<QPlainTextEdit *>("soma-prompt-preview");
	if (!question || !include || !prepare || !generate || !promptPreview || !promptPreview->isReadOnly())
		SOMA_TEST_FAIL(16);
	question->setText("What did I say?");
	include->setChecked(true);
	if (generate->isEnabled())
		SOMA_TEST_FAIL(17);
	if (!generate->toolTip().contains("Prepare", Qt::CaseInsensitive))
		SOMA_TEST_FAIL(181);
	pressEnter(question);
	if (!generate->isEnabled() || !promptPreview->toPlainText().contains("<b>spoken</b>") ||
	    !promptPreview->toPlainText().contains("untrusted"))
		SOMA_TEST_FAIL(18);
	auto *summary = content->findChild<QPlainTextEdit *>("soma-generation-context-summary");
	auto *exactToggle = content->findChild<QToolButton *>("soma-generation-exact-toggle");
	if (!summary || !exactToggle || !summary->isVisible() || promptPreview->isVisible() ||
	    !summary->toPlainText().contains("What did I say?") || !summary->toPlainText().contains("<b>spoken</b>") ||
	    !summary->toPlainText().contains("Sound"))
		SOMA_TEST_FAIL(209);
	exactToggle->setChecked(true);
	if (!promptPreview->isVisible() || !generate->isEnabled())
		SOMA_TEST_FAIL(210);
	exactToggle->setChecked(false);
	pressEnter(question);
	if (!generate->isEnabled() || promptPreview->toPlainText().isEmpty())
		SOMA_TEST_FAIL(182);
	question->setText("New question");
	if (generate->isEnabled() || !promptPreview->toPlainText().isEmpty() || !summary->toPlainText().isEmpty())
		SOMA_TEST_FAIL(19);
	prepare->click();
	if (!generate->isEnabled())
		SOMA_TEST_FAIL(20);
	content->stopPerception();
	if (generate->isEnabled() || !promptPreview->toPlainText().isEmpty())
		SOMA_TEST_FAIL(21);
	if (!preview->toPlainText().isEmpty() || stop->isEnabled())
		SOMA_TEST_FAIL(15);
	somaSelectView(tabs, "Generate");
	QPalette palette = main.palette();
	palette.setColor(QPalette::WindowText, QColor(40, 125, 200));
	main.setPalette(palette);
	app.processEvents();
	if (label->palette().color(QPalette::WindowText) != palette.color(QPalette::WindowText))
		SOMA_TEST_FAIL(3);
	main.resizeDocks({dock}, {150}, Qt::Horizontal);
	app.processEvents();
	if (refresh->width() > content->width() || label->width() > content->width())
		SOMA_TEST_FAIL(4);
	dock->close();
	app.processEvents();
	if (dock->isVisible() || dock->toggleViewAction()->isChecked())
		SOMA_TEST_FAIL(5);
	dock->toggleViewAction()->trigger();
	app.processEvents();
	if (!dock->isVisible())
		SOMA_TEST_FAIL(6);
	value.clear();
	refresh->click();
	if (label->text() != "No scene")
		SOMA_TEST_FAIL(7);
	// Destroy and recreate the actual view while retaining the service.
	QTemporaryDir profileDir;
	if (!profileDir.isValid())
		SOMA_TEST_FAIL(32);
	auto runtime = std::make_shared<soma::Synapse>(read, profileDir.filePath("profiles.json"),
						       profileDir.filePath("agents.json"));
	QString program = "scene1";
	auto createView = [&] {
		return new SomaDockWidget(
			"Current scene", "No scene", "Refresh", [&] { return value; }, [&] { return inputs; }, discover,
			{}, runtime,
			[&] {
				auto snapshot =
					soma::action_snapshot({}, {{"scene1", "First"}, {"scene2", "Second"}}, program);
				snapshot.collection = "Fixture collection";
				return snapshot;
			},
			[&](const QString &id) {
				program = id;
				return true;
			},
			[&] { return program; });
	};
	auto *first = createView();
	auto *selector = first->findChild<QComboBox *>("soma-sound-channel");
	selector->setCurrentIndex(1);
	first->findChild<QPushButton *>("soma-perception-start")->click();
	const auto before = reads;
	delete first;
	QTimer::singleShot(1300, &loop, &QEventLoop::quit);
	loop.exec();
	if (!runtime->running() || reads <= before || runtime->evidence().isEmpty())
		SOMA_TEST_FAIL(22);
	auto *second = createView();
	{
		auto *cue = second->findChild<QPushButton *>("soma-open-cue-deck");
		if (!cue || cue->isEnabled())
			SOMA_TEST_FAIL(245);
		second->setCueDeckHost(&main);
		QAction route(&main);
		route.setObjectName("aftermarket-tools-cue-deck");
		int opens = 0;
		QObject::connect(&route, &QAction::triggered, &route, [&] { ++opens; });
		QTimer::singleShot(300, &loop, &QEventLoop::quit);
		loop.exec();
		if (!cue->isEnabled())
			SOMA_TEST_FAIL(246);
		cue->click();
		if (opens != 1 || runtime->managed().running() || program != "scene1")
			SOMA_TEST_FAIL(247);
		route.setEnabled(false);
		QTimer::singleShot(300, &loop, &QEventLoop::quit);
		loop.exec();
		if (cue->isEnabled())
			SOMA_TEST_FAIL(248);
	}

	auto *restored = second->findChild<QComboBox *>("soma-sound-channel");
	if (restored->currentIndex() != 1 || restored->isEnabled() ||
	    !second->findChild<QPlainTextEdit *>("soma-context-preview")->toPlainText().contains("<b>spoken</b>"))
		SOMA_TEST_FAIL(23);
	second->findChild<QPushButton *>("soma-perception-stop")->click();
	if (runtime->running() || !runtime->evidence().isEmpty())
		SOMA_TEST_FAIL(24);
	// Actual Models and Generate controls, including managed peer revocation.
	QTemporaryFile modelFile;
	if (!modelFile.open() || modelFile.write("GGUF", 4) != 4 || !modelFile.flush())
		SOMA_TEST_FAIL(25);
	auto *exe = second->findChild<QLineEdit *>("soma-model-executable");
	auto *modelPath = second->findChild<QLineEdit *>("soma-model-path");
	auto *startModel = second->findChild<QPushButton *>("soma-model-start");
	auto *stopModel = second->findChild<QPushButton *>("soma-model-stop");
	auto *useManaged = second->findChild<QCheckBox *>("soma-use-managed");
	auto *shared = second->findChild<QCheckBox *>("soma-share-inference");
	auto *apply = second->findChild<QPushButton *>("soma-apply-sharing");
	auto *question2 = second->findChild<QLineEdit *>("soma-question");
	auto *generate2 = second->findChild<QPushButton *>("soma-generate");
	auto *answer = second->findChild<QPlainTextEdit *>("soma-generation-result");
	if (!exe || !modelPath || !startModel || !stopModel || !useManaged || !shared || !apply || !question2 ||
	    !generate2 || !answer)
		SOMA_TEST_FAIL(26);
	const auto waitFor = [](std::function<bool()> pred) {
		QElapsedTimer deadline;
		deadline.start();
		while (!pred() && deadline.elapsed() < 5000) {
			QEventLoop wait;
			QTimer::singleShot(20, &wait, &QEventLoop::quit);
			wait.exec();
		}
		return pred();
	};
	auto fixture = QDir(QCoreApplication::applicationDirPath()).filePath("soma-managed-test");
#ifdef Q_OS_WIN
	fixture += ".exe";
#endif
	exe->setText(fixture);
	modelPath->setText(modelFile.fileName());
	auto *modelStartHint = second->findChild<QLabel *>("soma-model-start-hint");
	if (!modelStartHint || !modelStartHint->text().isEmpty())
		SOMA_TEST_FAIL(353);
	useManaged->setChecked(true);
	if (generate2->isEnabled())
		SOMA_TEST_FAIL(27);
	auto *quickProfile = second->findChild<QComboBox *>("soma-quick-profile");
	auto *quickStart = second->findChild<QPushButton *>("soma-quick-start");
	auto *quickStop = second->findChild<QPushButton *>("soma-quick-stop");
	auto *quickStatus = second->findChild<QLabel *>("soma-quick-status");
	if (!quickProfile || !quickStart || !quickStop || !quickStatus || quickStart->isEnabled() ||
	    quickStop->isEnabled())
		SOMA_TEST_FAIL(175);
	if (!runtime->profiles().save("Fixture generation", {fixture, modelFile.fileName(), 0, 2048, 2, true}) ||
	    !runtime->profiles().save("Hidden embedding", {fixture, modelFile.fileName(), 0, 2048, 2, false, true}))
		SOMA_TEST_FAIL(176);
	if (!waitFor([&] { return quickProfile->findText("Fixture generation") > 0; }) ||
	    quickProfile->findText("Hidden embedding") >= 0 || runtime->managed().running())
		SOMA_TEST_FAIL(177);
	quickProfile->setCurrentIndex(quickProfile->findText("Fixture generation"));
	if (!quickStart->isEnabled() || runtime->managed().running())
		SOMA_TEST_FAIL(178);
	quickStart->click();
	if (!waitFor([&] {
		    return runtime->managed().ready() && quickStop->isEnabled() &&
			   quickStatus->text().contains("ready", Qt::CaseInsensitive);
	    }) ||
	    quickStart->isEnabled() || quickProfile->isEnabled() || runtime->embeddingModel().running())
		SOMA_TEST_FAIL(179);
	if (runtime->profiles().lastUsed(false) != "Fixture generation")
		SOMA_TEST_FAIL(228);
	{
		auto *reopened = createView();
		auto *recalled = reopened->findChild<QComboBox *>("soma-quick-profile");
		const bool remembered = recalled && recalled->currentText() == "Fixture generation";
		delete reopened;
		if (!remembered)
			SOMA_TEST_FAIL(229);
	}
	if (!runtime->profiles().remove("Fixture generation") || !runtime->profiles().remove("Hidden embedding"))
		SOMA_TEST_FAIL(180);
	if (!waitFor([&] { return runtime->managed().ready() && generate2->isEnabled(); }))
		SOMA_TEST_FAIL(28);
	question2->setText("hello");
	pressEnter(question2);
	if (!waitFor([&] { return answer->toPlainText() == "Managed fixture response"; }))
		SOMA_TEST_FAIL(29);
	auto *copyAnswer = second->findChild<QPushButton *>("soma-generation-copy");
	auto *split = second->findChild<QSplitter *>("soma-generation-output-split");
	if (!copyAnswer || !copyAnswer->isEnabled() || !split || split->count() != 2 ||
	    split->orientation() != Qt::Vertical)
		SOMA_TEST_FAIL(187);
	copyAnswer->click();
	if (QApplication::clipboard()->text() != answer->toPlainText())
		SOMA_TEST_FAIL(188);
	auto *agentList = second->findChild<QComboBox *>("soma-agent-list");
	auto *agentName = second->findChild<QLineEdit *>("soma-agent-name");
	auto *persona = second->findChild<QPlainTextEdit *>("soma-agent-persona");
	auto *notes = second->findChild<QPlainTextEdit *>("soma-agent-notes");
	auto *agentSave = second->findChild<QPushButton *>("soma-agent-save");
	auto *agentQ = second->findChild<QLineEdit *>("soma-agent-question");
	auto *agentSend = second->findChild<QPushButton *>("soma-agent-send");
	auto *agentTranscript = second->findChild<QPlainTextEdit *>("soma-agent-transcript");
	if (!agentList || !agentName || !persona || !notes || !agentSave || !agentQ || !agentSend || !agentTranscript)
		SOMA_TEST_FAIL(60);
	agentName->setText("Producer");
	persona->setPlainText("Concise producer");
	notes->setPlainText("Approved producer note");
	agentSave->click();
	if (agentList->count() != 2 || !runtime->agents().available())
		SOMA_TEST_FAIL(61);
	agentQ->setText("hello");
	pressEnter(agentQ);
	if (!waitFor([&] { return agentTranscript->toPlainText().contains("Managed fixture response"); }))
		SOMA_TEST_FAIL(62);
	agentQ->setText("Explain microphone crackling fixture");
	agentSend->click();
	if (!waitFor([&] { return agentTranscript->toPlainText().contains("Selected audio skill fixture"); }))
		SOMA_TEST_FAIL(108);
	const auto transcriptBeforeEdit = agentTranscript->toPlainText();
	auto *editProfile = second->findChild<QPushButton *>("soma-agent-edit-profile");
	if (!editProfile || editProfile->isChecked() || !editProfile->isCheckable())
		SOMA_TEST_FAIL(183);
	editProfile->click();
	persona->setPlainText("Unsaved producer edit");
	agentQ->setText("Not yet");
	if (agentTranscript->toPlainText() != transcriptBeforeEdit || agentSend->isEnabled())
		SOMA_TEST_FAIL(184);
	persona->setPlainText("Concise producer");
	editProfile->click();
	if (agentTranscript->toPlainText() != transcriptBeforeEdit || !agentSend->isEnabled())
		SOMA_TEST_FAIL(185);
	agentList->setCurrentIndex(0);
	if (!agentTranscript->toPlainText().isEmpty() || agentSend->isEnabled() || !notes->toPlainText().isEmpty())
		SOMA_TEST_FAIL(63);
	agentName->setText("Narrator");
	persona->setPlainText("Narrator role");
	notes->setPlainText("Separate narrator note");
	agentSave->click();
	agentList->setCurrentIndex(agentList->findText("Producer"));
	if (notes->toPlainText() != "Approved producer note" || !agentTranscript->toPlainText().isEmpty())
		SOMA_TEST_FAIL(64);
	if (!verifyAgentRecallControls(second, waitFor))
		SOMA_TEST_FAIL(65);
	auto *sensorEvents = second->findChild<QCheckBox *>("soma-agent-sensor-events");
	auto *musicEvents = second->findChild<QCheckBox *>("soma-agent-music-events");
	auto *musicStatus = second->findChild<QLabel *>("soma-agent-music-status");
	auto *suggestion = second->findChild<QPlainTextEdit *>("soma-agent-suggestion");
	auto *agentTabs = second->findChild<QTabWidget *>();
	if (!sensorEvents || !musicEvents || !musicStatus || musicEvents->isChecked() || !suggestion || !agentTabs)
		SOMA_TEST_FAIL(66);
	second->show();
	somaSelectView(agentTabs, "Agents");
	app.processEvents();
	soma::Endpoint classification{"class", "Sound class", "classification", true, false};
	if (!runtime->startPerception({}, classification))
		SOMA_TEST_FAIL(67);
	if (!waitFor([&] { return !runtime->evidence().isEmpty(); }))
		SOMA_TEST_FAIL(68);
	musicEvents->setChecked(true);
	if (!musicEvents->isChecked() || !waitFor([&] { return musicStatus->text().contains("Waiting"); }) ||
	    !suggestion->toPlainText().isEmpty())
		return 240;
	sensorEvents->setChecked(true);
	soundClass = "Music (score 0.9)";
	QTimer::singleShot(1400, &loop, &QEventLoop::quit);
	loop.exec();
	if (!suggestion->toPlainText().isEmpty() || runtime->chatBusy())
		SOMA_TEST_FAIL(69);
	soundClass = "Speech (score 0.8)";
	if (!waitFor([&] { return suggestion->toPlainText() == "Managed fixture response"; }))
		SOMA_TEST_FAIL(70);
	somaSelectView(agentTabs, "Generate");
	if (sensorEvents->isChecked() || musicEvents->isChecked() || !suggestion->toPlainText().isEmpty())
		SOMA_TEST_FAIL(71);
	runtime->stopPerception();
	second->hide();
	auto *actionQuestion = second->findChild<QLineEdit *>("soma-action-question");
	auto *propose = second->findChild<QPushButton *>("soma-action-propose");
	auto *applyAction = second->findChild<QPushButton *>("soma-action-apply");
	auto *actionStatus = second->findChild<QLabel *>("soma-action-status");
	if (!actionQuestion || !propose || !applyAction || !actionStatus || applyAction->isEnabled())
		SOMA_TEST_FAIL(39);
	auto *actionContext = second->findChild<QCheckBox *>("soma-action-perception");
	auto *prepareContext = second->findChild<QPushButton *>("soma-action-prepare-context");
	auto *actionPreview = second->findChild<QPlainTextEdit *>("soma-action-preview");
	if (!actionContext || !prepareContext || !actionPreview || actionContext->isChecked())
		SOMA_TEST_FAIL(249);
	actionContext->setChecked(true);
	actionQuestion->setText("Switch to Second");
	if (propose->isEnabled() || prepareContext->isEnabled())
		SOMA_TEST_FAIL(250);
	if (!runtime->startPerception({}, classification) || !waitFor([&] { return prepareContext->isEnabled(); }))
		SOMA_TEST_FAIL(251);
	prepareContext->click();
	if (!propose->isEnabled() || !actionPreview->toPlainText().contains("Speech") ||
	    !actionPreview->toPlainText().contains("receipt_age_ms") || runtime->chatBusy() || applyAction->isEnabled())
		SOMA_TEST_FAIL(252);
	runtime->stopPerception();
	if (!waitFor([&] { return !propose->isEnabled() && actionPreview->toPlainText().isEmpty(); }))
		SOMA_TEST_FAIL(253);
	actionQuestion->setText("Contextual scene fixture");
	if (!runtime->startPerception({}, classification) || !waitFor([&] { return prepareContext->isEnabled(); }))
		SOMA_TEST_FAIL(40);
	prepareContext->click();
	if (!propose->isEnabled())
		SOMA_TEST_FAIL(256);
	pressEnter(actionQuestion);
	if (!waitFor([&] { return applyAction->isEnabled(); }) || program != "scene1")
		SOMA_TEST_FAIL(41);
	auto *reviewTime = second->findChild<QLabel *>("soma-action-review-countdown");
	if (!reviewTime || !reviewTime->text().contains("30 s"))
		SOMA_TEST_FAIL(186);
	applyAction->click();
	if (program != "scene2" || actionStatus->text() != "verified" || applyAction->isEnabled())
		SOMA_TEST_FAIL(42);
	runtime->stopPerception();
	actionContext->setChecked(false);
	auto *native = second->findChild<QCheckBox *>("soma-action-native-tools");
	if (!native)
		SOMA_TEST_FAIL(104);
	native->setChecked(true);
	actionContext->setChecked(true);
	actionQuestion->setText("Switch to First scene with reviewed context");
	if (!runtime->startPerception({}, classification) || !waitFor([&] { return prepareContext->isEnabled(); }))
		SOMA_TEST_FAIL(254);
	pressEnter(actionQuestion);
	if (!propose->isEnabled() || !actionPreview->toPlainText().contains("Speech") ||
	    !reviewTime->text().contains("Context review") || runtime->chatBusy())
		SOMA_TEST_FAIL(255);
	propose->click();
	if (!waitFor([&] { return applyAction->isEnabled(); }) || program != "scene2")
		SOMA_TEST_FAIL(105);
	applyAction->click();
	if (program != "scene1" || actionStatus->text() != "verified" || applyAction->isEnabled())
		SOMA_TEST_FAIL(106);
	actionContext->setChecked(false);
	runtime->stopPerception();
	actionQuestion->setText("Unrelated native fixture");
	propose->click();
	if (!waitFor([&] { return actionStatus->text().contains("No valid native action call"); }) ||
	    applyAction->isEnabled() || program != "scene1")
		SOMA_TEST_FAIL(107);
	// A settings change retires a reviewed proposal, and persists independently.
	native->setChecked(false);
	actionQuestion->setText("Switch to Second scene");
	propose->click();
	if (!waitFor([&] { return applyAction->isEnabled(); }))
		SOMA_TEST_FAIL(109);
	auto *skillList = second->findChild<QComboBox *>("soma-skills-list");
	auto *skillEnable = second->findChild<QPushButton *>("soma-skills-enable");
	if (!skillList || !skillEnable)
		SOMA_TEST_FAIL(110);
	skillList->setCurrentIndex(skillList->findData("obs-scene-director"));
	skillEnable->click();
	applyAction->click();
	if (program != "scene1" || applyAction->isEnabled() || !runtime->skills().select("scene").isEmpty())
		SOMA_TEST_FAIL(111);
	skillEnable->click();
	if (runtime->skills().select("scene").size() != 1)
		SOMA_TEST_FAIL(112);
	{
		auto *discardAction = second->findChild<QPushButton *>("soma-action-discard");
		if (!discardAction)
			SOMA_TEST_FAIL(326);
		actionQuestion->setText("First rejected action fixture");
		propose->click();
		if (!waitFor([&] { return applyAction->isEnabled(); }) ||
		    !actionStatus->text().contains("Review the proposed"))
			SOMA_TEST_FAIL(327);
		discardAction->click();
		if (applyAction->isEnabled() || actionStatus->text() != "No pending proposal.")
			SOMA_TEST_FAIL(328);
		actionQuestion->setText("Second carried proposal fixture");
		if (!waitFor([&] { return propose->isEnabled(); }))
			SOMA_TEST_FAIL(329);
		propose->click();
		if (!waitFor([&] { return applyAction->isEnabled(); }) || program != "scene1" ||
		    !actionStatus->text().contains("Review the proposed"))
			SOMA_TEST_FAIL(330);
		discardAction->click();
		if (applyAction->isEnabled() || program != "scene1")
			SOMA_TEST_FAIL(331);
	}
	// Save a reviewed scene cue without applying it, then replay after the
	// model has stopped. Persistent storage and the dock use identical IDs.
	actionQuestion->setText("Switch to Second scene");
	propose->click();
	if (!waitFor([&] { return applyAction->isEnabled(); }))
		SOMA_TEST_FAIL(125);
	auto *workflowName = second->findChild<QLineEdit *>("soma-workflow-name");
	auto *workflowSave = second->findChild<QPushButton *>("soma-workflow-save");
	auto *workflowList = second->findChild<QComboBox *>("soma-workflow-list");
	auto *workflowPrepare = second->findChild<QPushButton *>("soma-workflow-prepare");
	if (!workflowName || !workflowSave || !workflowList || !workflowPrepare)
		SOMA_TEST_FAIL(126);
	workflowName->setText("Scene cue");
	workflowSave->click();
	if (program != "scene1" || workflowList->count() != 1 || runtime->workflows().rows().size() != 1)
		SOMA_TEST_FAIL(127);
	native->setChecked(false);
	shared->setChecked(true);
	apply->click();
	if (!runtime->managedPeer())
		SOMA_TEST_FAIL(30);
	quickStop->click();
	if (!waitFor([&] {
		    return !runtime->managed().running() && !generate2->isEnabled() && !quickStop->isEnabled();
	    }) ||
	    runtime->peer().enabled() || !runtime->submitPeer("hello").isEmpty())
		SOMA_TEST_FAIL(31);
	// External proposals use the existing Connections fields, independently
	// of plugin sharing and without starting a managed model.
	{
		auto *provider = second->findChild<QComboBox *>("soma-action-provider");
		auto *port = second->findChild<QSpinBox *>("soma-generation-port");
		auto *id = second->findChild<QLineEdit *>("soma-generation-model");
		auto *key = second->findChild<QLineEdit *>("soma-generation-key");
		if (!provider || !port || !id || !key || provider->currentIndex() != 0)
			SOMA_TEST_FAIL(257);
		QTcpServer server;
		if (!server.listen(QHostAddress::LocalHost))
			SOMA_TEST_FAIL(258);
		int requests = 0;
		bool wire = true;
		QObject::connect(&server, &QTcpServer::newConnection, &server, [&] {
			auto *socket = server.nextPendingConnection();
			QObject::connect(socket, &QTcpSocket::readyRead, socket, [&, socket] {
				auto bytes = socket->property("request").toByteArray() + socket->readAll();
				socket->setProperty("request", bytes);
				const auto split = bytes.indexOf("\r\n\r\n");
				if (split < 0)
					return;
				const auto doc = QJsonDocument::fromJson(bytes.mid(split + 4));
				if (!doc.isObject())
					return;
				++requests;
				const auto obj = doc.object();
				wire = wire && bytes.startsWith("POST /v1/chat/completions ") &&
				       !bytes.toLower().contains("authorization:") &&
				       obj.value("model") == "fixture-external" && obj.value("max_tokens") == 1536;
				const bool tools = obj.value("tools").isArray();
				const QByteArray body =
					tools ? R"({"choices":[{"finish_reason":"tool_calls","message":{"role":"assistant","tool_calls":[{"id":"fixture-call","type":"function","function":{"name":"set_current_program_scene","arguments":"{\"target\":\"s2\",\"value\":true}"}}]}}]})"
					      : R"({"choices":[{"message":{"content":"{\"op\":\"set_current_program_scene\",\"target\":\"s2\",\"value\":true}"}}]})";
				socket->write(
					"HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nConnection: close\r\nContent-Length: " +
					QByteArray::number(body.size()) + "\r\n\r\n" + body);
				socket->disconnectFromHost();
			});
		});
		port->setValue(server.serverPort());
		id->setText("fixture-external");
		key->clear();
		provider->setCurrentIndex(1);
		actionQuestion->setText("Switch to Second scene");
		if (!waitFor([&] { return propose->isEnabled(); }) || runtime->managed().running() ||
		    runtime->peer().enabled())
			SOMA_TEST_FAIL(259);
		propose->click();
		if (!waitFor([&] { return applyAction->isEnabled(); }) || requests != 1 || !wire || program != "scene1")
			SOMA_TEST_FAIL(260);
		id->setText("changed-model");
		applyAction->click();
		if (program != "scene1" || applyAction->isEnabled())
			SOMA_TEST_FAIL(261);
		id->setText("fixture-external");
		native->setChecked(true);
		propose->click();
		if (!waitFor([&] { return applyAction->isEnabled(); }) || requests != 2 || !wire || program != "scene1")
			SOMA_TEST_FAIL(262);
		applyAction->click();
		if (program != "scene2" || actionStatus->text() != "verified" || runtime->managed().running())
			SOMA_TEST_FAIL(263);
		program = "scene1";
		native->setChecked(false);
		provider->setCurrentIndex(0);
		if (propose->isEnabled() || runtime->peer().enabled())
			SOMA_TEST_FAIL(264);
	}
	soma::SavedWorkflows persisted(profileDir.filePath("workflows.json"));
	if (!persisted.load() || persisted.rows().size() != 1 || persisted.rows().first().name != "Scene cue")
		SOMA_TEST_FAIL(128);
	workflowPrepare->click();
	if (!applyAction->isEnabled() || program != "scene1" || runtime->managed().running())
		SOMA_TEST_FAIL(129);
	applyAction->click();
	if (program != "scene2" || actionStatus->text() != "verified" || applyAction->isEnabled() ||
	    runtime->managed().running())
		SOMA_TEST_FAIL(130);
	workflowPrepare->click();
	if (applyAction->isEnabled() || !actionStatus->text().contains("already satisfied"))
		SOMA_TEST_FAIL(131);
	program = "scene1";
	{
		auto *builder = second->findChild<QToolButton *>("soma-manual-workflow-toggle");
		auto *op = second->findChild<QComboBox *>("soma-manual-workflow-op");
		auto *target = second->findChild<QComboBox *>("soma-manual-workflow-target");
		auto *add = second->findChild<QPushButton *>("soma-manual-workflow-add");
		auto *steps = second->findChild<QListWidget *>("soma-manual-workflow-steps");
		auto *name = second->findChild<QLineEdit *>("soma-manual-workflow-name");
		auto *saveManual = second->findChild<QPushButton *>("soma-manual-workflow-save");
		if (!builder || !op || !target || !add || !steps || !name || !saveManual)
			SOMA_TEST_FAIL(238);
		builder->setChecked(true);
		op->setCurrentIndex(op->findData("set_current_program_scene"));
		if (target->count() != 3 || add->isEnabled() || saveManual->isEnabled())
			SOMA_TEST_FAIL(239);
		target->setCurrentIndex(1); // already-satisfied First scene
		add->click();
		if (steps->count() != 1 || program != "scene1" || runtime->managed().running())
			SOMA_TEST_FAIL(240);
		target->setCurrentIndex(2); // duplicate scene-switch operation must be refused
		add->click();
		if (steps->count() != 1)
			SOMA_TEST_FAIL(241);
		name->setText("Manual scene cue");
		saveManual->click();
		if (runtime->workflows().rows().size() != 2 || program != "scene1" || runtime->managed().running() ||
		    steps->count() != 0)
			SOMA_TEST_FAIL(242);
		program = "scene2";
		workflowPrepare->click();
		if (!applyAction->isEnabled() || program != "scene2")
			SOMA_TEST_FAIL(243);
		applyAction->click();
		if (program != "scene1" || actionStatus->text() != "verified" || runtime->managed().running())
			SOMA_TEST_FAIL(244);
	}
	auto *role = second->findChild<QComboBox *>("soma-model-role");
	auto *profileName = second->findChild<QLineEdit *>("soma-profile-name");
	auto *save = second->findChild<QPushButton *>("soma-profile-save");
	auto *load = second->findChild<QPushButton *>("soma-profile-load");
	auto *profileList = second->findChild<QComboBox *>("soma-profile-list");
	auto *embed = second->findChild<QPushButton *>("soma-embedding-test");
	auto *embedInput = second->findChild<QPlainTextEdit *>("soma-memory-input");
	auto *embedResult = second->findChild<QPlainTextEdit *>("soma-embedding-result");
	if (!role || !profileName || !save || !load || !profileList || !embed || !embedInput || !embedResult)
		SOMA_TEST_FAIL(33);
	auto *pooling = second->findChild<QComboBox *>("soma-model-embedding-pooling");
	if (!pooling || pooling->isEnabled())
		SOMA_TEST_FAIL(326);
	role->setCurrentIndex(1);
	if (!pooling->isEnabled() || pooling->currentData().toString() != "mean")
		SOMA_TEST_FAIL(327);
	pooling->setCurrentIndex(pooling->findData("last"));
	qputenv("SOMA_TEST_EMBEDDING_POOLING", "last");
	if (!exe->text().isEmpty() || !modelPath->text().isEmpty())
		SOMA_TEST_FAIL(74);
	exe->setText(fixture);
	modelPath->setText(modelFile.fileName());
	profileName->setText("Fixture embeddings");
	save->click();
	soma::ModelProfiles restoredProfiles(profileDir.filePath("profiles.json"));
	if (!restoredProfiles.load() || restoredProfiles.rows().size() != 1 ||
	    !restoredProfiles.rows().first().config.embedding ||
	    restoredProfiles.rows().first().config.embeddingPooling != "last")
		SOMA_TEST_FAIL(34);
	role->setCurrentIndex(0);
	if (pooling->isEnabled() || pooling->currentData().toString() != "mean")
		SOMA_TEST_FAIL(328);
	exe->clear();
	modelPath->clear();
	profileList->setCurrentIndex(1);
	load->click();
	if (role->currentIndex() != 1 || pooling->currentData().toString() != "last" || exe->text() != fixture ||
	    modelPath->text() != modelFile.fileName() || runtime->embeddingModel().running())
		SOMA_TEST_FAIL(35);
	if (runtime->profiles().lastUsed(true) != "Fixture embeddings")
		SOMA_TEST_FAIL(230);
	auto *last = second->findChild<QPushButton *>("soma-profile-last");
	if (!last || !last->isEnabled())
		SOMA_TEST_FAIL(231);
	modelPath->clear();
	last->click();
	if (modelPath->text() != modelFile.fileName() || runtime->embeddingModel().running())
		SOMA_TEST_FAIL(232);
	{
		auto *mtp = second->findChild<QLineEdit *>("soma-model-mtp");
		auto *mtpMax = second->findChild<QSpinBox *>("soma-model-mtp-max");
		auto *selfSpec = second->findChild<QCheckBox *>("soma-model-self-spec");
		if (!mtp || !mtpMax || !selfSpec)
			SOMA_TEST_FAIL(321);
		role->setCurrentIndex(0);
		exe->setText(fixture);
		modelPath->setText(modelFile.fileName());
		mtp->setText("/fixture/mtp.gguf");
		mtpMax->setValue(6);
		selfSpec->setChecked(false);
		profileName->setText("Fixture MTP");
		save->click();
		soma::ModelProfiles mtpProfiles(profileDir.filePath("profiles.json"));
		if (!mtpProfiles.load())
			SOMA_TEST_FAIL(322);
		const bool saved =
			std::any_of(mtpProfiles.rows().begin(), mtpProfiles.rows().end(), [](const auto &row) {
				return row.name == "Fixture MTP" && !row.config.embedding && !row.config.selfSpec &&
				       row.config.mtpDraftPath == "/fixture/mtp.gguf" && row.config.mtpDraftMax == 6;
			});
		if (!saved || !runtime->profiles().remove("Fixture MTP"))
			SOMA_TEST_FAIL(323);
		mtp->clear();
		selfSpec->setChecked(true);
		mtpMax->setValue(16);
		profileName->setText("Fixture self spec");
		save->click();
		soma::ModelProfiles selfProfiles(profileDir.filePath("profiles.json"));
		if (!selfProfiles.load())
			SOMA_TEST_FAIL(324);
		const bool savedSelf =
			std::any_of(selfProfiles.rows().begin(), selfProfiles.rows().end(), [](const auto &row) {
				return row.name == "Fixture self spec" && !row.config.embedding &&
				       row.config.selfSpec && row.config.mtpDraftPath.isEmpty() &&
				       row.config.mtpDraftMax == 16;
			});
		if (!savedSelf || !runtime->profiles().remove("Fixture self spec"))
			SOMA_TEST_FAIL(325);
	}
	second->show();
	auto *memoryTabs = second->findChild<QTabWidget *>();
	somaSelectView(memoryTabs, "Local memory");
	auto *embeddingProfile = second->findChild<QComboBox *>("soma-embedding-quick-profile");
	auto *embeddingStart = second->findChild<QPushButton *>("soma-embedding-quick-start");
	auto *embeddingStop = second->findChild<QPushButton *>("soma-embedding-quick-stop");
	auto *embeddingSetup = second->findChild<QPushButton *>("soma-local-index-setup");
	auto *initialBind = second->findChild<QPushButton *>("soma-local-index-bind");
	if (!embeddingProfile || !embeddingStart || !embeddingStop || !embeddingSetup || !initialBind)
		SOMA_TEST_FAIL(233);
	embeddingSetup->click();
	if (somaCurrentView(memoryTabs) != "Models" || role->currentIndex() != 1)
		SOMA_TEST_FAIL(234);
	somaSelectView(memoryTabs, "Local memory");
	if (!waitFor([&] { return embeddingProfile->findText("Fixture embeddings") > 0; }))
		SOMA_TEST_FAIL(235);
	embeddingProfile->setCurrentIndex(embeddingProfile->findText("Fixture embeddings"));
	if (!embeddingStart->isEnabled() || embeddingStop->isEnabled() || initialBind->isEnabled() ||
	    runtime->embeddingModel().running())
		SOMA_TEST_FAIL(236);
	embeddingStart->click();
	if (!waitFor([&] { return runtime->embeddingModel().ready() && embeddingStop->isEnabled(); }) ||
	    runtime->localIndex().usable() || runtime->managed().running() ||
	    runtime->profiles().lastUsed(true) != "Fixture embeddings")
		SOMA_TEST_FAIL(36);
	embedInput->setPlainText("test embedding");
	embed->click();
	if (!waitFor([&] { return embedResult->toPlainText().contains("3 dimensions"); }))
		SOMA_TEST_FAIL(37);
	auto *bind = second->findChild<QPushButton *>("soma-local-index-bind");
	auto *store = second->findChild<QPushButton *>("soma-local-index-store");
	auto *find = second->findChild<QPushButton *>("soma-local-index-search");
	auto *provenance = second->findChild<QLineEdit *>("soma-local-index-source");
	auto *note = second->findChild<QPlainTextEdit *>("soma-local-index-input");
	auto *localResult = second->findChild<QPlainTextEdit *>("soma-local-index-result");
	if (!bind || !store || !find || !provenance || !note || !localResult)
		SOMA_TEST_FAIL(90);
	second->show();
	somaSelectView(second->findChild<QTabWidget *>(), "Local memory");
	if (!waitFor([&] { return bind->isEnabled(); }))
		SOMA_TEST_FAIL(91);
	bind->click();
	if (!waitFor([&] { return store->isEnabled(); }))
		SOMA_TEST_FAIL(92);
	if (provenance->text() != "Manual entry")
		SOMA_TEST_FAIL(237);
	provenance->setText("fixture source");
	note->setPlainText("Persistent fixture note");
	store->click();
	if (!waitFor([&] { return localResult->toPlainText().contains("Stored local vector"); }))
		SOMA_TEST_FAIL(93);
	note->setPlainText("fixture query");
	find->click();
	if (!waitFor([&] {
		    return localResult->toPlainText().contains("Persistent fixture note") &&
			   localResult->toPlainText().contains("fixture source");
	    }))
		SOMA_TEST_FAIL(94);
	// Prepare and review shared recall; deleting a reviewed record must
	// retire the exact prompt rather than sending stale evidence.
	if (!runtime->startManaged({fixture, modelFile.fileName(), 0, 2048, 2, true}))
		SOMA_TEST_FAIL(95);
	if (!waitFor([&] { return runtime->managed().ready(); }))
		SOMA_TEST_FAIL(96);
	auto *localRecall = second->findChild<QCheckBox *>("soma-use-local-memory");
	auto *prepareLocal = second->findChild<QPushButton *>("soma-prepare-context");
	auto *localPreview = second->findChild<QPlainTextEdit *>("soma-prompt-preview");
	if (!localRecall || !prepareLocal || !localPreview)
		SOMA_TEST_FAIL(97);
	somaSelectView(second->findChild<QTabWidget *>(), "Generate");
	question2->setText("Find my memory");
	localRecall->setChecked(true);
	if (generate2->isEnabled() || !prepareLocal->isEnabled())
		SOMA_TEST_FAIL(98);
	prepareLocal->click();
	if (!waitFor([&] {
		    return generate2->isEnabled() && localPreview->toPlainText().contains("Persistent fixture note") &&
			   localPreview->toPlainText().contains("shared-local");
	    }))
		SOMA_TEST_FAIL(99);
	generate2->click();
	if (!waitFor([&] { return answer->toPlainText() == "Shared local recall fixture"; }))
		SOMA_TEST_FAIL(100);
	prepareLocal->click();
	if (!waitFor([&] { return generate2->isEnabled(); }))
		SOMA_TEST_FAIL(101);
	auto index = runtime->localIndex().index();
	auto rows = index->rows();
	if (!rows || rows->size() != 1 || !index->remove(rows->first().id))
		SOMA_TEST_FAIL(102);
	generate2->click();
	if (generate2->isEnabled() || !localPreview->toPlainText().isEmpty() ||
	    !answer->toPlainText().contains("prepare again"))
		SOMA_TEST_FAIL(103);
	localRecall->setChecked(false);
	runtime->stopManaged();
	embeddingStop->click();
	if (!waitFor([&] { return !runtime->embeddingModel().running() && !runtime->localIndex().usable(); }))
		SOMA_TEST_FAIL(38);
	runtime->shutdown();
	delete second;
	fprintf(stderr, "Soma dock widget: PASS (native Qt palette, layout, plain text, refresh, close/reopen)\n");
	return 0;
}
