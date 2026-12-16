#include "features/audio-graph-widget.hpp"
#include "external-draft-fixture.hpp"
#include <QApplication>
#include <QTemporaryDir>
#include <QTemporaryFile>
#include <QElapsedTimer>
#include <QEventLoop>
#include <cstdio>

static const char *name(void *)
{
	return "Graph composer fixture";
}
static void *dummy(obs_data_t *, obs_source_t *s)
{
	return s;
}
static void destroy(void *) {}
static void defaults(obs_data_t *s)
{
	obs_data_set_default_string(s, "graph_json", R"({"schema":1,"nodes":[],"output":-1})");
}
static void *provider(obs_data_t *, obs_source_t *s)
{
	proc_handler_add(
		obs_source_get_proc_handler(s),
		"void hyperdsp_graph_apply_v1(in string graph,in bool validate_only,out bool ok,out string status)",
		[](void *p, calldata_t *d) {
			auto *f = static_cast<obs_source_t *>(p);
			if (!calldata_bool(d, "validate_only")) {
				auto *settings = obs_source_get_settings(f);
				obs_data_set_string(settings, "graph_json", calldata_string(d, "graph"));
				obs_source_update(f, settings);
				obs_data_release(settings);
			}
			calldata_set_bool(d, "ok", true);
			calldata_set_string(d, "status", "Fixture accepted");
		},
		s);
	return s;
}
static bool waitFor(std::function<bool()> pred, int ms = 6000)
{
	QElapsedTimer t;
	t.start();
	while (!pred() && t.elapsed() < ms) {
		QEventLoop loop;
		QTimer::singleShot(20, &loop, &QEventLoop::quit);
		loop.exec();
	}
	return pred();
}
int main(int argc, char **argv)
{
	QApplication app(argc, argv);
	const bool real = argc == 4;
	if (!obs_startup("en-US", nullptr, nullptr))
		return 1;
	obs_audio_info ai{};
	ai.samples_per_sec = 48000;
	ai.speakers = SPEAKERS_STEREO;
	if (!obs_reset_audio(&ai))
		return 2;
	if (real) {
		obs_module_t *m = nullptr;
		if (obs_open_module(&m, argv[2], argv[3]) != MODULE_SUCCESS || !obs_init_module(m))
			return 3;
	}
	obs_source_info input{};
	input.id = "soma.graph.widget.input";
	input.type = OBS_SOURCE_TYPE_INPUT;
	input.output_flags = OBS_SOURCE_AUDIO;
	input.get_name = name;
	input.create = dummy;
	input.destroy = destroy;
	obs_register_source(&input);
	obs_source_info filter{};
	filter.id = "hyperdsp_graph_filter";
	filter.type = OBS_SOURCE_TYPE_FILTER;
	filter.output_flags = OBS_SOURCE_AUDIO;
	filter.get_name = name;
	filter.create = provider;
	filter.destroy = destroy;
	filter.get_defaults = defaults;
	if (!real)
		obs_register_source(&filter);
	auto *source = obs_source_create(input.id, "Public audio", nullptr, nullptr);
	auto *graph = obs_source_create_private(filter.id, "Graph", nullptr);
	obs_source_filter_add(source, graph);
	auto runtime = std::make_shared<soma::Synapse>(soma::Synapse::Read{});
	QString collection = "Fixture collection";
	QTemporaryDir files;
	QFile file(files.filePath("catalog.json"));
	if (!file.open(QIODevice::WriteOnly))
		return 6;
	file.write(
		R"({"schema":1,"effects":[],"graph_utilities":[{"id":"gain","name":"Gain","parameters":[{"key":"gain_db","type":"number","min":-24,"max":24}]}]})");
	file.close();
	{
		SomaAudioGraphWidget widget(
			runtime,
			[&] {
				auto snap = soma::action_snapshot(soma::audio_targets(), {}, {});
				snap.collection = collection;
				return snap;
			},
			nullptr, [&](QWidget *) { return file.fileName(); });
		widget.resize(360, 680);
		widget.show();
		app.processEvents();
		auto *targets = widget.findChild<QComboBox *>("soma-graph-target");
		auto *load = widget.findChild<QPushButton *>("soma-graph-load");
		auto *effects = widget.findChild<QListWidget *>("soma-graph-effects");
		auto *request = widget.findChild<QLineEdit *>("soma-graph-request");
		auto *compose = widget.findChild<QPushButton *>("soma-graph-compose");
		auto *draft = widget.findChild<QPlainTextEdit *>("soma-graph-draft");
		auto *validate = widget.findChild<QPushButton *>("soma-graph-validate");
		auto *apply = widget.findChild<QPushButton *>("soma-graph-apply");
		auto *status = widget.findChild<QLabel *>("soma-graph-status");
		if (!targets || targets->count() != 1 || !load || !effects || !request || !compose || !draft ||
		    !validate || !apply || !status)
			return 4;
		targets->setCurrentIndex(0);
		load->click();
		auto original = soma::graph_current(graph);
		if (draft->toPlainText() != original || apply->isEnabled())
			return 5;
		if (real) {
			widget.findChild<QPushButton *>("soma-graph-catalog")->click();
			if (!waitFor([&] { return effects->count() > 1; })) {
				std::printf("CATALOG_FAIL %s\n", qPrintable(status->text()));
				return 6;
			}
		} else {
			widget.findChild<QPushButton *>("soma-graph-import")->click();
			if (effects->count() != 1)
				return 6;
		}
		for (int i = 0; i < effects->count(); ++i)
			if (effects->item(i)->data(Qt::UserRole) == "gain")
				effects->item(i)->setSelected(true);
		{
			ExternalComposerFixture fixture;
			if (!fixture.server.listen(QHostAddress::LocalHost))
				return 30;
			auto *provider = widget.findChild<QComboBox *>("soma-graph-provider");
			if (!provider || provider->currentIndex() != 0)
				return 31;
			widget.setExternalTarget([&]() -> std::optional<soma::ExternalGenerationTarget> {
				return soma::ExternalGenerationTarget{fixture.server.serverPort(),
								      "composer-fixture",
								      {},
								      fixture.revision};
			});
			provider->setCurrentIndex(1);
			fixture.expectedPrompt = "External graph fixture";
			fixture.response =
				R"({"schema":1,"nodes":[{"effect":"gain","params":{"gain_db":-3},"inputs":[{"source":-1,"weight":1}]}],"output":0})";
			request->setText(fixture.expectedPrompt);
			const auto before = soma::graph_current(graph);
			if (!waitFor([&] { return compose->isEnabled(); }) || runtime->managed().running())
				return 32;
			compose->click();
			if (!waitFor([&] { return status->text().startsWith("Draft generated"); }) ||
			    fixture.requests != 1 || !fixture.wire || soma::graph_current(graph) != before ||
			    apply->isEnabled())
				return 33;
			const auto generated = draft->toPlainText();
			fixture.response = "{}";
			compose->click();
			++fixture.revision;
			if (!waitFor([&] { return compose->isEnabled(); }) || fixture.requests != 2 ||
			    draft->toPlainText() != generated || soma::graph_current(graph) != before)
				return 34;
			provider->setCurrentIndex(0);
			widget.setExternalTarget({});
			load->click();
			std::printf("EXTERNAL_GRAPH draft_only=1 stale_reply_rejected=1 wire=1 managed_stopped=1\n");
		}
		QTemporaryFile weights;
		if (!weights.open() || weights.write("GGUF", 4) != 4 || !weights.flush())
			return 7;
		auto executable = QFileInfo(QString::fromLocal8Bit(argv[1])).absoluteFilePath();
		if (!runtime->startManaged({executable, weights.fileName(), 0, 2048, 2, true}) ||
		    !waitFor([&] { return runtime->managed().ready(); }))
			return 8;
		request->setText("Soften by 6 dB graph fixture");
		if (!waitFor([&] { return compose->isEnabled(); }))
			return 9;
		compose->click();
		if (!waitFor([&] { return draft->toPlainText().contains("gain_db"); }) || apply->isEnabled() ||
		    soma::graph_current(graph) != original) {
			std::printf("DRAFT_FAIL %s\n", qPrintable(status->text()));
			return 10;
		}
		const auto generated = draft->toPlainText();
		validate->click();
		if (!apply->isEnabled() || soma::graph_current(graph) != original)
			return 11;
		draft->appendPlainText(" ");
		if (apply->isEnabled())
			return 12;
		draft->setPlainText(generated);
		validate->click();
		if (!apply->isEnabled())
			return 13;
		apply->click();
		if (soma::graph_current(graph) != generated || apply->isEnabled())
			return 14;
		request->setText("Invalid graph fixture");
		if (!waitFor([&] { return compose->isEnabled(); }))
			return 15;
		compose->click();
		if (!waitFor([&] { return status->text().contains("Model draft rejected"); }) ||
		    draft->toPlainText() != generated || soma::graph_current(graph) != generated)
			return 16;
		validate->click();
		if (!apply->isEnabled())
			return 17;
		collection = "Changed collection";
		widget.refreshCatalog();
		if (apply->isEnabled() || soma::graph_current(graph) != generated)
			return 18;
		runtime->stopManaged();
		waitFor([&] { return !runtime->managed().running(); });
		std::printf(
			"GRAPH_WIDGET provider=%s catalog=%d managed_fixture=1 draft_only=1 validation_no_write=1 edit_invalidates=1 explicit_apply=1 invalid_output_rejected=1 collection_guard=1\n",
			real ? "HyperDSP" : "fixture", effects->count());
	}
	runtime.reset();
	obs_source_filter_remove(source, graph);
	obs_source_release(graph);
	obs_source_release(source);
	obs_shutdown();
	return 0;
}
