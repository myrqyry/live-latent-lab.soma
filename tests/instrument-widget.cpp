#include "features/instrument-widget.hpp"
#include "external-draft-fixture.hpp"
#include <QApplication>
#include <QTemporaryFile>
#include <QElapsedTimer>
#include <QEventLoop>
#include <cstdio>
static const char *name(void *)
{
	return "Instrument fixture";
}
static void *dummy(obs_data_t *, obs_source_t *s)
{
	return s;
}
static void destroy(void *) {}
static void defaults(obs_data_t *s)
{
	obs_data_set_default_int(s, "mv_x", 160);
	obs_data_set_default_int(s, "frequency_high", 0);
	obs_data_set_default_bool(s, "layer_compressed", false);
}
static void *provider(obs_data_t *, obs_source_t *s)
{
	proc_handler_add(
		obs_source_get_proc_handler(s),
		"void framerot_instrument_schema_v1(out bool available, out string json)",
		[](void *p, calldata_t *d) {
			auto *settings = obs_source_get_settings(static_cast<obs_source_t *>(p));
			auto *schema = obs_data_create_from_json(
				R"({"version":1,"fields":[{"key":"mv_x","type":"integer","min":-500,"max":500,"label":"Motion X"},{"key":"frequency_high","type":"integer","min":-100,"max":200,"label":"High spectral change"},{"key":"layer_compressed","type":"boolean","label":"Packet editing"}]})");
			auto *current = obs_data_create();
			obs_data_set_int(current, "mv_x", obs_data_get_int(settings, "mv_x"));
			obs_data_set_int(current, "frequency_high", obs_data_get_int(settings, "frequency_high"));
			obs_data_set_bool(current, "layer_compressed", obs_data_get_bool(settings, "layer_compressed"));
			obs_data_set_obj(schema, "current", current);
			obs_data_release(current);
			calldata_set_string(d, "json", obs_data_get_json(schema));
			calldata_set_bool(d, "available", true);
			obs_data_release(schema);
			obs_data_release(settings);
		},
		s);
	proc_handler_add(
		obs_source_get_proc_handler(s),
		"void framerot_instrument_apply_v1(in ptr patch,in string expected,in bool validate_only,out bool ok,out string status)",
		[](void *p, calldata_t *d) {
			auto *f = static_cast<obs_source_t *>(p);
			auto *settings = obs_source_get_settings(f);
			bool ok = !strcmp(obs_data_get_json(settings), calldata_string(d, "expected"));
			if (ok && !calldata_bool(d, "validate_only"))
				obs_source_update(f, static_cast<obs_data_t *>(calldata_ptr(d, "patch")));
			obs_data_release(settings);
			calldata_set_bool(d, "ok", ok);
			calldata_set_string(d, "status", ok ? "Accepted" : "Stale");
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
	bool real = argc == 4;
	if (!obs_startup("en-US", nullptr, nullptr))
		return 1;
	if (real) {
		obs_module_t *m = nullptr;
		if (obs_open_module(&m, argv[2], argv[3]) != MODULE_SUCCESS || !obs_init_module(m))
			return 2;
	}
	obs_source_info input{};
	input.id = "soma.instrument.input";
	input.type = OBS_SOURCE_TYPE_INPUT;
	input.output_flags = OBS_SOURCE_VIDEO;
	input.get_name = name;
	input.create = dummy;
	input.destroy = destroy;
	obs_register_source(&input);
	obs_source_info filter{};
	filter.id = "framerot_filter";
	filter.type = OBS_SOURCE_TYPE_FILTER;
	filter.output_flags = OBS_SOURCE_VIDEO;
	filter.get_name = name;
	filter.create = provider;
	filter.destroy = destroy;
	filter.get_defaults = defaults;
	if (!real)
		obs_register_source(&filter);
	auto *source = obs_source_create(input.id, "Public video", nullptr, nullptr);
	auto *settings = obs_data_create();
	obs_data_set_int(settings, "mode", 9);
	obs_data_set_int(settings, "wet_mix", 43);
	obs_data_set_string(settings, "audio_source", "keep-route");
	auto *f = obs_source_create_private(filter.id, "Instrument", settings);
	obs_data_release(settings);
	if (!source || !f)
		return 3;
	obs_source_filter_add(source, f);
	auto runtime = std::make_shared<soma::Synapse>(soma::Synapse::Read{});
	QString collection = "Fixture collection";
	{
		SomaInstrumentWidget widget(runtime, [&] {
			auto snap = soma::action_snapshot({}, {}, {});
			snap.collection = collection;
			return snap;
		});
		widget.resize(360, 680);
		widget.show();
		app.processEvents();
		auto *target = widget.findChild<QComboBox *>("soma-instrument-target");
		auto *load = widget.findChild<QPushButton *>("soma-instrument-load");
		auto *request = widget.findChild<QLineEdit *>("soma-instrument-request");
		auto *compose = widget.findChild<QPushButton *>("soma-instrument-compose");
		auto *draft = widget.findChild<QPlainTextEdit *>("soma-instrument-draft");
		auto *validate = widget.findChild<QPushButton *>("soma-instrument-validate");
		auto *apply = widget.findChild<QPushButton *>("soma-instrument-apply");
		auto *status = widget.findChild<QLabel *>("soma-instrument-status");
		if (!target || target->count() != 1 || !load || !request || !compose || !draft || !validate || !apply ||
		    !status)
			return 4;
		target->setCurrentIndex(0);
		load->click();
		auto initial = soma::graph_settings(f);
		if (apply->isEnabled() || draft->toPlainText() != "{}")
			return 5;
		{
			ExternalComposerFixture fixture;
			if (!fixture.server.listen(QHostAddress::LocalHost))
				return 30;
			auto *provider = widget.findChild<QComboBox *>("soma-instrument-provider");
			if (!provider || provider->currentIndex() != 0)
				return 31;
			widget.setExternalTarget([&]() -> std::optional<soma::ExternalGenerationTarget> {
				return soma::ExternalGenerationTarget{fixture.server.serverPort(),
								      "composer-fixture",
								      {},
								      fixture.revision};
			});
			provider->setCurrentIndex(1);
			fixture.expectedPrompt = "External instrument fixture";
			fixture.response = R"({"mv_x":-70})";
			request->setText(fixture.expectedPrompt);
			const auto before = soma::graph_settings(f);
			if (!waitFor([&] { return compose->isEnabled(); }) || runtime->managed().running())
				return 32;
			compose->click();
			if (!waitFor([&] { return status->text().startsWith("Draft generated"); }) ||
			    fixture.requests != 1 || !fixture.wire || soma::graph_settings(f) != before ||
			    apply->isEnabled())
				return 33;
			const auto generated = draft->toPlainText();
			fixture.response = "{}";
			compose->click();
			++fixture.revision;
			if (!waitFor([&] { return compose->isEnabled(); }) || fixture.requests != 2 ||
			    draft->toPlainText() != generated || soma::graph_settings(f) != before)
				return 34;
			provider->setCurrentIndex(0);
			widget.setExternalTarget({});
			load->click();
			std::printf(
				"EXTERNAL_INSTRUMENT draft_only=1 stale_reply_rejected=1 wire=1 managed_stopped=1\n");
		}
		QTemporaryFile weights;
		if (!weights.open() || weights.write("GGUF", 4) != 4 || !weights.flush())
			return 6;
		if (!runtime->startManaged({QFileInfo(QString::fromLocal8Bit(argv[1])).absoluteFilePath(),
					    weights.fileName(), 0, 4096, 2, true}) ||
		    !waitFor([&] { return runtime->managed().ready(); }))
			return 7;
		request->setText("Backward spectral drift fixture");
		if (!waitFor([&] { return compose->isEnabled(); }))
			return 8;
		compose->click();
		if (!waitFor([&] { return draft->toPlainText().contains("mv_x"); }) || apply->isEnabled() ||
		    soma::graph_settings(f) != initial) {
			std::printf("DRAFT_FAIL %s\n", qPrintable(status->text()));
			return 9;
		}
		auto generated = draft->toPlainText();
		validate->click();
		if (!apply->isEnabled() || soma::graph_settings(f) != initial)
			return 10;
		draft->appendPlainText(" ");
		if (apply->isEnabled())
			return 11;
		draft->setPlainText(generated);
		validate->click();
		if (!apply->isEnabled())
			return 12;
		apply->click();
		auto actual = soma::instrument_schema(f);
		if (actual.current.value("mv_x") != -140 || actual.current.value("frequency_high") != 150 ||
		    actual.current.value("layer_compressed") != true || apply->isEnabled()) {
			std::printf("APPLY_FAIL %s\n", qPrintable(status->text()));
			return 13;
		}
		auto *saved = obs_source_get_settings(f);
		bool preserved = obs_data_get_int(saved, "wet_mix") == 43 &&
				 !strcmp(obs_data_get_string(saved, "audio_source"), "keep-route");
		obs_data_release(saved);
		if (!preserved)
			return 14;
		auto applied = soma::graph_settings(f);
		request->setText("Invalid instrument fixture");
		if (!waitFor([&] { return compose->isEnabled(); }))
			return 15;
		compose->click();
		if (!waitFor([&] { return status->text().contains("Model patch rejected"); }) ||
		    draft->toPlainText() != generated || soma::graph_settings(f) != applied)
			return 16;
		validate->click();
		if (!apply->isEnabled())
			return 17;
		collection = "New collection";
		widget.refreshCatalog();
		if (apply->isEnabled())
			return 18;
		runtime->stopManaged();
		waitFor([&] { return !runtime->managed().running(); });
		std::printf(
			"INSTRUMENT_WIDGET provider=%s fields=%lld draft_only=1 validate_only=1 explicit_apply=1 edit_guard=1 invalid_output=1 preserved=1 collection_guard=1\n",
			real ? "Framerot" : "fixture", (long long)actual.fields.size());
	}
	runtime.reset();
	obs_source_filter_remove(source, f);
	obs_source_release(f);
	obs_source_release(source);
	obs_shutdown();
	return 0;
}
