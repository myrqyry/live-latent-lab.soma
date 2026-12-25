#include <QListWidget>
// Test-only probe: real desktop frontend and Soma; deterministic local child.
#include <obs-module.h>
#include <util/platform.h>
#include <QPixmap>
#include <QScrollArea>
#include <QImage>
#include <QColor>
#include <algorithm>
#include <array>
#include "../tests/agent-memory-fixture.hpp"
#include "../tests/workspace-navigation.hpp"
#include <obs-frontend-api.h>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QApplication>
#include <QDockWidget>
#include <QDialog>
#include <QKeyEvent>
#include <QShortcut>
#include <QTest>
#include <QTabWidget>
#include <QEventLoop>
#include <QMessageBox>
#include <cstring>
#include <QCheckBox>
#include <QMessageBox>
#include <QAbstractButton>
#include <QToolButton>
#include <QJsonDocument>
#include <QJsonObject>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryFile>
#include <QTemporaryDir>
#include <QFileDialog>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QMainWindow>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QTimer>
#include <QTcpServer>
#include <QTcpSocket>
#include <QJsonArray>
#include <memory>

OBS_DECLARE_MODULE()
namespace {
void finish(QMainWindow *main, bool ok, const QString &message)
{
	QFile file(qEnvironmentVariable("SOMA_HOST_RECEIPT"));
	if (file.open(QIODevice::WriteOnly))
		file.write((QString(ok ? "PASS " : "FAIL ") + message + "\n").toUtf8());
	QTimer::singleShot(100, main, [main] { main->close(); });
}
QString program()
{
	auto *s = obs_frontend_get_current_scene();
	auto name = s ? QString::fromUtf8(obs_source_get_name(s)) : QString{};
	obs_source_release(s);
	return name;
}
int speechCalls = 0;
const char *speechName(void *)
{
	return "Local speech fixture";
}
void speechDestroy(void *) {}
void *speechCreate(obs_data_t *, obs_source_t *source)
{
	auto *handler = obs_source_get_proc_handler(source);
	proc_handler_add(
		handler, "void sound_tts_local_route_v1(out bool available, out string backend)",
		[](void *, calldata_t *c) {
			calldata_set_bool(c, "available", true);
			calldata_set_string(c, "backend", "fixture");
		},
		nullptr);
	proc_handler_add(
		handler, "void sound_tts_enqueue_local_v1(in string text, out bool accepted)",
		[](void *, calldata_t *c) {
			++speechCalls;
			calldata_set_bool(c, "accepted",
					  (QString::fromUtf8(calldata_string(c, "text")) ==
						   "Managed fixture response" ||
					   QString::fromUtf8(calldata_string(c, "text")) ==
						   "Ready to help with your production."));
		},
		nullptr);
	proc_handler_add(
		handler, "void sound_tts_status_v1(out int completed, out int failed)",
		[](void *, calldata_t *c) {
			calldata_set_int(c, "completed", 0);
			calldata_set_int(c, "failed", 0);
		},
		nullptr);
	proc_handler_add(
		handler, "void sound_tts_enqueue_local_ticket_v1(in string text,out bool accepted,out int request)",
		[](void *, calldata_t *c) {
			++speechCalls;
			calldata_set_bool(c, "accepted",
					  (QString::fromUtf8(calldata_string(c, "text")) ==
						   "Managed fixture response" ||
					   QString::fromUtf8(calldata_string(c, "text")) ==
						   "Ready to help with your production."));
			calldata_set_int(c, "request", 77);
		},
		nullptr);
	proc_handler_add(
		handler, "void sound_tts_request_status_v1(in int request,out string state)",
		[](void *, calldata_t *c) {
			calldata_set_string(c, "state",
					    calldata_int(c, "request") == 77 ? "audio_submitted" : "unknown");
		},
		nullptr);
	return source;
}
void registerSpeechFixture()
{
	static bool registered = false;
	if (registered)
		return;
	registered = true;
	obs_source_info info{};
	info.id = "lll.sound.tts_source";
	info.type = OBS_SOURCE_TYPE_INPUT;
	info.output_flags = OBS_SOURCE_AUDIO;
	info.get_name = speechName;
	info.create = speechCreate;
	info.destroy = speechDestroy;
	obs_register_source(&info);
}
int imageCalls = 0, musicCalls = 0;
void *promptCreate(obs_data_t *, obs_source_t *source)
{
	auto *h = obs_source_get_proc_handler(source);
	const bool image = !strcmp(obs_source_get_unversioned_id(source), "lll.sight.generator");
	proc_handler_add(
		h,
		image ? "void sight_generator_prompt_route_v1(out bool available)"
		      : "void sound_diffusion_prompt_route_v1(out bool available)",
		[](void *, calldata_t *c) { calldata_set_bool(c, "available", true); }, nullptr);
	proc_handler_add(
		h,
		image ? "void sight_generator_enqueue_prompt_v1(in string prompt, out bool accepted, out int request)"
		      : "void sound_diffusion_enqueue_prompt_v1(in string prompt, out bool accepted, out int request)",
		[](void *ctx, calldata_t *c) {
			++*static_cast<int *>(ctx);
			calldata_set_bool(c, "accepted",
					  QString::fromUtf8(calldata_string(c, "prompt")) == "Reviewed prompt");
			calldata_set_int(c, "request", 99);
		},
		image ? &imageCalls : &musicCalls);
	if (image)
		proc_handler_add(
			h, "void sight_generator_request_status_v1(in int request, out string state)",
			[](void *, calldata_t *c) {
				calldata_set_string(c, "state",
						    calldata_int(c, "request") == 99 ? "image_published" : "unknown");
			},
			nullptr);
	return source;
}
bool promptControls(QMainWindow *main, QComboBox *target, QPushButton *refresh, QPlainTextEdit *text, QPushButton *send,
		    QLabel *result)
{
	obs_source_info info{};
	info.type = OBS_SOURCE_TYPE_INPUT;
	info.get_name = speechName;
	info.create = promptCreate;
	info.destroy = speechDestroy;
	info.id = "lll.sight.generator";
	obs_register_source(&info);
	auto image = std::shared_ptr<obs_source_t>(obs_source_create(info.id, "Image fixture", nullptr, nullptr),
						   obs_source_release);
	info.id = "lll.sound.audio_diffusion_source";
	info.output_flags = OBS_SOURCE_AUDIO;
	obs_register_source(&info);
	auto music = std::shared_ptr<obs_source_t>(obs_source_create(info.id, "Music fixture", nullptr, nullptr),
						   obs_source_release);
	if (!image || !music)
		return false;
	refresh->click();
	for (const auto &label : {QString("Sight image: Image fixture"), QString("Sound music/SFX: Music fixture")}) {
		const int index = target->findText(label);
		if (index <= 0)
			return false;
		target->setCurrentIndex(index);
		if (!text->toPlainText().isEmpty() || send->isEnabled())
			return false;
		text->setPlainText("Reviewed prompt");
		if (!send->isEnabled())
			return false;
		auto confirm = [main](QMessageBox::StandardButton choice) {
			QTimer::singleShot(0, main, [choice] {
				for (auto *widget : QApplication::topLevelWidgets())
					if (auto *box = qobject_cast<QMessageBox *>(widget))
						if (auto *button = box->button(choice))
							button->click();
			});
		};
		const int before = imageCalls + musicCalls;
		confirm(QMessageBox::No);
		send->click();
		if (imageCalls + musicCalls != before || !send->isEnabled())
			return false;
		confirm(QMessageBox::Yes);
		send->click();
		if (imageCalls + musicCalls != before + 1 || send->isEnabled() ||
		    !result->text().contains("request 99"))
			return false;
		auto *ticket = main->findChild<QLabel *>("soma-creative-ticket");
		if (!ticket ||
		    !ticket->text().contains(label.startsWith("Sight") ? "Image published to source"
								       : "Provider does not expose request outcomes"))
			return false;
		refresh->click();
		if (send->isEnabled() || !ticket->text().contains("99"))
			return false;
	}
	return imageCalls == 1 && musicCalls == 1;
}
bool waitFor(const std::function<bool()> &pred, int ms)
{
	QElapsedTimer timer;
	timer.start();
	while (!pred() && timer.elapsed() < ms) {
		QEventLoop loop;
		QTimer::singleShot(25, &loop, &QEventLoop::quit);
		loop.exec();
	}
	return pred();
}
bool externalEvidenceControls(QMainWindow *main);
bool evidenceControls(QMainWindow *main, obs_sceneitem_t *item)
{
	auto *refresh = main->findChild<QPushButton *>("soma-evidence-refresh");
	auto *video = main->findChild<QComboBox *>("soma-evidence-video");
	auto *audio = main->findChild<QComboBox *>("soma-evidence-audio");
	auto *frame = main->findChild<QPushButton *>("soma-evidence-frame");
	auto *clip = main->findChild<QPushButton *>("soma-evidence-clip");
	auto *send = main->findChild<QPushButton *>("soma-evidence-send");
	auto *question = main->findChild<QLineEdit *>("soma-evidence-question");
	auto *preview = main->findChild<QLabel *>("soma-evidence-preview");
	auto *status = main->findChild<QLabel *>("soma-evidence-status");
	auto *answer = main->findChild<QPlainTextEdit *>("soma-evidence-answer");
	auto *countdown = main->findChild<QLabel *>("soma-evidence-review-countdown");
	if (!countdown || !countdown->text().isEmpty()) {
		fprintf(stderr, "Evidence setup failed at line %d\n", __LINE__);
		return false;
	}
	if (!refresh || !video || !audio || !frame || !clip || !send || !question || !preview || !status || !answer) {
		fprintf(stderr, "Evidence setup failed at line %d\n", __LINE__);
		return false;
	}
	QTabWidget *tabs = nullptr;
	for (auto *w = video->parentWidget(); w; w = w->parentWidget())
		if ((tabs = qobject_cast<QTabWidget *>(w)))
			break;
	if (!tabs) {
		fprintf(stderr, "Evidence setup failed at line %d\n", __LINE__);
		return false;
	}
	obs_source_info info{};
	info.id = "soma.evidence.fixture";
	info.type = OBS_SOURCE_TYPE_INPUT;
	info.output_flags = OBS_SOURCE_AUDIO;
	info.get_name = speechName;
	info.create = [](obs_data_t *, obs_source_t *s) -> void * {
		return s;
	};
	info.destroy = speechDestroy;
	obs_register_source(&info);
	auto *mic = obs_source_create(info.id, "Soma evidence audio fixture", nullptr, nullptr);
	if (!mic) {
		fprintf(stderr, "Evidence setup failed at line %d\n", __LINE__);
		return false;
	}
	auto held = std::shared_ptr<obs_source_t>(mic, obs_source_release);
	auto *source = obs_sceneitem_get_source(item);
	auto *settings = obs_source_get_settings(source);
	obs_data_set_int(settings, "color", 0xff0000ff);
	obs_source_update(source, settings);
	obs_data_release(settings);
	obs_sceneitem_set_visible(item, true);
	if (!waitFor([&] { return obs_source_showing(source); }, 2000)) {
		fprintf(stderr, "Evidence setup failed at line %d\n", __LINE__);
		return false;
	}
	auto *role = main->findChild<QComboBox *>("soma-model-role");
	auto *exe = main->findChild<QLineEdit *>("soma-model-executable");
	auto *model = main->findChild<QLineEdit *>("soma-model-path");
	auto *projector = main->findChild<QLineEdit *>("soma-model-projector");
	auto *start = main->findChild<QPushButton *>("soma-model-start");
	auto *stop = main->findChild<QPushButton *>("soma-model-stop");
	auto *bind = main->findChild<QPushButton *>("soma-local-index-bind");
	auto *localStatus = main->findChild<QLabel *>("soma-local-index-status");
	auto *localInput = main->findChild<QPlainTextEdit *>("soma-local-index-input");
	auto *localSearch = main->findChild<QPushButton *>("soma-local-index-search");
	auto *localResult = main->findChild<QPlainTextEdit *>("soma-local-index-result");
	auto *rememberFrame = main->findChild<QPushButton *>("soma-evidence-remember-frame");
	auto *rememberAudio = main->findChild<QPushButton *>("soma-evidence-remember-audio");
	auto *memoryNote = main->findChild<QLineEdit *>("soma-evidence-memory-note");
	auto *memoryStatus = main->findChild<QLabel *>("soma-evidence-memory-status");
	if (!role || !exe || !model || !projector || !start || !stop || !bind || !localStatus || !localInput ||
	    !localSearch || !localResult || !rememberFrame || !rememberAudio || !memoryNote || !memoryStatus) {
		fprintf(stderr, "Evidence setup failed at line %d\n", __LINE__);
		return false;
	}
	role->setCurrentIndex(1);
	exe->setText(qEnvironmentVariable("SOMA_FIXTURE_EXECUTABLE"));
	model->setText(qEnvironmentVariable("SOMA_FIXTURE_MODEL"));
	projector->setText(qEnvironmentVariable("SOMA_FIXTURE_MODEL") + ".projector");
	auto *embeddingName = main->findChild<QLineEdit *>("soma-profile-name");
	auto *embeddingSave = main->findChild<QPushButton *>("soma-profile-save");
	auto *embeddingProfile = main->findChild<QComboBox *>("soma-embedding-quick-profile");
	auto *embeddingStart = main->findChild<QPushButton *>("soma-embedding-quick-start");
	auto *embeddingStop = main->findChild<QPushButton *>("soma-embedding-quick-stop");
	auto *setup = main->findChild<QPushButton *>("soma-local-index-setup");
	auto *provenance = main->findChild<QLineEdit *>("soma-local-index-source");
	if (!embeddingName || !embeddingSave || !embeddingProfile || !embeddingStart || !embeddingStop || !setup ||
	    !provenance) {
		fprintf(stderr,
			"Embedding controls present: name=%d save=%d profile=%d start=%d stop=%d setup=%d provenance=%d\n",
			!!embeddingName, !!embeddingSave, !!embeddingProfile, !!embeddingStart, !!embeddingStop,
			!!setup, !!provenance);
		return false;
	}
	somaSelectView(tabs, "Models");
	embeddingName->setText("Host embedding fixture");
	embeddingSave->click();
	auto *saved = main->findChild<QComboBox *>("soma-profile-list");
	if (!saved || saved->findText("Host embedding fixture") < 1) {
		fprintf(stderr, "Embedding fixture profile save failed (enabled=%d role=%d)\n",
			embeddingSave->isEnabled(), role->currentIndex());
		for (auto *label : role->parentWidget()->findChildren<QLabel *>())
			if (label->text().contains("profile", Qt::CaseInsensitive))
				fprintf(stderr, "Profile feedback: %s\n", qPrintable(label->text()));
		{
			fprintf(stderr, "Evidence setup failed at line %d\n", __LINE__);
			return false;
		}
	}
	somaSelectView(tabs, "Local memory");
	setup->click();
	if (somaCurrentView(tabs) != "Models" || role->currentIndex() != 1) {
		fprintf(stderr, "Evidence setup failed at line %d\n", __LINE__);
		return false;
	}
	somaSelectView(tabs, "Local memory");
	if (!waitFor([&] { return embeddingProfile->findText("Host embedding fixture") > 0; }, 3000) ||
	    provenance->text() != "Manual entry") {
		fprintf(stderr, "Embedding fixture catalog or provenance mismatch: %d / %s\n",
			embeddingProfile->count(), qPrintable(provenance->text()));
		{
			fprintf(stderr, "Evidence setup failed at line %d\n", __LINE__);
			return false;
		}
	}
	embeddingProfile->setCurrentIndex(embeddingProfile->findText("Host embedding fixture"));
	if (!embeddingStart->isEnabled() || embeddingStop->isEnabled() || bind->isEnabled()) {
		fprintf(stderr, "Evidence setup failed at line %d\n", __LINE__);
		return false;
	}
	embeddingStart->click();
	if (!waitFor([&] { return bind->isEnabled() && embeddingStop->isEnabled(); }, 5000)) {
		fprintf(stderr, "Evidence setup failed at line %d\n", __LINE__);
		return false;
	}
	bind->click();
	if (!waitFor([&] { return localStatus->text().contains("Bound space:"); }, 5000)) {
		fprintf(stderr, "Evidence setup failed at line %d\n", __LINE__);
		return false;
	}
	fprintf(stderr,
		"Local memory: embedding profile start, setup navigation, default provenance and explicit bind PASS\n");
	role->setCurrentIndex(0);
	somaSelectView(tabs, "Evidence");
	if (!waitFor(
		    [&] {
			    return video->findText("Soma fixture color") > 0 &&
				   audio->findText("Soma evidence audio fixture") > 0;
		    },
		    2000) ||
	    video->currentIndex() != 0 || audio->currentIndex() != 0 || !preview->pixmap().isNull())
		return false;
	int vi = video->findText("Soma fixture color"), ai = audio->findText("Soma evidence audio fixture");
	if (vi < 1 || ai < 1)
		return false;
	video->setCurrentIndex(vi);
	audio->setCurrentIndex(ai);
	refresh->click();
	if (video->currentText() != "Soma fixture color" || audio->currentText() != "Soma evidence audio fixture")
		return false;
	question->setText("Describe captured fixture evidence");
	if (send->isEnabled() || !frame->isEnabled() || !clip->isEnabled())
		return false;
	frame->click();
	if (!countdown->text().isEmpty())
		return false;
	if (!waitFor([&] { return !preview->pixmap().isNull(); }, 3000)) {
		fprintf(stderr, "Frame evidence: %s\n", qPrintable(status->text()));
		return false;
	}
	if (!countdown->text().contains("30 s"))
		return false;
	auto pixels = preview->pixmap().toImage();
	auto color = pixels.pixelColor(pixels.width() / 2, pixels.height() / 2);
	if (color.red() < 200 || color.green() > 30 || color.blue() > 30) {
		fprintf(stderr, "Captured pixel %s\n", qPrintable(color.name()));
		return false;
	}
	clip->click();
	float data[480];
	std::fill_n(data, 480, .25f);
	obs_source_audio packet{};
	packet.data[0] = packet.data[1] = reinterpret_cast<const uint8_t *>(data);
	packet.frames = 480;
	packet.samples_per_sec = 48000;
	packet.speakers = SPEAKERS_STEREO;
	packet.format = AUDIO_FORMAT_FLOAT_PLANAR;
	const auto base = os_gettime_ns();
	for (int i = 0; i < 205; ++i) {
		packet.timestamp = base + uint64_t(i) * 10000000;
		obs_source_output_audio(mic, &packet);
	}
	if (!waitFor([&] { return status->text().contains("Audio captured"); }, 3000) || !send->isEnabled()) {
		fprintf(stderr, "Audio evidence: %s\n", qPrintable(status->text()));
		return false;
	}
	memoryNote->setText("Red OBS frame fixture");
	if (!rememberFrame->isEnabled())
		return false;
	rememberFrame->click();
	if (!waitFor([&] { return memoryStatus->text().contains("Stored local memory:") && rememberAudio->isEnabled(); },
		     4000))
		return false;
	memoryNote->setText("PCM OBS audio fixture");
	rememberAudio->click();
	if (!waitFor([&] { return memoryStatus->text().contains("Stored local memory:"); }, 4000))
		return false;
	send->click();
	if (!waitFor([&] { return answer->toPlainText() == "Captured image and audio fixture received"; }, 4000)) {
		fprintf(stderr, "Evidence response: %s\n", qPrintable(answer->toPlainText()));
		return false;
	}
	if (send->isEnabled() || !preview->pixmap().isNull() || !countdown->text().isEmpty())
		return false;
	if (!externalEvidenceControls(main))
		return false;
	frame->click();
	if (!waitFor([&] { return !preview->pixmap().isNull(); }, 3000))
		return false;
	somaSelectView(tabs, "Generate");
	if (!preview->pixmap().isNull() || send->isEnabled())
		return false;
	// Leave while audio capture is still registered, then re-enter. No retained
	// partial window and no inference submission.
	somaSelectView(tabs, "Evidence");
	clip->click();
	if (!status->text().contains("Capturing two seconds"))
		return false;
	somaSelectView(tabs, "Generate");
	if (!status->text().contains("No captured evidence") || send->isEnabled())
		return false;
	somaSelectView(tabs, "Local memory");
	localInput->setPlainText("Find captured evidence");
	localSearch->click();
	if (!waitFor(
		    [&] {
			    auto result = localResult->toPlainText();
			    return result.contains("Red OBS frame fixture") &&
				   result.contains("PCM OBS audio fixture") && result.contains("obs-source://") &&
				   result.contains("Soma fixture color") &&
				   result.contains("Soma evidence audio fixture");
		    },
		    4000))
		return false;
	auto *localRecall = main->findChild<QCheckBox *>("soma-use-local-memory");
	auto *managed = main->findChild<QCheckBox *>("soma-use-managed");
	auto *genQuestion = main->findChild<QLineEdit *>("soma-question");
	auto *genPrepare = main->findChild<QPushButton *>("soma-prepare-context");
	auto *genPreview = main->findChild<QPlainTextEdit *>("soma-prompt-preview");
	auto *generate = main->findChild<QPushButton *>("soma-generate");
	auto *genAnswer = main->findChild<QPlainTextEdit *>("soma-generation-result");
	if (!localRecall || !managed || !genQuestion || !genPrepare || !genPreview || !generate || !genAnswer)
		return false;
	somaSelectView(tabs, "Generate");
	managed->setChecked(true);
	genQuestion->setText("Find the captured evidence");
	localRecall->setChecked(true);
	if (generate->isEnabled() || !waitFor([&] { return genPrepare->isEnabled(); }, 3000))
		return false;
	genPrepare->click();
	if (!waitFor(
		    [&] {
			    return generate->isEnabled() &&
				   genPreview->toPlainText().contains("Red OBS frame fixture") &&
				   genPreview->toPlainText().contains("PCM OBS audio fixture") &&
				   genPreview->toPlainText().contains("shared-local");
		    },
		    4000))
		return false;
	generate->click();
	if (!waitFor([&] { return genAnswer->toPlainText() == "Shared local recall fixture"; }, 4000))
		return false;
	localRecall->setChecked(false);
	// A newly saved assistant may explicitly recall shared sensory notes,
	// without access to another assistant's private collection.
	somaSelectView(tabs, "Agents");
	auto *list = main->findChild<QComboBox *>("soma-agent-list");
	auto *name = main->findChild<QLineEdit *>("soma-agent-name");
	auto *persona = main->findChild<QPlainTextEdit *>("soma-agent-persona");
	auto *save = main->findChild<QPushButton *>("soma-agent-save");
	auto *toggle = main->findChild<QPushButton *>("soma-agent-memory-toggle");
	auto *shared = main->findChild<QCheckBox *>("soma-agent-shared-local");
	auto *recall = main->findChild<QCheckBox *>("soma-agent-use-recall");
	auto *prepare = main->findChild<QPushButton *>("soma-agent-prepare-recall");
	auto *recallPreview = main->findChild<QPlainTextEdit *>("soma-agent-recall-preview");
	auto *agentQuestion = main->findChild<QLineEdit *>("soma-agent-question");
	auto *agentSend = main->findChild<QPushButton *>("soma-agent-send");
	auto *transcript = main->findChild<QPlainTextEdit *>("soma-agent-transcript");
	auto *privateStore = main->findChild<QPushButton *>("soma-agent-memory-store");
	if (!list || !name || !persona || !save || !toggle || !shared || !recall || !prepare || !recallPreview ||
	    !agentQuestion || !agentSend || !transcript || !privateStore)
		return false;
	list->setCurrentIndex(0);
	name->setText("Shared recall fixture");
	persona->setPlainText("Answer from reviewed evidence");
	save->click();
	if (!toggle->isChecked())
		toggle->click();
	shared->setChecked(true);
	recall->setChecked(true);
	agentQuestion->setText("Recall the captured evidence");
	if (privateStore->isEnabled() || agentSend->isEnabled() || !waitFor([&] { return prepare->isEnabled(); }, 3000))
		return false;
	prepare->click();
	if (!waitFor(
		    [&] {
			    return agentSend->isEnabled() &&
				   recallPreview->toPlainText().contains("Red OBS frame fixture") &&
				   recallPreview->toPlainText().contains("PCM OBS audio fixture");
		    },
		    4000))
		return false;
	auto *recallSummary = main->findChild<QPlainTextEdit *>("soma-agent-recall-summary");
	auto *recallExact = main->findChild<QToolButton *>("soma-agent-recall-exact-toggle");
	const auto messages = QJsonDocument::fromJson(recallPreview->toPlainText().toUtf8()).array();
	if (!recallSummary || !recallExact || !recallSummary->isVisible() || recallPreview->isVisible() ||
	    !recallSummary->toPlainText().contains("Red OBS frame fixture") ||
	    !recallSummary->toPlainText().contains("PCM OBS audio fixture") || messages.size() < 2 ||
	    messages.first().toObject().value("role") != "system" ||
	    messages.last().toObject().value("role") != "user" ||
	    !messages.first().toObject().value("content").toString().contains("Answer from reviewed evidence"))
		return false;
	recallExact->setChecked(true);
	if (!recallPreview->isVisible() || !agentSend->isEnabled())
		return false;
	recallExact->setChecked(false);
	agentSend->click();
	if (!waitFor([&] { return transcript->toPlainText().contains("Shared local recall fixture"); }, 4000))
		return false;
	agentQuestion->setText("A different question");
	prepare->click();
	if (!waitFor([&] { return agentSend->isEnabled(); }, 4000))
		return false;
	list->setCurrentIndex(0);
	if (shared->isChecked() || recall->isChecked() || !recallPreview->toPlainText().isEmpty() ||
	    !recallSummary->toPlainText().isEmpty())
		return false;
	list->setCurrentIndex(list->findText("Shared recall fixture"));
	auto *remove = main->findChild<QPushButton *>("soma-agent-delete");
	if (!remove)
		remove = main->findChild<QPushButton *>("soma-agent-remove");
	if (!remove)
		return false;
	QTimer::singleShot(100, main, [] {
		if (auto *dialog = qobject_cast<QMessageBox *>(QApplication::activeModalWidget()))
			if (auto *yes = dialog->button(QMessageBox::Yes))
				yes->click();
	});
	remove->click();
	toggle->setChecked(false);
	somaSelectView(tabs, "Generate");
	role->setCurrentIndex(1);
	stop->click();
	role->setCurrentIndex(0);
	obs_sceneitem_set_visible(item, false);
	obs_source_remove(mic);
	return true;
}
// This runs in the isolated native OBS host, against the registered
// production ledger backend rather than the widget's callback fixture.
bool liveLedgerProof(QMainWindow *main, obs_source_t *input)
{
	using LedgerFn = bool (*)(obs_data_t *, obs_data_t *);
	auto *module = obs_get_module("live-latent-lab-soma");
	auto ledger = module ? reinterpret_cast<LedgerFn>(os_dlsym(obs_get_module_lib(module), "soma_ledger_v1"))
			     : nullptr;
	auto *capture = main->findChild<QPushButton *>("soma-inspect-ledger-capture");
	auto *drift = main->findChild<QPushButton *>("soma-inspect-ledger-drift");
	auto *status = main->findChild<QLabel *>("soma-inspect-ledger-status");
	if (!ledger || !capture || !drift || !status || !capture->isEnabled() || !drift->isEnabled())
		return false;
	auto invoke = [&](const char *op, const char *which = "", bool expected = true) -> QJsonObject {
		std::unique_ptr<obs_data_t, decltype(&obs_data_release)> request(obs_data_create(), obs_data_release),
			response(obs_data_create(), obs_data_release);
		obs_data_set_int(request.get(), "version", 1);
		obs_data_set_string(request.get(), "op", op);
		obs_data_set_string(request.get(), "which", which);
		if (!ledger(request.get(), response.get()) || obs_data_get_int(response.get(), "version") != 1 ||
		    obs_data_get_bool(response.get(), "ok") != expected)
			return {};
		if (!expected)
			return {{"error", QString::fromUtf8(obs_data_get_string(response.get(), "error"))}};
		return QJsonDocument::fromJson(obs_data_get_string(response.get(), "result")).object();
	};
	const auto initial = invoke("status");
	const auto inventory = invoke("inventory").value("inventory").toObject();
	const auto video = inventory.value("obs").toObject().value("video").toObject();
	bool hasFixture = false;
	for (const auto value : inventory.value("audio_inputs").toArray()) {
		const auto row = value.toObject();
		if (row.value("name") == "Preflight audio fixture" && row.value("muted").toBool() &&
		    row.value("linear_gain").toDouble() == 0.5)
			hasFixture = true;
	}
	if (initial.isEmpty() || initial.value("initialized").toBool() || inventory.size() != 3 ||
	    video.value("base_width").toInt() <= 0 || !hasFixture)
		return false;
	capture->click();
	const auto shown = invoke("show", "latest");
	const auto matched = invoke("diff", "latest");
	if (!status->text().contains("captured observed") || shown.value("classification") != "observed" ||
	    matched.value("classification") != "MATCH" || invoke("show", "good", false).isEmpty())
		return false;
	// The proof changes only the synthetic input, then restores it.
	obs_source_set_muted(input, false);
	const auto changed = invoke("diff", "latest");
	obs_source_set_muted(input, true);
	const auto restored = invoke("diff", "latest");
	const auto verified = invoke("verify");
	bool muteChange = false;
	for (const auto value : changed.value("differences").toArray()) {
		const auto row = value.toObject();
		if (row.value("path").toString().contains("audio_inputs") &&
		    row.value("path").toString().endsWith("muted"))
			muteChange = true;
	}
	drift->click();
	const bool ok = changed.value("classification") == "DRIFT" && muteChange &&
			restored.value("classification") == "MATCH" && verified.value("ok").toBool() &&
			verified.value("count").toInt() == 1 && status->text().contains("Settings drift check failed");
	fprintf(stderr,
		"Live settings ledger: %s native capture, exact mute drift/restoration, no false proven baseline\n",
		ok ? "PASS" : "FAIL");
	return ok;
}
bool productionPreflightControls(QMainWindow *main)
{
	auto *tabs = main->findChild<QTabWidget *>("soma-workspaces");
	auto *preflight = main->findChild<QPushButton *>("soma-inspect-preflight");
	auto *targets = main->findChild<QComboBox *>("soma-inspect-target");
	auto *summary = main->findChild<QPlainTextEdit *>("soma-inspect-summary");
	auto *preview = main->findChild<QPlainTextEdit *>("soma-inspect-preview");
	auto *status = main->findChild<QLabel *>("soma-inspect-status");
	auto *send = main->findChild<QPushButton *>("soma-inspect-send");
	auto *modelStop = main->findChild<QPushButton *>("soma-model-stop");
	if (!tabs || !preflight || !targets || !summary || !preview || !status || !send || !modelStop ||
	    modelStop->isEnabled()) {
		fprintf(stderr, "Preflight: missing controls or model already running\n");
		return false;
	}
	obs_source_info info{};
	info.id = "soma.preflight.fixture";
	info.type = OBS_SOURCE_TYPE_INPUT;
	info.output_flags = OBS_SOURCE_AUDIO;
	info.get_name = speechName;
	info.create = [](obs_data_t *, obs_source_t *source) -> void * {
		return source;
	};
	info.destroy = speechDestroy;
	obs_register_source(&info);
	auto input = std::unique_ptr<obs_source_t, decltype(&obs_source_release)>(
		obs_source_create(info.id, "Preflight audio fixture", nullptr, nullptr), obs_source_release);
	if (!input)
		return false;
	obs_source_set_muted(input.get(), true);
	obs_source_set_volume(input.get(), 0.5f);
	const auto scene = program();
	const bool streaming = obs_frontend_streaming_active(), recording = obs_frontend_recording_active();
	const auto previous = somaCurrentView(tabs);
	for (auto *w = tabs->parentWidget(); w; w = w->parentWidget())
		if (auto *dock = qobject_cast<QDockWidget *>(w)) {
			dock->show();
			break;
		}
	somaSelectView(tabs, "Inspect");
	targets->setCurrentIndex(0);
	if (!waitFor([&] { return preflight->isVisible() && preflight->isEnabled(); }, 2000)) {
		fprintf(stderr, "Preflight: not visible or disabled (visible=%d enabled=%d)\n", preflight->isVisible(),
			preflight->isEnabled());
		return false;
	}
	if (!liveLedgerProof(main, input.get())) {
		fprintf(stderr, "Live settings ledger native proof failed\n");
		return false;
	}
	preflight->click();
	const auto text = summary->toPlainText();
	const auto exact = QJsonDocument::fromJson(preview->toPlainText().toUtf8()).object();
	const auto broadcast = exact.value("broadcast").toObject();
	bool ok = text.contains("Production preflight") && text.contains("Preflight audio fixture: muted") &&
		  text.contains("Frame budget:") && text.contains("not an end-to-end test") &&
		  broadcast.value("program_scene").toString() == scene &&
		  broadcast.value("streaming").toBool() == streaming &&
		  broadcast.value("recording").toBool() == recording && status->text().contains("No model request") &&
		  !send->isEnabled() && !modelStop->isEnabled() && obs_source_muted(input.get()) &&
		  obs_source_get_volume(input.get()) == 0.5f && program() == scene &&
		  obs_frontend_streaming_active() == streaming && obs_frontend_recording_active() == recording;
	// Verify the actual frontend directory path is reflected only as metadata.
	char *recordPath = obs_frontend_get_current_record_output_path();
	const QString destination = QString::fromUtf8(recordPath ? recordPath : "");
	bfree(recordPath);
	const QFileInfo destinationInfo(destination);
	const auto health = exact.value("recording_health").toObject();
	const auto dest = health.value("destination").toObject();
	const QString expected = destination.isEmpty() || !destinationInfo.isAbsolute() ? "unknown"
				 : !destinationInfo.exists()                            ? "missing"
				 : destinationInfo.isDir()                              ? "directory"
											: "not_directory";
	ok = ok && dest.value("state") == expected && text.contains("Recording health") &&
	     text.contains("not verified playable") &&
	     (destination.isEmpty() || !preview->toPlainText().contains(destination)) &&
	     health.value("last_file").toObject().value("state") == (recording ? "deferred_active" : "unknown");
	fprintf(stderr,
		"Recording health preflight: %s native destination metadata (%s), no recording started or model request\n",
		ok ? "PASS" : "FAIL", qPrintable(expected));
	auto *pasteLog = main->findChild<QPushButton *>("soma-inspect-log");
	auto *clearLog = main->findChild<QPushButton *>("soma-inspect-log-clear");
	if (!pasteLog || !clearLog || !pasteLog->isEnabled() || clearLog->isEnabled())
		return false;
	pasteLog->click();
	if (!waitFor([] { return qobject_cast<QInputDialog *>(QApplication::activeModalWidget()) != nullptr; }, 2000))
		return false;
	auto *dialog = qobject_cast<QInputDialog *>(QApplication::activeModalWidget());
	dialog->setTextValue("12:00:01.001: NVENC error: PRIVATE_LOG_FIXTURE");
	dialog->accept();
	if (!waitFor([&] { return clearLog->isEnabled(); }, 2000))
		return false;
	ok = ok && summary->toPlainText().contains("Encoder error") &&
	     !preview->toPlainText().contains("PRIVATE_LOG_FIXTURE") && !send->isEnabled();
	preflight->click();
	const auto combined = QJsonDocument::fromJson(preview->toPlainText().toUtf8()).object();
	ok = ok && combined.value("historical_log").toObject().value("status") == "analyzed" &&
	     summary->toPlainText().contains("Historical log") &&
	     !preview->toPlainText().contains("PRIVATE_LOG_FIXTURE");
	clearLog->click();
	preflight->click();
	ok = ok && !clearLog->isEnabled() &&
	     !QJsonDocument::fromJson(preview->toPlainText().toUtf8()).object().contains("historical_log");
	auto *openLog = main->findChild<QPushButton *>("soma-inspect-log-file");
	QTemporaryFile file;
	if (!openLog || !file.open() ||
	    file.write("12:00:01.001: Video stopped, number of skipped frames due to encoding lag: 5/100 (5.0%)\n"
		       "12:00:02.001: NVENC error: PRIVATE_FILE_FIXTURE") < 0 ||
	    !file.flush())
		return false;
	openLog->click();
	if (!waitFor([] { return qobject_cast<QFileDialog *>(QApplication::activeModalWidget()) != nullptr; }, 2000))
		return false;
	auto *picker = qobject_cast<QFileDialog *>(QApplication::activeModalWidget());
	picker->selectFile(file.fileName());
	QMetaObject::invokeMethod(picker, "accept", Qt::DirectConnection);
	if (!waitFor([&] { return clearLog->isEnabled(); }, 2000))
		return false;
	const auto fileReport = QJsonDocument::fromJson(preview->toPlainText().toUtf8()).object();
	ok = ok &&
	     fileReport.value("frame_metrics")
			     .toObject()
			     .value("encoding_lag")
			     .toObject()
			     .value("reported_percent")
			     .toDouble(-1) == 5 &&
	     summary->toPlainText().contains("5.0%") && !preview->toPlainText().contains("PRIVATE_FILE_FIXTURE") &&
	     !preview->toPlainText().contains(file.fileName()) && !send->isEnabled();
	clearLog->click();
	auto *latest = main->findChild<QPushButton *>("soma-inspect-log-latest");
	auto *prior = main->findChild<QPushButton *>("soma-inspect-log-previous");
	if (!latest || !prior || !latest->isEnabled() || !prior->isEnabled())
		return false;
	latest->click();
	const auto latestReport = QJsonDocument::fromJson(preview->toPlainText().toUtf8()).object();
	ok = ok && latestReport.value("selection") == "latest_saved" &&
	     latestReport.value("timestamped_lines").toInt() > 2 &&
	     summary->toPlainText().contains("not verified as the running session") && !send->isEnabled();
	prior->click();
	const auto priorReport = QJsonDocument::fromJson(preview->toPlainText().toUtf8()).object();
	ok = ok && priorReport.value("selection") == "previous_saved" &&
	     priorReport.value("frame_metrics")
			     .toObject()
			     .value("encoding_lag")
			     .toObject()
			     .value("reported_percent")
			     .toDouble(-1) == 5 &&
	     !preview->toPlainText().contains("PRIVATE_COPILOT_LOG") && !send->isEnabled();
	clearLog->click();
	fprintf(stderr, "Inspect saved logs: %s latest real host log and seeded previous log, no model request\n",
		ok ? "PASS" : "FAIL");
	auto *openCrash = main->findChild<QPushButton *>("soma-inspect-crash-file");
	if (!openCrash || !openCrash->isEnabled())
		return false;
	openCrash->click();
	if (!waitFor([] { return qobject_cast<QFileDialog *>(QApplication::activeModalWidget()) != nullptr; }, 2000))
		return false;
	auto *crashPicker = qobject_cast<QFileDialog *>(QApplication::activeModalWidget());
	crashPicker->selectFile(QDir::tempPath() + "/PRIVATE_CRASH_REPORT.txt");
	QMetaObject::invokeMethod(crashPicker, "accept", Qt::DirectConnection);
	if (!waitFor([&] { return clearLog->isEnabled(); }, 2000))
		return false;
	const auto crashReport = QJsonDocument::fromJson(preview->toPlainText().toUtf8()).object();
	ok = ok && crashReport.value("exception_category") == "access_violation" &&
	     crashReport.value("fault_component") == "browser" &&
	     crashReport.value("crashed_thread_frames").toInt() == 2 &&
	     !preview->toPlainText().contains("PRIVATE_CRASH") && !preview->toPlainText().contains("graphics_driver") &&
	     summary->toPlainText().contains("not a root-cause verdict") && !send->isEnabled();
	preflight->click();
	const auto crashSnapshot = QJsonDocument::fromJson(preview->toPlainText().toUtf8()).object();
	ok = ok && crashSnapshot.value("historical_crash").toObject() == crashReport &&
	     !crashSnapshot.contains("historical_log");
	clearLog->click();
	fprintf(stderr, "Inspect crash: %s local file, typed crash provenance, no model request\\n",
		ok ? "PASS" : "FAIL");

	auto *probeLast = main->findChild<QPushButton *>("soma-inspect-recording-last");
	auto *probeFile = main->findChild<QPushButton *>("soma-inspect-recording-file");
	auto *clearProbe = main->findChild<QPushButton *>("soma-inspect-recording-clear");
	const auto mediaPath = QDir::tempPath() + "/PRIVATE_RECORDING_PROBE.mkv";
	QFile mediaFile(mediaPath);
	if (!probeLast || !probeFile || !clearProbe || !mediaFile.open(QIODevice::ReadOnly))
		return false;
	const auto originalMedia = mediaFile.readAll();
	mediaFile.close();
	auto selectMedia = [&](const QString &path) {
		probeFile->click();
		if (!waitFor([] { return qobject_cast<QFileDialog *>(QApplication::activeModalWidget()) != nullptr; },
			     2000))
			return false;
		auto *picker = qobject_cast<QFileDialog *>(QApplication::activeModalWidget());
		picker->selectFile(path);
		QMetaObject::invokeMethod(picker, "accept", Qt::DirectConnection);
		return true;
	};
	probeLast->click();
	ok = ok && waitFor([&] { return summary->toPlainText().contains("Select a nonempty regular"); }, 2000);
	clearProbe->click();
	if (!selectMedia(mediaPath) ||
	    !waitFor([&] { return summary->toPlainText().contains("Recognized container"); }, 5000))
		return false;
	const auto probe = QJsonDocument::fromJson(preview->toPlainText().toUtf8()).object();
	ok = ok && probe.value("status") == "probed" && probe.value("selection") == "selected_file" &&
	     probe.value("container") == "matroska/webm" && probe.value("video_streams").toInt() == 1 &&
	     probe.value("audio_streams").toInt() == 1 && probe.value("duration_seconds").toDouble() >= 0.9 &&
	     summary->toPlainText().contains("160 × 90") && summary->toPlainText().contains("not a full decode") &&
	     !preview->toPlainText().contains("PRIVATE_RECORDING_PROBE") && !send->isEnabled();
	preflight->click();
	ok = ok && QJsonDocument::fromJson(preview->toPlainText().toUtf8())
				   .object()
				   .value("recording_media_probe")
				   .toObject() == probe;
	clearProbe->click();
	preflight->click();
	ok = ok && !QJsonDocument::fromJson(preview->toPlainText().toUtf8()).object().contains("recording_media_probe");
	QTemporaryFile corrupt(QDir::tempPath() + "/corrupt-probe-XXXXXX.mkv");
	if (!corrupt.open() || corrupt.write("not a media container") <= 0 || !corrupt.flush() ||
	    !selectMedia(corrupt.fileName()) ||
	    !waitFor([&] { return summary->toPlainText().contains("Media probe failed"); }, 5000))
		return false;
	ok = ok && QJsonDocument::fromJson(preview->toPlainText().toUtf8()).object().value("status") == "probe_failed";
	clearProbe->click();
	if (!selectMedia(mediaPath))
		return false;
	clearProbe->click();
	ok = ok && waitFor([&] { return probeFile->isEnabled() && !clearProbe->isEnabled(); }, 3000) &&
	     preview->toPlainText().isEmpty() && summary->toPlainText().isEmpty() &&
	     mediaFile.open(QIODevice::ReadOnly) && mediaFile.readAll() == originalMedia && program() == scene &&
	     !modelStop->isEnabled() && obs_frontend_streaming_active() == streaming &&
	     obs_frontend_recording_active() == recording;
	fprintf(stderr,
		"Recording media probe: %s real local MKV audio/video, failure, cancellation, reviewed snapshot, unchanged file/output\n",
		ok ? "PASS" : "FAIL");
	if (!ok)
		fprintf(stderr, "Preflight mismatch: %s\n%s\n", qPrintable(status->text()), qPrintable(text));
	somaSelectView(tabs, previous);
	if (ok && summary->toPlainText().isEmpty() && preview->toPlainText().isEmpty()) {
		fprintf(stderr,
			"Production preflight: native broadcast state and muted audio inventory, historical paste and file frame-loss evidence, no model or output changes, snapshot retirement PASS\n");
		return true;
	}
	return false;
}
// A separate, keyless loopback generation endpoint. Verify the actual
// wire request independently of the existing managed model and MCP server.
struct ExternalDraftFixture {
	QTcpServer server;
	QSpinBox *port;
	QLineEdit *model, *key;
	QComboBox *provider;
	int priorPort = 0, requests = 0;
	QString priorModel, priorKey, response, expectedPrompt;
	bool json = false, media = false, wire = true, ready = false;
	QJsonArray lastMessages;
	ExternalDraftFixture(QMainWindow *main, const char *id)
		: port(main->findChild<QSpinBox *>("soma-generation-port")),
		  model(main->findChild<QLineEdit *>("soma-generation-model")),
		  key(main->findChild<QLineEdit *>("soma-generation-key")),
		  provider(main->findChild<QComboBox *>(id))
	{
		if (!port || !model || !key || !provider || provider->currentIndex() != 0 ||
		    !server.listen(QHostAddress::LocalHost))
			return;
		priorPort = port->value();
		priorModel = model->text();
		priorKey = key->text();
		QObject::connect(&server, &QTcpServer::newConnection, &server, [this] {
			auto *socket = server.nextPendingConnection();
			QObject::connect(socket, &QTcpSocket::readyRead, socket, [this, socket] {
				auto bytes = socket->property("request").toByteArray() + socket->readAll();
				socket->setProperty("request", bytes);
				auto split = bytes.indexOf("\r\n\r\n");
				if (split < 0)
					return;
				auto doc = QJsonDocument::fromJson(bytes.mid(split + 4));
				if (!doc.isObject())
					return;
				++requests;
				const auto obj = doc.object();
				lastMessages = obj.value("messages").toArray();
				const auto content = lastMessages.last().toObject().value("content");
				auto prompt = content.toString();
				if (media) {
					auto parts = content.toArray();
					const auto url = parts.isEmpty() ? QString{}
									 : parts.first()
										   .toObject()
										   .value("image_url")
										   .toObject()
										   .value("url")
										   .toString();
					auto pixels = QImage::fromData(QByteArray::fromBase64(
						url.mid(QString("data:image/jpeg;base64,").size()).toLatin1()));
					wire = wire && lastMessages.size() == 1 && parts.size() == 2 &&
					       url.startsWith("data:image/jpeg;base64,") && !pixels.isNull() &&
					       pixels.pixelColor(pixels.width() / 2, pixels.height() / 2).red() > 150;
					prompt = parts.last().toObject().value("text").toString();
				}
				wire = wire && bytes.startsWith("POST /v1/chat/completions ") &&
				       !bytes.toLower().contains("authorization:") &&
				       obj.value("model") == "external-draft-fixture" &&
				       obj.value("max_tokens") == 1536 && prompt.contains(expectedPrompt) &&
				       (obj.value("response_format").toObject().value("type") == "json_object") == json;
				const auto body =
					QJsonDocument(QJsonObject{{"choices",
								   QJsonArray{QJsonObject{
									   {"message",
									    QJsonObject{{"content", response}}}}}}})
						.toJson(QJsonDocument::Compact);
				socket->write(
					"HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nConnection: close\r\nContent-Length: " +
					QByteArray::number(body.size()) + "\r\n\r\n" + body);
				socket->disconnectFromHost();
			});
		});
		port->setValue(server.serverPort());
		model->setText("external-draft-fixture");
		key->clear();
		provider->setCurrentIndex(1);
		ready = true;
	}
	~ExternalDraftFixture()
	{
		if (!ready)
			return;
		provider->setCurrentIndex(0);
		port->setValue(priorPort);
		model->setText(priorModel);
		key->setText(priorKey);
	}
};
bool externalEvidenceControls(QMainWindow *main)
{
	ExternalDraftFixture fixture(main, "soma-evidence-provider");
	if (!fixture.ready) {
		fprintf(stderr, "External Evidence provider missing\n");
		return false;
	}
	fixture.media = true;
	fixture.expectedPrompt = "External red frame";
	fixture.response = "External image received";
	auto *frame = main->findChild<QPushButton *>("soma-evidence-frame");
	auto *send = main->findChild<QPushButton *>("soma-evidence-send");
	auto *clip = main->findChild<QPushButton *>("soma-evidence-clip");
	auto *question = main->findChild<QLineEdit *>("soma-evidence-question");
	auto *preview = main->findChild<QLabel *>("soma-evidence-preview");
	auto *answer = main->findChild<QPlainTextEdit *>("soma-evidence-answer");
	auto *status = main->findChild<QLabel *>("soma-evidence-status");
	if (!frame || !send || !clip || !question || !preview || !answer || !status)
		return false;
	question->setText(fixture.expectedPrompt);
	if (send->isEnabled() || fixture.requests)
		return false;
	frame->click();
	if (!waitFor([&] { return !preview->pixmap().isNull() && send->isEnabled(); }, 3000) || fixture.requests)
		return false;
	fixture.model->setText("changed");
	send->click();
	if (!waitFor([&] { return preview->pixmap().isNull() && !send->isEnabled(); }, 2000) || fixture.requests)
		return false;
	fixture.model->setText("external-draft-fixture");
	frame->click();
	if (!waitFor([&] { return send->isEnabled(); }, 3000) || fixture.requests)
		return false;
	send->click();
	if (!waitFor([&] { return answer->toPlainText() == fixture.response; }, 5000) || fixture.requests != 1 ||
	    !fixture.wire || !preview->pixmap().isNull() || send->isEnabled())
		return false;
	auto *sequence = main->findChild<QPushButton *>("soma-evidence-sequence");
	if (!sequence)
		return false;
	fixture.expectedPrompt = "three-panel contact sheet";
	fixture.response = "External contact sheet received";
	sequence->click();
	if (!waitFor([&] { return status->text().contains("3/3 captured") && send->isEnabled(); }, 8000) ||
	    fixture.requests != 1)
		return false;
	send->click();
	if (!waitFor([&] { return answer->toPlainText() == fixture.response; }, 5000) || fixture.requests != 2 ||
	    !fixture.wire || !preview->pixmap().isNull() || send->isEnabled())
		return false;
	// Audio remains capturable for the existing memory path, but must never
	// be silently omitted from an external image-only generation request.
	auto mic = std::unique_ptr<obs_source_t, decltype(&obs_source_release)>(
		obs_get_source_by_name("Soma evidence audio fixture"), obs_source_release);
	auto *clear = main->findChild<QPushButton *>("soma-evidence-clear");
	if (!mic || !clear)
		return false;
	frame->click();
	if (!waitFor([&] { return send->isEnabled(); }, 3000))
		return false;
	clip->click();
	float data[480];
	std::fill_n(data, 480, .25f);
	obs_source_audio packet{};
	packet.data[0] = packet.data[1] = reinterpret_cast<const uint8_t *>(data);
	packet.frames = 480;
	packet.samples_per_sec = 48000;
	packet.speakers = SPEAKERS_STEREO;
	packet.format = AUDIO_FORMAT_FLOAT_PLANAR;
	const auto base = os_gettime_ns();
	for (int i = 0; i < 205; ++i) {
		packet.timestamp = base + uint64_t(i) * 10000000;
		obs_source_output_audio(mic.get(), &packet);
	}
	if (!waitFor([&] { return status->text().contains("Audio captured"); }, 4000) || send->isEnabled() ||
	    !send->toolTip().contains("does not accept captured audio") || fixture.requests != 2)
		return false;
	clear->click();
	fixture.expectedPrompt = "External red frame";
	fixture.response = "External stale reply";
	frame->click();
	if (!waitFor([&] { return send->isEnabled(); }, 3000))
		return false;
	send->click();
	fixture.model->setText("changed");
	if (!waitFor([&] { return !answer->toPlainText().contains("Generating") && !send->isEnabled(); }, 3000) ||
	    answer->toPlainText() == fixture.response)
		return false;
	fprintf(stderr,
		"External Evidence: native frame and contact sheet, keyless image wire, mixed audio refused, stale capture and reply retirement PASS\n");
	return true;
}
bool inspectionControls(QMainWindow *main, obs_sceneitem_t *item)
{
	auto *refresh = main->findChild<QPushButton *>("soma-inspect-refresh");
	auto *targets = main->findChild<QComboBox *>("soma-inspect-target");
	auto *read = main->findChild<QPushButton *>("soma-inspect-read");
	auto *question = main->findChild<QLineEdit *>("soma-inspect-question");
	auto *prepare = main->findChild<QPushButton *>("soma-inspect-prepare");
	auto *preview = main->findChild<QPlainTextEdit *>("soma-inspect-preview");
	auto *send = main->findChild<QPushButton *>("soma-inspect-send");
	auto *answer = main->findChild<QPlainTextEdit *>("soma-inspect-answer");
	if (!refresh || !targets || !read || !question || !prepare || !preview || !send || !answer ||
	    !preview->isReadOnly() || !answer->isReadOnly())
		return false;
	QTabWidget *tabs = nullptr;
	QDockWidget *dock = nullptr;
	for (auto *w = targets->parentWidget(); w; w = w->parentWidget()) {
		if (!tabs)
			tabs = qobject_cast<QTabWidget *>(w);
		if (!dock)
			dock = qobject_cast<QDockWidget *>(w);
	}
	if (!tabs || !dock)
		return false;
	dock->show();
	somaSelectView(tabs, "Inspect");
	if (!waitFor([&] { return targets->isVisible(); }, 2000))
		return false;
	auto *monitor = main->findChild<QCheckBox *>("soma-inspect-monitor");
	auto *metrics = main->findChild<QLabel *>("soma-inspect-metrics");
	if (!monitor || !metrics || monitor->isChecked())
		return false;
	monitor->setChecked(true);
	if (!waitFor([&] { return metrics->text().contains("fps") && metrics->text().contains("Cumulative"); }, 2000))
		return false;
	if (!waitFor([&] { return metrics->text().contains("Last ") && metrics->text().contains("video skipped"); },
		     2500))
		return false;
	if (qEnvironmentVariableIntValue("SOMA_BUFFERING_PROBE") == 1) {
		// Actual Streaming Media source, no URL and no network. Idle is a
		// legitimate zero observation; absent capability must fail this probe.
		auto *media = obs_source_create("streaming_media_youtube", "Soma buffering fixture", nullptr, nullptr);
		if (!media)
			return false;
		refresh->click();
		const int mediaIndex = targets->findText("Soma buffering fixture", Qt::MatchStartsWith);
		bool visible = false, captured = false;
		if (mediaIndex > 0) {
			targets->setCurrentIndex(mediaIndex);
			visible = waitFor(
				[&] {
					return metrics->text().contains(
						"observed decoder buffering: 0 episode(s), 0.0 s");
				},
				4000);
			read->click();
			const auto sample = QJsonDocument::fromJson(preview->toPlainText().toUtf8())
						    .object()
						    .value("snapshot")
						    .toObject()
						    .value("provider_health")
						    .toObject()
						    .value("buffering")
						    .toObject();
			captured = sample.value("status") == "observed" && sample.value("episodes").toInt(-1) == 0 &&
				   sample.value("observedMs").toInt(-1) == 0 && !sample.contains("currentMs") &&
				   !send->isEnabled();
		}
		targets->setCurrentIndex(0);
		obs_source_remove(media);
		obs_source_release(media);
		refresh->click();
		fprintf(stderr, "SOMA_NATIVE_BUFFERING visible=%d captured=%d PASS=%d\n", visible, captured,
			visible && captured);
		if (!visible || !captured)
			return false;
	}
	vec2 pos{};
	vec2_set(&pos, 24, 42);
	obs_sceneitem_set_pos(item, &pos);
	if (targets->currentIndex() != 0 || !preview->toPlainText().isEmpty())
		return false;
	int index = targets->findText("Soma fixture color", Qt::MatchStartsWith);
	if (index < 1)
		return false;
	targets->setCurrentIndex(index);
	refresh->click();
	if (!targets->currentText().startsWith("Soma fixture color"))
		return false;
	read->click();
	auto *summary = main->findChild<QPlainTextEdit *>("soma-inspect-summary");
	auto *exactToggle = main->findChild<QToolButton *>("soma-inspect-exact-toggle");
	if (!summary || !exactToggle || !summary->isVisible() || preview->isVisible() ||
	    !summary->toPlainText().contains("Captured source: Soma fixture color") ||
	    !summary->toPlainText().contains("X: 24") || !summary->toPlainText().contains("Y: 42") ||
	    !summary->toPlainText().contains("Broadcast state"))
		return false;
	exactToggle->setChecked(true);
	if (!preview->isVisible() || summary->isVisible())
		return false;
	exactToggle->setChecked(false);
	if (!preview->toPlainText().contains("properties") || !preview->toPlainText().contains("recording") ||
	    !preview->toPlainText().contains("render_lagged_frames") ||
	    !preview->toPlainText().contains("provider_health") || !preview->toPlainText().contains("placements") ||
	    !preview->toPlainText().contains("\"x\": 24") || !preview->toPlainText().contains("\"y\": 42") ||
	    send->isEnabled())
		return false;
	// Inspect the actual native selection box, independent of visibility.
	obs_transform_info original{};
	obs_sceneitem_get_info2(item, &original);
	obs_sceneitem_crop originalCrop{};
	obs_sceneitem_get_crop(item, &originalCrop);
	obs_video_info video{};
	if (!obs_get_video_info(&video))
		return false;
	auto *geometrySource = obs_sceneitem_get_source(item);
	const double width = obs_source_get_width(geometrySource), height = obs_source_get_height(geometrySource);
	if (width <= 0 || height <= 0)
		return false;
	const float scale = float(std::min(video.base_width / width, video.base_height / height) * .4);
	obs_transform_info t = original;
	t.alignment = OBS_ALIGN_TOP | OBS_ALIGN_LEFT;
	t.bounds_type = OBS_BOUNDS_NONE;
	t.rot = 0;
	vec2_set(&t.scale, scale, scale);
	obs_sceneitem_crop crop{};
	obs_sceneitem_set_crop(item, &crop);
	const bool wasVisible = obs_sceneitem_visible(item);
	auto observe = [&](float x, float y, float rotation, const QString &state, double fraction) {
		vec2_set(&t.pos, x, y);
		t.rot = rotation;
		obs_sceneitem_set_info2(item, &t);
		obs_sceneitem_force_update_transform(item);
		read->click();
		auto doc = QJsonDocument::fromJson(preview->toPlainText().toUtf8());
		auto rows = doc.object().value("snapshot").toObject().value("placements").toArray();
		for (const auto &v : rows) {
			auto r = v.toObject();
			if (r.value("item_id").toString() != QString::number(obs_sceneitem_get_id(item)))
				continue;
			auto g = r.value("canvas_coverage").toObject();
			if (g.value("state") == state && std::abs(g.value("fraction").toDouble(-1) - fraction) < .005 &&
			    r.value("visible").toBool() == wasVisible &&
			    summary->toPlainText().contains("Canvas coverage"))
				return true;
		}
		return false;
	};
	bool inside = observe(0, 0, 0, "inside", 1);
	bool half = observe(float(-width * scale * .5), 0, 0, "partly_outside", .5);
	bool outside = observe(float(video.base_width + 20), 0, 0, "outside", 0);
	bool rotated = observe(float(height * scale * .5), 0, 90, "partly_outside", .5);
	obs_sceneitem_set_crop(item, &originalCrop);
	obs_sceneitem_set_info2(item, &original);
	obs_sceneitem_force_update_transform(item);
	read->click();
	fprintf(stderr, "INSPECT_FRAMING inside=%d half=%d outside=%d rotated=%d PASS=%d\n", inside, half, outside,
		rotated, inside && half && outside && rotated);
	if (!inside || !half || !outside || !rotated || obs_sceneitem_visible(item) != wasVisible)
		return false;
	question->setText("Describe this source");
	prepare->click();
	if (!waitFor([&] { return send->isEnabled(); }, 2000) ||
	    !preview->toPlainText().contains("read-only OBS snapshot"))
		return false;
	question->setText("Changed question");
	if (send->isEnabled() || !preview->toPlainText().isEmpty() || !summary->toPlainText().isEmpty())
		return false;
	prepare->click();
	if (!send->isEnabled())
		return false;
	send->click();
	if (!waitFor([&] { return answer->toPlainText() == "Read-only inspection fixture"; }, 5000) ||
	    obs_sceneitem_visible(item))
		return false;
	{
		ExternalDraftFixture fixture(main, "soma-inspect-provider");
		if (!fixture.ready)
			return false;
		fixture.expectedPrompt = "External inspection fixture";
		fixture.response = "External read-only answer";
		question->setText(fixture.expectedPrompt);
		if (!waitFor([&] { return prepare->isEnabled(); }, 3000))
			return false;
		prepare->click();
		if (!send->isEnabled() || fixture.requests)
			return false;
		fixture.model->setText("changed");
		send->click();
		if (fixture.requests || send->isEnabled())
			return false;
		fixture.model->setText("external-draft-fixture");
		prepare->click();
		if (!send->isEnabled())
			return false;
		send->click();
		if (!waitFor([&] { return answer->toPlainText() == fixture.response; }, 5000) ||
		    fixture.requests != 1 || !fixture.wire || obs_sceneitem_visible(item))
			return false;
		fprintf(stderr,
			"External Inspect: frozen snapshot, stale model rejection, keyless wire answer and no mutation PASS\n");
		targets->setCurrentIndex(0);
		fixture.expectedPrompt = "Explain production frame lag";
		fixture.response = "Production analysis fixture";
		question->setText(fixture.expectedPrompt);
		const auto before = program();
		const bool streaming = obs_frontend_streaming_active(), recording = obs_frontend_recording_active();
		if (!waitFor([&] { return prepare->isEnabled(); }, 2000))
			return false;
		prepare->click();
		if (!send->isEnabled() || fixture.requests != 1 ||
		    !summary->toPlainText().contains("Production preflight") ||
		    !preview->toPlainText().contains("audio_inputs"))
			return false;
		question->setText("Changed production question");
		if (send->isEnabled() || !preview->toPlainText().isEmpty())
			return false;
		question->setText(fixture.expectedPrompt);
		prepare->click();
		if (!send->isEnabled())
			return false;
		send->click();
		if (!waitFor([&] { return answer->toPlainText() == fixture.response; }, 5000) ||
		    fixture.requests != 2 || !fixture.wire || program() != before ||
		    obs_frontend_streaming_active() != streaming || obs_frontend_recording_active() != recording ||
		    obs_sceneitem_visible(item))
			return false;
		const auto prompt = fixture.lastMessages.last().toObject().value("content").toString();
		const auto payload = QJsonDocument::fromJson(prompt.mid(prompt.indexOf('\n') + 1).toUtf8()).object();
		if (payload.value("production").toObject().value("broadcast").toObject().value("program_scene") !=
			    before ||
		    !payload.value("production").toObject().value("audio_inputs").isArray())
			return false;
		targets->setCurrentIndex(index);
		fprintf(stderr,
			"Production question: no selected source, reviewed wire snapshot, question retirement, unchanged broadcast PASS\n");
	}
	prepare->click();
	if (!send->isEnabled())
		return false;
	somaSelectView(tabs, "Generate");
	if (send->isEnabled() || !preview->toPlainText().isEmpty() || monitor->isChecked() ||
	    metrics->text() != "Diagnostics off")
		return false;
	return !obs_sceneitem_visible(item);
}
bool audienceControls(QMainWindow *main, QTabWidget *tabs)
{
	auto *toggle = main->findChild<QPushButton *>("soma-agent-audience-toggle");
	auto *room = main->findChild<QLineEdit *>("soma-agent-audience-room");
	auto *text = main->findChild<QCheckBox *>("soma-agent-audience-text");
	auto *enabled = main->findChild<QCheckBox *>("soma-agent-audience-enabled");
	auto *suggestion = main->findChild<QPlainTextEdit *>("soma-agent-suggestion");
	auto *transcript = main->findChild<QPlainTextEdit *>("soma-agent-transcript");
	if (!toggle || !room || !text || !enabled || !suggestion || !transcript || enabled->isChecked() ||
	    text->isChecked())
		return false;
	toggle->setChecked(true);
	room->setText("room");
	text->setChecked(true);
	enabled->setChecked(true);
	if (!enabled->isChecked())
		return false;
	auto *handler = obs_get_signal_handler();
	if (!signal_handler_add(
		    handler,
		    "void chatterino7_chat_event_v1(int sequence, string type, string platform, string channel, string json)"))
		return false;
	auto publish = [&](QString type, QString channel, QString id, QString origin) {
		QJsonObject event{{"type", type},
				  {"platform", "twitch"},
				  {"channelName", channel},
				  {"id", id},
				  {"origin", origin},
				  {"message", QJsonObject{{"id", id},
							  {"text", "Hello scoped audience"},
							  {"user", QJsonObject{{"username", "omit identity"}}}}}};
		auto bytes = QJsonDocument(event).toJson(QJsonDocument::Compact);
		calldata_t c{};
		calldata_set_int(&c, "sequence", 1);
		calldata_set_string(&c, "type", type.toUtf8().constData());
		calldata_set_string(&c, "platform", "twitch");
		calldata_set_string(&c, "channel", channel.toUtf8().constData());
		calldata_set_string(&c, "json", bytes.constData());
		signal_handler_signal(handler, "chatterino7_chat_event_v1", &c);
		calldata_free(&c);
	};
	publish("message", "other", "a", "live");
	publish("message", "room", "b", "replay");
	if (waitFor([&] { return !suggestion->toPlainText().isEmpty(); }, 550))
		return false;
	const auto before = transcript->toPlainText();
	publish("message", "room", "c", "live");
	if (!waitFor([&] { return suggestion->toPlainText() == "Audience fixture response"; }, 5000) ||
	    transcript->toPlainText() != before)
		return false;
	publish("message-delete", "room", "c", "live");
	if (!waitFor([&] { return suggestion->toPlainText().isEmpty(); }, 1500))
		return false;
	somaSelectView(tabs, "Generate");
	if (enabled->isChecked())
		return false;
	publish("message", "room", "d", "live");
	somaSelectView(tabs, "Agents");
	if (waitFor([&] { return !suggestion->toPlainText().isEmpty(); }, 550) || enabled->isChecked())
		return false;
	toggle->setChecked(false);
	return true;
}
bool musicStructureControls(QMainWindow *main, QTabWidget *tabs, QPlainTextEdit *suggestion, QPlainTextEdit *transcript)
{
	auto *enabled = main->findChild<QCheckBox *>("soma-agent-music-events");
	auto *status = main->findChild<QLabel *>("soma-agent-music-status");
	QWidget *timeline = nullptr;
	for (auto *w : main->findChildren<QWidget *>())
		if (QString(w->metaObject()->className()) == "TimelineDock") {
			timeline = w;
			break;
		}
	QObject *scheduler = nullptr;
	if (timeline)
		for (auto *o : timeline->findChildren<QObject *>())
			if (QString(o->metaObject()->className()) == "TimelineScheduler") {
				scheduler = o;
				break;
			}
	if (!enabled || !status || !timeline || !scheduler || enabled->isChecked())
		return false;
	const auto conversation = transcript->toPlainText();
	const auto scene = program();
	QTemporaryFile cues;
	bool imported = false;
	if (!cues.open())
		return false;
	cues.write(
		R"([{"id":"beat","type":"beat_pulse","timeMs":700,"strength":1},{"id":"chorus","type":"chorus_power_moment","timeMs":2000,"durationMs":6000,"strength":1}])");
	cues.flush();
	QMetaObject::invokeMethod(timeline, "importMusicIntentFile", Qt::DirectConnection, Q_RETURN_ARG(bool, imported),
				  Q_ARG(QString, cues.fileName()));
	if (!imported)
		return false;
	auto seek = [&](double ms) {
		return QMetaObject::invokeMethod(scheduler, "seek", Qt::DirectConnection, Q_ARG(double, ms));
	};
	auto control = [&](const char *action) {
		return QMetaObject::invokeMethod(scheduler, action, Qt::DirectConnection);
	};
	control("pause");
	seek(0);
	enabled->setChecked(true);
	if (!waitFor([&] { return status->text().contains("Following"); }, 1500))
		return false;
	if (!control("start") || waitFor([&] { return !suggestion->toPlainText().isEmpty(); }, 1400))
		return false; // Beat must not trigger a suggestion.
	if (!waitFor([&] { return suggestion->toPlainText() == "Music structure fixture response"; }, 5500) ||
	    transcript->toPlainText() != conversation || program() != scene)
		return false;
	blog(LOG_INFO,
	     "SOMA_MUSIC native_provider=1 beat_ignored=1 chorus_suggestion=1 scene_unchanged=1 transcript_unchanged=1");
	control("pause");
	if (!waitFor([&] { return suggestion->toPlainText().isEmpty(); }, 1500))
		return false;
	// Seeking into the already-active chorus and resuming is a baseline.
	seek(3000);
	control("start");
	if (waitFor([&] { return !suggestion->toPlainText().isEmpty(); }, 850))
		return false;
	QMetaObject::invokeMethod(timeline, "clearMusicIntent", Qt::DirectConnection);
	if (!waitFor([&] { return status->text().contains("Waiting"); }, 1500))
		return false;
	somaSelectView(tabs, "Generate");
	if (!waitFor([&] { return !enabled->isChecked(); }, 1500))
		return false;
	control("pause");
	blog(LOG_INFO, "SOMA_MUSIC pause_retired=1 seek_baseline=1 provider_cleared=1 hide_revoked=1");
	somaSelectView(tabs, "Agents");
	return true;
}

bool agentControls(QMainWindow *main)
{
	auto *list = main->findChild<QComboBox *>("soma-agent-list");
	auto *name = main->findChild<QLineEdit *>("soma-agent-name");
	auto *persona = main->findChild<QPlainTextEdit *>("soma-agent-persona");
	auto *notes = main->findChild<QPlainTextEdit *>("soma-agent-notes");
	auto *save = main->findChild<QPushButton *>("soma-agent-save");
	auto *question = main->findChild<QLineEdit *>("soma-agent-question");
	auto *send = main->findChild<QPushButton *>("soma-agent-send");
	auto *transcript = main->findChild<QPlainTextEdit *>("soma-agent-transcript");
	auto *event = main->findChild<QCheckBox *>("soma-agent-events");
	auto *suggestion = main->findChild<QPlainTextEdit *>("soma-agent-suggestion");
	if (!list || !name || !persona || !notes || !save || !question || !send || !transcript || !event || !suggestion)
		return false;
	QTabWidget *tabs = nullptr;
	QDockWidget *dock = nullptr;
	for (auto *w = list->parentWidget(); w; w = w->parentWidget()) {
		if (!tabs)
			tabs = qobject_cast<QTabWidget *>(w);
		if (!dock)
			dock = qobject_cast<QDockWidget *>(w);
	}
	if (!tabs || !dock)
		return false;
	dock->show();
	somaSelectView(tabs, "Agents");
	if (!waitFor([&] { return list->isVisible(); }, 2000) || event->isChecked())
		return false;
	name->setText("Producer");
	persona->setPlainText("Concise producer");
	notes->setPlainText("Approved note");
	save->click();
	if (list->findText("Producer") <= 0)
		return false;
	question->setText("hello");
	if (!waitFor([&] { return send->isEnabled(); }, 3000))
		return false;
	send->click();
	if (!waitFor([&] { return transcript->toPlainText().contains("Managed fixture response"); }, 4000))
		return false;
	if (!verifyAgentRecallControls(main, [](std::function<bool()> p) { return waitFor(p, 4000); }))
		return false;
	{
		ExternalDraftFixture fixture(main, "soma-agent-provider");
		if (!fixture.ready || !transcript->toPlainText().isEmpty() || event->isEnabled() || event->isChecked())
			return false;
		fixture.expectedPrompt = "External agent greeting";
		fixture.response = "External agent reply";
		question->setText(fixture.expectedPrompt);
		if (!waitFor([&] { return send->isEnabled(); }, 3000))
			return false;
		send->click();
		if (!waitFor([&] { return transcript->toPlainText().contains(fixture.response); }, 5000) ||
		    fixture.requests != 1 || !fixture.wire || fixture.lastMessages.size() != 2 ||
		    !fixture.lastMessages.first().toObject().value("content").toString().contains("Concise producer") ||
		    !fixture.lastMessages.first().toObject().value("content").toString().contains("Approved note"))
			return false;
		fixture.expectedPrompt = "External follow-up";
		fixture.response = "External second reply";
		question->setText(fixture.expectedPrompt);
		send->click();
		if (!waitFor([&] { return transcript->toPlainText().contains(fixture.response); }, 5000) ||
		    fixture.requests != 2 || !fixture.wire || fixture.lastMessages.size() != 4 ||
		    fixture.lastMessages[2].toObject().value("content") != "External agent reply")
			return false;
		fixture.expectedPrompt = "External stale request";
		fixture.response = "Must not display";
		question->setText(fixture.expectedPrompt);
		send->click();
		fixture.model->setText("changed");
		if (!waitFor([&] { return transcript->toPlainText().isEmpty(); }, 3000))
			return false;
		question->setText("Next question");
		if (!waitFor([&] { return send->isEnabled(); }, 5000) || fixture.requests != 3 ||
		    transcript->toPlainText().contains("Must not display") || event->isEnabled())
			return false;
		fprintf(stderr,
			"External Agents: persona and notes, bounded conversation history, stale model retirement and managed-only suggestions PASS\n");
	}
	if (qEnvironmentVariableIntValue("SOMA_MUSIC_PROBE") == 1) {
		if (!musicStructureControls(main, tabs, suggestion, transcript))
			return false;
		// Existing scene-source toggle starts a new admission session.
		event->setChecked(true);
		event->setChecked(false);
	}
	if (!audienceControls(main, tabs))
		return false;
	const auto conversation = transcript->toPlainText();
	auto scene =
		std::shared_ptr<obs_scene_t>(obs_scene_create("Soma agent event fixture scene"), obs_scene_release);
	if (!scene)
		return false;
	event->setChecked(true);
	obs_frontend_set_current_scene(obs_scene_get_source(scene.get()));
	if (!waitFor([&] { return suggestion->toPlainText() == "Managed fixture response"; }, 5000))
		return false;
	if (program() != "Soma agent event fixture scene" || transcript->toPlainText() != conversation)
		return false;
	// Explicitly re-enable the event source to establish a new baseline.
	event->setChecked(false);
	auto delayed = std::shared_ptr<obs_scene_t>(obs_scene_create("Slow suggestion fixture"), obs_scene_release);
	auto *status = main->findChild<QLabel *>("soma-agent-status");
	if (!delayed || !status)
		return false;
	event->setChecked(true);
	obs_frontend_set_current_scene(obs_scene_get_source(delayed.get()));
	if (!waitFor([&] { return status->text() == "Drafting event suggestion…"; }, 3000))
		return false;
	question->setText("Foreground during suggestion");
	if (!waitFor([&] { return send->isEnabled(); }, 500))
		return false;
	send->click();
	if (!waitFor(
		    [&] {
			    return transcript->toPlainText().contains("Foreground during suggestion") &&
				   status->text().startsWith("Response received");
		    },
		    4000))
		return false;
	if (waitFor([&] { return !suggestion->toPlainText().isEmpty(); }, 1700))
		return false;
	somaSelectView(tabs, "Generate");
	if (!waitFor([&] { return !event->isChecked(); }, 2000) || !suggestion->toPlainText().isEmpty())
		return false;
	somaSelectView(tabs, "Agents");
	list->setCurrentIndex(0);
	if (!transcript->toPlainText().isEmpty() || !notes->toPlainText().isEmpty())
		return false;
	list->setCurrentIndex(list->findText("Producer"));
	if (notes->toPlainText() != "Approved note" || !transcript->toPlainText().isEmpty())
		return false;
	return true;
}
bool mcpControls(QMainWindow *main, bool actual = false)
{
	auto *endpoint = main->findChild<QLineEdit *>("soma-mcp-endpoint");
	auto *connectButton = main->findChild<QPushButton *>("soma-mcp-connect");
	auto *disconnect = main->findChild<QPushButton *>("soma-mcp-disconnect");
	auto *tools = main->findChild<QComboBox *>("soma-mcp-tools");
	auto *question = main->findChild<QLineEdit *>("soma-mcp-question");
	auto *draft = main->findChild<QPushButton *>("soma-mcp-draft");
	auto *selectDraft = main->findChild<QPushButton *>("soma-mcp-select-draft");
	auto *args = main->findChild<QPlainTextEdit *>("soma-mcp-arguments");
	auto *call = main->findChild<QPushButton *>("soma-mcp-call");
	auto *status = main->findChild<QLabel *>("soma-mcp-status");
	auto *result = main->findChild<QPlainTextEdit *>("soma-mcp-result");
	auto failure = [&](int line) {
		fprintf(stderr, "MCP dock failure line %d, status=%s, args=%s, tools=%d, call=%d, visible=%d\n", line,
			status ? qPrintable(status->text()) : "(missing)",
			args ? qPrintable(args->toPlainText()) : "(missing)", tools ? tools->count() : -1,
			call ? call->isEnabled() : 0, endpoint ? endpoint->isVisible() : 0);
		return false;
	};

	if (!endpoint || !connectButton || !disconnect || !tools || !question || !draft || !selectDraft || !args ||
	    !call || !status || !result)
		return failure(__LINE__);
	QTabWidget *tabs = nullptr;
	for (auto *w = endpoint->parentWidget(); w; w = w->parentWidget())
		if ((tabs = qobject_cast<QTabWidget *>(w)))
			break;
	if (!tabs)
		return failure(__LINE__);
	auto previous = somaCurrentView(tabs);
	somaSelectView(tabs, "MCP");
	QTcpServer server;
	if (!server.listen(QHostAddress::LocalHost))
		return failure(__LINE__);
	int calls = 0;
	bool changed = false;
	QObject::connect(&server, &QTcpServer::newConnection, &server, [&] {
		auto *s = server.nextPendingConnection();
		QObject::connect(s, &QTcpSocket::readyRead, s, [&, s] {
			auto bytes = s->property("request").toByteArray() + s->readAll();
			s->setProperty("request", bytes);
			auto split = bytes.indexOf("\r\n\r\n");
			if (split < 0)
				return;
			if (bytes.startsWith("DELETE ")) {
				s->write("HTTP/1.1 200 OK\r\nContent-Length: 0\r\nConnection: close\r\n\r\n");
				s->disconnectFromHost();
				return;
			}
			auto doc = QJsonDocument::fromJson(bytes.mid(split + 4));
			if (!doc.isObject())
				return;
			auto o = doc.object();
			auto method = o.value("method").toString();
			auto id = o.value("id");
			QJsonObject reply;
			QByteArray code = "200 OK", body, header;
			if (method == "initialize") {
				reply = {{"protocolVersion", "2025-11-25"},
					 {"capabilities", QJsonObject{{"tools", QJsonObject{}}}},
					 {"serverInfo", QJsonObject{{"name", "host fixture"}, {"version", "1"}}}};
				header = "Mcp-Session-Id: host-fixture\r\n";
			} else if (method == "notifications/initialized")
				code = "202 Accepted";
			else if (method == "tools/list") {
				reply = {{"tools",
					  QJsonArray{
						  QJsonObject{{"name", "status"},
							      {"description", "Read service status"},
							      {"inputSchema", QJsonObject{{"type", "object"}}}},
						  QJsonObject{
							  {"name", "echo"},
							  {"description", changed ? "Changed echo" : "Echo fixture"},
							  {"inputSchema",
							   QJsonObject{{"type", "object"},
								       {"properties",
									QJsonObject{{"text",
										     QJsonObject{{"type", "string"}}}}},
								       {"required", QJsonArray{"text"}}}}}}}};
			} else if (method == "tools/call") {
				++calls;
				reply = {{"content", QJsonArray{QJsonObject{{"type", "text"},
									    {"text", o.value("params")
											     .toObject()
											     .value("arguments")
											     .toObject()
											     .value("text")}}}}};
			} else
				return;
			if (!id.isUndefined())
				body = QJsonDocument(QJsonObject{{"jsonrpc", "2.0"}, {"id", id}, {"result", reply}})
					       .toJson(QJsonDocument::Compact);
			s->write("HTTP/1.1 " + code + "\r\nContent-Type: application/json\r\n" + header +
				 "Connection: close\r\nContent-Length: " + QByteArray::number(body.size()) +
				 "\r\n\r\n" + body);
			s->disconnectFromHost();
		});
	});
	endpoint->setText(QString("http://127.0.0.1:%1/mcp").arg(server.serverPort()));
	connectButton->click();
	if (!waitFor([&] { return tools->count() == 2 && call->isEnabled(); }, 4000) || calls)
		return failure(__LINE__);
	if (!actual) {
		if (tools->currentText() != "status")
			return failure(__LINE__);
		question->setText("MCP choose echo fixture");
		if (!waitFor([&] { return selectDraft->isEnabled(); }, 3000))
			return failure(__LINE__);
		selectDraft->click();
		if (!waitFor([&] { return status->text().contains("not executed"); }, 5000) ||
		    tools->currentText() != "echo" || !args->toPlainText().contains("selected MCP fixture") || calls)
			return failure(__LINE__);
		const auto original = args->toPlainText();
		for (const auto &request :
		     {QString("MCP invalid selection fixture"), QString("MCP no matching tool fixture")}) {
			question->setText(request);
			if (!waitFor([&] { return selectDraft->isEnabled(); }, 3000))
				return failure(__LINE__);
			selectDraft->click();
			if (!waitFor([&] { return status->text().contains("unchanged"); }, 5000) ||
			    tools->currentText() != "echo" || args->toPlainText() != original || calls)
				return failure(__LINE__);
		}
		question->setText("MCP choose echo fixture");
		if (!waitFor([&] { return selectDraft->isEnabled(); }, 3000))
			return failure(__LINE__);
		selectDraft->click();
		question->setText("Changed while drafting");
		if (!waitFor([&] { return selectDraft->isEnabled(); }, 5000) || tools->currentText() != "echo" ||
		    args->toPlainText() != original || status->text().contains("Selecting a tool") || calls)
			return failure(__LINE__);
		fprintf(stderr,
			"MCP conversational drafting: exact two-tool catalog, matching tool and arguments, unknown/no-match preservation, stale draft rejection, no invocation PASS\n");
	}
	tools->setCurrentIndex(tools->findText("status"));
	tools->setCurrentIndex(tools->findText("echo"));
	auto *field = main->findChild<QLineEdit *>("soma-mcp-field-text");
	auto *include = main->findChild<QCheckBox *>("soma-mcp-include-text");
	if (!field || !include || include->isChecked())
		return failure(__LINE__);
	include->setChecked(true);
	field->setText("manual draft");
	if (QJsonDocument::fromJson(args->toPlainText().toUtf8()).object().value("text") != "manual draft" || calls)
		return failure(__LINE__);
	question->setText(actual ? "Echo the text native MCP fixture, exactly." : "MCP echo fixture");
	if (!waitFor([&] { return draft->isEnabled(); }, 3000))
		return failure(__LINE__);
	draft->click();
	if (!waitFor(
		    [&] {
			    return args->toPlainText().contains("native MCP fixture") &&
					   status->text().contains("not executed") ||
				   status->text().contains("unchanged") || status->text().contains("failed");
		    },
		    actual ? 60000 : 5000) ||
	    !status->text().contains("not executed") || calls)
		return failure(__LINE__);
	if (!include->isChecked() || field->text() != "native MCP fixture")
		return failure(__LINE__);
	if (!actual) {
		field->setText("reviewed native MCP fixture");
		if (!waitFor([&] { return draft->isEnabled(); }, 3000))
			return failure(__LINE__);
		draft->click();
		if (!waitFor([&] { return args->toPlainText().contains("carried MCP fixture"); }, 5000) ||
		    !status->text().contains("not executed") || calls)
			return failure(__LINE__);
		fprintf(stderr,
			"MCP revision carry: edited arguments seeded bounded revision context, no invocation PASS\n");
	}
	auto confirm = [&](QMessageBox::StandardButton choice) {
		QTimer::singleShot(100, main, [choice] {
			if (auto *b = qobject_cast<QMessageBox *>(QApplication::activeModalWidget()))
				if (auto *button = b->button(choice))
					button->click();
		});
		call->click();
	};
	confirm(QMessageBox::Cancel);
	if (calls)
		return failure(__LINE__);
	changed = true;
	confirm(QMessageBox::Yes);
	if (!waitFor([&] { return status->text().contains("definition changed") && call->isEnabled(); }, 4000) ||
	    calls || tools->currentText() != "echo" || args->toPlainText() != "{}")
		return failure(__LINE__);
	field = main->findChild<QLineEdit *>("soma-mcp-field-text");
	include = main->findChild<QCheckBox *>("soma-mcp-include-text");
	if (!field || !include)
		return failure(__LINE__);
	include->setChecked(true);
	field->setText("reviewed MCP echo");
	confirm(QMessageBox::Yes);
	if (!waitFor([&] { return result->toPlainText().contains("reviewed MCP echo"); }, 4000) || calls != 1)
		return failure(__LINE__);
	if (result->toPlainText() != "reviewed MCP echo")
		return failure(__LINE__);
	if (!actual) {
		ExternalDraftFixture fixture(main, "soma-mcp-provider");
		if (!fixture.ready)
			return failure(__LINE__);
		fixture.json = true;
		fixture.expectedPrompt = "External select fixture";
		fixture.response = R"({"tool":"echo","arguments":{"text":"external selected"}})";
		question->setText(fixture.expectedPrompt);
		if (!waitFor([&] { return selectDraft->isEnabled(); }, 3000))
			return failure(__LINE__);
		selectDraft->click();
		if (!waitFor([&] { return status->text().contains("not executed"); }, 5000) || fixture.requests != 1 ||
		    !fixture.wire || tools->currentText() != "echo" ||
		    !args->toPlainText().contains("external selected") || calls != 1)
			return failure(__LINE__);
		fixture.expectedPrompt = "External args fixture";
		fixture.response = R"({"text":"external arguments"})";
		question->setText(fixture.expectedPrompt);
		if (!waitFor([&] { return draft->isEnabled(); }, 3000))
			return failure(__LINE__);
		draft->click();
		if (!waitFor([&] { return args->toPlainText().contains("external arguments"); }, 5000) ||
		    fixture.requests != 2 || !fixture.wire || calls != 1)
			return failure(__LINE__);
		const auto prior = args->toPlainText();
		fixture.response = R"({"text":"stale external arguments"})";
		draft->click();
		fixture.model->setText("changed");
		if (!waitFor([&] { return draft->isEnabled(); }, 5000) || fixture.requests != 3 ||
		    args->toPlainText() != prior || calls != 1)
			return failure(__LINE__);
		fprintf(stderr,
			"External MCP: keyless selection and argument drafts, stale connection rejection, no invocation PASS\n");
	}
	auto *rawResult = main->findChild<QPlainTextEdit *>("soma-mcp-raw-result");
	if (!rawResult || !rawResult->toPlainText().contains("\"content\""))
		return failure(__LINE__);
	disconnect->click();
	auto *recent = main->findChild<QComboBox *>("soma-mcp-recent");
	if (!recent || recent->findData(endpoint->text()) < 1)
		return failure(__LINE__);
	if (call->isEnabled() || tools->count() != 0)
		return failure(__LINE__);
	somaSelectView(tabs, previous);
	fprintf(stderr,
		"MCP dock: discovery, local draft, Cancel, stale definition, reviewed echo and disconnect PASS\n");
	return true;
}
bool overlayControls(QMainWindow *main, bool actual = false)
{
	auto *view = main->findChild<QComboBox *>("soma-overlay-view");
	auto *question = main->findChild<QLineEdit *>("soma-overlay-question");
	auto *compose = main->findChild<QPushButton *>("soma-overlay-compose");
	auto *settings = main->findChild<QPlainTextEdit *>("soma-overlay-settings");
	auto *channel = main->findChild<QLineEdit *>("soma-overlay-channel");
	auto *url = main->findChild<QLineEdit *>("soma-overlay-url");
	auto *scene = main->findChild<QComboBox *>("soma-overlay-scene");
	auto *refresh = main->findChild<QPushButton *>("soma-overlay-refresh");
	auto *install = main->findChild<QPushButton *>("soma-overlay-install");
	auto *status = main->findChild<QLabel *>("soma-overlay-status");
	if (!view || !question || !compose || !settings || !channel || !url || !scene || !refresh || !install ||
	    !status)
		return false;
	QTabWidget *tabs = nullptr;
	for (auto *w = view->parentWidget(); w; w = w->parentWidget())
		if ((tabs = qobject_cast<QTabWidget *>(w)))
			break;
	if (!tabs)
		return false;
	auto previous = somaCurrentView(tabs);
	somaSelectView(tabs, "Overlay Kit");
	auto *toggle = main->findChild<QToolButton *>("soma-overlay-toggle");
	if (!toggle)
		return false;
	toggle->setChecked(true);
	view->setCurrentIndex(view->findData("wall"));
	auto *sizeControl = main->findChild<QDoubleSpinBox *>("soma-overlay-field-wallSize");
	auto *includeSize = main->findChild<QCheckBox *>("soma-overlay-include-wallSize");
	if (!sizeControl || !includeSize || includeSize->isChecked())
		return false;
	includeSize->setChecked(true);
	sizeControl->setValue(48);
	if (QJsonDocument::fromJson(settings->toPlainText().toUtf8()).object().value("wallSize") != 48)
		return false;
	if (!actual) {
		ExternalDraftFixture fixture(main, "soma-overlay-provider");
		if (!fixture.ready)
			return false;
		fixture.expectedPrompt = "External wall fixture";
		fixture.response = R"({"wallSize":64})";
		question->setText(fixture.expectedPrompt);
		if (!waitFor([&] { return compose->isEnabled(); }, 3000))
			return false;
		compose->click();
		if (!waitFor([&] { return status->text() == "Validated draft. Nothing installed."; }, 5000) ||
		    fixture.requests != 1 || !fixture.wire || sizeControl->value() != 64 || install->isEnabled())
			return false;
		const auto prior = settings->toPlainText();
		fixture.response = R"({"wallSize":72})";
		compose->click();
		fixture.model->setText("changed");
		if (!waitFor([&] { return compose->isEnabled(); }, 5000) || fixture.requests != 2 ||
		    settings->toPlainText() != prior || install->isEnabled())
			return false;
		sizeControl->setValue(48);
		fprintf(stderr,
			"External Overlay: appearance draft, stale reply rejection and no source installation PASS\n");
	}
	question->setText(actual ? "Set material to ink-wash, color to warm, and motion to orbit."
				 : "Warm orbit fixture");
	if (!waitFor([&] { return compose->isEnabled(); }, 3000))
		return false;
	compose->click();
	if (!waitFor([&] { return status->text() == "Validated draft. Nothing installed."; }, actual ? 90000 : 5000)) {
		fprintf(stderr, "Overlay compose: %s\n", qPrintable(status->text()));
		return false;
	}
	auto draft = QJsonDocument::fromJson(settings->toPlainText().toUtf8()).object();
	fprintf(stderr, "Overlay draft: %s\n", qPrintable(settings->toPlainText()));
	if (draft.value("wallStyle") != "ink-wash" || draft.value("wallColor") != "warm" ||
	    draft.value("motion") != "orbit" || draft.value("wallSize") != 48 || !url->text().isEmpty())
		return false;
	auto *material = main->findChild<QComboBox *>("soma-overlay-field-wallStyle");
	if (!material || material->currentData().toString() != "ink-wash" || sizeControl->value() != 48 ||
	    !includeSize->isChecked())
		return false;
	const char *id = nullptr;
	bool browser = false;
	for (size_t i = 0; obs_enum_input_types(i, &id); ++i)
		if (QString::fromUtf8(id) == "browser_source")
			browser = true;
	if (!browser && qEnvironmentVariable("SOMA_REAL_BROWSER") == "1") {
		fprintf(stderr, "Required real Browser Source is unavailable\n");
		return false;
	}
	if (!browser) {
		obs_source_info info{};
		info.id = "browser_source";
		info.type = OBS_SOURCE_TYPE_INPUT;
		info.get_name = speechName;
		info.create = [](obs_data_t *, obs_source_t *s) -> void * {
			return s;
		};
		info.destroy = speechDestroy;
		obs_register_source(&info);
	}
	refresh->click();
	scene->setCurrentIndex(scene->findText("Soma fixture second scene"));
	if (install->isEnabled())
		return false;
	channel->setText("fixture_room");
	if (!install->isEnabled() || !url->text().contains("wallSize=48") ||
	    !url->text().contains("channel=fixture_room"))
		return false;
	auto confirm = [&](QMessageBox::StandardButton choice) {
		QTimer::singleShot(100, main, [choice] {
			if (auto *b = qobject_cast<QMessageBox *>(QApplication::activeModalWidget()))
				if (auto *button = b->button(choice))
					button->click();
		});
		install->click();
	};
	confirm(QMessageBox::Cancel);
	auto *existing = obs_get_source_by_name("Overlay Kit Emote Wall");
	if (existing) {
		obs_source_release(existing);
		return false;
	}
	confirm(QMessageBox::Yes);
	auto *source = obs_get_source_by_name("Overlay Kit Emote Wall");
	if (!source)
		return false;
	auto held = std::shared_ptr<obs_source_t>(source, obs_source_release);
	auto *owner = obs_get_source_by_name("Soma fixture second scene");
	auto sceneRef = std::shared_ptr<obs_source_t>(owner, obs_source_release);
	auto *placement = owner ? obs_scene_find_source(obs_scene_from_source(owner), "Overlay Kit Emote Wall")
				: nullptr;
	auto *data = obs_source_get_settings(source);
	bool ok = placement && QString::fromUtf8(obs_data_get_string(data, "url")) == url->text() &&
		  obs_data_get_int(data, "width") == 1920 && obs_data_get_int(data, "height") == 1080 &&
		  status->text().contains("placement verified");
	obs_data_release(data);
	confirm(QMessageBox::Yes);
	ok = ok && status->text().contains("already exists");
	if (!ok)
		return false;
	auto *existingList = main->findChild<QComboBox *>("soma-overlay-existing");
	auto *refreshExisting = main->findChild<QPushButton *>("soma-overlay-existing-refresh");
	auto *loadExisting = main->findChild<QPushButton *>("soma-overlay-existing-load");
	auto *update = main->findChild<QPushButton *>("soma-overlay-update");
	auto *newDraft = main->findChild<QPushButton *>("soma-overlay-new");
	if (!existingList || !refreshExisting || !loadExisting || !update || !newDraft)
		return false;
	const QString originalUrl =
		"https://myrqyry.github.io/overlay-kit/wall.html?source=kick%3Aone&source=twitch%3Atwo&wallStyle=ink-wash&wallColor=warm&motion=orbit&wallSize=48&unknown=a%2Bb%20c#fixture=opaque%2Fvalue";
	auto setUrl = [&](const QString &value) {
		auto *patch = obs_data_create();
		obs_data_set_string(patch, "url", value.toUtf8().constData());
		obs_source_update(source, patch);
		obs_data_release(patch);
	};
	auto currentUrl = [&] {
		auto *read = obs_source_get_settings(source);
		auto result = QString::fromUtf8(obs_data_get_string(read, "url"));
		obs_data_release(read);
		return result;
	};
	auto *custom = obs_data_create();
	obs_data_set_string(custom, "url", originalUrl.toUtf8().constData());
	obs_data_set_int(custom, "width", 1234);
	obs_data_set_int(custom, "height", 567);
	obs_data_set_string(custom, "css", "body { opacity: 0.8; }");
	obs_source_update(source, custom);
	obs_data_release(custom);
	auto *another = obs_scene_create("Overlay shared placement fixture");
	if (!another)
		return false;
	auto other = std::shared_ptr<obs_scene_t>(another, obs_scene_release);
	auto *secondPlacement = obs_scene_add(another, source);
	if (!secondPlacement)
		return false;
	obs_sceneitem_set_visible(placement, false);
	obs_sceneitem_set_locked(placement, true);
	if (browser) {
		vec2 p;
		vec2_set(&p, 123, 234);
		obs_sceneitem_set_pos(placement, &p);
	}
	auto load = [&] {
		refreshExisting->click();
		existingList->setCurrentIndex(existingList->findData(QString::fromUtf8(obs_source_get_uuid(source))));
		if (!loadExisting->isEnabled())
			return false;
		loadExisting->click();
		return !update->isEnabled() && !install->isEnabled() && url->text().isEmpty() &&
		       !settings->toPlainText().contains("opaque") && !settings->toPlainText().contains("source=");
	};
	if (!load())
		return false;
	question->setText(actual ? "Change wallSize to 72 pixels; keep all other settings unchanged."
				 : "Larger wall fixture");
	if (!waitFor([&] { return compose->isEnabled(); }, 3000))
		return false;
	compose->click();
	if (!waitFor([&] { return update->isEnabled() && status->text() == "Validated draft. Nothing installed."; },
		     actual ? 90000 : 5000)) {
		fprintf(stderr, "Overlay edit compose: %s\n", qPrintable(status->text()));
		return false;
	}
	auto revision = QJsonDocument::fromJson(settings->toPlainText().toUtf8()).object();
	if (revision.value("wallSize") != 72 || revision.value("motion") != "orbit" || currentUrl() != originalUrl)
		return false;
	auto confirmUpdate = [&](QMessageBox::StandardButton choice, bool stale = false) {
		QTimer::singleShot(100, main, [&, choice, stale] {
			if (stale)
				setUrl(originalUrl + "&fixture_external"); // fragment change only, still stale
			if (auto *b = qobject_cast<QMessageBox *>(QApplication::activeModalWidget()))
				if (auto *button = b->button(choice))
					button->click();
		});
		update->click();
	};
	confirmUpdate(QMessageBox::Cancel);
	if (currentUrl() != originalUrl)
		return false;
	confirmUpdate(QMessageBox::Yes, true);
	if (!status->text().contains("Source changed") || currentUrl() != originalUrl + "&fixture_external" ||
	    update->isEnabled() || install->isEnabled() || !settings->toPlainText().contains("72"))
		return false;
	setUrl(originalUrl);
	if (!load())
		return false;
	if (sizeControl->value() != 48 || !includeSize->isChecked())
		return false;
	sizeControl->setValue(72);
	if (currentUrl() != originalUrl ||
	    QJsonDocument::fromJson(settings->toPlainText().toUtf8()).object().value("wallSize") != 72 ||
	    !update->isEnabled())
		return false;
	confirmUpdate(QMessageBox::Yes);
	auto expected = originalUrl;
	expected.replace("wallSize=48", "wallSize=72");
	auto *read = obs_source_get_settings(source);
	ok = status->text().contains("URL readback verified") && currentUrl() == expected &&
	     obs_data_get_int(read, "width") == 1234 && obs_data_get_int(read, "height") == 567 &&
	     QString::fromUtf8(obs_data_get_string(read, "css")) == "body { opacity: 0.8; }" &&
	     !obs_sceneitem_visible(placement) && obs_sceneitem_locked(placement) &&
	     obs_sceneitem_get_source(secondPlacement) == source && !update->isEnabled();
	obs_data_release(read);
	if (browser) {
		vec2 p;
		obs_sceneitem_get_pos(placement, &p);
		ok = ok && std::abs(p.x - 123) < 0.01 && std::abs(p.y - 234) < 0.01;
	}
	newDraft->click();
	fprintf(stderr, "Overlay existing-source update (%s Browser Source): %s\n", browser ? "real" : "fixture",
		ok ? "PASS" : "FAIL");
	obs_sceneitem_remove(secondPlacement);

	if (placement)
		obs_sceneitem_remove(placement);
	obs_source_remove(source);
	somaSelectView(tabs, previous);
	fprintf(stderr, "Overlay source install/readback (%s Browser Source): %s\n", browser ? "real" : "fixture",
		ok ? "PASS" : "FAIL");
	return ok;
}
void creativeTest(QMainWindow *main, QPushButton *stop)
{
	auto *refresh = main->findChild<QPushButton *>("soma-creative-refresh");
	auto *target = main->findChild<QComboBox *>("soma-creative-target");
	auto *prompt = main->findChild<QLineEdit *>("soma-creative-prompt");
	auto *draft = main->findChild<QPushButton *>("soma-creative-draft");
	auto *text = main->findChild<QPlainTextEdit *>("soma-creative-text");
	auto *send = main->findChild<QPushButton *>("soma-creative-send");
	auto *result = main->findChild<QLabel *>("soma-creative-result");
	if (!refresh || !target || !prompt || !draft || !text || !send || !result)
		return finish(main, false, "creative controls unavailable");
	registerSpeechFixture();
	auto *source = obs_source_create("lll.sound.tts_source", "Soma fixture speech", nullptr, nullptr);
	if (!source)
		return finish(main, false, "speech fixture unavailable");
	auto retained = std::shared_ptr<obs_source_t>(source, obs_source_release);
	somaSelectView(main->findChild<QTabWidget *>("soma-workspaces"), "Media");
	refresh->click();
	if (target->count() != 2 || send->isEnabled())
		return finish(main, false, "creative selection must be explicit");
	target->setCurrentIndex(1);
	{
		ExternalDraftFixture fixture(main, "soma-creative-provider");
		if (!fixture.ready)
			return finish(main, false, "external Media provider unavailable");
		fixture.expectedPrompt = "External greeting";
		fixture.response = "External speech draft";
		prompt->setText(fixture.expectedPrompt);
		if (!waitFor([&] { return draft->isEnabled(); }, 3000))
			return finish(main, false, "external Media draft disabled");
		draft->click();
		if (!waitFor([&] { return text->toPlainText() == fixture.response; }, 5000) || fixture.requests != 1 ||
		    !fixture.wire || speechCalls)
			return finish(main, false, "external Media wire or draft failed");
		fixture.response = "Stale draft";
		draft->click();
		fixture.model->setText("changed");
		if (!waitFor([&] { return draft->isEnabled(); }, 5000) || fixture.requests != 2 ||
		    text->toPlainText() != "External speech draft" || speechCalls)
			return finish(main, false, "external Media stale draft overwrote editor");
		fprintf(stderr,
			"External Media: keyless speech draft, stale reply rejected, no speech dispatch PASS\n");
	}
	text->clear();
	prompt->setText("Draft a short greeting");
	if (!draft->isEnabled())
		return finish(main, false, "draft unavailable");
	draft->click();
	auto *poll = new QTimer(main);
	auto age = std::make_shared<QElapsedTimer>();
	age->start();
	QObject::connect(poll, &QTimer::timeout, main, [=] {
		(void)retained;
		if (!send->isEnabled() && age->elapsed() < 5000)
			return;
		poll->stop();
		if (!send->isEnabled() || text->toPlainText() != "Managed fixture response" || speechCalls)
			return finish(main, false, "draft delivery or premature speech");
		send->click();
		auto *ticket = main->findChild<QLabel *>("soma-creative-ticket");
		const bool ok = ticket && ticket->text().contains("Audio submitted to OBS") &&
				ticket->text().contains("77") && speechCalls == 1 && !send->isEnabled() &&
				result->text().contains("Accepted by Sound") &&
				result->text().contains("not yet verified");
		refresh->click();
		if (send->isEnabled() || !result->text().contains("Accepted by Sound") || speechCalls != 1)
			return finish(main, false, "refresh lost creative submission receipt");
		const bool prompts = ok && promptControls(main, target, refresh, text, send, result);
		const bool agents = prompts && agentControls(main);
		stop->click();
		finish(main, agents,
		       "native workflow, captured image/audio evidence and reviewed local recall, creative confirmation, persistent agent, read-only inspection, real scene and scoped audience signal suggestions, foreground priority (fixtures)");
	});
	poll->start(100);
}
// Separate actual-model qualification: synthetic OBS inputs, same dock
// controls, actual model endpoint, and no user profile/media.
bool realEvidence(QMainWindow *main, obs_sceneitem_t *item)
{
	auto *refresh = main->findChild<QPushButton *>("soma-evidence-refresh");
	auto *video = main->findChild<QComboBox *>("soma-evidence-video");
	auto *audio = main->findChild<QComboBox *>("soma-evidence-audio");
	auto *frame = main->findChild<QPushButton *>("soma-evidence-frame");
	auto *clip = main->findChild<QPushButton *>("soma-evidence-clip");
	auto *send = main->findChild<QPushButton *>("soma-evidence-send");
	auto *question = main->findChild<QLineEdit *>("soma-evidence-question");
	auto *preview = main->findChild<QLabel *>("soma-evidence-preview");
	auto *status = main->findChild<QLabel *>("soma-evidence-status");
	auto *answer = main->findChild<QPlainTextEdit *>("soma-evidence-answer");
	if (!refresh || !video || !audio || !frame || !clip || !send || !question || !preview || !status || !answer)
		return false;
	QTabWidget *tabs = nullptr;
	for (auto *w = video->parentWidget(); w; w = w->parentWidget())
		if ((tabs = qobject_cast<QTabWidget *>(w)))
			break;
	if (!tabs)
		return false;
	obs_source_info info{};
	info.id = "soma.real.audio";
	info.type = OBS_SOURCE_TYPE_INPUT;
	info.output_flags = OBS_SOURCE_AUDIO;
	info.get_name = speechName;
	info.create = [](obs_data_t *, obs_source_t *s) -> void * {
		return s;
	};
	info.destroy = speechDestroy;
	obs_register_source(&info);
	auto *mic = obs_source_create(info.id, "Soma synthetic spoken phrase", nullptr, nullptr);
	if (!mic)
		return false;
	auto held = std::shared_ptr<obs_source_t>(mic, obs_source_release);
	auto *source = obs_sceneitem_get_source(item);
	obs_sceneitem_set_visible(item, true);
	if (!waitFor([&] { return obs_source_showing(source); }, 3000))
		return false;
	somaSelectView(tabs, "Evidence");
	refresh->click();
	int vi = video->findText("Soma fixture color"), ai = audio->findText("Soma synthetic spoken phrase");
	if (vi < 1 || ai < 1)
		return false;
	video->setCurrentIndex(vi);
	audio->setCurrentIndex(ai);
	auto one = [&](uint32_t rgba, QString color, QString word) {
		auto *settings = obs_source_get_settings(source);
		obs_data_set_int(settings, "color", rgba);
		obs_source_update(source, settings);
		obs_data_release(settings);
		// Wait for native render to observe the update, not merely the setting.
		question->setText("Name the image color and the password spoken in the audio. Answer with both words.");
		frame->click();
		if (!waitFor([&] { return !preview->pixmap().isNull(); }, 3000))
			return false;
		auto pixels = preview->pixmap().toImage();
		auto center = pixels.pixelColor(pixels.width() / 2, pixels.height() / 2);
		if ((color == "red" && center.red() < 200) || (color == "blue" && center.blue() < 200))
			return false;
		clip->click();
		QFile f(qEnvironmentVariable("TMPDIR") + "/" + word + ".f32");
		if (!f.open(QIODevice::ReadOnly))
			return false;
		auto bytes = f.readAll();
		if (bytes.size() < 205 * 480 * 4)
			return false;
		obs_source_audio packet{};
		packet.frames = 480;
		packet.samples_per_sec = 48000;
		packet.speakers = SPEAKERS_STEREO;
		packet.format = AUDIO_FORMAT_FLOAT_PLANAR;
		const auto base = os_gettime_ns();
		for (int i = 0; i < 205; ++i) {
			packet.data[0] = packet.data[1] =
				reinterpret_cast<const uint8_t *>(bytes.constData() + i * 480 * 4);
			packet.timestamp = base + uint64_t(i) * 10000000;
			obs_source_output_audio(mic, &packet);
		}
		if (!waitFor([&] { return status->text().contains("Audio captured") && send->isEnabled(); }, 4000)) {
			fprintf(stderr, "Audio capture: %s\n", qPrintable(status->text()));
			return false;
		}
		send->click();
		if (!waitFor(
			    [&] {
				    auto t = answer->toPlainText();
				    return !t.isEmpty() && t != "Generating…";
			    },
			    90000))
			return false;
		auto result = answer->toPlainText();
		fprintf(stderr, "REAL OBS %s + %s: %s\n", qPrintable(color), qPrintable(word), qPrintable(result));
		return result.contains(color, Qt::CaseInsensitive) && result.contains(word, Qt::CaseInsensitive) &&
		       !send->isEnabled();
	};
	bool ok = one(0xff0000ff, "red", "orchid") && one(0xffff0000, "blue", "mango");
	auto *sequence = main->findChild<QPushButton *>("soma-evidence-sequence");
	if (!sequence)
		return false;
	auto temporal = [&](const std::array<uint32_t, 3> &colors, const QStringList &names) {
		auto setColor = [&](uint32_t rgba) {
			auto *settings = obs_source_get_settings(source);
			obs_data_set_int(settings, "color", rgba);
			obs_source_update(source, settings);
			obs_data_release(settings);
		};
		setColor(colors[0]);
		question->setText(
			"What are the dominant colors of the left, center, and right panels? Answer with only the three color words from left to right.");
		sequence->click();
		for (int i = 0; i < 3; ++i) {
			if (!waitFor(
				    [&] {
					    return status->text().contains(
						    QString("Sequence: %1/3 captured").arg(i + 1));
				    },
				    4000)) {
				fprintf(stderr, "Sequence status: %s\n", qPrintable(status->text()));
				return false;
			}
			auto strip = preview->pixmap().toImage();
			if (strip.width() != 240 || strip.height() != 94)
				return false;
			auto c = strip.pixelColor(i * 80 + 40, 55);
			if ((names[i] == "red" && (c.red() < 200 || c.green() > 40 || c.blue() > 40)) ||
			    (names[i] == "green" && (c.green() < 200 || c.red() > 40 || c.blue() > 40)) ||
			    (names[i] == "blue" && (c.blue() < 200 || c.red() > 40 || c.green() > 40)))
				return false;
			if (i < 2) {
				if (send->isEnabled())
					return false;
				setColor(colors[i + 1]);
			}
		}
		if (!send->isEnabled())
			return false;
		send->click();
		if (!waitFor(
			    [&] {
				    auto t = answer->toPlainText();
				    return !t.isEmpty() && t != "Generating…";
			    },
			    90000))
			return false;
		const auto result = answer->toPlainText().toLower();
		fprintf(stderr, "REAL OBS sequence %s: %s\n", qPrintable(names.join(", ")), qPrintable(result));
		qsizetype previous = -1;
		for (const auto &name : names) {
			auto pos = result.indexOf(name);
			if (pos <= previous)
				return false;
			previous = pos;
		}
		return !send->isEnabled() && preview->pixmap().isNull();
	};
	ok = temporal({0xff0000ff, 0xff00ff00, 0xffff0000}, {"red", "green", "blue"}) && ok;
	ok = temporal({0xffff0000, 0xff00ff00, 0xff0000ff}, {"blue", "green", "red"}) && ok;
	// Cancel while between frames; no partial sequence remains.
	sequence->click();
	if (!waitFor([&] { return status->text().contains("Sequence: 1/3 captured"); }, 3000))
		return false;
	somaSelectView(tabs, "Generate");
	ok = ok && preview->pixmap().isNull() && !send->isEnabled();

	obs_source_remove(mic);
	return ok;
}
// Same native UI for real model and deterministic transport qualification.
bool transformControls(QMainWindow *main, obs_sceneitem_t *item, bool actual)
{
	auto *question = main->findChild<QLineEdit *>("soma-action-question");
	auto *propose = main->findChild<QPushButton *>("soma-action-propose");
	auto *apply = main->findChild<QPushButton *>("soma-action-apply");
	auto *status = main->findChild<QLabel *>("soma-action-status");
	auto *preview = main->findChild<QPlainTextEdit *>("soma-action-preview");
	auto *native = main->findChild<QCheckBox *>("soma-action-native-tools");
	auto *multi = main->findChild<QCheckBox *>("soma-action-multi");
	if (!question || !propose || !apply || !status || !preview || !native || !multi)
		return false;
	obs_transform_info original{};
	obs_sceneitem_get_info2(item, &original);
	const bool wasVisible = obs_sceneitem_visible(item);
	obs_sceneitem_crop oldCrop{};
	obs_sceneitem_get_crop(item, &oldCrop);
	obs_sceneitem_crop testCrop{2, 3, 4, 5};
	obs_sceneitem_set_crop(item, &testCrop);
	auto *owner = obs_sceneitem_get_scene(item);
	auto *source = obs_sceneitem_get_source(item);
	// Do not create duplicate same-name placements in the actual model test.
	auto *sibling = actual ? nullptr : obs_scene_add(owner, source);
	// In fixture mode catalog may include a sibling, so the fixture chooses
	// the first eligible target by explicit order below.
	if (sibling)
		obs_sceneitem_set_locked(sibling, true);
	const auto timeout = actual ? 60000 : 4000;
	native->setChecked(true);
	multi->setChecked(false);
	question->setText(
		"Transform Soma fixture color in Soma fixture second scene to position x=320 y=180, scale_x=0.5 scale_y=0.5, rotation=15 degrees. Preserve crop and alignment.");
	if (!waitFor([&] { return propose->isEnabled(); }, 3000))
		return false;
	propose->click();
	if (!waitFor([&] { return apply->isEnabled(); }, timeout)) {
		fprintf(stderr, "Transform proposal: %s / %s\n", qPrintable(status->text()),
			qPrintable(preview->toPlainText()));
		return false;
	}
	obs_transform_info before{};
	obs_sceneitem_get_info2(item, &before);
	if (before.pos.x != original.pos.x || before.scale.x != original.scale.x || before.rot != original.rot)
		return false;
	fprintf(stderr, "Transform reviewed: %s\n", qPrintable(preview->toPlainText()));
	apply->click();
	obs_transform_info after{};
	obs_sceneitem_get_info2(item, &after);
	obs_sceneitem_crop crop{};
	obs_sceneitem_get_crop(item, &crop);
	bool ok = status->text() == "verified" && after.pos.x == 320 && after.pos.y == 180 && after.scale.x == 0.5f &&
		  after.scale.y == 0.5f && after.rot == 15 && after.alignment == original.alignment && crop.left == 2 &&
		  crop.top == 3 && crop.right == 4 && crop.bottom == 5 && obs_sceneitem_visible(item) == wasVisible;
	if (sibling) {
		obs_transform_info other{};
		obs_sceneitem_get_info2(sibling, &other);
		ok = ok && other.pos.x == 0 && other.pos.y == 0 && other.scale.x == 1 && other.rot == 0;
	}
	fprintf(stderr, "Transform readback: %.3f %.3f scale %.3f %.3f rot %.3f status %s\n", after.pos.x, after.pos.y,
		after.scale.x, after.scale.y, after.rot, qPrintable(status->text()));
	obs_sceneitem_set_info2(item, &original);
	if (ok && !actual) {
		propose->click();
		if (!waitFor([&] { return apply->isEnabled(); }, timeout))
			ok = false;
		else {
			obs_sceneitem_set_locked(item, true);
			apply->click();
			obs_sceneitem_set_locked(item, false);
			obs_sceneitem_get_info2(item, &after);
			ok = status->text() == "stale" && after.pos.x == original.pos.x &&
			     after.scale.x == original.scale.x && !apply->isEnabled();
		}
	}
	if (ok && !actual) {
		question->setText(
			"Crop Soma fixture color in Soma fixture second scene to left 12 top 24 right 36 bottom 48 source pixels. Preserve position, scale and rotation.");
		propose->click();
		if (!waitFor([&] { return apply->isEnabled(); }, timeout) ||
		    !preview->toPlainText().contains("12,24,36,48"))
			ok = false;
		else {
			obs_sceneitem_get_crop(item, &crop);
			ok = crop.left == 2 && crop.top == 3 && crop.right == 4 && crop.bottom == 5;
			// Independent user crop edit invalidates a pending proposal.
			obs_sceneitem_crop modified{6, 7, 8, 9};
			obs_sceneitem_set_crop(item, &modified);
			apply->click();
			obs_sceneitem_get_crop(item, &crop);
			ok = ok && status->text() == "stale" && crop.left == 6 && crop.top == 7 && crop.right == 8 &&
			     crop.bottom == 9;
			propose->click();
			ok = ok && waitFor([&] { return apply->isEnabled(); }, timeout);
			if (ok) {
				apply->click();
				obs_sceneitem_get_crop(item, &crop);
				obs_sceneitem_get_info2(item, &after);
				ok = status->text() == "verified" && crop.left == 12 && crop.top == 24 &&
				     crop.right == 36 && crop.bottom == 48 && after.pos.x == original.pos.x &&
				     after.pos.y == original.pos.y && after.scale.x == original.scale.x &&
				     after.scale.y == original.scale.y && after.rot == original.rot &&
				     after.alignment == original.alignment && obs_sceneitem_visible(item) == wasVisible;
				if (sibling) {
					obs_sceneitem_crop other{};
					obs_sceneitem_get_crop(sibling, &other);
					ok = ok && other.left == 0 && other.top == 0 && other.right == 0 &&
					     other.bottom == 0;
				}
				if (ok)
					fprintf(stderr,
						"Crop proposal: explicit review, stale crop rejection, exact native readback and sibling isolation PASS\n");
			}
		}
	}
	if (ok && !actual) {
		question->setText(
			"Anchor Soma fixture color in Soma fixture second scene at bottom right, x=640 y=480.");
		propose->click();
		ok = waitFor([&] { return apply->isEnabled(); }, timeout) &&
		     preview->toPlainText().contains("Bottom right");
		if (ok) {
			obs_sceneitem_get_info2(item, &before);
			ok = before.alignment == original.alignment && before.pos.x == original.pos.x;
			apply->click();
			obs_sceneitem_get_info2(item, &after);
			obs_sceneitem_get_crop(item, &crop);
			ok = ok && status->text() == "verified" &&
			     after.alignment == (OBS_ALIGN_RIGHT | OBS_ALIGN_BOTTOM) && after.pos.x == 640 &&
			     after.pos.y == 480 && after.scale.x == original.scale.x &&
			     after.scale.y == original.scale.y && after.rot == original.rot && crop.left == 12 &&
			     crop.top == 24 && crop.right == 36 && crop.bottom == 48 &&
			     obs_sceneitem_visible(item) == wasVisible;
			if (sibling) {
				obs_transform_info other{};
				obs_sceneitem_get_info2(sibling, &other);
				ok = ok && other.pos.x == 0 && other.pos.y == 0 &&
				     other.alignment == original.alignment;
			}
			if (ok)
				fprintf(stderr,
					"Anchor proposal: bottom-right native readback, retained crop/scale/rotation and sibling isolation PASS\n");
		}
	}
	if (sibling)
		obs_sceneitem_remove(sibling);
	obs_sceneitem_set_crop(item, &oldCrop);
	obs_sceneitem_set_info2(item, &original);
	return ok;
}
bool contextualActionControls(QMainWindow *main)
{
	obs_source_info info{};
	info.id = "lll.sound.yamnet_classifier_source";
	info.type = OBS_SOURCE_TYPE_INPUT;
	info.get_name = speechName;
	info.destroy = speechDestroy;
	info.create = [](obs_data_t *, obs_source_t *source) -> void * {
		auto *h = obs_source_get_proc_handler(source);
		proc_handler_add(
			h, "void sound_signal_list_v1(in ptr inventory)",
			[](void *, calldata_t *c) {
				auto *data = static_cast<obs_data_t *>(calldata_ptr(c, "inventory"));
				auto *row = obs_data_create();
				obs_data_set_string(row, "channel", "context-action-fixture");
				obs_data_set_string(row, "label", "Context action sound fixture");
				obs_data_set_string(row, "kind", "classification");
				obs_data_set_bool(row, "enabled", true);
				auto *arr = obs_data_array_create();
				obs_data_array_push_back(arr, row);
				obs_data_set_int(data, "version", 1);
				obs_data_set_array(data, "channels", arr);
				obs_data_array_release(arr);
				obs_data_release(row);
			},
			nullptr);
		proc_handler_add(
			h,
			"void sound_signal_read_v1(in string channel, in string stream, in string category, out bool available, out bool connected, out string kind, out int sequence, out string label, out float score)",
			[](void *, calldata_t *c) {
				static int64_t seq = 0;
				const bool match = QString::fromUtf8(calldata_string(c, "channel")) ==
						   "context-action-fixture";
				calldata_set_bool(c, "available", match);
				calldata_set_bool(c, "connected", match);
				calldata_set_string(c, "kind", "classification");
				calldata_set_int(c, "sequence", ++seq);
				calldata_set_string(c, "label", "Speech");
				calldata_set_float(c, "score", 0.8);
			},
			nullptr);
		return source;
	};
	obs_register_source(&info);
	auto source = std::unique_ptr<obs_source_t, decltype(&obs_source_release)>(
		obs_source_create(info.id, "Context action sound fixture", nullptr, nullptr), obs_source_release);
	auto *tabs = main->findChild<QTabWidget *>("soma-workspaces");
	auto *sound = main->findChild<QComboBox *>("soma-sound-channel");
	auto *start = main->findChild<QPushButton *>("soma-perception-start");
	auto *stop = main->findChild<QPushButton *>("soma-perception-stop");
	auto *use = main->findChild<QCheckBox *>("soma-action-perception");
	auto *prepare = main->findChild<QPushButton *>("soma-action-prepare-context");
	auto *question = main->findChild<QLineEdit *>("soma-action-question");
	auto *native = main->findChild<QCheckBox *>("soma-action-native-tools");
	auto *multi = main->findChild<QCheckBox *>("soma-action-multi");
	auto *preview = main->findChild<QPlainTextEdit *>("soma-action-preview");
	auto *propose = main->findChild<QPushButton *>("soma-action-propose");
	auto *apply = main->findChild<QPushButton *>("soma-action-apply");
	if (!source || !tabs || !sound || !start || !stop || !use || !prepare || !question || !native || !multi ||
	    !preview || !propose || !apply)
		return false;
	somaSelectView(tabs, "Perception");
	for (auto *button : start->parentWidget()->findChildren<QPushButton *>())
		if (button->text() == "Discover channels")
			button->click();
	const int index = sound->findText("Context action sound fixture");
	if (index < 1)
		return false;
	sound->setCurrentIndex(index);
	start->click();
	somaSelectView(tabs, "Assistant");
	native->setChecked(true);
	multi->setChecked(false);
	use->setChecked(true);
	question->setText("Switch to First scene with reviewed context");
	bool ok = waitFor([&] { return prepare->isEnabled(); }, 4000);
	const auto before = program();
	if (ok) {
		prepare->click();
		ok = propose->isEnabled() && !apply->isEnabled() && preview->toPlainText().contains("Speech");
	}
	if (ok) {
		propose->click();
		ok = waitFor([&] { return apply->isEnabled(); }, 4000) && program() == before;
	}
	stop->click();
	ok = ok && waitFor([&] { return !apply->isEnabled(); }, 2000) && program() == before;
	use->setChecked(false);
	if (ok)
		fprintf(stderr,
			"Contextual assistant: native Sound procedure, explicit input review, wire-checked proposal and subscription revocation PASS\n");
	if (!ok)
		return false;
	auto *copilot = main->findChild<QWidget *>("soma-copilot");
	auto *composer = main->findChild<QPlainTextEdit *>("soma-copilot-composer");
	auto *send = main->findChild<QPushButton *>("soma-copilot-send");
	auto *remove = main->findChild<QToolButton *>("soma-copilot-remove-image");
	if (!copilot || !composer || !send || !remove || main->findChild<QAction *>("soma-copilot-perception"))
		return false;
	somaSelectView(tabs, "Soma Stagehand");
	// The producer is running, but Soma's optional collector is stopped.
	ok = !stop->isEnabled() && !remove->isVisible();
	if (ok) {
		composer->setPlainText("Consult Sound fixture and propose switching scene");
		ok = send->isEnabled();
	}
	if (ok) {
		send->click();
		ok = waitFor(
			     [&] {
				     for (auto *b : copilot->findChildren<QPushButton *>("soma-copilot-apply"))
					     if (b->isVisible() && b->isEnabled())
						     return true;
				     return false;
			     },
			     5000) &&
		     program() == before && !remove->isVisible() && !stop->isEnabled();
		if (!ok)
			for (auto *label : copilot->findChildren<QLabel *>("soma-copilot-message"))
				fprintf(stderr, "Copilot message: %s\n", qPrintable(label->text()));
	}
	if (ok) {
		for (auto *b : copilot->findChildren<QPushButton *>("soma-copilot-dismiss"))
			if (b->isVisible()) {
				b->click();
				break;
			}
	}
	fprintf(stderr,
		"Copilot perception: %s model-initiated native Sound read, tool result, no attachment or collector, reviewed proposal\n",
		ok ? "PASS" : "FAIL");
	return ok;
}
bool externalAssistantControls(QMainWindow *main, obs_scene_t *scene)
{
	auto *tabs = main->findChild<QTabWidget *>("soma-workspaces");
	auto *provider = main->findChild<QComboBox *>("soma-action-provider");
	auto *port = main->findChild<QSpinBox *>("soma-generation-port");
	auto *model = main->findChild<QLineEdit *>("soma-generation-model");
	auto *key = main->findChild<QLineEdit *>("soma-generation-key");
	auto *share = main->findChild<QCheckBox *>("soma-share-inference");
	auto *stop = main->findChild<QPushButton *>("soma-model-stop");
	auto *question = main->findChild<QLineEdit *>("soma-action-question");
	auto *propose = main->findChild<QPushButton *>("soma-action-propose");
	auto *apply = main->findChild<QPushButton *>("soma-action-apply");
	auto *native = main->findChild<QCheckBox *>("soma-action-native-tools");
	auto *status = main->findChild<QLabel *>("soma-action-status");
	if (!tabs || !provider || !port || !model || !key || !share || !stop || !question || !propose || !apply ||
	    !native || !status || stop->isEnabled() || share->isChecked() || provider->currentIndex() != 0)
		return false;
	QTcpServer server;
	if (!server.listen(QHostAddress::LocalHost))
		return false;
	int requests = 0;
	bool wire = true;
	QObject::connect(&server, &QTcpServer::newConnection, &server, [&] {
		auto *socket = server.nextPendingConnection();
		QObject::connect(socket, &QTcpSocket::readyRead, socket, [&, socket] {
			const auto bytes = socket->property("request").toByteArray() + socket->readAll();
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
			       obj.value("model") == "external-host-fixture" && obj.value("tools").isArray();
			const auto target = QString::fromUtf8(obs_source_get_name(obs_scene_get_source(scene)));
			const auto sys = obj.value("messages").toArray().first().toObject().value("content").toString();
			const auto catalog =
				QJsonDocument::fromJson(sys.mid(sys.indexOf("Current catalog: ") + 17).toUtf8())
					.object();
			QString id;
			for (const auto &row : catalog.value("scenes").toArray())
				if (row.toObject().value("name") == target)
					id = row.toObject().value("target").toString();
			wire = wire && !id.isEmpty();
			const auto arguments =
				QString::fromUtf8(QJsonDocument(QJsonObject{{"target", id}, {"value", true}})
							  .toJson(QJsonDocument::Compact));
			const auto body =
				QJsonDocument(
					QJsonObject{
						{"choices",
						 QJsonArray{QJsonObject{
							 {"finish_reason", "tool_calls"},
							 {"message",
							  QJsonObject{
								  {"role", "assistant"},
								  {"tool_calls",
								   QJsonArray{QJsonObject{
									   {"id", "fixture-call"},
									   {"type", "function"},
									   {"function",
									    QJsonObject{{"name",
											 "set_current_program_scene"},
											{"arguments",
											 arguments}}}}}}}}}}}})
					.toJson(QJsonDocument::Compact);
			socket->write(
				"HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nConnection: close\r\nContent-Length: " +
				QByteArray::number(body.size()) + "\r\n\r\n" + body);
			socket->disconnectFromHost();
		});
	});
	auto original = std::unique_ptr<obs_source_t, decltype(&obs_source_release)>(obs_frontend_get_current_scene(),
										     obs_source_release);
	if (!original)
		return false;
	const auto before = program();
	const auto oldPort = port->value();
	const auto oldModel = model->text();
	const auto oldKey = key->text();
	somaSelectView(tabs, "Assistant");
	port->setValue(server.serverPort());
	model->setText("external-host-fixture");
	key->clear();
	provider->setCurrentIndex(1);
	native->setChecked(true);
	question->setText("Switch to Soma fixture second scene");
	bool ok = waitFor([&] { return propose->isEnabled(); }, 3000);
	if (ok) {
		propose->click();
		ok = waitFor([&] { return apply->isEnabled(); }, 5000) && requests == 1 && wire && program() == before;
	}
	if (ok) {
		apply->click();
		ok = waitFor([&] { return program() == "Soma fixture second scene"; }, 4000) &&
		     status->text() == "verified" && !stop->isEnabled() && !share->isChecked();
	}
	obs_frontend_set_current_scene(original.get());
	ok = waitFor([&] { return program() == before; }, 4000) && ok;
	provider->setCurrentIndex(0);
	native->setChecked(false);
	port->setValue(oldPort);
	model->setText(oldModel);
	key->setText(oldKey);
	if (ok)
		fprintf(stderr,
			"External Assistant: keyless loopback native proposal and real scene readback with managed model stopped PASS\n");
	else
		fprintf(stderr, "External Assistant: status=%s requests=%d wire=%d\n", qPrintable(status->text()),
			requests, wire);
	return ok;
}
struct VoiceFixture {
	int64_t seq = 10;
	QString text = "Old transcript";
	QString channel;
	bool ready = true;
};
VoiceFixture voiceFixture;
void *voiceSttCreate(obs_data_t *, obs_source_t *source)
{
	auto *h = obs_source_get_proc_handler(source);
	proc_handler_add(
		h, "void sound_signal_list_v1(in ptr inventory)",
		[](void *, calldata_t *c) {
			auto *d = static_cast<obs_data_t *>(calldata_ptr(c, "inventory"));
			auto *row = obs_data_create();
			auto *rows = obs_data_array_create();
			obs_data_set_string(row, "channel", voiceFixture.channel.toUtf8().constData());
			obs_data_set_string(row, "label", "Chat microphone fixture");
			obs_data_set_string(row, "kind", "transcript");
			obs_data_set_bool(row, "enabled", true);
			obs_data_array_push_back(rows, row);
			obs_data_set_int(d, "version", 1);
			obs_data_set_array(d, "channels", rows);
			obs_data_array_release(rows);
			obs_data_release(row);
		},
		nullptr);
	proc_handler_add(
		h,
		"void sound_stt_read_v1(out string text,out string status,out bool available,out int sequence,out int inference_ms,out int dropped_samples)",
		[](void *, calldata_t *c) {
			calldata_set_string(c, "status", voiceFixture.ready ? "ready" : "loading");
			calldata_set_string(c, "text", voiceFixture.text.toUtf8().constData());
			calldata_set_bool(c, "available", voiceFixture.ready && !voiceFixture.text.isEmpty());
			calldata_set_int(c, "sequence", voiceFixture.seq);
		},
		nullptr);
	return source;
}
bool chatVoiceControls(QWidget *copilot, QPlainTextEdit *composer, QPushButton *send)
{
	registerSpeechFixture();
	obs_source_info info{};
	info.id = "soma.voice.mic.fixture";
	info.type = OBS_SOURCE_TYPE_INPUT;
	info.output_flags = OBS_SOURCE_AUDIO;
	info.get_name = speechName;
	info.destroy = speechDestroy;
	info.create = [](obs_data_t *, obs_source_t *s) -> void * {
		return s;
	};
	obs_register_source(&info);
	info.id = "lll.sound.stt_filter";
	info.type = OBS_SOURCE_TYPE_FILTER;
	info.create = voiceSttCreate;
	obs_register_source(&info);
	using Source = std::unique_ptr<obs_source_t, decltype(&obs_source_release)>;
	Source mic(obs_source_create("soma.voice.mic.fixture", "Chat microphone fixture", nullptr, nullptr),
		   obs_source_release);
	Source stt(obs_source_create("lll.sound.stt_filter", "Chat STT fixture", nullptr, nullptr), obs_source_release);
	Source speech(obs_source_create("lll.sound.tts_source", "Chat voice fixture", nullptr, nullptr),
		      obs_source_release);
	if (!mic || !stt || !speech)
		return false;
	obs_source_filter_add(mic.get(), stt.get());
	voiceFixture.channel = QString::fromUtf8(obs_source_get_uuid(mic.get())) + "/" +
			       QString::fromUtf8(obs_source_get_uuid(stt.get()));
	auto *toggle = copilot->findChild<QToolButton *>("soma-copilot-voice");
	auto *input = copilot->findChild<QComboBox *>("soma-voice-stt");
	auto *output = copilot->findChild<QComboBox *>("soma-voice-tts");
	auto *dictate = copilot->findChild<QPushButton *>("soma-voice-dictate");
	auto *status = copilot->findChild<QLabel *>("soma-voice-status");
	auto *read = copilot->findChild<QPushButton *>("soma-copilot-read-aloud");
	auto *onAir = copilot->findChild<QPushButton *>("soma-copilot-speak-output");
	if (!toggle || !input || !output || !dictate || !status || !read || !onAir)
		return false;
	toggle->setChecked(true);
	bool discovered = input->findText("Chat microphone fixture") > 0 && output->count() > 1;
	bool inserted = false, stale = false, guard = false, submitted = false, broadcast = false;
	if (discovered) {
		input->setCurrentIndex(input->findText("Chat microphone fixture"));
		output->setCurrentIndex(1);
		composer->setPlainText("Existing");
		dictate->click();
		voiceFixture.seq = 11;
		voiceFixture.text = "fresh words";
		bool observed = waitFor([&] { return status->text() == "fresh words"; }, 2000);
		stale = observed && composer->toPlainText() == "Existing" && !send->isEnabled();
		dictate->click();
		inserted = composer->toPlainText() == "Existing fresh words" && send->isEnabled();
		composer->clear();
		const int before = speechCalls;
		obs_source_set_audio_mixers(speech.get(), 1);
		read->click();
		guard = speechCalls == before && status->text().contains("Monitor Only");
		obs_source_set_audio_mixers(speech.get(), 0);
		obs_source_set_monitoring_type(speech.get(), OBS_MONITORING_TYPE_MONITOR_ONLY);
		read->click();
		submitted = speechCalls == before + 1 && status->text().contains("accepted");
		obs_source_set_audio_mixers(speech.get(), 1);
		obs_source_set_monitoring_type(speech.get(), OBS_MONITORING_TYPE_MONITOR_AND_OUTPUT);
		auto choose = [&](QMessageBox::StandardButton choice) {
			QTimer timer;
			timer.setInterval(20);
			QObject::connect(&timer, &QTimer::timeout, &timer, [&] {
				auto *box = qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
				if (box && box->windowTitle() == "Speak on OBS source?") {
					if (auto *button = box->button(choice)) {
						timer.stop();
						button->click();
					}
				}
			});
			timer.start();
			onAir->click();
			timer.stop();
		};
		choose(QMessageBox::No);
		const bool declined = speechCalls == before + 1;
		choose(QMessageBox::Yes);
		broadcast = declined && speechCalls == before + 2;

		speechCalls = before;
	}
	toggle->setChecked(false);
	composer->clear();
	obs_source_filter_remove(mic.get(), stt.get());
	fprintf(stderr, "CHAT_VOICE_NATIVE discover=%d fresh=%d insert=%d guard=%d submit=%d broadcast=%d PASS=%d\n",
		discovered, stale, inserted, guard, submitted, broadcast,
		discovered && stale && inserted && guard && submitted && broadcast);
	return discovered && stale && inserted && guard && submitted && broadcast;
}
bool copilotNavigation(QTabWidget *tabs, QWidget *copilot, QPlainTextEdit *composer)
{
	auto *content = tabs->parentWidget();
	auto *button = copilot->findChild<QToolButton *>("soma-copilot-navigate");
	auto *shortcut = content->findChild<QShortcut *>("soma-navigation-shortcut");
	if (!button || !button->isVisible() || !shortcut || shortcut->context() != Qt::WidgetWithChildrenShortcut ||
	    shortcut->key() != QKeySequence(Qt::CTRL | Qt::Key_K)) {
		fprintf(stderr, "COPILOT_NAVIGATION available=0\n");
		return false;
	}
	auto press = [](QWidget *widget, int key) {
		QKeyEvent event(QEvent::KeyPress, key, Qt::NoModifier);
		QApplication::sendEvent(widget, &event);
	};
	composer->setPlainText("Keep the draft across navigation");
	button->click();
	auto *palette = content->findChild<QDialog *>("soma-navigation-palette");
	auto *search = palette ? palette->findChild<QLineEdit *>("soma-navigation-search") : nullptr;
	auto *results = palette ? palette->findChild<QListWidget *>("soma-navigation-results") : nullptr;
	if (!palette || !palette->isVisible() || !search || !results || results->count() != 17)
		return false;
	press(search, Qt::Key_Down);
	if (results->currentRow() != 1)
		return false;
	press(search, Qt::Key_Up);
	if (results->currentRow() != 0)
		return false;
	search->setText("soma stagehand");
	if (results->count() != 1 || results->currentItem()->data(Qt::UserRole).toString() != "Soma Stagehand")
		return false;
	press(search, Qt::Key_Return);
	if (palette->isVisible() || somaCurrentView(tabs) != "Soma Stagehand")
		return false;
	button->click();
	search->setText("not a real view");
	press(search, Qt::Key_Return);
	if (results->count() || !palette->isVisible() || somaCurrentView(tabs) != "Soma Stagehand")
		return false;
	press(search, Qt::Key_Escape);
	if (palette->isVisible() || somaCurrentView(tabs) != "Soma Stagehand")
		return false;
	composer->window()->activateWindow();
	composer->setFocus();
	QApplication::processEvents();
	QTest::keyClick(composer, Qt::Key_K, Qt::ControlModifier);
	if (!waitFor([&] { return palette->isVisible(); }, 1000)) {
		fprintf(stderr, "COPILOT_NAVIGATION shortcut did not open the palette\n");
		return false;
	}
	search->setText("inspect CONTEXT");
	if (results->count() != 1 || !results->currentItem() || !results->currentItem()->text().contains("Inspect"))
		return false;
	press(search, Qt::Key_Return);
	const bool ok = !palette->isVisible() && somaCurrentView(tabs) == "Inspect" &&
			somaSelectView(tabs, "Soma Stagehand") &&
			composer->toPlainText() == "Keep the draft across navigation";
	composer->clear();
	fprintf(stderr, "COPILOT_NAVIGATION available=1 keyboard=%d\n", ok);
	return ok;
}
bool copilotControls(QMainWindow *main, obs_scene_t *scene)
{
	auto *tabs = main->findChild<QTabWidget *>("soma-workspaces");
	auto *copilot = main->findChild<QWidget *>("soma-copilot");
	auto *composer = main->findChild<QPlainTextEdit *>("soma-copilot-composer");
	auto *send = main->findChild<QPushButton *>("soma-copilot-send");
	auto *messages = main->findChild<QScrollArea *>("soma-copilot-messages");
	auto *modelMenu = main->findChild<QToolButton *>("soma-copilot-model");
	if (!tabs || !copilot || !composer || !send || !messages || !modelMenu)
		return false;
	const auto previous = somaCurrentView(tabs);
	somaSelectView(tabs, "Soma Stagehand");
	QDockWidget *chatDock = nullptr;
	for (auto *w = tabs->parentWidget(); w; w = w->parentWidget())
		if (auto *dock = qobject_cast<QDockWidget *>(w)) {
			chatDock = dock;
			break;
		}
	if (!chatDock)
		return false;
	const bool floated = chatDock->isFloating();
	const auto oldGeometry = chatDock->geometry();
	chatDock->setFloating(true);
	chatDock->resize(320, 550);
	chatDock->show();
	QApplication::processEvents();
	if (!copilotNavigation(tabs, copilot, composer))
		return false;
	auto *port = main->findChild<QSpinBox *>("soma-generation-port");
	auto *model = main->findChild<QLineEdit *>("soma-generation-model");
	auto *key = main->findChild<QLineEdit *>("soma-generation-key");
	auto *provider = main->findChild<QComboBox *>("soma-copilot-provider");
	if (!port || !model || !key || !provider)
		return false;
	QTcpServer server;
	if (!server.listen(QHostAddress::LocalHost))
		return false;
	int requests = 0;
	bool wire = true;
	const auto targetName = QString::fromUtf8(obs_source_get_name(obs_scene_get_source(scene)));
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
			const auto rows = obj.value("messages").toArray();
			const auto logData =
				QJsonDocument::fromJson(rows.last().toObject().value("content").toString().toUtf8())
					.object();
			const bool savedDiagnostic = logData.value("question") == "Diagnose the previous saved log";
			const bool crashDiagnostic = logData.value("question") == "Review this crash";
			const bool diagnostic = crashDiagnostic || savedDiagnostic ||
						logData.value("question") == "Diagnose this historical log";
			wire = wire && obj.value("model") == "copilot-fixture" &&
			       (diagnostic ? !obj.contains("tools")
					   : ((requests <= 2 || requests >= 5) ? obj.value("tools").isArray()
									       : !obj.contains("tools"))) &&
			       !bytes.toLower().contains("authorization:");
			QByteArray response;
			if (crashDiagnostic) {
				const auto crash = logData.value("historical_crash").toObject();
				wire = wire && rows.size() == 2 && !logData.contains("historical_log") &&
				       crash.value("exception_category") == "access_violation" &&
				       crash.value("fault_component") == "browser" &&
				       crash.value("crashed_thread_frames").toInt() == 2 &&
				       !bytes.contains("PRIVATE_CRASH") && !bytes.contains("123ABC") &&
				       !bytes.contains("graphics_driver") &&
				       rows.first().toObject().value("content").toString().contains("not culpability");
				response =
					R"({"choices":[{"finish_reason":"stop","message":{"role":"assistant","content":"Crash location is browser-related, not proof of cause."}}]})";
			} else if (diagnostic) {
				const auto log = logData.value("historical_log").toObject();
				wire = wire && rows.size() == 2 &&
				       (savedDiagnostic ? log.value("selection") == "previous_saved"
							: !log.contains("selection")) &&
				       log.value("frame_metrics")
						       .toObject()
						       .value("encoding_lag")
						       .toObject()
						       .value("reported_percent")
						       .toDouble(-1) == 5 &&
				       log.value("findings").toArray().size() == 1 &&
				       !bytes.contains("PRIVATE_COPILOT_LOG") &&
				       rows.first().toObject().value("content").toString().contains(
					       "not raw log lines");
				response =
					savedDiagnostic
						? R"({"choices":[{"finish_reason":"stop","message":{"role":"assistant","content":"Previous saved log shows 5.0% encoding loss."}}]})"
						: R"({"choices":[{"finish_reason":"stop","message":{"role":"assistant","content":"Historical encoding loss was 5.0%; check encoder capacity."}}]})";
			} else if (requests == 1) {
				wire = wire && rows.size() == 2 &&
				       rows.last().toObject().value("content") == "Hello Soma";
				response =
					R"({"choices":[{"finish_reason":"stop","message":{"role":"assistant","content":"Ready to help with your production."}}]})";
			} else if (requests == 27) {
				const auto policy = rows.first().toObject().value("content").toString();
				const auto marker = QString("Current catalog: ");
				const auto catalog =
					QJsonDocument::fromJson(
						policy.mid(policy.lastIndexOf(marker) + marker.size()).toUtf8())
						.object();
				QString id;
				for (const auto &v : catalog.value("items").toArray())
					if (v.toObject().value("name") == "Soma built background")
						id = v.toObject().value("target").toString();
				bool advertised = false;
				for (const auto &v : obj.value("tools").toArray()) {
					const auto f = v.toObject().value("function").toObject();
					if (f.value("name") != "add_registered_filter")
						continue;
					const auto fields = f.value("parameters")
								    .toObject()
								    .value("properties")
								    .toObject()
								    .value("value")
								    .toObject()
								    .value("properties")
								    .toObject();
					advertised = fields.value("type").toObject().value("enum").toArray().contains(
						"scale_filter");
				}
				wire = wire && advertised && !id.isEmpty();
				const auto args = QString::fromUtf8(
					QJsonDocument(QJsonObject{{"target", id},
								  {"value", QJsonObject{{"type", "scale_filter"},
											{"name", "Soma added scale"}}}})
						.toJson(QJsonDocument::Compact));
				QJsonObject call{{"id", "native-filter-create"},
						 {"type", "function"},
						 {"function",
						  QJsonObject{{"name", "add_registered_filter"}, {"arguments", args}}}};
				response =
					QJsonDocument(
						QJsonObject{{"choices",
							     QJsonArray{QJsonObject{
								     {"finish_reason", "tool_calls"},
								     {"message", QJsonObject{{"role", "assistant"},
											     {"tool_calls",
											      QJsonArray{call}}}}}}}})
						.toJson(QJsonDocument::Compact);
			} else if (requests == 15 || requests == 17 || requests == 19 || requests == 21 ||
				   requests == 23 || requests == 25) {
				const bool filter = requests == 17 || requests == 25;
				const auto policy = rows.first().toObject().value("content").toString();
				const auto marker = QString("Current catalog: ");
				const auto catalog =
					QJsonDocument::fromJson(
						policy.mid(policy.lastIndexOf(marker) + marker.size()).toUtf8())
						.object();
				QString id;
				for (const auto &v : catalog.value(filter ? "filters" : "items").toArray())
					if (v.toObject().value("name") == (requests == 25   ? "Soma scale fixture"
									   : filter         ? "Soma correction fixture"
									   : requests == 23 ? "Soma built title"
											    : "Soma built background"))
						id = v.toObject().value("target").toString();
				bool advertised = false;
				for (const auto &v : obj.value("tools").toArray())
					if (v.toObject().value("function").toObject().value("name") ==
					    "read_plugin_properties")
						advertised = true;
				wire = wire && advertised && !id.isEmpty() &&
				       rows.last().toObject().value("role") == "user";
				const auto args = QString::fromUtf8(
					QJsonDocument(QJsonObject{{"target", id}}).toJson(QJsonDocument::Compact));
				QJsonObject call{{"id", "property-fixture"},
						 {"type", "function"},
						 {"function", QJsonObject{{"name", "read_plugin_properties"},
									  {"arguments", args}}}};
				response =
					QJsonDocument(
						QJsonObject{{"choices",
							     QJsonArray{QJsonObject{
								     {"finish_reason", "tool_calls"},
								     {"message", QJsonObject{{"role", "assistant"},
											     {"tool_calls",
											      QJsonArray{call}}}}}}}})
						.toJson(QJsonDocument::Compact);
			} else if (requests == 16 || requests == 18 || requests == 20 || requests == 22 ||
				   requests == 24 || requests == 26) {
				const bool filter = requests == 18;
				const auto result = rows.last().toObject();
				const auto data =
					QJsonDocument::fromJson(result.value("content").toString().toUtf8()).object();
				const QString key = requests == 26   ? "sampling"
						    : filter         ? "contrast"
						    : requests == 22 ? "color"
						    : requests == 24 ? "text"
								     : "width";
				const QJsonValue before = requests == 26   ? QJsonValue("bicubic")
							  : requests == 22 ? QJsonValue("#203040FF")
							  : requests == 24 ? QJsonValue("Starting Soon")
									   : QJsonValue(filter           ? 0.0
											: requests == 16 ? 1280.0
													 : 1024.0);
				const QJsonValue after = requests == 26   ? QJsonValue("lanczos")
							 : requests == 22 ? QJsonValue("#8040C0FF")
							 : requests == 24 ? QJsonValue("Welcome to the stream!")
									  : QJsonValue(filter           ? .25
										       : requests == 16 ? 1024
													: 99999);
				bool present = false;
				for (const auto &v : data.value("properties").toArray()) {
					const auto r = v.toObject();
					if (r.value("key") == key && r.value("current") == before &&
					    (before.isString() || r.value("max").toDouble() > before.toDouble()))
						present = true;
				}
				if (requests == 26) {
					bool listed = false, editableAbsent = true;
					for (const auto &v : data.value("properties").toArray()) {
						const auto r = v.toObject();
						if (r.value("key") == "resolution")
							editableAbsent = false;
						if (r.value("key") == "sampling")
							for (const auto &c : r.value("choices").toArray())
								if (c.toObject().value("value") == "lanczos")
									listed = true;
					}
					present = present && listed && editableAbsent;
				}
				wire = wire && result.value("role") == "tool" &&
				       result.value("tool_call_id") == "property-fixture" && present;
				const auto args = QString::fromUtf8(
					QJsonDocument(QJsonObject{{"target", data.value("target")},
								  {"value", QJsonObject{{"key", key},
											{"before", before},
											{"after", after}}}})
						.toJson(QJsonDocument::Compact));
				QJsonObject call{{"id", "edit-property"},
						 {"type", "function"},
						 {"function",
						  QJsonObject{{"name", "set_plugin_property"}, {"arguments", args}}}};
				response =
					QJsonDocument(
						QJsonObject{{"choices",
							     QJsonArray{QJsonObject{
								     {"finish_reason", "tool_calls"},
								     {"message", QJsonObject{{"role", "assistant"},
											     {"tool_calls",
											      QJsonArray{call}}}}}}}})
						.toJson(QJsonDocument::Compact);
			} else if (requests == 11 || requests == 13) {
				bool advertised = false;
				for (const auto &v : obj.value("tools").toArray())
					if (v.toObject().value("function").toObject().value("name") == "search_youtube")
						advertised = true;
				wire = wire && advertised && rows.last().toObject().value("role") == "user";
				response =
					R"({"choices":[{"finish_reason":"tool_calls","message":{"role":"assistant","tool_calls":[{"id":"video-search-fixture","type":"function","function":{"name":"search_youtube","arguments":"{\"query\":\"Big Buck Bunny Blender\"}"}}]}}]})";
			} else if (requests == 12 || requests == 14) {
				const auto result = rows.last().toObject();
				const auto data =
					QJsonDocument::fromJson(result.value("content").toString().toUtf8()).object();
				const auto videos = data.value("videos").toArray();
				wire = wire && result.value("role") == "tool" &&
				       result.value("tool_call_id") == "video-search-fixture" &&
				       data.value("status") == "received" && videos.size() == 1 &&
				       videos.first().toObject().value("title") == "Big Buck Bunny Official";
				const auto policy = rows.first().toObject().value("content").toString();
				const auto marker = QString("Current catalog: ");
				const auto catalog =
					QJsonDocument::fromJson(
						policy.mid(policy.lastIndexOf(marker) + marker.size()).toUtf8())
						.object();
				QString id;
				for (const auto &v : catalog.value("scenes").toArray())
					if (v.toObject().value("name") == "Soma built scene")
						id = v.toObject().value("target").toString();
				wire = wire && !id.isEmpty();
				const QJsonObject layer{
					{"kind", "streaming_media"},
					{"name", requests == 12 ? "Soma searched video" : "Soma invented video"},
					{"url", requests == 12 ? "https://www.youtube.com/watch?v=aqz-KE-bpKQ"
							       : "https://www.youtube.com/watch?v=abcdefghijk"},
					{"x", 0},
					{"y", 0}};
				const auto args = QString::fromUtf8(
					QJsonDocument(
						QJsonObject{{"target", id},
							    {"value", QJsonObject{{"layers", QJsonArray{layer}}}}})
						.toJson(QJsonDocument::Compact));
				QJsonObject call{{"id", "searched-video"},
						 {"type", "function"},
						 {"function",
						  QJsonObject{{"name", "add_scene_layers"}, {"arguments", args}}}};
				response =
					QJsonDocument(
						QJsonObject{{"choices",
							     QJsonArray{QJsonObject{
								     {"finish_reason", "tool_calls"},
								     {"message", QJsonObject{{"role", "assistant"},
											     {"tool_calls",
											      QJsonArray{call}}}}}}}})
						.toJson(QJsonDocument::Compact);
			} else if (requests >= 7 && requests <= 10) {
				const bool media = requests <= 8;
				const auto op = media ? QString("add_scene_layers") : QString("create_shader_filter");
				const auto engine = requests == 9 ? QString("shaderfilter") : QString("hypershader");
				const auto kind = requests == 7 ? QString("streaming_media") : QString("browser");
				bool advertised = false;
				for (const auto &v : obj.value("tools").toArray()) {
					const auto f = v.toObject().value("function").toObject();
					if (f.value("name") != op)
						continue;
					const auto fields = f.value("parameters")
								    .toObject()
								    .value("properties")
								    .toObject()
								    .value("value")
								    .toObject()
								    .value("properties")
								    .toObject();
					const auto types =
						media ? fields.value("layers")
								.toObject()
								.value("items")
								.toObject()
								.value("properties")
								.toObject()
								.value("kind")
								.toObject()
								.value("enum")
								.toArray()
						      : fields.value("engine").toObject().value("enum").toArray();
					advertised = types.contains(media ? kind : engine);
				}
				const auto policy = rows.first().toObject().value("content").toString();
				const auto marker = QString("Current catalog: ");
				const auto catalog =
					QJsonDocument::fromJson(
						policy.mid(policy.lastIndexOf(marker) + marker.size()).toUtf8())
						.object();
				QString id;
				for (const auto &v : catalog.value(media ? "scenes" : "items").toArray())
					if (v.toObject().value("name") ==
					    (media ? "Soma built scene" : "Soma fixture color"))
						id = v.toObject().value("target").toString();
				wire = wire && advertised && !id.isEmpty();
				QJsonObject value;
				if (media) {
					QJsonObject layer{{"kind", kind},
							  {"name", requests == 7 ? "Soma video fixture"
										 : "Soma browser fixture"},
							  {"url", "https://youtu.be/aqz-KE-bpKQ"},
							  {"x", 0},
							  {"y", 0}};
					if (requests == 8) {
						layer["width"] = 1280;
						layer["height"] = 720;
					}
					value = {{"layers", QJsonArray{layer}}};
				} else {
					const QString code =
						requests == 9
							? QString("float4 mainImage(VertData v_in) : TARGET { float4 c=image.Sample(textureSampler,v_in.uv); return float4(c.r,0.0,c.b,c.a); }")
							: QString(R"(uniform float4x4 ViewProj; uniform texture2d image; sampler_state tex { Filter=Linear; AddressU=Clamp; AddressV=Clamp; }; struct VertData { float4 pos:POSITION; float2 uv:TEXCOORD0; }; VertData VS(VertData v) { v.pos=mul(float4(v.pos.xyz,1.0),ViewProj); return v; } float4 PS(VertData v):TARGET { float4 c=image.Sample(tex,v.uv); return float4(c.r,c.g,0.0,c.a); } technique Draw { pass { vertex_shader=VS(v); pixel_shader=PS(v); } })");
					value = {{"engine", engine},
						 {"name", requests == 9 ? "Soma ShaderFilter fixture"
									: "Soma HyperShader fixture"},
						 {"code", code}};
				}
				const auto args =
					QString::fromUtf8(QJsonDocument(QJsonObject{{"target", id}, {"value", value}})
								  .toJson(QJsonDocument::Compact));
				QJsonObject call{{"id", "provider-fixture"},
						 {"type", "function"},
						 {"function", QJsonObject{{"name", op}, {"arguments", args}}}};
				response =
					QJsonDocument(
						QJsonObject{{"choices",
							     QJsonArray{QJsonObject{
								     {"finish_reason", "tool_calls"},
								     {"message", QJsonObject{{"role", "assistant"},
											     {"tool_calls",
											      QJsonArray{call}}}}}}}})
						.toJson(QJsonDocument::Compact);
			} else if (requests == 5 || requests == 6) {
				const auto op = requests == 5 ? QString("create_scene") : QString("add_scene_layers");
				bool advertised = false;
				for (const auto &v : obj.value("tools").toArray()) {
					const auto f = v.toObject().value("function").toObject();
					if (f.value("name") == op && QJsonDocument(f).toJson().contains("\"text\""))
						advertised = true;
				}
				wire = wire && advertised;
				QString id = "collection";
				if (requests == 6) {
					const auto policy = rows.first().toObject().value("content").toString();
					const auto marker = QString("Current catalog: ");
					const auto catalog =
						QJsonDocument::fromJson(
							policy.mid(policy.lastIndexOf(marker) + marker.size()).toUtf8())
							.object();
					id.clear();
					for (const auto &v : catalog.value("scenes").toArray())
						if (v.toObject().value("name") == "Soma built scene")
							id = v.toObject().value("target").toString();
					wire = wire && !id.isEmpty();
				}
				const auto value =
					requests == 5
						? QJsonDocument::fromJson(
							  R"({"name":"Soma built scene","layers":[{"kind":"color","name":"Soma built background","color":"#203040","width":1280,"height":720,"x":0,"y":0},{"kind":"text","name":"Soma built title","text":"Starting Soon","font_size":64,"x":100,"y":80},{"kind":"existing","name":"Soma fixture color","x":300,"y":200,"scale":0.5}]})")
							  .object()
						: QJsonDocument::fromJson(
							  R"({"layers":[{"kind":"text","name":"Soma built subtitle","text":"Be right there","font_size":36,"x":100,"y":180}]})")
							  .object();
				wire = wire && rows.last().toObject().value("content") ==
						       (requests == 5 ? "Build a starting scene"
								      : "Add a subtitle to the new scene");
				const auto args =
					QString::fromUtf8(QJsonDocument(QJsonObject{{"target", id}, {"value", value}})
								  .toJson(QJsonDocument::Compact));
				QJsonObject call{{"id", "construct-fixture"},
						 {"type", "function"},
						 {"function", QJsonObject{{"name", op}, {"arguments", args}}}};
				response =
					QJsonDocument(
						QJsonObject{{"choices",
							     QJsonArray{QJsonObject{
								     {"finish_reason", "tool_calls"},
								     {"message", QJsonObject{{"role", "assistant"},
											     {"tool_calls",
											      QJsonArray{call}}}}}}}})
						.toJson(QJsonDocument::Compact);
			} else if (requests == 4) {
				const auto data = QJsonDocument::fromJson(
							  rows.last().toObject().value("content").toString().toUtf8())
							  .object();
				const auto excerpts = data.value("excerpts").toArray();
				wire = wire && data.value("question") == "When did the boss fight happen?" &&
				       !excerpts.isEmpty() &&
				       excerpts.first().toString().contains("[01:23] boss fight begins") &&
				       !obj.contains("tools");
				response =
					R"({"choices":[{"finish_reason":"stop","message":{"role":"assistant","content":"The boss fight began at 01:23."}}]})";
			} else if (requests == 3) {
				const auto parts = rows.last().toObject().value("content").toArray();
				const auto url =
					parts.first().toObject().value("image_url").toObject().value("url").toString();
				const auto img = QImage::fromData(QByteArray::fromBase64(
					url.mid(QString("data:image/jpeg;base64,").size()).toLatin1()));
				const auto prompt = parts.last().toObject().value("text").toString();
				wire = wire && rows.size() == 1 && parts.size() == 2 &&
				       url.startsWith("data:image/jpeg;base64,") && !img.isNull() &&
				       img.width() <= 256 && img.height() <= 256 &&
				       prompt.contains("Review this composition") && prompt.contains("Hello Soma") &&
				       prompt.contains("verified");
				response =
					R"({"choices":[{"finish_reason":"stop","message":{"role":"assistant","content":"Captured composition reviewed."}}]})";
			} else {
				wire = wire && rows.size() == 4 &&
				       rows.at(1).toObject().value("content") == "Hello Soma" &&
				       rows.at(2).toObject().value("content") == "Ready to help with your production.";
				const auto policy = rows.first().toObject().value("content").toString();
				const auto marker = QString("Current catalog: ");
				const auto catalog =
					QJsonDocument::fromJson(
						policy.mid(policy.lastIndexOf(marker) + marker.size()).toUtf8())
						.object();
				QString id;
				for (const auto &v : catalog.value("scenes").toArray())
					if (v.toObject().value("name") == targetName)
						id = v.toObject().value("target").toString();
				wire = wire && !id.isEmpty();
				const auto args =
					QString::fromUtf8(QJsonDocument(QJsonObject{{"target", id}, {"value", true}})
								  .toJson(QJsonDocument::Compact));
				QJsonObject call{{"id", "copilot-call"},
						 {"type", "function"},
						 {"function", QJsonObject{{"name", "set_current_program_scene"},
									  {"arguments", args}}}};
				QJsonObject message{{"role", "assistant"}, {"tool_calls", QJsonArray{call}}};
				response = QJsonDocument(
						   QJsonObject{{"choices",
								QJsonArray{QJsonObject{{"finish_reason", "tool_calls"},
										       {"message", message}}}}})
						   .toJson(QJsonDocument::Compact);
			}
			socket->write(
				"HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nConnection: close\r\nContent-Length: " +
				QByteArray::number(response.size()) + "\r\n\r\n" + response);
			socket->disconnectFromHost();
		});
	});
	auto original = std::unique_ptr<obs_source_t, decltype(&obs_source_release)>(obs_frontend_get_current_scene(),
										     obs_source_release);
	if (!original)
		return false;
	const auto before = program();
	auto *inspect = copilot->findChild<QToolButton *>("soma-copilot-inspect-program");
	if (!inspect || !inspect->isVisible() || !inspect->isEnabled()) {
		fprintf(stderr, "COPILOT_QUICK_INSPECT available=0\n");
		return false;
	}
	using Source = std::unique_ptr<obs_source_t, decltype(&obs_source_release)>;
	Source shown(obs_source_create("color_source_v3", "Soma quick inspect visible fixture", nullptr, nullptr),
		     obs_source_release);
	Source hidden(obs_source_create("color_source_v3", "Soma quick inspect hidden fixture", nullptr, nullptr),
		      obs_source_release);
	auto *activeScene = obs_scene_from_source(original.get());
	if (!shown || !hidden || !activeScene)
		return false;
	auto *shownItem = obs_scene_add(activeScene, shown.get());
	auto *hiddenItem = obs_scene_add(activeScene, hidden.get());
	if (!shownItem || !hiddenItem)
		return false;
	obs_sceneitem_set_visible(hiddenItem, false);
	const QString localDraft = "Retain my existing draft";
	composer->setPlainText(localDraft);
	inspect->click();
	bool captured = false;
	for (const auto *label : copilot->findChildren<QLabel *>("soma-copilot-message")) {
		const auto text = label->text();
		captured = captured || (label->textFormat() == Qt::PlainText && text.contains(before) &&
					text.contains("Visible · Soma quick inspect visible fixture") &&
					text.contains("Hidden · Soma quick inspect hidden fixture") &&
					text.contains("Not sent to a model"));
	}
	const bool localOnly = !requests && composer->toPlainText() == localDraft && program() == before &&
			       obs_sceneitem_visible(shownItem) && !obs_sceneitem_visible(hiddenItem);
	obs_sceneitem_remove(hiddenItem);
	obs_sceneitem_remove(shownItem);
	obs_source_remove(shown.get());
	obs_source_remove(hidden.get());
	composer->clear();
	fprintf(stderr, "COPILOT_QUICK_INSPECT available=1 captured=%d local_only=%d\n", captured, localOnly);
	if (!captured || !localOnly)
		return false;
	const auto oldPort = port->value();
	const auto oldModel = model->text(), oldKey = key->text();
	port->setValue(server.serverPort());
	model->setText("copilot-fixture");
	key->clear();
	auto *handoff = main->findChild<QPushButton *>("soma-server-external");
	auto geometry = [&](const char *stage) {
		fprintf(stderr,
			"Copilot geometry %s: dock=%dx%d tabs=%dx%d content=%dx%d copilot=%dx%d minimum dock=%dx%d\n",
			stage, chatDock->width(), chatDock->height(), tabs->width(), tabs->height(),
			tabs->parentWidget()->width(), tabs->parentWidget()->height(), copilot->width(),
			copilot->height(), chatDock->minimumWidth(), chatDock->minimumHeight());
	};
	geometry("before Connections");
	if (!handoff || !somaSelectView(tabs, "Connections") || !handoff->isEnabled())
		return false;
	QApplication::processEvents();
	geometry("Connections");
	handoff->click();
	QApplication::processEvents();
	geometry("after handoff");
	if (tabs->currentIndex() != 0 || provider->currentIndex() != 1 || requests != 0)
		return false;
	modelMenu->setChecked(false);
	const auto has = [&](const QString &t) {
		for (auto *label : copilot->findChildren<QLabel *>("soma-copilot-message"))
			if (label->text().contains(t))
				return true;
		return false;
	};
	composer->setPlainText("Hello Soma");
	const bool enabled = waitFor([&] { return send->isEnabled(); }, 2000);
	bool ok = enabled && composer->isVisible() && messages->isVisible() && !provider->isVisible() &&
		  composer->mapTo(copilot, QPoint(0, composer->height())).y() <= copilot->height() &&
		  messages->height() > composer->height() && copilot->width() <= 350 && copilot->height() >= 350;
	fprintf(stderr,
		"Copilot layout: enabled=%d composer visible=%d messages visible=%d provider visible=%d bottom=%d dockheight=%d\n",
		enabled, composer->isVisible(), messages->isVisible(), provider->isVisible(),
		composer->mapTo(copilot, QPoint(0, composer->height())).y(), copilot->height());
	copilot->grab().save(QFileInfo(qEnvironmentVariable("SOMA_HOST_RECEIPT")).absolutePath() +
			     "/copilot-empty.png");
	if (ok) {
		send->click();
		ok = waitFor([&] { return has("Ready to help with your production."); }, 5000) && has("Hello Soma") &&
		     requests == 1 && wire && program() == before;
	}
	if (ok) {
		auto *read = copilot->findChild<QPushButton *>("soma-copilot-read-aloud");
		auto *onAir = copilot->findChild<QPushButton *>("soma-copilot-speak-output");
		ok = (!read || !read->isVisible()) && (!onAir || !onAir->isVisible());
	}
	if (ok)
		ok = chatVoiceControls(copilot, composer, send);
	if (ok) {
		composer->setPlainText("Switch to Soma fixture second scene");
		send->click();
		ok = waitFor(
			     [&] {
				     auto *b = copilot->findChild<QPushButton *>("soma-copilot-apply");
				     return b && b->isVisible() && b->isEnabled();
			     },
			     5000) &&
		     requests == 2 && wire && program() == before;
	}
	if (ok) {
		auto *countdown = copilot->findChild<QLabel *>("soma-copilot-review-status");
		auto *diff = copilot->findChild<QLabel *>("soma-copilot-review-diff");
		const bool preview =
			diff && diff->isVisible() && diff->wordWrap() &&
			diff->width() <= messages->viewport()->width() && diff->textFormat() == Qt::PlainText &&
			diff->text().contains("Current: " + before) && diff->text().contains("Proposed: " + targetName);
		fprintf(stderr, "COPILOT_INLINE_REVIEW preview=%d unchanged=%d width=%d\n", preview,
			program() == before, chatDock->width());
		ok = preview && countdown && countdown->text().contains("expires in") &&
		     !countdown->text().contains("Switch program");
		if (!ok)
			return false;
		if (qEnvironmentVariableIntValue("SOMA_COPILOT_EXPIRY") == 1) {
			QPointer<QPushButton> apply = copilot->findChild<QPushButton *>("soma-copilot-apply");
			QPointer<QPushButton> dismiss = copilot->findChild<QPushButton *>("soma-copilot-dismiss");
			QPointer<QLabel> status = countdown;
			const QString initial = countdown->text();
			QElapsedTimer elapsed;
			elapsed.start();
			const bool ticking = waitFor(
				[&] {
					return status && status->text() != initial &&
					       status->text().contains("expires in") && apply && apply->isVisible();
				},
				2500);
			const bool expired =
				ticking &&
				waitFor(
					[&] {
						return status && status->text().contains("Proposal expired") && apply &&
						       !apply->isVisible() && dismiss && !dismiss->isVisible();
					},
					32000);
			const auto duration = elapsed.elapsed();
			const bool unchanged = program() == before && requests == 2 && wire;
			if (expired && apply)
				apply->click(); // Even a stale retained button cannot mutate.
			const bool refused = program() == before;
			ok = expired && duration >= 28000 && duration <= 32000 && unchanged && refused;
			fprintf(stderr,
				"COPILOT_EXPIRY ticking=%d expired=%d elapsed_ms=%lld unchanged=%d stale_refused=%d PASS=%d\n",
				ticking, expired, static_cast<long long>(duration), unchanged, refused, ok);
			return ok;
		}
		copilot->grab().save(QFileInfo(qEnvironmentVariable("SOMA_HOST_RECEIPT")).absolutePath() +
				     "/copilot.png");
		copilot->findChild<QPushButton *>("soma-copilot-apply")->click();
		ok = waitFor([&] { return program() == targetName; }, 3000) &&
		     countdown->text() == "Applied · verified";
	}
	if (ok) {
		auto *attach = copilot->findChild<QToolButton *>("soma-copilot-capture");
		auto *remove = copilot->findChild<QToolButton *>("soma-copilot-remove-image");
		auto *thumb = copilot->findChild<QLabel *>("soma-copilot-image-preview");
		ok = attach && remove && thumb && waitFor([&] { return attach->isEnabled(); }, 3000);
		if (ok) {
			attach->click();
			ok = waitFor([&] { return thumb->isVisible() && !thumb->pixmap().isNull(); }, 5000) &&
			     requests == 2;
		}
		if (ok) {
			remove->click();
			ok = !thumb->isVisible() && requests == 2;
			attach->click();
			ok = ok && waitFor([&] { return thumb->isVisible() && !thumb->pixmap().isNull(); }, 5000) &&
			     requests == 2;
		}
		if (ok) {
			composer->setPlainText("Review this composition");
			copilot->grab().save(QFileInfo(qEnvironmentVariable("SOMA_HOST_RECEIPT")).absolutePath() +
					     "/copilot-attachment.png");
			send->click();
			ok = waitFor([&] { return has("Captured composition reviewed."); }, 5000) && requests == 3 &&
			     wire && !thumb->isVisible() && program() == targetName;
		}
		if (ok)
			fprintf(stderr,
				"Copilot attachment: native scene capture, removable preview, explicit image send with recent conversation, unchanged scene PASS\n");
		else
			fprintf(stderr, "Copilot attachment: FAIL requests=%d wire=%d\n", requests, wire);
	}
	if (ok) {
		auto *attachText = copilot->findChild<QToolButton *>("soma-copilot-transcript");
		auto *remove = copilot->findChild<QToolButton *>("soma-copilot-remove-image");
		QTemporaryFile file(QDir::tempPath() + "/soma-transcript-XXXXXX.srt");
		ok = attachText && remove && file.open();
		if (ok) {
			file.write(
				"1\n00:01:23,000 --> 00:01:26,000\nboss fight begins\n\n2\n00:02:15,000 --> 00:02:18,000\nVictory celebration\n");
			file.flush();
			const auto path = file.fileName();
			file.close();
			QTimer picker;
			picker.setInterval(150);
			int attempts = 0;
			QObject::connect(&picker, &QTimer::timeout, main, [&] {
				++attempts;
				for (auto *window : QApplication::topLevelWidgets()) {
					auto *dialog = qobject_cast<QFileDialog *>(window);
					if (!dialog || !dialog->isVisible())
						continue;
					if (attempts > 12) {
						dialog->reject();
						return;
					}
					dialog->setDirectory(QFileInfo(path).absolutePath());
					dialog->selectFile(QFileInfo(path).fileName());
					if (auto *edit = dialog->findChild<QLineEdit *>("fileNameEdit"))
						edit->setText(path);
					QMetaObject::invokeMethod(dialog, "accept");
					break;
				}
			});
			picker.start();
			attachText->click();
			picker.stop();
			ok = remove->isVisible() && requests == 3;
		}
		if (ok) {
			composer->setPlainText("When did the boss fight happen?");
			send->click();
			ok = waitFor([&] { return has("The boss fight began at 01:23."); }, 5000) && requests == 4 &&
			     wire && program() == targetName;
			remove->click();
			ok = ok && !remove->isVisible();
		}
		fprintf(stderr,
			"Copilot transcript: %s local SRT import, timestamped retrieval, no tools, removable context\n",
			ok ? "PASS" : "FAIL");
	}
	{
		using Source = std::unique_ptr<obs_source_t, decltype(&obs_source_release)>;
		const auto get = [](const char *name) {
			return Source(obs_get_source_by_name(name), obs_source_release);
		};
		auto applyButton = [&]() -> QPushButton * {
			for (auto *b : copilot->findChildren<QPushButton *>("soma-copilot-apply"))
				if (b->isVisible() && b->isEnabled())
					return b;
			return nullptr;
		};
		const auto verify = [&](int count) {
			auto created = get("Soma built scene");
			if (!created || obs_source_removed(created.get()) || !obs_scene_from_source(created.get()))
				return false;
			obs_frontend_source_list list{};
			obs_frontend_get_scenes(&list);
			bool adopted = false;
			for (size_t i = 0; i < list.sources.num; ++i)
				if (list.sources.array[i] == created.get())
					adopted = true;
			obs_frontend_source_list_free(&list);
			if (!adopted)
				return false;
			struct Layer {
				QString name;
				float x, y, scale;
			};
			QVector<Layer> layers;
			obs_scene_enum_items(
				obs_scene_from_source(created.get()),
				[](obs_scene_t *, obs_sceneitem_t *item, void *p) {
					obs_transform_info t{};
					obs_sceneitem_get_info2(item, &t);
					static_cast<QVector<Layer> *>(p)->append(
						{QString::fromUtf8(obs_source_get_name(obs_sceneitem_get_source(item))),
						 t.pos.x, t.pos.y, t.scale.x});
					return true;
				},
				&layers);
			if (layers.size() != count || layers[0].name != "Soma built background" ||
			    layers[1].name != "Soma built title" || layers[2].name != "Soma fixture color" ||
			    layers[1].x != 100 || layers[1].y != 80 || layers[2].x != 300 || layers[2].y != 200 ||
			    layers[2].scale != 0.5f)
				return false;
			if (count == 4 && (layers[3].name != "Soma built subtitle" || layers[3].y != 180))
				return false;
			auto bg = get("Soma built background"), title = get("Soma built title");
			if (!bg || !title || obs_source_get_width(bg.get()) != 1280 ||
			    obs_source_get_height(bg.get()) != 720 || !obs_source_get_width(title.get()) ||
			    !obs_source_get_height(title.get()))
				return false;
			auto *settings = obs_source_get_settings(bg.get());
			bool good = obs_data_get_int(settings, "color") == 0xff403020;
			obs_data_release(settings);
			settings = obs_source_get_settings(title.get());
			good = good && QString::fromUtf8(obs_data_get_string(settings, "text")) == "Starting Soon";
			obs_data_release(settings);
			return good && program() == targetName;
		};
		if (ok) {
			composer->setPlainText("Build a starting scene");
			send->click();
			ok = waitFor([&] { return applyButton() != nullptr; }, 5000) && wire && requests == 5 &&
			     !get("Soma built scene");
			if (ok) {
				applyButton()->click();
				ok = waitFor([&] { return verify(3); }, 5000);
			}
			if (ok) {
				composer->setPlainText("Add a subtitle to the new scene");
				send->click();
				ok = waitFor([&] { return applyButton() != nullptr; }, 5000) && wire && requests == 6 &&
				     !get("Soma built subtitle");
				if (ok) {
					applyButton()->click();
					ok = waitFor([&] { return verify(4); }, 5000);
				}
			}
			fprintf(stderr,
				"Copilot construction: %s native scene adoption, ordered background/text/shared source, additional layer, unchanged program\n",
				ok ? "PASS" : "FAIL");
			if (!ok)
				for (auto *label : copilot->findChildren<QLabel *>("soma-copilot-message"))
					fprintf(stderr, "Construction message: %s\n", qPrintable(label->text()));
		}
		if (ok && qEnvironmentVariableIntValue("SOMA_PROVIDER_PROBE") == 1) {
			for (int n = 7; n <= 10 && ok; ++n) {
				if (n == 8 && qEnvironmentVariableIntValue("SOMA_REAL_BROWSER") != 1) {
					// This optional qualification requests real browser too.
					ok = false;
					break;
				}
				composer->setPlainText(
					n == 7   ? "Play the supplied YouTube video using Streaming Media Source"
					: n == 8 ? "Use Browser Source for the same video"
					: n == 9 ? "Create a simple ShaderFilter tint"
						 : "Create a HyperShader tint");
				send->click();
				ok = waitFor([&] { return applyButton() != nullptr; }, 5000) && wire && requests == n;
				if (!ok)
					break;
				applyButton()->click();
				if (n <= 8) {
					auto src = get(n == 7 ? "Soma video fixture" : "Soma browser fixture");
					if (!src) {
						ok = false;
						break;
					}
					auto *settings = obs_source_get_settings(src.get());
					const auto expected =
						n == 7 ? QString("https://www.youtube.com/watch?v=aqz-KE-bpKQ")
						       : QString("https://www.youtube.com/embed/aqz-KE-bpKQ?autoplay=1");
					ok = QString::fromUtf8(obs_source_get_unversioned_id(src.get())) ==
						     (n == 7 ? "streaming_media_youtube" : "browser_source") &&
					     QString::fromUtf8(obs_data_get_string(settings, "url")) == expected;
					obs_data_release(settings);
				} else {
					auto src = get("Soma fixture color");
					const auto name = n == 9 ? "Soma ShaderFilter fixture"
								 : "Soma HyperShader fixture";
					Source filter(src ? obs_source_get_filter_by_name(src.get(), name) : nullptr,
						      obs_source_release);
					ok = filter && obs_filter_get_parent(filter.get()) == src.get();
					if (ok && n == 10)
						ok = waitFor(
							[&] {
								auto *priv =
									obs_source_get_private_settings(filter.get());
								const auto ready =
									QString::fromUtf8(obs_data_get_string(
										priv, "hypershader_live_state")) ==
									"ready";
								obs_data_release(priv);
								return ready;
							},
							10000);
					if (ok && n == 9) {
						auto *settings = obs_source_get_settings(filter.get());
						ok = QString::fromUtf8(obs_data_get_string(settings, "shader_text"))
							     .contains("mainImage") &&
						     QString::fromUtf8(obs_data_get_string(settings, "last_error"))
							     .isEmpty();
						obs_data_release(settings);
					}
					if (filter)
						obs_source_filter_remove(src.get(), filter.get());
				}
				fprintf(stderr, "Copilot provider %d: %s\n", n, ok ? "PASS" : "FAIL");
			}
			fprintf(stderr,
				"Copilot providers: %s native Streaming Media/Browser Source configuration and shader filter attachment\n",
				ok ? "PASS" : "FAIL");
			if (ok) {
				composer->setPlainText("Find Big Buck Bunny by Blender and add it to the new scene");
				send->click();
				ok = waitFor([&] { return applyButton() != nullptr; }, 6000) && wire &&
				     requests == 12 && !get("Soma searched video");
				if (ok) {
					applyButton()->click();
					auto src = get("Soma searched video");
					if (!src)
						ok = false;
					else {
						auto *settings = obs_source_get_settings(src.get());
						ok = QString::fromUtf8(obs_source_get_unversioned_id(src.get())) ==
							     "streaming_media_youtube" &&
						     QString::fromUtf8(obs_data_get_string(settings, "url")) ==
							     "https://www.youtube.com/watch?v=aqz-KE-bpKQ";
						obs_data_release(settings);
						obs_source_remove(src.get());
					}
				}
				if (ok) {
					composer->setPlainText("Find another Big Buck Bunny video and add it");
					send->click();
					ok = waitFor(
						     [&] {
							     return has(
								     "Proposed video was not returned by this search. Nothing changed.");
						     },
						     6000) &&
					     requests == 14 && wire && !applyButton() && !get("Soma invented video");
				}
				fprintf(stderr,
					"Copilot YouTube search: %s process result, continuation, native source readback, fabricated URL refused\n",
					ok ? "PASS" : "FAIL");
			}

			if (ok) {
				auto bg = get("Soma built background");
				Source correction(obs_source_create("color_filter_v2", "Soma correction fixture",
								    nullptr, nullptr),
						  obs_source_release);
				if (bg && correction)
					obs_source_filter_add(bg.get(), correction.get());
				ok = bg && correction;
				if (ok) {
					composer->setPlainText("Set the background width to 1024");
					send->click();
					ok = waitFor([&] { return applyButton() != nullptr; }, 5000) && wire &&
					     requests == 16 && obs_source_get_width(bg.get()) == 1280;
					if (ok) {
						applyButton()->click();
						ok = waitFor([&] { return obs_source_get_width(bg.get()) == 1024; },
							     4000);
					}
				}
				if (ok) {
					composer->setPlainText("Set the correction filter contrast to 0.25");
					send->click();
					ok = waitFor([&] { return applyButton() != nullptr; }, 5000) && wire &&
					     requests == 18;
					auto read = [&]() {
						auto *settings = obs_source_get_settings(correction.get());
						const auto n = obs_data_get_double(settings, "contrast");
						obs_data_release(settings);
						return n;
					};
					if (ok) {
						ok = read() == 0;
						applyButton()->click();
						ok = ok && read() == .25;
					}
				}
				if (ok) {
					composer->setPlainText("Change the background width again");
					send->click();
					ok = waitFor([&] { return has("No valid supported action. Nothing changed."); },
						     5000) &&
					     wire && requests == 20 && !applyButton() &&
					     obs_source_get_width(bg.get()) == 1024;
				}
				if (ok) {
					composer->setPlainText("Make the background purple");
					send->click();
					ok = waitFor([&] { return applyButton() != nullptr; }, 5000) && wire &&
					     requests == 22;
					auto read = [&]() {
						auto *settings = obs_source_get_settings(bg.get());
						const auto n = obs_data_get_int(settings, "color");
						obs_data_release(settings);
						return n;
					};
					if (ok) {
						ok = read() == 0xff403020;
						applyButton()->click();
						ok = ok && read() == 0xffc04080;
					}
				}
				if (ok) {
					auto title = get("Soma built title");
					composer->setPlainText("Change the title to Welcome to the stream!");
					send->click();
					ok = title && waitFor([&] { return applyButton() != nullptr; }, 5000) && wire &&
					     requests == 24;
					auto read = [&]() {
						auto *settings = obs_source_get_settings(title.get());
						const auto t = QString::fromUtf8(obs_data_get_string(settings, "text"));
						obs_data_release(settings);
						return t;
					};
					if (ok) {
						const auto oldWidth = obs_source_get_width(title.get());
						ok = read() == "Starting Soon" && oldWidth > 0;
						applyButton()->click();
						ok = ok && read() == "Welcome to the stream!" &&
						     waitFor(
							     [&] {
								     return obs_source_get_width(title.get()) >
									    oldWidth;
							     },
							     4000);
					}
				}
				fprintf(stderr,
					"Copilot color/text: %s actual native RGB/alpha and FreeType text updates\n",
					ok ? "PASS" : "FAIL");
				if (ok) {
					Source scale(obs_source_create("scale_filter", "Soma scale fixture", nullptr,
								       nullptr),
						     obs_source_release);
					if (scale)
						obs_source_filter_add(bg.get(), scale.get());
					auto read = [&]() {
						auto *settings = obs_source_get_settings(scale.get());
						const auto v =
							QString::fromUtf8(obs_data_get_string(settings, "sampling"));
						obs_data_release(settings);
						return v;
					};
					composer->setPlainText("Use Lanczos scaling on the background");
					send->click();
					ok = scale && waitFor([&] { return applyButton() != nullptr; }, 5000) && wire &&
					     requests == 26;
					if (ok) {
						ok = read() == "bicubic";
						applyButton()->click();
						ok = ok && read() == "lanczos";
					}
					if (scale)
						obs_source_filter_remove(bg.get(), scale.get());
					fprintf(stderr,
						"Copilot dropdown: %s native scale filter sampling choice, editable list excluded\n",
						ok ? "PASS" : "FAIL");
				}
				if (ok) {
					auto lookup = [&]() {
						return Source(obs_source_get_filter_by_name(bg.get(),
											    "Soma added scale"),
							      obs_source_release);
					};
					composer->setPlainText("Add a scaling filter to the background");
					send->click();
					ok = waitFor([&] { return applyButton() != nullptr; }, 5000) && wire &&
					     requests == 27 && !lookup();
					if (ok) {
						applyButton()->click();
						auto filter = lookup();
						ok = filter && obs_filter_get_parent(filter.get()) == bg.get() &&
						     QString::fromUtf8(obs_source_get_id(filter.get())) ==
							     "scale_filter";
						if (filter)
							obs_source_filter_remove(bg.get(), filter.get());
					}
					fprintf(stderr,
						"Copilot registered filter: %s actual runtime type discovery and native attachment\n",
						ok ? "PASS" : "FAIL");
				}
				if (bg && correction)
					obs_source_filter_remove(bg.get(), correction.get());
				fprintf(stderr,
					"Copilot properties: %s real source dimensions, real filter settings, out of range refused\n",
					ok ? "PASS" : "FAIL");
			}
			for (const auto *name : {"Soma video fixture", "Soma browser fixture"})
				if (auto src = get(name))
					obs_source_remove(src.get());
		}
		// Only remove objects created by this isolated fixture, not shared inputs.
		if (auto created = get("Soma built scene"))
			obs_source_remove(created.get());
		for (const auto *name : {"Soma built background", "Soma built title", "Soma built subtitle"})
			if (auto src = get(name))
				obs_source_remove(src.get());
	}
	if (ok) {
		auto *action = copilot->findChild<QAction *>("soma-copilot-log");
		auto *review = copilot->findChild<QToolButton *>("soma-copilot-log-review");
		auto *remove = copilot->findChild<QToolButton *>("soma-copilot-remove-image");
		QTemporaryFile file(QDir::tempPath() + "/soma-log-XXXXXX.txt");
		const auto priorRequests = requests;
		const auto sceneBefore = program();
		ok = action && review && remove && file.open() &&
		     file.write(
			     "12:00:01.001: Video stopped, number of skipped frames due to encoding lag: 5/100 (5.0%)\n"
			     "12:00:02.001: NVENC error: PRIVATE_COPILOT_LOG") > 0 &&
		     file.flush();
		if (ok) {
			action->trigger();
			ok = waitFor(
				[] { return qobject_cast<QFileDialog *>(QApplication::activeModalWidget()) != nullptr; },
				2000);
			if (ok) {
				auto *picker = qobject_cast<QFileDialog *>(QApplication::activeModalWidget());
				picker->selectFile(file.fileName());
				QMetaObject::invokeMethod(picker, "accept", Qt::DirectConnection);
				ok = waitFor([&] { return review->isVisible() && remove->isVisible(); }, 2000) &&
				     requests == priorRequests;
			}
		}
		if (ok) {
			review->click();
			ok = waitFor(
				[&] {
					auto *dialog = QApplication::activeModalWidget();
					return dialog &&
					       dialog->findChild<QPlainTextEdit *>("soma-copilot-log-summary");
				},
				2000);
			if (ok) {
				auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
				auto *summary = dialog->findChild<QPlainTextEdit *>("soma-copilot-log-summary");
				ok = summary->toPlainText().contains("5.0%") &&
				     !summary->toPlainText().contains("PRIVATE_COPILOT_LOG");
				dialog->reject();
			}
		}
		if (ok) {
			composer->setPlainText("Diagnose this historical log");
			send->click();
			ok = waitFor([&] { return has("Historical encoding loss was 5.0%; check encoder capacity."); },
				     5000) &&
			     requests == priorRequests + 1 && wire && !review->isVisible() && !remove->isVisible() &&
			     program() == sceneBefore;
		}
		fprintf(stderr,
			"Copilot historical log: %s explicit file selection, review, typed findings on wire, no tools, one-turn attachment\n",
			ok ? "PASS" : "FAIL");
		auto *latest = copilot->findChild<QAction *>("soma-copilot-log-latest");
		auto *previousLog = copilot->findChild<QAction *>("soma-copilot-log-previous");
		ok = ok && latest && previousLog && latest->isEnabled() && previousLog->isEnabled();
		if (ok) {
			latest->trigger();
			ok = review->isVisible() && remove->isVisible() && requests == priorRequests + 1;
			remove->click();
			ok = ok && !review->isVisible() && !remove->isVisible();
			previousLog->trigger();
			ok = ok && review->isVisible() && requests == priorRequests + 1;
		}
		if (ok) {
			review->click();
			ok = waitFor(
				[&] {
					auto *dialog = QApplication::activeModalWidget();
					return dialog &&
					       dialog->findChild<QPlainTextEdit *>("soma-copilot-log-summary");
				},
				2000);
			if (ok) {
				auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
				const auto text =
					dialog->findChild<QPlainTextEdit *>("soma-copilot-log-summary")->toPlainText();
				ok = text.contains("Previous saved log") && text.contains("5.0%") &&
				     !text.contains("PRIVATE_COPILOT_LOG");
				dialog->reject();
			}
		}
		if (ok) {
			composer->setPlainText("Diagnose the previous saved log");
			send->click();
			ok = waitFor([&] { return has("Previous saved log shows 5.0% encoding loss."); }, 5000) &&
			     requests == priorRequests + 2 && wire && !review->isVisible() && !remove->isVisible() &&
			     program() == sceneBefore;
		}
		fprintf(stderr,
			"Copilot saved logs: %s real host discovery, removable latest, reviewed previous provenance on wire, no action tools\n",
			ok ? "PASS" : "FAIL");
		auto *crashAction = copilot->findChild<QAction *>("soma-copilot-crash");
		ok = ok && crashAction;
		if (ok) {
			crashAction->trigger();
			ok = waitFor(
				[] { return qobject_cast<QFileDialog *>(QApplication::activeModalWidget()) != nullptr; },
				2000);
			if (ok) {
				auto *picker = qobject_cast<QFileDialog *>(QApplication::activeModalWidget());
				picker->selectFile(QDir::tempPath() + "/PRIVATE_CRASH_REPORT.txt");
				QMetaObject::invokeMethod(picker, "accept", Qt::DirectConnection);
				ok = waitFor([&] { return review->isVisible() && remove->isVisible(); }, 2000) &&
				     requests == priorRequests + 2;
			}
		}
		if (ok) {
			review->click();
			ok = waitFor(
				[&] {
					auto *dialog = QApplication::activeModalWidget();
					return dialog &&
					       dialog->findChild<QPlainTextEdit *>("soma-copilot-log-summary");
				},
				2000);
			if (ok) {
				auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
				const auto text =
					dialog->findChild<QPlainTextEdit *>("soma-copilot-log-summary")->toPlainText();
				ok = text.contains("access violation") && text.contains("not a root-cause verdict") &&
				     !text.contains("PRIVATE_CRASH");
				dialog->reject();
			}
		}
		if (ok) {
			composer->setPlainText("Review this crash");
			send->click();
			ok = waitFor([&] { return has("Crash location is browser-related, not proof of cause."); },
				     5000) &&
			     requests == priorRequests + 3 && wire && !review->isVisible() && !remove->isVisible() &&
			     program() == sceneBefore;
		}
		fprintf(stderr,
			"Copilot crash: %s typed crash report on wire, reviewed single-use attachment, no action tools\\n",
			ok ? "PASS" : "FAIL");
	}
	obs_frontend_set_current_scene(original.get());
	ok = waitFor([&] { return program() == before; }, 3000) && ok;
	composer->setPlainText("Keep this draft");
	const auto visibleBefore = copilot->findChildren<QLabel *>("soma-copilot-message").size();
	provider->setCurrentIndex(0);
	ok = ok && composer->toPlainText() == "Keep this draft" &&
	     copilot->findChildren<QLabel *>("soma-copilot-message").size() >= visibleBefore;
	composer->clear();
	port->setValue(oldPort);
	model->setText(oldModel);
	key->setText(oldKey);
	fprintf(stderr, "Copilot: %s width=%d height=%d messages=%d composer=%d requests=%d wire=%d\n",
		ok ? "PASS" : "FAIL", copilot->width(), copilot->height(), messages->height(), composer->height(),
		requests, wire);
	chatDock->setFloating(floated);
	if (floated)
		chatDock->setGeometry(oldGeometry);
	somaSelectView(tabs, previous);
	return ok;
}
void run(QMainWindow *main)
{
	if (qEnvironmentVariableIntValue("SOMA_CUE_PROBE") == 1) {
		auto *tabs = main->findChild<QTabWidget *>("soma-workspaces");
		auto *open = main->findChild<QPushButton *>("soma-open-cue-deck");
		if (!tabs || !open || !somaSelectView(tabs, "Assistant"))
			return finish(main, false, "combined cue route unavailable");
		main->findChild<QToolButton *>("soma-workflow-toggle")->setChecked(true);
		if (!waitFor([&] { return open->isEnabled(); }, 3000))
			return finish(main, false, "Aftermarket native navigation not discovered");
		const auto before = program();
		open->click();
		auto *workspace = main->findChild<QDialog *>("aftermarket-inspector");
		auto *deck = workspace ? workspace->findChild<QTabWidget *>("augment-workspace") : nullptr;
		if (!workspace || !workspace->isVisible() || !deck ||
		    deck->currentWidget()->objectName() != "aftermarket-cue-deck-manager" || program() != before)
			return finish(main, false, "combined cue navigation failed or mutated scene");
		workspace->close();
		fprintf(stderr, "Combined Cue Deck navigation: Soma opened existing native Aftermarket editor PASS\n");
		auto scene = std::unique_ptr<obs_scene_t, decltype(&obs_scene_release)>(
			obs_scene_create("Soma fixture second scene"), obs_scene_release);
		auto source = std::unique_ptr<obs_source_t, decltype(&obs_source_release)>(
			obs_source_create("color_source_v3", "Soma fixture color", nullptr, nullptr),
			obs_source_release);
		auto *item = scene && source ? obs_scene_add(scene.get(), source.get()) : nullptr;
		if (!item || !obs_sceneitem_visible(item))
			return finish(main, false, "combined cue fixture item unavailable");
		auto *exe = main->findChild<QLineEdit *>("soma-model-executable");
		auto *model = main->findChild<QLineEdit *>("soma-model-path");
		auto *start = main->findChild<QPushButton *>("soma-model-start");
		auto *stop = main->findChild<QPushButton *>("soma-model-stop");
		auto *multi = main->findChild<QCheckBox *>("soma-action-multi");
		auto *question = main->findChild<QLineEdit *>("soma-action-question");
		auto *propose = main->findChild<QPushButton *>("soma-action-propose");
		auto *apply = main->findChild<QPushButton *>("soma-action-apply");
		auto *name = main->findChild<QLineEdit *>("soma-workflow-name");
		auto *send = main->findChild<QPushButton *>("soma-send-pending-cue");
		auto *saved = main->findChild<QComboBox *>("soma-workflow-list");
		auto *status = main->findChild<QLabel *>("soma-action-status");
		if (!exe || !model || !start || !stop || !multi || !question || !propose || !apply || !name || !send ||
		    !saved || !status)
			return finish(main, false, "combined recipe controls missing");
		somaSelectView(tabs, "Models");
		exe->setText(qEnvironmentVariable("SOMA_FIXTURE_EXECUTABLE"));
		model->setText(qEnvironmentVariable("SOMA_FIXTURE_MODEL"));
		start->click();
		somaSelectView(tabs, "Assistant");
		if (!waitFor([&] { return propose->isEnabled(); }, 6000))
			return finish(main, false, "combined recipe fixture model unavailable");
		multi->setChecked(true);
		question->setText("Switch to Soma fixture second scene and hide Soma fixture color");
		propose->click();
		name->setText("Combined typed cue");
		if (!waitFor([&] { return apply->isEnabled() && send->isEnabled(); }, 5000))
			return finish(main, false, "combined typed proposal unavailable: " + status->text());
		send->click();
		if (!status->text().contains("Saved to Aftermarket") || saved->count() != 0 || program() != before ||
		    !obs_sceneitem_visible(item) || !workspace->isVisible())
			return finish(main, false, "combined transfer failed or mutated state: " + status->text());
		auto *cueList = workspace->findChild<QListWidget *>("aftermarket-cue-list");
		auto *details = workspace->findChild<QListWidget *>("aftermarket-cue-step-preview");
		auto *cueRun = workspace->findChild<QPushButton *>("aftermarket-cue-run");
		auto *cueStatus = workspace->findChild<QLabel *>("aftermarket-cue-status");
		if (!cueList || !details || !cueRun || !cueStatus || cueList->count() != 1 || details->count() != 1 ||
		    !details->item(0)->text().contains("set_scene_item_enabled") ||
		    !details->item(0)->text().contains("Soma fixture color"))
			return finish(main, false, "typed cue preview missing");
		// The cue is independent of the originating inference server and library.
		stop->click();
		if (!waitFor([&] { return !propose->isEnabled() && !stop->isEnabled(); }, 4000))
			return finish(main, false, "combined model stop failed");
		// A rename makes the exact identity stale; preflight must not switch scenes.
		obs_source_set_name(source.get(), "Renamed fixture color");
		cueRun->click();
		if (!cueStatus->text().contains("preflight failed") || program() != before ||
		    !obs_sceneitem_visible(item))
			return finish(main, false, "stale typed cue preflight failed: " + cueStatus->text());
		obs_source_set_name(source.get(), "Soma fixture color");
		cueRun->click();
		if (!waitFor([&] { return program() == "Soma fixture second scene" && !obs_sceneitem_visible(item); },
			     4000) ||
		    !cueStatus->text().contains("1 Soma recipe block(s) verified") || propose->isEnabled())
			return finish(main, false, "typed cue readback failed: " + cueStatus->text());
		fprintf(stderr,
			"Combined typed cue: proposal saved only in Aftermarket, exact-target stale rejection, model-free native scene/visibility readback PASS\n");
		workspace->close();
		return finish(main, true, "combined Cue Deck navigation and typed action playback");
	}

	auto *exe = main->findChild<QLineEdit *>("soma-model-executable");
	auto *model = main->findChild<QLineEdit *>("soma-model-path");
	auto *start = main->findChild<QPushButton *>("soma-model-start");
	auto *stop = main->findChild<QPushButton *>("soma-model-stop");
	auto *question = main->findChild<QLineEdit *>("soma-action-question");
	auto *propose = main->findChild<QPushButton *>("soma-action-propose");
	auto *apply = main->findChild<QPushButton *>("soma-action-apply");
	auto *status = main->findChild<QLabel *>("soma-action-status");
	auto *modelStatus = main->findChild<QLabel *>("soma-model-status");
	auto *preview = main->findChild<QPlainTextEdit *>("soma-action-preview");
	auto *multi = main->findChild<QCheckBox *>("soma-action-multi");
	auto *receipts = main->findChild<QPlainTextEdit *>("soma-action-receipts");
	if (!exe || !model || !start || !stop || !question || !propose || !apply || !status || !preview || !multi ||
	    !receipts)
		return finish(main, false, "controls unavailable");
	// Exercise the actual Models page with the staged fixture folder.
	if (qEnvironmentVariableIsEmpty("SOMA_REAL_RUNTIME")) {
		if (!productionPreflightControls(main))
			return finish(main, false, "native production preflight failed");
		auto *tabs = main->findChild<QTabWidget *>("soma-workspaces");
		auto *folder = main->findChild<QLineEdit *>("soma-model-discovery-folder");
		auto *scan = main->findChild<QPushButton *>("soma-model-discovery-scan");
		auto *candidates = main->findChild<QComboBox *>("soma-model-candidates");
		auto *use = main->findChild<QPushButton *>("soma-model-use-candidate");
		auto *advanced = main->findChild<QToolButton *>("soma-model-advanced");
		auto *device = main->findChild<QComboBox *>("soma-model-device");
		auto *layers = main->findChild<QSpinBox *>("soma-model-gpu-layers");
		if (!tabs || !folder || !scan || !candidates || !use || !advanced || !device || !layers)
			return finish(main, false, "local model setup controls unavailable");
		const auto previous = somaCurrentView(tabs);
		somaSelectView(tabs, "Models");
		auto *externalRoute = main->findChild<QPushButton *>("soma-setup-external");
		auto *workflowRoute = main->findChild<QPushButton *>("soma-setup-workflows");
		auto *workflowToggle = main->findChild<QToolButton *>("soma-workflow-toggle");
		if (!externalRoute || !workflowRoute || !workflowToggle)
			return finish(main, false, "setup navigation unavailable");
		externalRoute->click();
		if (somaCurrentView(tabs) != "Connections")
			return finish(main, false, "setup external route failed");
		somaSelectView(tabs, "Models");
		workflowRoute->click();
		if (somaCurrentView(tabs) != "Assistant" || !workflowToggle->isChecked())
			return finish(main, false, "setup model-free route failed");
		somaSelectView(tabs, "Models");
		if (!modelStatus || !start->isVisible() || !scan->isVisible() || advanced->isChecked() ||
		    !(start->mapToGlobal(QPoint(0, 0)).y() < scan->mapToGlobal(QPoint(0, 0)).y()))
			return finish(main, false, "first-run Start is not above optional scan/tuning");
		fprintf(stderr, "Setup routes: existing connection and saved workflow navigation PASS\n");
		const auto oldPath = model->text();
		folder->setText(QFileInfo(qEnvironmentVariable("SOMA_FIXTURE_MODEL")).absolutePath());
		scan->click();
		if (candidates->count() != 1 || model->text() != oldPath || advanced->isChecked())
			return finish(main, false, "local model discovery changed settings implicitly");
		use->click();
		if (model->text() != qEnvironmentVariable("SOMA_FIXTURE_MODEL"))
			return finish(main, false, "local model candidate selection failed");
		device->setCurrentIndex(1);
		if (layers->value() != 999)
			return finish(main, false, "GPU preset did not update explicit layers");
		device->setCurrentIndex(0);
		model->setText(oldPath);
		fprintf(stderr, "Local model setup: native discovery, explicit selection and device presets PASS\n");
		somaSelectView(tabs, "Connections");
		auto *catalog = main->findChild<QComboBox *>("soma-server-models");
		auto *query = main->findChild<QPushButton *>("soma-server-discover");
		auto *choose = main->findChild<QPushButton *>("soma-server-use-model");
		auto *test = main->findChild<QPushButton *>("soma-server-test-model");
		auto *testStatus = main->findChild<QLabel *>("soma-server-test-status");
		auto *port = main->findChild<QSpinBox *>("soma-generation-port");
		auto *externalId = main->findChild<QLineEdit *>("soma-generation-model");
		auto *key = main->findChild<QLineEdit *>("soma-generation-key");
		auto *managed = main->findChild<QCheckBox *>("soma-use-managed");
		auto *share = main->findChild<QCheckBox *>("soma-share-inference");
		if (!catalog || !query || !choose || !test || !testStatus || !port || !externalId || !key || !managed ||
		    !share)
			return finish(main, false, "external catalog controls unavailable");
		QTcpServer listServer;
		if (!listServer.listen(QHostAddress::LocalHost))
			return finish(main, false, "catalog fixture unavailable");
		int requests = 0, generations = 0;
		bool validTest = false;
		QPointer<QTcpSocket> pending;
		QObject::connect(&listServer, &QTcpServer::newConnection, &listServer, [&] {
			auto *socket = listServer.nextPendingConnection();
			QObject::connect(socket, &QTcpSocket::readyRead, socket, [&, socket] {
				const auto bytes = socket->property("request").toByteArray() + socket->readAll();
				socket->setProperty("request", bytes);
				const auto headerEnd = bytes.indexOf("\r\n\r\n");
				if (headerEnd < 0)
					return;
				const bool authorized =
					bytes.left(headerEnd).contains("Authorization: Bearer fixture-key");
				QByteArray body, status = "200 OK";
				if (bytes.startsWith("POST /v1/chat/completions ")) {
					const auto payload = QJsonDocument::fromJson(bytes.mid(headerEnd + 4));
					if (!payload.isObject())
						return;
					++generations;
					const auto object = payload.object();
					const auto messages = object.value("messages").toArray();
					validTest = messages.size() == 1 &&
						    messages.first().toObject().value("role") == "user" &&
						    messages.first().toObject().value("content") == "Reply with OK." &&
						    !object.contains("tools") &&
						    object.value("max_tokens").toInt() == 48 &&
						    !object.value("stream").toBool();
					if (!authorized) {
						status = "401 Unauthorized";
						body = R"({"error":"private provider text"})";
					} else if (object.value("model") == "host-model-b") {
						body = R"({"choices":[{"message":{"content":"OK"}}]})";
					} else if (object.value("model") == "no-text") {
						body = R"({"choices":[{"message":{"content":""}}]})";
					} else {
						pending = socket;
						return;
					}
				} else {
					++requests;
					body = bytes.startsWith("GET /v1/models ") && authorized
						       ? R"({"data":[{"id":"host-model-a"},{"id":"host-model-b"}]})"
						       : "{}";
				}
				socket->write("HTTP/1.1 " + status + "\r\nConnection: close\r\nContent-Length: " +
					      QByteArray::number(body.size()) + "\r\n\r\n" + body);
				socket->disconnectFromHost();
			});
		});
		const auto oldManaged = managed->isChecked();
		managed->setChecked(false);
		port->setValue(listServer.serverPort());
		key->setText("fixture-key");
		externalId->setText("original");
		query->click();
		if (!waitFor([&] { return catalog->count() == 2; }, 5000) || requests != 1 ||
		    externalId->text() != "original" || share->isChecked())
			return finish(main, false, "external discovery failed or changed sharing/model implicitly");
		catalog->setCurrentIndex(1);
		choose->click();
		if (externalId->text() != "host-model-b")
			return finish(main, false, "explicit external model choice failed");
		if (generations || !test->isEnabled() || !test->isVisible())
			return finish(main, false, "model discovery generated implicitly or explicit test unavailable");
		test->click();
		if (!waitFor([&] { return testStatus->text().contains("returned a text reply"); }, 5000) ||
		    generations != 1 || !validTest || share->isChecked() || somaCurrentView(tabs) != "Connections")
			return finish(main, false, "model test did not verify a plain reply in Connections");
		externalId->setText("no-text");
		if (!testStatus->text().isEmpty())
			return finish(main, false, "model edit retained stale test result");
		test->click();
		if (!waitFor([&] { return testStatus->text().contains("No text response"); }, 5000))
			return finish(main, false, "empty model response treated as success");
		key->setText("wrong");
		test->click();
		if (!waitFor([&] { return testStatus->text().contains("401"); }, 5000) ||
		    testStatus->text().contains("private provider text"))
			return finish(main, false, "model test did not report sanitized authentication error");
		key->setText("fixture-key");
		externalId->setText("wait");
		test->click();
		if (!waitFor([&] { return pending && generations == 4; }, 5000))
			return finish(main, false, "pending model test not observed");
		externalId->setText("host-model-b");
		if (!waitFor([&] { return pending && pending->state() == QAbstractSocket::UnconnectedState; }, 5000) ||
		    !testStatus->text().isEmpty() || !test->isEnabled())
			return finish(main, false, "editing model did not cancel and clear the test");
		fprintf(stderr,
			"Connections model test: explicit text reply, empty response, auth error and cancellation PASS\n");
		key->clear();
		if (catalog->count() || choose->isEnabled())
			return finish(main, false, "stale external catalog retained");
		externalId->clear();
		port->setValue(8080);
		managed->setChecked(oldManaged);
		fprintf(stderr,
			"External server setup: authenticated GET, explicit model selection, stale catalog invalidation PASS\n");
		somaSelectView(tabs, previous);
	}
	auto *scene = obs_scene_create("Soma fixture second scene");
	if (!scene)
		return finish(main, false, "scene creation failed");
	// Keep the test scene alive until OBS has adopted its source.
	auto retained = std::shared_ptr<obs_scene_t>(scene, obs_scene_release);
	const auto before = program();
	auto *source = obs_source_create("color_source_v3", "Soma fixture color", nullptr, nullptr);
	if (!source)
		return finish(main, false, "fixture source unavailable");
	auto *item = obs_scene_add(scene, source);
	obs_source_release(source);
	if (!item || !obs_sceneitem_visible(item))
		return finish(main, false, "fixture scene item unavailable");
	obs_sceneitem_addref(item);
	auto retainedItem = std::shared_ptr<obs_sceneitem_t>(item, obs_sceneitem_release);
	if (qEnvironmentVariableIsEmpty("SOMA_REAL_RUNTIME")) {
		QTemporaryDir boundsDir;
		bool boundsRefused = boundsDir.isValid();
		if (boundsRefused) {
			const auto boundsPath = boundsDir.filePath("oversized.png");
			calldata_t bounds{};
			calldata_init(&bounds);
			calldata_set_string(&bounds, "scene_name", "Soma fixture second scene");
			calldata_set_string(&bounds, "path", qPrintable(boundsPath));
			calldata_set_int(&bounds, "width", 100000);
			calldata_set_int(&bounds, "height", 100000);
			const bool called =
				proc_handler_call(obs_get_proc_handler(), "soma_framebuffer_render_scene", &bounds);
			boundsRefused = called && calldata_int(&bounds, "success") == 0 && !QFile::exists(boundsPath);
			calldata_free(&bounds);
		}
		fprintf(stderr, "Framebuffer render bounds: oversized dimensions refused=%d\n", boundsRefused);
		if (!boundsRefused)
			return finish(main, false, "oversized framebuffer render not refused");
		if (!externalAssistantControls(main, scene))
			return finish(main, false, "external Assistant controls failed");
		if (!copilotControls(main, scene))
			return finish(main, false, "native copilot conversation failed");
		if (qEnvironmentVariableIntValue("SOMA_COPILOT_EXPIRY") == 1)
			return finish(main, true, "native Copilot expiry and stale apply refusal");
		// The following independent workflow fixture counts its own receipts.
		receipts->clear();
	}

	if (!qEnvironmentVariableIsEmpty("SOMA_REAL_RUNTIME")) {
		auto *proj = main->findChild<QLineEdit *>("soma-model-projector");
		auto *layers = main->findChild<QSpinBox *>("soma-model-gpu-layers");
		auto *noThinking = main->findChild<QCheckBox *>("soma-model-no-thinking");
		if (!proj || !layers || !noThinking)
			return finish(main, false, "real model controls unavailable");
		exe->setText(qEnvironmentVariable("SOMA_REAL_RUNTIME"));
		model->setText(qEnvironmentVariable("SOMA_REAL_MODEL"));
		proj->setText(qEnvironmentVariable("SOMA_REAL_PROJECTOR"));
		layers->setValue(0);
		noThinking->setChecked(true);
		start->click();
		if (!waitFor([&] { return propose->isEnabled(); }, 60000))
			return finish(main, false, "actual model not ready: " + modelStatus->text());
		obs_frontend_set_current_scene(obs_scene_get_source(scene));
		const bool overlay = !qEnvironmentVariableIsEmpty("SOMA_REAL_OVERLAY");
		const bool mcp = !qEnvironmentVariableIsEmpty("SOMA_REAL_MCP");
		bool ok = waitFor([&] { return program() == "Soma fixture second scene"; }, 4000) &&
			  (mcp                                                   ? mcpControls(main, true)
			   : overlay                                             ? overlayControls(main, true)
			   : !qEnvironmentVariableIsEmpty("SOMA_REAL_TRANSFORM") ? transformControls(main, item, true)
										 : realEvidence(main, item));
		stop->click();
		return finish(main, ok,
			      mcp       ? "actual Gemma MCP argument drafting and reviewed echo"
			      : overlay ? "actual Gemma Overlay Kit draft, reviewed source installation and update"
			      : !qEnvironmentVariableIsEmpty("SOMA_REAL_TRANSFORM")
				      ? "actual local Gemma 4 reviewed native transform"
				      : "actual OBS source capture to local Gemma 4 joint and chronological reasoning");
	}

	exe->setText(qEnvironmentVariable("SOMA_FIXTURE_EXECUTABLE"));
	model->setText(qEnvironmentVariable("SOMA_FIXTURE_MODEL"));
	auto *projector = main->findChild<QLineEdit *>("soma-model-projector");
	if (!projector)
		return finish(main, false, "projector control unavailable");
	QFile projectorFile(qEnvironmentVariable("SOMA_FIXTURE_MODEL") + ".projector");
	if (!projectorFile.open(QIODevice::WriteOnly) || projectorFile.write("GGUF", 4) != 4)
		return finish(main, false, "projector fixture failed");
	projectorFile.close();
	projector->setText(projectorFile.fileName());
	start->click();
	auto *timer = new QTimer(main);
	auto deadline = std::make_shared<QElapsedTimer>();
	deadline->start();
	QObject::connect(timer, &QTimer::timeout, main, [=] {
		(void)retained;
		(void)retainedItem;
		if (!propose->isEnabled() && deadline->elapsed() < 10000)
			return;
		timer->stop();
		if (!propose->isEnabled())
			return finish(main, false,
				      "model fixture not ready: " + (modelStatus ? modelStatus->text() : QString{}));
		obs_frontend_source_list list{};
		obs_frontend_get_scenes(&list);
		const bool two = list.sources.num == 2 &&
				 QString::fromUtf8(obs_source_get_name(list.sources.array[1])) ==
					 "Soma fixture second scene";
		obs_frontend_source_list_free(&list);
		if (!two)
			return finish(main, false, "second scene not in frontend catalog");
		multi->setChecked(true);
		auto *native = main->findChild<QCheckBox *>("soma-action-native-tools");
		if (!native)
			return finish(main, false, "native action control unavailable");
		native->setChecked(true);
		question->setText("Switch to Soma fixture second scene and hide Soma fixture color");
		propose->click();
		auto *poll = new QTimer(main);
		deadline->restart();
		QObject::connect(poll, &QTimer::timeout, main, [=] {
			if (!apply->isEnabled() && deadline->elapsed() < 10000)
				return;
			poll->stop();
			if (!apply->isEnabled() || program() != before ||
			    !preview->toPlainText().contains("Soma fixture second scene") ||
			    !preview->toPlainText().contains("Hide Soma fixture color") ||
			    !obs_sceneitem_visible(retainedItem.get()))
				return finish(main, false, "proposal or review failed: " + status->text());
			auto *workflowName = main->findChild<QLineEdit *>("soma-workflow-name");
			auto *workflowSave = main->findChild<QPushButton *>("soma-workflow-save");
			auto *workflowPrepare = main->findChild<QPushButton *>("soma-workflow-prepare");
			auto *workflowList = main->findChild<QComboBox *>("soma-workflow-list");
			if (!workflowName || !workflowSave || !workflowPrepare || !workflowList)
				return finish(main, false, "workflow library controls unavailable");
			workflowName->setText("Fixture production cue");
			workflowSave->click();
			if (workflowList->count() != 1 || program() != before ||
			    !obs_sceneitem_visible(retainedItem.get()))
				return finish(main, false, "saving mutated state or failed");

			apply->click();
			auto *readback = new QTimer(main);
			deadline->restart();
			QObject::connect(readback, &QTimer::timeout, main, [=] {
				if (program() != "Soma fixture second scene" && deadline->elapsed() < 4000)
					return;
				readback->stop();
				if (program() != "Soma fixture second scene" || !apply->isEnabled() ||
				    !obs_sceneitem_visible(retainedItem.get()))
					return finish(main, false,
						      "first step did not preserve second step: " + status->text());
				workflowName->setText("Fixture entry hide");
				workflowSave->click();
				if (workflowList->count() != 2 || !obs_sceneitem_visible(retainedItem.get()))
					return finish(main, false, "entry recipe save failed");

				apply->click();
				const bool ok = !obs_sceneitem_visible(retainedItem.get()) && !apply->isEnabled() &&
						receipts->toPlainText().count("verified") == 2;
				if (!ok)
					return finish(main, false, "workflow readback failed: " + status->text());
				// Both saved steps already satisfied: no pending action.
				workflowPrepare->click();
				if (apply->isEnabled() || !status->text().contains("already satisfied"))
					return finish(main, false, "satisfied workflow failed");
				// Stop the actual managed child, restore the input, then replay
				// the saved two-step cue without inference or new proposals.
				stop->click();
				if (!waitFor(
					    [&] {
						    return !propose->isEnabled() && start->isEnabled() &&
							   !stop->isEnabled();
					    },
					    4000))
					return finish(main, false, "model stop failed");
				obs_sceneitem_set_visible(retainedItem.get(), true);
				workflowPrepare->click();
				if (!apply->isEnabled() || !status->text().contains("1 already satisfied") ||
				    !obs_sceneitem_visible(retainedItem.get()))
					return finish(main, false, "saved offline prepare failed: " + status->text());
				apply->click();
				if (obs_sceneitem_visible(retainedItem.get()) || status->text() != "verified" ||
				    apply->isEnabled())
					return finish(main, false, "saved offline replay failed");
				fprintf(stderr,
					"Saved workflow replay: scene already satisfied, native visibility verified with managed model stopped\n");
				// Build a new two-step cue entirely from native controls with no model.
				auto *builder = main->findChild<QToolButton *>("soma-manual-workflow-toggle");
				auto *operation = main->findChild<QComboBox *>("soma-manual-workflow-op");
				auto *target = main->findChild<QComboBox *>("soma-manual-workflow-target");
				auto *add = main->findChild<QPushButton *>("soma-manual-workflow-add");
				auto *steps = main->findChild<QListWidget *>("soma-manual-workflow-steps");
				auto *manualName = main->findChild<QLineEdit *>("soma-manual-workflow-name");
				auto *manualSave = main->findChild<QPushButton *>("soma-manual-workflow-save");
				auto *up = main->findChild<QPushButton *>("soma-manual-workflow-up");
				auto *state = main->findChild<QComboBox *>("soma-manual-workflow-state");
				if (!builder || !operation || !target || !add || !steps || !manualName || !manualSave ||
				    !up || !state)
					return finish(main, false, "manual workflow controls unavailable");
				main->findChild<QToolButton *>("soma-workflow-toggle")->setChecked(true);
				builder->setChecked(true);
				operation->setCurrentIndex(operation->findData("set_current_program_scene"));
				target->setCurrentIndex(target->findText("Soma fixture second scene"));
				add->click();
				operation->setCurrentIndex(operation->findData("set_scene_item_enabled"));
				for (int i = 1; i < target->count(); ++i)
					if (target->itemText(i).contains(
						    "Soma fixture second scene / Soma fixture color"))
						target->setCurrentIndex(i);
				state->setCurrentIndex(state->findText("Show"));
				add->click();
				if (steps->count() != 2 || obs_sceneitem_visible(retainedItem.get()) ||
				    propose->isEnabled())
					return finish(main, false, "manual draft changed state or missing steps");
				up->click();
				if (!steps->item(0)->text().startsWith("Show"))
					return finish(main, false, "manual step reorder failed");
				manualName->setText("Manual show cue");
				manualSave->click();
				if (steps->count() != 0 || workflowList->count() != 3 ||
				    obs_sceneitem_visible(retainedItem.get()))
					return finish(main, false, "manual save failed or applied");
				workflowPrepare->click();
				if (!apply->isEnabled() || !status->text().contains("1 already satisfied") ||
				    obs_sceneitem_visible(retainedItem.get()))
					return finish(main, false, "manual saved review failed");
				apply->click();
				if (!obs_sceneitem_visible(retainedItem.get()) || apply->isEnabled() ||
				    status->text() != "verified" || propose->isEnabled())
					return finish(main, false, "manual offline replay failed");
				fprintf(stderr,
					"Manual workflow: model-free native composition, reorder, satisfied guard, save and reviewed visibility readback PASS\n");
				auto *anchorToggle = main->findChild<QCheckBox *>("soma-manual-workflow-set-anchor");
				auto *anchorChoice = main->findChild<QComboBox *>("soma-manual-workflow-anchor");
				auto *removeStep = main->findChild<QPushButton *>("soma-manual-workflow-remove");
				if (!anchorToggle || !anchorChoice || !removeStep || anchorChoice->count() != 9)
					return finish(main, false, "manual anchor controls missing");
				operation->setCurrentIndex(operation->findData("set_scene_item_transform"));
				for (int i = 1; i < target->count(); ++i)
					if (target->itemText(i).contains(
						    "Soma fixture second scene / Soma fixture color"))
						target->setCurrentIndex(i);
				obs_transform_info unchanged{};
				obs_sceneitem_get_info2(retainedItem.get(), &unchanged);
				anchorToggle->setChecked(true);
				anchorChoice->setCurrentIndex(anchorChoice->findData(10));
				add->click();
				if (steps->count() != 1 || !steps->item(0)->text().contains("Bottom right"))
					return finish(main, false, "manual anchor draft failed");
				obs_transform_info still{};
				obs_sceneitem_get_info2(retainedItem.get(), &still);
				if (still.alignment != unchanged.alignment || still.pos.x != unchanged.pos.x ||
				    still.pos.y != unchanged.pos.y)
					return finish(main, false, "manual anchor draft mutated placement");
				removeStep->click();
				anchorToggle->setChecked(false);
				fprintf(stderr,
					"Manual anchor: nine native choices, named bottom-right recipe draft, no mutation PASS\n");

				auto *trigger = main->findChild<QComboBox *>("soma-automation-scene");
				auto *refreshTrigger = main->findChild<QPushButton *>("soma-automation-refresh");
				auto *arm = main->findChild<QPushButton *>("soma-automation-arm");
				auto *disarm = main->findChild<QPushButton *>("soma-automation-disarm");
				auto *autoStatus = main->findChild<QLabel *>("soma-automation-status");
				if (!trigger || !refreshTrigger || !arm || !disarm || !autoStatus)
					return finish(main, false, "automation controls missing");
				int cue = -1;
				for (int i = 0; i < workflowList->count(); ++i)
					if (workflowList->itemText(i).startsWith("Fixture entry hide"))
						cue = i;
				if (cue < 0)
					return finish(main, false, "entry cue missing");
				workflowList->setCurrentIndex(cue);
				refreshTrigger->click();
				trigger->setCurrentIndex(trigger->findText("Soma fixture second scene"));
				if (!arm->isEnabled())
					return finish(main, false, "arm unavailable");
				obs_sceneitem_set_visible(retainedItem.get(), true);
				// Cancel once, then explicitly authorize the same exact recipe.
				auto confirmArm = [&](QMessageBox::StandardButton button) {
					QTimer::singleShot(100, main, [button] {
						if (auto *box = qobject_cast<QMessageBox *>(
							    QApplication::activeModalWidget()))
							if (auto *b = box->button(button))
								b->click();
					});
					arm->click();
				};
				confirmArm(QMessageBox::Cancel);
				if (disarm->isEnabled() || !obs_sceneitem_visible(retainedItem.get()))
					return finish(main, false, "cancel armed or applied");
				confirmArm(QMessageBox::Yes);
				if (!disarm->isEnabled() || !obs_sceneitem_visible(retainedItem.get()))
					return finish(main, false,
						      "arm failed or immediate mutation: " + autoStatus->text());
				auto other = std::shared_ptr<obs_source_t>(
					obs_get_source_by_name(before.toUtf8().constData()), obs_source_release);
				if (!other)
					return finish(main, false, "original scene missing");
				auto enter = [&](obs_source_t *scene, QString name) {
					obs_frontend_set_current_scene(scene);
					return waitFor([&] { return program() == name; }, 4000);
				};
				if (!enter(other.get(), before) ||
				    !waitFor([&] { return autoStatus->text().contains("Waiting for entry."); }, 4000) ||
				    !obs_sceneitem_visible(retainedItem.get()) ||
				    !enter(obs_scene_get_source(retained.get()), "Soma fixture second scene") ||
				    !waitFor(
					    [&] {
						    return !obs_sceneitem_visible(retainedItem.get()) &&
							   autoStatus->text().contains("1 verified");
					    },
					    4000))
					return finish(main, false,
						      "automatic entry readback failed: " + autoStatus->text());
				if (propose->isEnabled() || stop->isEnabled())
					return finish(main, false, "automation started model");
				fprintf(stderr,
					"Scene-entry automation: native visibility verified with model stopped\n");
				// A second entry inside the cooldown is skipped.
				obs_sceneitem_set_visible(retainedItem.get(), true);
				if (!enter(other.get(), before) ||
				    !waitFor([&] { return autoStatus->text().contains("Waiting for entry."); }, 4000) ||
				    !enter(obs_scene_get_source(retained.get()), "Soma fixture second scene") ||
				    !waitFor([&] { return autoStatus->text().contains("cooldown"); }, 2000) ||
				    !obs_sceneitem_visible(retainedItem.get()))
					return finish(main, false, "cooldown failed");
				disarm->click();
				if (disarm->isEnabled() || !enter(other.get(), before) ||
				    !enter(obs_scene_get_source(retained.get()), "Soma fixture second scene"))
					return finish(main, false, "disarm failed");
				QEventLoop settle;
				QTimer::singleShot(200, &settle, &QEventLoop::quit);
				settle.exec();
				if (!obs_sceneitem_visible(retainedItem.get()) ||
				    !autoStatus->text().contains("Not armed"))
					return finish(main, false, "disarmed entry mutated state");
				obs_sceneitem_set_visible(retainedItem.get(), false);

				start->click();
				if (!waitFor([&] { return propose->isEnabled(); }, 6000))
					return finish(main, false, "fixture restart failed");

				if (!mcpControls(main))
					return finish(main, false, "MCP dock controls failed");
				if (!overlayControls(main))
					return finish(main, false, "Overlay Kit controls failed");
				if (!contextualActionControls(main))
					return finish(main, false, "contextual assistant controls failed");
				if (!transformControls(main, retainedItem.get(), false))
					return finish(main, false, "native transform controls failed");
				if (!inspectionControls(main, retainedItem.get()))
					return finish(main, false, "inspection controls failed");
				if (!evidenceControls(main, retainedItem.get()))
					return finish(main, false, "native evidence controls failed");
				creativeTest(main, stop);
			});
			readback->start(100);
		});
		poll->start(100);
	});
	timer->start(100);
}
void event(enum obs_frontend_event e, void *)
{
	if (e == OBS_FRONTEND_EVENT_FINISHED_LOADING) {
		auto *main = static_cast<QMainWindow *>(obs_frontend_get_main_window());
		if (main)
			QTimer::singleShot(1000, main, [main] { run(main); });
	} else if (e == OBS_FRONTEND_EVENT_EXIT)
		obs_frontend_remove_event_callback(event, nullptr);
}
} // namespace
bool obs_module_load(void)
{
	if (qEnvironmentVariableIsEmpty("SOMA_HOST_RECEIPT"))
		return false;
	obs_frontend_add_event_callback(event, nullptr);
	return true;
}
