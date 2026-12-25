#include <obs-module.h>
#include <obs-frontend-api.h>
#include <QApplication>
#include <QMainWindow>
#include <QTabWidget>
#include <QComboBox>
#include <QPushButton>
#include <QListWidget>
#include <QLineEdit>
#include <QLabel>
#include <QFileInfo>
#include <QFileDialog>
#include <QDialogButtonBox>
#include <QElapsedTimer>
#include <QTimer>
#include <QTest>
#include <QTcpServer>
#include <QTcpSocket>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <QPlainTextEdit>
#include <QToolButton>
#include <QSpinBox>
#include <QAction>
#include <QDockWidget>
#include "../tests/workspace-navigation.hpp"
#include <functional>
OBS_DECLARE_MODULE()
static bool until(const std::function<bool()> &f, int ms = 8000)
{
	QElapsedTimer t;
	t.start();
	while (t.elapsed() < ms) {
		if (f())
			return true;
		QTest::qWait(50);
	}
	return f();
}
static bool chatMontage(QMainWindow *main, QTabWidget *tabs, QListWidget *list)
{
	auto *copilot = main->findChild<QWidget *>("soma-copilot");
	auto *attach = main->findChild<QAction *>("soma-copilot-highlights");
	auto *provider = main->findChild<QComboBox *>("soma-copilot-provider");
	auto *port = main->findChild<QSpinBox *>("soma-generation-port");
	auto *model = main->findChild<QLineEdit *>("soma-generation-model");
	auto *key = main->findChild<QLineEdit *>("soma-generation-key");
	auto *composer = main->findChild<QPlainTextEdit *>("soma-copilot-composer");
	auto *send = main->findChild<QPushButton *>("soma-copilot-send");
	if (!copilot || !attach || !provider || !port || !model || !key || !composer || !send)
		return false;
	QTcpServer server;
	if (!server.listen(QHostAddress::LocalHost))
		return false;
	int requests = 0;
	bool wire = true;
	const auto first = QFileInfo(list->item(0)->toolTip()), second = QFileInfo(list->item(1)->toolTip());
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
			const auto o = doc.object();
			const auto data = QJsonDocument::fromJson(o.value("messages")
									  .toArray()
									  .last()
									  .toObject()
									  .value("content")
									  .toString()
									  .toUtf8())
						  .object();
			const auto rows = data.value("saved_highlights").toArray();
			wire = wire && o.value("model") == "montage-fixture" && !o.contains("tools") &&
			       o.value("response_format").toObject().value("type") == "json_object" &&
			       data.value("question") == "Make a montage with the opening last" && rows.size() == 2 &&
			       rows[0].toObject().value("filename") == first.fileName() &&
			       rows[0].toObject().value("note") == "Opening moment" &&
			       rows[1].toObject().value("filename") == second.fileName() &&
			       !bytes.contains(first.absolutePath().toUtf8());
			const QByteArray response =
				R"({"choices":[{"finish_reason":"stop","message":{"role":"assistant","content":"{\"text\":\"Based on your notes, finish with the opening moment.\",\"clips\":[\"H2\",\"H1\"]}"}}]})";
			socket->write(
				"HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nConnection: close\r\nContent-Length: " +
				QByteArray::number(response.size()) + "\r\n\r\n" + response);
			socket->disconnectFromHost();
		});
	});
	somaSelectView(tabs, "Soma Stagehand");
	for (auto *w = tabs->parentWidget(); w; w = w->parentWidget())
		if (auto *dock = qobject_cast<QDockWidget *>(w)) {
			dock->setFloating(true);
			dock->resize(350, 550);
			dock->show();
			break;
		}
	const auto oldPort = port->value();
	const auto oldModel = model->text(), oldKey = key->text();
	port->setValue(server.serverPort());
	model->setText("montage-fixture");
	key->clear();
	provider->setCurrentIndex(1);
	attach->trigger();
	composer->setPlainText("Make a montage with the opening last");
	bool ok = until([&] { return send->isEnabled(); }, 2000) && requests == 0;
	const auto target = first.absolutePath() + "/chat-montage.mkv";
	if (ok) {
		send->click();
		ok = until(
			     [&] {
				     auto *b = copilot->findChild<QPushButton *>("soma-copilot-save-montage");
				     return b && b->isVisible() && b->isEnabled();
			     },
			     4000) &&
		     wire && requests == 1 && !QFileInfo::exists(target);
	}
	if (ok) {
		bool order = false;
		for (auto *label : copilot->findChildren<QLabel *>())
			if (label->text().startsWith("H2 · " + second.fileName() + "\nH1 · " + first.fileName()))
				order = true;
		ok = order;
	}
	if (ok) {
		QApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
		QTimer choose;
		choose.setInterval(50);
		int attempts = 0;
		QObject::connect(&choose, &QTimer::timeout, main, [&] {
			++attempts;
			for (auto *w : QApplication::topLevelWidgets()) {
				auto *dialog = qobject_cast<QFileDialog *>(w);
				if (!dialog || !dialog->isVisible() ||
				    dialog->windowTitle() != "Save highlight montage")
					continue;
				if (attempts > 100) {
					dialog->reject();
					return;
				}
				auto *edit = dialog->findChild<QLineEdit *>("fileNameEdit");
				auto *buttons = dialog->findChild<QDialogButtonBox *>();
				if (!edit || !buttons)
					continue;
				if (edit->text() != target) {
					edit->setText(target);
					return;
				}
				if (auto *button = buttons->button(QDialogButtonBox::Save);
				    button && button->isEnabled())
					button->click();
				return;
			}
		});
		choose.start();
		copilot->findChild<QPushButton *>("soma-copilot-save-montage")->click();
		choose.stop();
		ok = until(
			[&] {
				for (auto *label : copilot->findChildren<QLabel *>())
					if (label->text().startsWith("Montage saved:") && QFileInfo(target).size() > 0)
						return true;
				return false;
			},
			10000);
	}
	provider->setCurrentIndex(0);
	port->setValue(oldPort);
	model->setText(oldModel);
	key->setText(oldKey);
	blog(LOG_INFO, "HIGHLIGHT_CHAT requests=%d wire=%d actual_export=%d PASS=%d", requests, wire,
	     QFileInfo(target).size() > 0, ok);
	return ok;
}
static void run()
{
	blog(LOG_INFO, "HIGHLIGHT_PROBE entered");
	auto *main = static_cast<QMainWindow *>(obs_frontend_get_main_window());
	auto *dock = main->findChild<QWidget *>("soma-dock-content");
	auto *tabs = dock ? dock->findChild<QTabWidget *>("soma-workspaces") : nullptr;
	bool ready = false, inactive = false, started = false, saved = false, external = false, note = false,
	     montage = false, chat = false;
	if (tabs) {
		for (int i = 0; i < tabs->count(); ++i) {
			auto *selector = tabs->widget(i)->findChild<QComboBox *>("soma-workspace-view");
			if (selector && selector->findText("Highlights") >= 0) {
				tabs->setCurrentIndex(i);
				selector->setCurrentIndex(selector->findText("Highlights"));
				break;
			}
		}
		auto *save = dock->findChild<QPushButton *>("soma-highlight-save");
		auto *list = dock->findChild<QListWidget *>("soma-highlight-list");
		auto *edit = dock->findChild<QLineEdit *>("soma-highlight-note");
		auto *annotate = dock->findChild<QPushButton *>("soma-highlight-annotate");
		ready = save && list && edit && annotate;
		if (ready) {
			inactive = !save->isEnabled() && !obs_frontend_replay_buffer_active();
			if (qEnvironmentVariableIntValue("SOMA_HIGHLIGHT_REOPEN") == 1) {
				bool restored = list->count() == 2 &&
						list->item(0)->text().contains("Opening moment") &&
						QFileInfo(list->item(0)->toolTip()).size() > 0 &&
						QFileInfo(list->item(1)->toolTip()).size() > 0;
				blog(LOG_INFO, "HIGHLIGHTS_REOPEN restored=%d inactive=%d PASS=%d", restored, inactive,
				     restored && inactive);
				main->close();
				return;
			}
			auto *scene = obs_frontend_get_current_scene();
			auto *settings = obs_data_create();
			obs_data_set_int(settings, "color", 0xff5489c4u);
			obs_data_set_int(settings, "width", 320);
			obs_data_set_int(settings, "height", 240);
			auto *source = obs_source_create("color_source_v3", "Highlight fixture", settings, nullptr);
			obs_data_release(settings);
			if (scene && source)
				obs_scene_add(obs_scene_from_source(scene), source);
			if (source)
				obs_source_release(source);
			if (scene)
				obs_source_release(scene);
			QTest::qWait(400);
			blog(LOG_INFO, "HIGHLIGHT_PROBE start request");
			obs_frontend_replay_buffer_start();
			blog(LOG_INFO, "HIGHLIGHT_PROBE start returned");
			started = until([&] { return obs_frontend_replay_buffer_active() && save->isEnabled(); });
			if (started) {
				QTest::qWait(2400);
				save->click();
				saved = until([&] { return list->count() == 1; }) &&
					QFileInfo(list->item(0)->toolTip()).size() > 0;
				if (saved) {
					edit->setText("Opening moment");
					annotate->click();
					note = list->item(0)->text().contains("Opening moment");
					QTest::qWait(1300);
					obs_frontend_replay_buffer_save();
					external = until([&] { return list->count() == 2; }) &&
						   QFileInfo(list->item(1)->toolTip()).size() > 0;
					for (int i = 0; i < list->count(); ++i)
						blog(LOG_INFO, "HIGHLIGHT_FILE %s",
						     qPrintable(list->item(i)->toolTip()));
				}
				obs_frontend_replay_buffer_stop();
				until([] { return !obs_frontend_replay_buffer_active(); });
				if (external) {
					auto *assemble = dock->findChild<QPushButton *>("soma-highlight-assemble");
					auto *status = dock->findChild<QLabel *>("soma-highlight-montage-status");
					if (assemble && status && !assemble->isEnabled()) {
						list->item(0)->setCheckState(Qt::Checked);
						list->item(1)->setCheckState(Qt::Checked);
						const auto target = QFileInfo(list->item(0)->toolTip()).absolutePath() +
								    "/montage.mkv";
						QApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
						QTimer choose;
						choose.setInterval(50);
						int attempts = 0;
						QObject::connect(&choose, &QTimer::timeout, main, [&] {
							++attempts;
							for (auto *w : QApplication::topLevelWidgets()) {
								auto *dialog = qobject_cast<QFileDialog *>(w);
								if (!dialog || !dialog->isVisible() ||
								    dialog->windowTitle() != "Save highlight montage")
									continue;
								if (attempts > 100) {
									blog(LOG_WARNING,
									     "HIGHLIGHT_PROBE save dialog timed out");
									dialog->reject();
									return;
								}
								auto *filename =
									dialog->findChild<QLineEdit *>("fileNameEdit");
								auto *buttons = dialog->findChild<QDialogButtonBox *>();
								if (!filename || !buttons)
									continue;
								if (filename->text() != target) {
									filename->setText(target);
									return;
								}
								if (auto *button =
									    buttons->button(QDialogButtonBox::Save);
								    button && button->isEnabled()) {
									blog(LOG_INFO,
									     "HIGHLIGHT_PROBE accepting montage destination");
									button->click();
								}
								return;
							}
						});
						if (assemble->isEnabled()) {
							choose.start();
							assemble->click();
							choose.stop();
							montage = until([&] {
									  return QFileInfo(target).size() > 0 &&
										 status->text().startsWith(
											 "Montage saved:");
								  }) &&
								  list->count() == 2;
						}
					}
					if (montage)
						chat = chatMontage(main, tabs, list);
				}
			}
		}
	}
	blog(LOG_INFO, "HIGHLIGHTS ready=%d inactive=%d started=%d saved=%d external=%d note=%d montage=%d PASS=%d",
	     ready, inactive, started, saved, external, note, montage,
	     ready && inactive && started && saved && external && note && montage && chat);
	main->close();
}
static void event(obs_frontend_event e, void *)
{
	if (e == OBS_FRONTEND_EVENT_FINISHED_LOADING) {
		blog(LOG_INFO, "HIGHLIGHT_PROBE frontend ready");
		QTimer::singleShot(2000, qApp, run);
	}
}
bool obs_module_load()
{
	obs_frontend_add_event_callback(event, nullptr);
	return true;
}
void obs_module_unload()
{
	obs_frontend_remove_event_callback(event, nullptr);
}
