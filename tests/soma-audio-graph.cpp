#include "soma/audio-graph.hpp"
#include <QCoreApplication>
#include <QFile>
#include <array>
#include <cstdio>
#include <util/platform.h>
static const char *name(void *)
{
	return "Graph fixture";
}
static void *dummy(obs_data_t *, obs_source_t *s)
{
	return s;
}
static void destroy(void *) {}
static unsigned validated = 0, applied = 0;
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
			QString raw = QString::fromUtf8(calldata_string(d, "graph"));
			bool ok = !raw.contains("reject");
			if (calldata_bool(d, "validate_only"))
				++validated;
			else if (ok) {
				++applied;
				auto *s = obs_source_get_settings(f);
				obs_data_set_string(s, "graph_json", raw.toUtf8().constData());
				obs_source_update(f, s);
				obs_data_release(s);
			}
			calldata_set_bool(d, "ok", ok);
			calldata_set_string(d, "status", ok ? "Accepted" : "Rejected by provider");
		},
		s);
	return s;
}
static double peak = 0;
static obs_audio_data *probe(void *, obs_audio_data *a)
{
	if (a && a->data[0])
		for (unsigned i = 0; i < a->frames; ++i)
			peak = std::max(peak, double(std::abs(reinterpret_cast<float *>(a->data[0])[i])));
	return a;
}
int main(int argc, char **argv)
{
	QCoreApplication app(argc, argv);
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
		if (obs_open_module(&m, argv[1], argv[2]) != MODULE_SUCCESS || !obs_init_module(m))
			return 3;
	}
	QByteArray raw =
		R"({"schema":1,"effects":[{"id":"ladspa:/bad","name":"Bad","format":"ladspa","compatible":true,"graph_supported":true,"parameters":[]}],"graph_utilities":[{"id":"gain","name":"Gain","parameters":[{"key":"gain_db","type":"number","min":-24,"max":24}]}]})";
	if (real) {
		QFile file(argv[3]);
		if (!file.open(QIODevice::ReadOnly))
			return 4;
		raw = file.readAll();
	}
	auto catalog = soma::graph_catalog(raw);
	auto gain = catalog.value("gain");
	if (gain.id != "gain" || catalog.contains("ladspa:/bad") ||
	    !soma::graph_catalog(QByteArray(512 * 1024 + 1, 'x')).isEmpty())
		return 5;
	const QString graph =
		R"({"schema":1,"nodes":[{"effect":"gain","params":{"gain_db":-6},"inputs":[{"source":-1,"weight":1}]}],"output":0})";
	if (!soma::graph_draft_error(graph, catalog).isEmpty() ||
	    soma::graph_draft_error(QString(graph).replace("-6", "99"), catalog).isEmpty() ||
	    soma::graph_draft_error(QString(graph).replace("gain\"", "ladspa:/bad\""), catalog).isEmpty() ||
	    soma::graph_draft_error(QString(graph).replace("\"schema\":1", "\"schema\":1,\"routes\":[]"), catalog)
		    .isEmpty() ||
	    !soma::graph_prompt("soften input", {{"gain", gain}}).contains("gain_db"))
		return 6;
	obs_source_info input{};
	input.id = "soma.graph.input";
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
	obs_source_info monitor{};
	monitor.id = "soma.graph.probe";
	monitor.type = OBS_SOURCE_TYPE_FILTER;
	monitor.output_flags = OBS_SOURCE_AUDIO;
	monitor.get_name = name;
	monitor.create = dummy;
	monitor.destroy = destroy;
	monitor.filter_audio = probe;
	obs_register_source(&monitor);
	auto *a = obs_source_create(input.id, "Public input", nullptr, nullptr);
	auto *b = obs_source_create(input.id, "Other input", nullptr, nullptr);
	auto *f = obs_source_create_private(filter.id, "Graph", nullptr);
	auto *watch = obs_source_create_private(monitor.id, "Probe", nullptr);
	obs_source_filter_add(a, watch);
	obs_source_filter_add(a, f);
	obs_source_filter_set_order(a, f, OBS_ORDER_MOVE_TOP);
	soma::FilterTarget target{soma::source_uuid(a), soma::source_name(a), soma::source_uuid(f),
				  soma::source_name(f), true};
	auto baseline = soma::graph_settings(f);
	auto prior = soma::graph_current(f);
	auto v = soma::graph_transaction(target, graph, catalog, baseline, true);
	if (!v.ok || soma::graph_current(f) != prior || soma::graph_settings(f) != baseline) {
		std::printf("VALIDATION_FAIL %s\n", qPrintable(v.status));
		return 7;
	}
	unsigned samples = 0;
	auto start = os_gettime_ns();
	auto measure = [&]() {
		peak = 0;
		std::array<float, 480> l{}, r{};
		l.fill(.4f);
		r.fill(.4f);
		for (int i = 0; i < 80; ++i) {
			l.fill(.4f);
			r.fill(.4f);
			obs_source_audio aout{};
			aout.data[0] = (uint8_t *)l.data();
			aout.data[1] = (uint8_t *)r.data();
			aout.frames = 480;
			aout.speakers = SPEAKERS_STEREO;
			aout.format = AUDIO_FORMAT_FLOAT_PLANAR;
			aout.samples_per_sec = 48000;
			aout.timestamp = start + uint64_t(samples) * 1000000000ULL / 48000;
			obs_source_output_audio(a, &aout);
			samples += 480;
		}
		return peak;
	};
	auto before = real ? measure() : 0.;
	auto *settings = obs_source_get_settings(f);
	obs_data_set_int(settings, "soma_test_revision", 1);
	obs_source_update(f, settings);
	obs_data_release(settings);
	auto stale = soma::graph_transaction(target, graph, catalog, baseline, false);
	if (stale.ok || soma::graph_current(f) != prior)
		return 8;
	baseline = soma::graph_settings(f);
	auto wrong = target;
	wrong.owner = soma::source_uuid(b);
	wrong.ownerName = soma::source_name(b);
	if (soma::graph_transaction(wrong, graph, catalog, baseline, false).ok)
		return 9;
	obs_source_set_enabled(f, false);
	if (soma::graph_transaction(target, graph, catalog, baseline, false).ok)
		return 10;
	obs_source_set_enabled(f, true);
	baseline = soma::graph_settings(f);
	auto rejected = real ? QString(graph).replace("\"schema\":1", "\"schema\":1,\"schema\":1")
			     : QString(graph).replace("\"schema\":1", "\"schema\":1").append(" ");
	if (real && soma::graph_transaction(target, rejected, catalog, baseline, true).ok)
		return 11;
	auto accepted = soma::graph_transaction(target, graph, catalog, baseline, false);
	if (!accepted.ok || soma::graph_current(f) != graph) {
		std::printf("APPLY_FAIL %s\n", qPrintable(accepted.status));
		return 12;
	}
	auto after = real ? measure() : 0.;
	bool audio = !real || (before > .39 && after > .18 && after < .23);
	obs_source_filter_remove(a, f);
	if (soma::graph_transaction(target, graph, catalog, soma::graph_settings(f), false).ok)
		return 13;
	bool calls = real || (validated == 1 && applied == 1);
	std::printf(
		"GRAPH_AUTHOR provider=%s catalog=%lld validate_no_write=1 stale_guard=1 disabled_guard=1 owner_guard=1 removed_guard=1 applied_readback=1 before=%.4f after=%.4f audio=%d fixture_calls=%d\n",
		real ? "HyperDSP" : "fixture", (long long)catalog.size(), before, after, audio, calls);
	obs_source_filter_remove(a, watch);
	obs_source_release(watch);
	obs_source_release(f);
	obs_source_release(a);
	obs_source_release(b);
	obs_shutdown();
	return audio && calls ? 0 : 14;
}
