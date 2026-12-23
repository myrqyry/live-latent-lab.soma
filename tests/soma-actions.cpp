#include "soma/obs-actions.hpp"
#include "soma/saved-workflows.hpp"
#include "soma/scene-automation.hpp"
#include <QTemporaryDir>
#include "soma/native-action-tools.hpp"
#include "soma/domain-skills.hpp"
#include "soma/managed-model.hpp"
#include "soma/llama-client.hpp"
#include <QEventLoop>
#include <QCoreApplication>
#include <cstdio>
#include "test-diagnostics.hpp"
static const char *name(void *)
{
	return "Action fixture";
}
static void *create(obs_data_t *, obs_source_t *s)
{
	return s;
}
static void destroy(void *) {}
static obs_properties_t *controls(void *)
{
	auto *p = obs_properties_create();
	auto *group = obs_properties_create();
	obs_properties_add_float_slider(group, "gain", "Gain", 0, 2, .1);
	obs_properties_add_group(p, "controls", "Controls", OBS_GROUP_NORMAL, group);
	obs_properties_add_bool(p, "bypass", "Bypass");
	obs_properties_add_color_alpha(p, "tint", "Tint");
	auto *mode = obs_properties_add_list(p, "mode", "Mode", OBS_COMBO_TYPE_LIST, OBS_COMBO_FORMAT_STRING);
	obs_property_list_add_string(mode, "Smooth", "smooth");
	obs_property_list_add_string(mode, "Sharp", "sharp");
	obs_property_list_add_string(mode, "Disabled", "disabled");
	obs_property_list_item_disable(mode, 2, true);
	auto *path = obs_properties_add_list(p, "file_choice", "File", OBS_COMBO_TYPE_LIST, OBS_COMBO_FORMAT_STRING);
	obs_property_list_add_string(path, "File", "/tmp/private.txt");
	auto *editable =
		obs_properties_add_list(p, "editable", "Editable", OBS_COMBO_TYPE_EDITABLE, OBS_COMBO_FORMAT_STRING);
	obs_property_list_add_string(editable, "Choice", "choice");

	auto *hidden = obs_properties_add_int(p, "hidden", "Hidden", 0, 10, 1);
	obs_property_set_visible(hidden, false);
	obs_properties_add_text(p, "secret", "Secret", OBS_TEXT_PASSWORD);
	return p;
}
static void defaults(obs_data_t *d)
{
	obs_data_set_default_double(d, "gain", 1.0);
	obs_data_set_default_bool(d, "bypass", false);
	obs_data_set_default_int(d, "tint", 0xff403020);
	obs_data_set_default_string(d, "mode", "smooth");
	obs_data_set_default_string(d, "file_choice", "/tmp/private.txt");
	obs_data_set_default_string(d, "editable", "choice");
}

int main(int argc, char **argv)
{
	QCoreApplication app(argc, argv);
	if (!obs_startup("en-US", nullptr, nullptr))
		SOMA_TEST_FAIL(1);
	obs_audio_info audio{};
	audio.samples_per_sec = 48000;
	audio.speakers = SPEAKERS_STEREO;
	if (!obs_reset_audio(&audio))
		SOMA_TEST_FAIL(2);
	obs_source_info info{};
	info.id = "soma.action.fixture";
	info.type = OBS_SOURCE_TYPE_INPUT;
	info.output_flags = OBS_SOURCE_AUDIO;
	info.get_name = name;
	info.create = create;
	info.destroy = destroy;
	info.get_properties = controls;
	info.get_defaults = defaults;
	obs_register_source(&info);
	auto registeredFixture = info;
	registeredFixture.id = "soma.filter.fixture";
	registeredFixture.type = OBS_SOURCE_TYPE_FILTER;
	obs_register_source(&registeredFixture);
	auto videoFilter = registeredFixture;
	videoFilter.id = "soma.video.fixture";
	videoFilter.output_flags = OBS_SOURCE_VIDEO;
	obs_register_source(&videoFilter);

	auto *source = obs_source_create(info.id, "Fixture microphone", nullptr, nullptr);
	auto *priv = obs_source_create_private(info.id, "Private microphone", nullptr);
	if (!source || !priv)
		SOMA_TEST_FAIL(3);
	auto inventory = soma::audio_targets();
	if (inventory.size() != 1 || inventory.first().name != "Fixture microphone")
		SOMA_TEST_FAIL(4);
	soma::ActionReview review;
	auto catalog = soma::action_snapshot(inventory, {}, {});
	auto schema = soma::action_tools(catalog);
	{
		auto snap = catalog;
		snap.collection = "settings-fixture";
		const auto props = soma::read_plugin_properties(snap, "a1");
		const auto rows = props.value("properties").toArray();
		if (rows.size() != 4 || rows.first().toObject().value("key") != "gain" ||
		    rows.first().toObject().value("current") != 1.0 || QJsonDocument(props).toJson().contains("secret"))
			return 122;
		auto plan = QString(
			R"({"op":"set_plugin_property","target":"a1","value":{"key":"gain","before":1.0,"after":1.5}})");
		soma::ActionReview editor;
		if (editor.prepare(plan, snap) || !editor.prepare(plan, snap, false, true) ||
		    !editor.recipe().isEmpty())
			return 123;
		const auto disclosure = editor.description();
		if (editor.apply(snap) != "verified")
			return 124;
		if (!disclosure.contains("settings readback") || !disclosure.contains("not verified"))
			return 134;
		{
			auto typedPlan = QString(
				R"({"op":"set_plugin_property","target":"a1","value":{"key":"gain","before":1.5,"after":1.0}})");
			soma::ActionReview typed;
			if (!typed.prepare(typedPlan, snap, false, true))
				return 135;
			const auto receipt = typed.applyReceipt(snap);
			if (receipt.outcome != soma::ActionOutcome::Verified ||
			    receipt.evidence != soma::EvidenceKind::SettingsReadback || !receipt.verified() ||
			    receipt.name() != "verified" ||
			    receipt.toJson().value("evidence").toString() != "settings-readback")
				return 136;
			if (soma::action_outcome_from("submitted; readback not verified") !=
				    soma::ActionOutcome::Unverified ||
			    soma::action_outcome_from("stale") != soma::ActionOutcome::Stale ||
			    soma::action_outcome_from("no proposal") != soma::ActionOutcome::None ||
			    soma::action_outcome_from("already satisfied") != soma::ActionOutcome::AlreadySatisfied ||
			    soma::action_outcome_from("unknown failure") != soma::ActionOutcome::Failed ||
			    soma::receipt_for_legacy("submitted; readback not verified").verified() ||
			    soma::receipt_for_legacy("submitted; readback not verified").outcome !=
				    soma::ActionOutcome::Unverified)
				return 138;
			auto restorePlan = QString(
				R"({"op":"set_plugin_property","target":"a1","value":{"key":"gain","before":1.0,"after":1.5}})");
			soma::ActionReview restore;
			if (!restore.prepare(restorePlan, snap, false, true) || restore.apply(snap) != "verified")
				return 137;
		}
		auto *settings = obs_source_get_settings(source);
		const bool changed = obs_data_get_double(settings, "gain") == 1.5 &&
				     !obs_data_get_bool(settings, "bypass");
		obs_data_release(settings);
		if (!changed || editor.prepare(plan, snap, false, true))
			return 125;
		const auto invalid = QString(
			R"({"op":"set_plugin_property","target":"a1","value":{"key":"gain","before":1.5,"after":3}})");
		if (editor.prepare(invalid, snap, false, true))
			return 126;
		const auto color = QString(
			R"({"op":"set_plugin_property","target":"a1","value":{"key":"tint","before":"#203040FF","after":"#12345680"}})");
		if (!editor.prepare(color, snap, false, true) || editor.apply(snap) != "verified")
			return 127;
		settings = obs_source_get_settings(source);
		const bool tinted = obs_data_get_int(settings, "tint") == 0x80563412;
		obs_data_release(settings);
		if (!tinted)
			return 128;
		if (soma::property_color_string(0xff403020, true) != "#203040FF" ||
		    soma::property_color_string(0xff403020, false) != "#203040" ||
		    soma::property_native_color("#203040FF", 0) != 0xff403020 ||
		    soma::property_native_color("#12345680", 0) != 0x80563412 ||
		    soma::property_native_color("#123456", 0xaa000000) != 0xaa563412)
			return 250;
		if (editor.prepare(
			    QString(R"({"op":"set_plugin_property","target":"a1","value":{"key":"tint","before":"#12345680","after":"#XYZ"}})"),
			    snap, false, true))
			return 129;
		for (const auto &bad : {"disabled", "invented", "/tmp/private.txt"}) {
			const auto edit = QJsonObject{
				{"op", "set_plugin_property"},
				{"target", "a1"},
				{"value", QJsonObject{{"key", "mode"}, {"before", "smooth"}, {"after", bad}}}};
			if (editor.prepare(QString::fromUtf8(QJsonDocument(edit).toJson(QJsonDocument::Compact)), snap,
					   false, true))
				return 130;
		}
		const auto mode = QString(
			R"({"op":"set_plugin_property","target":"a1","value":{"key":"mode","before":"smooth","after":"sharp"}})");
		if (!editor.prepare(mode, snap, false, true) || editor.apply(snap) != "verified")
			return 131;
		settings = obs_source_get_settings(source);
		const bool selected = QString::fromUtf8(obs_data_get_string(settings, "mode")) == "sharp";
		obs_data_release(settings);
		if (!selected || editor.prepare(mode, snap, false, true))
			return 132;
	}

	if (schema.size() != 2)
		SOMA_TEST_FAIL(80);
	const auto response =
		QJsonDocument::fromJson(
			R"({"choices":[{"finish_reason":"tool_calls","message":{"role":"assistant","content":"","tool_calls":[{"type":"function","id":"call1","function":{"name":"set_input_mute","arguments":"{\"target\":\"a1\",\"value\":true}"}}]}}]})")
			.object();
	auto parsed = soma::decode_action_calls(response, schema, false);
	if (parsed.isEmpty() || !review.prepare(parsed, catalog) || obs_source_muted(source))
		SOMA_TEST_FAIL(81);
	auto mutate = [&](QString name, QString args, QString reason = "tool_calls", int count = 1) {
		QJsonArray calls;
		for (int i = 0; i < count; ++i)
			calls.append(QJsonObject{{"type", "function"},
						 {"id", QString::number(i)},
						 {"function", QJsonObject{{"name", name}, {"arguments", args}}}});
		return QJsonObject{
			{"choices", QJsonArray{QJsonObject{
					    {"finish_reason", reason},
					    {"message", QJsonObject{{"role", "assistant"}, {"tool_calls", calls}}}}}}};
	};
	{
		auto snap = catalog;
		snap.collection = "visual-fixture";
		int saved = 0;
		snap.visual.catalog = {{"target", "v1"},
				       {"source", "Fixture image"},
				       {"region", QJsonArray{2, 3, 16, 12}},
				       {"modes", QJsonArray{"color", "pattern"}}};
		snap.visual.token = "capture-1";
		snap.visual.commit = [&](const QJsonObject &value) {
			++saved;
			return value.value("name") == "Red result" ? QString("verified") : QString("invalid");
		};
		auto tools = QJsonArray{soma::visual_watcher_tool(snap.visual.catalog)};
		const auto args = QString(
			R"({"target":"v1","value":{"name":"Red result","mode":"color","enter":95,"leave":85,"confirm":3}})");
		const auto parsed = soma::decode_action_calls(mutate("create_visual_watcher", args), tools, true);
		soma::WorkflowReview visual;
		if (parsed.isEmpty() || visual.prepare(parsed, snap, true, false) ||
		    !visual.prepare(parsed, snap, true, true) || !visual.recipe().isEmpty() || saved)
			return 230;
		auto stale = snap;
		stale.visual.token = "capture-2";
		if (visual.apply(stale) != "stale" || saved || !visual.prepare(parsed, snap, true, true))
			return 231;
		if (visual.apply(snap) != "verified" || saved != 1 || visual.pending())
			return 232;
		if (!soma::decode_action_calls(mutate("create_visual_watcher", args, "tool_calls", 2), tools, true)
			     .isEmpty())
			return 233;
		auto bad = args;
		bad.replace("color", "search");
		if (!soma::decode_action_calls(mutate("create_visual_watcher", bad), tools, true).isEmpty())
			return 234;
		bad = args;
		bad.replace("85", "99");
		if (!soma::decode_action_calls(mutate("create_visual_watcher", bad), tools, true).isEmpty())
			return 235;
		if (!soma::action_prompt("Watch this", snap, true, true, {}, {}, true).contains("Fixture image"))
			return 236;
	}
	{
		auto snap = catalog;
		snap.collection = "filter-fixture";
		auto tools = soma::registered_filter_tools(snap);
		auto call =
			mutate("add_registered_filter",
			       R"({"target":"a1","value":{"type":"soma.filter.fixture","name":"New fixture filter"}})");
		auto parsed = soma::decode_action_calls(call, tools, true);
		soma::WorkflowReview work;
		if (parsed.isEmpty() || work.prepare(parsed, snap, true) || !work.prepare(parsed, snap, true, true) ||
		    !work.recipe().isEmpty())
			return 140;
		if (obs_source_get_filter_by_name(source, "New fixture filter"))
			return 141;
		auto stale = snap;
		stale.collection = "other";
		if (work.apply(stale) != "stale" || !work.prepare(parsed, snap, true, true))
			return 142;
		if (work.apply(snap) != "verified")
			return 143;
		auto *filter = obs_source_get_filter_by_name(source, "New fixture filter");
		if (!filter || QString::fromUtf8(obs_source_get_id(filter)) != "soma.filter.fixture" ||
		    obs_filter_get_parent(filter) != source)
			return 144;
		if (work.prepare(parsed, snap, true, true))
			return 145;
		obs_source_filter_remove(source, filter);
		obs_source_release(filter);
		auto bad = mutate("add_registered_filter",
				  R"({"target":"a1","value":{"type":"soma.video.fixture","name":"Wrong kind"}})");
		if (!soma::decode_action_calls(bad, tools, true).isEmpty())
			return 146;
	}
	if (!soma::decode_action_calls(mutate("set_input_mute", R"({"target":"a1","value":true})"), schema, false)
		     .size() ||
	    !soma::decode_action_calls(mutate("set_input_volume", R"({"target":"a1","value":0.5})"), schema, false)
		     .size())
		SOMA_TEST_FAIL(82);
	for (const auto &bad : {mutate("stop_stream", R"({"target":"a1","value":true})"),
				mutate("set_input_mute", R"({"target":"a2","value":true})"),
				mutate("set_input_mute", R"({"target":"a1","value":"true"})"),
				mutate("set_input_mute", R"({"target":"a1","value":true,"extra":1})"),
				mutate("set_input_volume", R"({"target":"a1","value":2})"),
				mutate("set_input_mute", R"({"target":"a1","value":true})", "length"),
				mutate("set_input_mute", R"({"target":"a1","value":true})", "tool_calls", 2)})
		if (!soma::decode_action_calls(bad, schema, false).isEmpty())
			SOMA_TEST_FAIL(83);
	if (!soma::decode_action_calls(mutate("set_input_mute", R"({"target":"a1","value":true})", "tool_calls", 5),
				       schema, true)
		     .isEmpty())
		SOMA_TEST_FAIL(84);
	review.clear();
	{
		auto construction = soma::construction_tool_schema(2, {"color", "text", "existing"});
		auto media = soma::construction_tool_schema(2, {"browser", "streaming_media"});
		auto link = mutate(
			"add_scene_layers",
			R"({"target":"s1","value":{"layers":[{"kind":"streaming_media","name":"Video","url":"https://www.youtube.com/watch?v=aqz-KE-bpKQ","x":0,"y":0}]}})");
		if (soma::decode_action_calls(link, media, true).isEmpty() ||
		    !soma::decode_action_calls(link, construction, true).isEmpty())
			return 116;
		auto page = mutate(
			"add_scene_layers",
			R"({"target":"s1","value":{"layers":[{"kind":"browser","name":"Web","url":"https://www.youtube.com/embed/aqz-KE-bpKQ","width":1280,"height":720,"x":0,"y":0}]}})");
		if (soma::decode_action_calls(page, media, true).isEmpty())
			return 117;
		for (const auto &bad :
		     {"file:///etc/passwd", "https://127.0.0.1/admin", "https://user:password@example.com",
		      "https://youtube.com.evil.invalid/watch?v=aqz-KE-bpKQ"}) {
			auto v = QJsonObject{{"kind", "streaming_media"},
					     {"name", "Video"},
					     {"url", bad},
					     {"x", 0},
					     {"y", 0}};
			auto json = QString::fromUtf8(
				QJsonDocument(QJsonObject{{"target", "s1"},
							  {"value", QJsonObject{{"layers", QJsonArray{v}}}}})
					.toJson(QJsonDocument::Compact));
			if (!soma::decode_action_calls(mutate("add_scene_layers", json), media, true).isEmpty())
				return 118;
		}
		if (soma::youtube_video_url("https://youtu.be/aqz-KE-bpKQ") !=
			    "https://www.youtube.com/watch?v=aqz-KE-bpKQ" ||
		    soma::youtube_video_url("https://www.youtube.com/results?search_query=music") != "")
			return 119;
		const auto shader = soma::shader_tool_schema(2, {"shaderfilter", "hypershader"});
		auto effect = mutate(
			"create_shader_filter",
			R"({"target":"i1","value":{"engine":"shaderfilter","name":"Tint","code":"float4 mainImage(VertData v_in) : TARGET { return image.Sample(textureSampler, v_in.uv); }"}})");
		if (soma::decode_action_calls(effect, shader, true).isEmpty() ||
		    !soma::decode_action_calls(effect, construction, true).isEmpty())
			return 120;
		if (!soma::decode_action_calls(
			     mutate("create_shader_filter",
				    R"({"target":"i1","value":{"engine":"shaderfilter","name":"Tint","code":"#include \"/etc/passwd\""}})"),
			     shader, true)
			     .isEmpty())
			return 121;

		auto request = mutate(
			"create_scene",
			R"({"target":"collection","value":{"name":"Starting Soon","layers":[{"kind":"color","name":"Background","color":"#203040","width":1920,"height":1080,"x":0,"y":0},{"kind":"text","name":"Title","text":"Starting Soon","font_size":64,"x":100,"y":80}]}})");
		const auto proposal = soma::decode_action_calls(request, construction, true);
		if (proposal.isEmpty() || !proposal.contains("Starting Soon"))
			return 110;
		for (const auto &bad :
		     {mutate("create_scene",
			     R"({"target":"collection","value":{"name":"A","layers":[{"kind":"color","name":"B","color":"#XYZ","width":1920,"height":1080,"x":0,"y":0}]}})"),
		      mutate("create_scene",
			     R"({"target":"collection","value":{"name":"A","layers":[{"kind":"browser","name":"B","x":0,"y":0}]}})"),
		      mutate("add_scene_layers",
			     R"({"target":"s9","value":{"layers":[{"kind":"existing","name":"Fixture microphone","x":0,"y":0}]}})"),
		      mutate("create_scene", R"({"target":"collection","value":{"name":"A","layers":[]}})",
			     "tool_calls", 2)})
			if (!soma::decode_action_calls(bad, construction, true).isEmpty())
				return 111;
		auto reuse = mutate(
			"create_scene",
			R"({"target":"collection","value":{"name":"Build fixture","layers":[{"kind":"existing","name":"Fixture microphone","x":12,"y":24}]}})");
		auto snap = soma::action_snapshot(inventory, {}, {});
		snap.collection = "construction-fixture";
		const auto build = soma::decode_action_calls(reuse, construction, true);
		soma::WorkflowReview work;
		if (work.prepare(build, snap, true) || !work.prepare(build, snap, true, true) ||
		    !work.recipe().isEmpty() || obs_get_source_by_name("Build fixture"))
			return 112;
		auto stale = snap;
		stale.collection = "different";
		if (work.apply(stale) != "stale")
			return 113;
		if (!work.prepare(build, snap, true, true))
			return 114;
		auto *collision = obs_source_create(info.id, "Build fixture", nullptr, nullptr);
		if (!collision || work.apply(snap) != "stale")
			return 115;
		obs_source_release(collision);
	}
	{
		const auto snap = soma::action_snapshot(inventory, {}, {});
		const QJsonObject revision{
			{"previous_question", "Unmute Fixture microphone"},
			{"rejected_actions",
			 QJsonArray{QJsonObject{{"op", "set_input_mute"}, {"target", "a1"}, {"value", false}}}}};
		const auto baseNative = soma::action_prompt("Mute Fixture microphone", snap, false, true);
		const auto carriedNative =
			soma::action_prompt("Mute Fixture microphone", snap, false, true, {}, {}, false, revision);
		const auto baseObject = QJsonDocument::fromJson(baseNative.toUtf8()).object();
		const auto carriedObject = QJsonDocument::fromJson(carriedNative.toUtf8()).object();
		if (baseNative.isEmpty() || carriedNative.isEmpty() ||
		    baseObject.value("catalog").toObject().contains("revision_context") ||
		    carriedObject.value("catalog").toObject().value("revision_context").toObject() != revision)
			return 240;
		const auto carriedText =
			soma::action_prompt("Mute Fixture microphone", snap, false, false, {}, {}, false, revision);
		if (carriedText.isEmpty() || !carriedText.contains("\"revision_context\"") ||
		    !carriedText.contains("Unmute Fixture microphone") || !carriedText.contains("set_input_mute"))
			return 241;
		const QJsonObject huge{{"previous_question", QString(20000, 'q')}};
		if (soma::action_prompt("Mute Fixture microphone", snap, false, true, {}, {}, false, huge) !=
		    baseNative)
			return 242;
	}
	// Optional real external provider qualification. No managed process or
	// network fallback; test against an already-running local model server.
	if (argc == 4 && QString::fromUtf8(argv[1]) == "--external") {
		const auto port = QString::fromUtf8(argv[2]).toUShort();
		const auto model = QString::fromUtf8(argv[3]);
		soma::LlamaClient client;
		const auto snapshot = soma::action_snapshot(inventory, {}, {});
		QString answer, error;
		bool done = false;
		const auto prompt = soma::action_prompt("Mute Fixture microphone", snapshot, false, true);
		const bool submitted = client.chatActionTools(
			port, model, prompt, soma::action_tools(snapshot), false,
			[&](QString text, QString failure) {
				answer = text;
				error = failure;
				done = true;
			},
			{}, 1536);
		QElapsedTimer clock;
		clock.start();
		while (submitted && !done && clock.elapsed() < 95000) {
			QEventLoop loop;
			QTimer::singleShot(25, &loop, &QEventLoop::quit);
			loop.exec();
		}
		const bool ok = submitted && done && error.isEmpty() && review.prepare(answer, snapshot) &&
				review.description() == "Mute Fixture microphone" && !obs_source_muted(source) &&
				review.apply(snapshot) == "verified" && obs_source_muted(source);
		fprintf(stderr, "Actual external provider: %s / %s; verified=%d\n", qPrintable(answer),
			qPrintable(error), ok);
		obs_source_release(priv);
		obs_source_release(source);
		obs_shutdown();
		return ok ? 0 : 92;
	}
	if (argc == 3 || argc == 4) {
		const bool withSkills = argc == 4 && QString::fromUtf8(argv[3]) == "native-skills";
		const bool native = withSkills || (argc == 4 && QString::fromUtf8(argv[3]) == "native");
		soma::DomainSkills skills;
		skills.load();
		auto guidance = [&](QString q) {
			return withSkills ? soma::skill_guidance(skills.select(q)) : QString{};
		};
		soma::ManagedModel model;
		if (!model.start({QString::fromUtf8(argv[1]), QString::fromUtf8(argv[2]), 0, 2048, 4, true}))
			SOMA_TEST_FAIL(13);
		const auto wait = [](std::function<bool()> condition, int timeout) {
			QElapsedTimer elapsed;
			elapsed.start();
			while (!condition() && elapsed.elapsed() < timeout) {
				QEventLoop loop;
				QTimer::singleShot(25, &loop, &QEventLoop::quit);
				loop.exec();
			}
			return condition();
		};
		if (!wait([&] { return model.ready() || !model.running(); }, 60000) || !model.ready()) {
			fprintf(stderr, "Managed startup: %s\n", qPrintable(model.status()));
			SOMA_TEST_FAIL(14);
		}
		auto target = model.target();
		soma::LlamaClient client;
		QString answer, error;
		bool done = false;
		auto snapshot = soma::action_snapshot(inventory, {}, {});
		auto complete = [&](QString text, QString failure) {
			answer = text;
			error = failure;
			done = true;
		};
		const auto prompt = soma::action_prompt("Mute Fixture microphone", snapshot, false, native,
							guidance("Mute Fixture microphone"));
		bool admitted = native ? client.chatActionTools(target->port, target->model, prompt,
								soma::action_tools(snapshot), false, complete,
								target->key, 256)
				       : client.chat(target->port, target->model, prompt, complete, target->key, 256);
		if (!admitted || !wait([&] { return done; }, 90000))
			SOMA_TEST_FAIL(15);
		fprintf(stderr, "Actual model proposal: %s / %s\n", qPrintable(answer), qPrintable(error));
		bool accepted = error.isEmpty() && review.prepare(answer, snapshot);
		fprintf(stderr, "Valid proposal: %s; source unchanged: %s\n", accepted ? "yes" : "no",
			obs_source_muted(source) ? "no" : "yes");
		bool correct = accepted && review.description() == "Mute Fixture microphone" &&
			       !obs_source_muted(source) && review.apply(snapshot) == "verified" &&
			       obs_source_muted(source);
		if (native && correct) {
			snapshot = soma::action_snapshot(soma::audio_targets(), {}, {});
			auto ask = [&](QString q) {
				done = false;
				answer.clear();
				error.clear();
				return client.chatActionTools(
					       target->port, target->model,
					       soma::action_prompt(q, snapshot, false, true, guidance(q)),
					       soma::action_tools(snapshot), false, complete, target->key, 256) &&
				       wait([&] { return done; }, 90000);
			};
			correct = ask("Unmute Fixture microphone") && error.isEmpty() &&
				  review.prepare(answer, snapshot) && obs_source_muted(source) &&
				  review.description() == "Unmute Fixture microphone" &&
				  review.apply(snapshot) == "verified" && !obs_source_muted(source);
			fprintf(stderr, "Actual unmute: %s / %s; verified=%d\n", qPrintable(answer), qPrintable(error),
				correct);
			snapshot = soma::action_snapshot(soma::audio_targets(), {}, {});
			correct = ask("What color is the sky?") && answer.isEmpty() && !error.isEmpty() &&
				  !obs_source_muted(source) && correct;
			fprintf(stderr, "Unrelated question: %s / %s; verified=%d\n", qPrintable(answer),
				qPrintable(error), correct);
		}

		model.shutdown();
		obs_source_release(priv);
		obs_source_release(source);
		obs_shutdown();
		return correct ? 0 : 16;
	}
	auto snapshot = soma::action_snapshot(inventory, {}, {});
	if (review.prepare(R"({"op":"set_input_mute","target":"a1","value":false})", snapshot))
		SOMA_TEST_FAIL(17);
	if (!review.prepare(R"({"op":"set_input_mute","target":"a1","value":true})", snapshot) ||
	    !review.reviewText().endsWith("Current: Unmuted\nProposed: Muted") || obs_source_muted(source))
		SOMA_TEST_FAIL(5);
	if (review.apply(snapshot) != "verified" || !obs_source_muted(source) ||
	    review.apply(snapshot) != "no proposal")
		SOMA_TEST_FAIL(6);
	snapshot = soma::action_snapshot(soma::audio_targets(), {}, {});
	if (review.prepare(R"({"op":"stopStream","target":"a1","value":true})", snapshot) ||
	    review.prepare(R"({"op":"set_input_mute","target":"a1","value":"false"})", snapshot) ||
	    review.prepare(R"({"op":"set_input_volume","target":"a1","value":2})", snapshot) ||
	    review.prepare(R"({"op":"set_input_mute","target":"a1","value":false,"extra":1})", snapshot))
		SOMA_TEST_FAIL(7);
	if (!review.prepare(R"({"op":"set_input_volume","target":"a1","value":0.5})", snapshot))
		SOMA_TEST_FAIL(8);
	obs_source_set_volume(source, 0.75f);
	if (review.apply(soma::action_snapshot(soma::audio_targets(), {}, {})) != "stale" ||
	    obs_source_get_volume(source) != 0.75f)
		SOMA_TEST_FAIL(9);
	snapshot = soma::action_snapshot(soma::audio_targets(), {}, {});
	if (!review.prepare(R"({"op":"set_input_volume","target":"a1","value":0.5})", snapshot) ||
	    review.apply(snapshot) != "verified" || obs_source_get_volume(source) != 0.5f)
		SOMA_TEST_FAIL(10);
	{
		auto beforeUndo = soma::action_snapshot(soma::audio_targets(), {}, {});
		soma::ActionReview action;
		if (!action.prepare(R"({"op":"set_input_mute","target":"a1","value":false})", beforeUndo))
			SOMA_TEST_FAIL(140);
		auto inverse = action.inverse();
		if (!inverse || action.apply(beforeUndo) != "verified" || obs_source_muted(source))
			SOMA_TEST_FAIL(141);
		auto afterUndo = soma::action_snapshot(soma::audio_targets(), {}, {});
		soma::ActionUndo undo;
		undo.set(std::move(inverse), afterUndo);
		if (!undo.available(afterUndo) || undo.apply(afterUndo) != "verified" || !obs_source_muted(source))
			SOMA_TEST_FAIL(142);
		auto staleBefore = soma::action_snapshot(soma::audio_targets(), {}, {});
		soma::ActionReview volume;
		if (!volume.prepare(R"({"op":"set_input_volume","target":"a1","value":0.25})", staleBefore))
			SOMA_TEST_FAIL(143);
		auto staleInverse = volume.inverse();
		if (!staleInverse || volume.apply(staleBefore) != "verified")
			SOMA_TEST_FAIL(144);
		undo.set(std::move(staleInverse), soma::action_snapshot(soma::audio_targets(), {}, {}));
		obs_source_set_volume(source, 0.75f);
		if (undo.available(soma::action_snapshot(soma::audio_targets(), {}, {})) ||
		    undo.apply(soma::action_snapshot(soma::audio_targets(), {}, {})) != "unavailable" ||
		    obs_source_get_volume(source) != 0.75f)
			SOMA_TEST_FAIL(145);
	}
	{
		const auto priorMuted = obs_source_muted(source);
		const auto priorVolume = obs_source_get_volume(source);
		obs_source_set_muted(source, false);
		obs_source_set_volume(source, 1.0f);
		auto multiSnapshot = soma::action_snapshot(soma::audio_targets(), {}, {});
		multiSnapshot.collection = "multi-undo";
		soma::WorkflowReview multi;
		if (!multi.prepare(
			    R"([{"op":"set_input_mute","target":"a1","value":true},{"op":"set_input_volume","target":"a1","value":0.25}])",
			    multiSnapshot, true) ||
		    multi.remaining() != 2 || multi.nextInverse())
			SOMA_TEST_FAIL(251);
		if (multi.apply(multiSnapshot) != "verified" || multi.remaining() != 1 || !multi.pending())
			SOMA_TEST_FAIL(252);
		if (!multi.nextInverse())
			SOMA_TEST_FAIL(253);
		if (multi.apply(soma::action_snapshot(soma::audio_targets(), {}, {})) != "verified" ||
		    multi.pending() || multi.nextInverse())
			SOMA_TEST_FAIL(254);
		obs_source_set_muted(source, priorMuted);
		obs_source_set_volume(source, priorVolume);
	}
	// Saved recipes bind identity, not ephemeral catalog positions.
	QTemporaryDir work;
	soma::SavedWorkflows library(work.filePath("workflows.json"));
	if (!library.load())
		SOMA_TEST_FAIL(110);
	auto original =
		soma::action_snapshot(soma::audio_targets(), {{"scene1", "First"}, {"scene2", "Second"}}, "scene1");
	original.collection = "Fixture collection";
	soma::WorkflowReview saved;
	if (!saved.prepare(
		    R"([{"op":"set_input_volume","target":"a1","value":0.25},{"op":"set_current_program_scene","target":"s2","value":true}])",
		    original, true))
		SOMA_TEST_FAIL(111);
	auto recipe = saved.recipe();
	if (recipe.size() != 2 || !library.save("Production cue", original.collection, recipe) ||
	    library.save("Production cue", original.collection, recipe))
		SOMA_TEST_FAIL(112);
	soma::SavedWorkflows reopened(work.filePath("workflows.json"));
	if (!reopened.load() || reopened.rows().size() != 1)
		SOMA_TEST_FAIL(113);
	auto row = reopened.rows().first();
	auto reordered = original;
	std::reverse(reordered.scenes.begin(), reordered.scenes.end());
	reordered.audio.prepend({"unrelated", "Other", false, 1});
	reordered.audio[1].volume = 0.25;
	obs_source_set_volume(source, 0.25);
	int satisfied = 0;
	if (!saved.prepareSaved(row, reordered, satisfied) || satisfied != 1 || saved.remaining() != 1 ||
	    !saved.description().contains("Second"))
		SOMA_TEST_FAIL(114);
	auto changedCollection = reordered;
	changedCollection.collection = "Different";
	if (saved.prepareSaved(row, changedCollection, satisfied))
		SOMA_TEST_FAIL(121);
	if (!saved.prepareSaved(row, reordered, satisfied))
		SOMA_TEST_FAIL(122);
	auto changedGuard = reordered;
	changedGuard.audio[1].volume = 0.5;
	if (saved.apply(changedGuard) != "stale" || saved.pending())
		SOMA_TEST_FAIL(123);
	if (!saved.prepareSaved(row, reordered, satisfied))
		SOMA_TEST_FAIL(124);
	QString programState = "scene1";
	if (saved.apply(
		    reordered,
		    [&](const QString &id) {
			    programState = id;
			    return true;
		    },
		    [&] { return programState; }) != "verified" ||
	    programState != "scene2")
		SOMA_TEST_FAIL(115);
	reordered.program = "scene2";
	if (!saved.prepareSaved(row, reordered, satisfied) || satisfied != 2 || saved.pending())
		SOMA_TEST_FAIL(116);
	reordered.audio[1].name = "Renamed";
	if (saved.prepareSaved(row, reordered, satisfied) || saved.pending())
		SOMA_TEST_FAIL(117);
	// Explicitly armed scene-entry rules use a stable trigger and a copied
	// recipe, not model output, with edge detection and a bounded cooldown.
	soma::SceneAutomation automation;
	auto cue = row;
	cue.steps = QJsonArray{recipe.first()};
	auto state = original;
	auto read = [&] {
		state.audio = soma::audio_targets();
		return state;
	};
	QStringList receipts;
	auto log = [&](QString r) {
		receipts.append(r);
	};
	if (automation.arm(row, "scene2", read(), 7) || !automation.arm(cue, "scene2", read(), 7))
		SOMA_TEST_FAIL(125);
	if (automation.observe(read(), 7, 0))
		SOMA_TEST_FAIL(126);
	state.program = "scene2";
	auto ticket = automation.observe(read(), 7, 100);
	if (!ticket || automation.observe(read(), 7, 101))
		SOMA_TEST_FAIL(127);
	// A scene left before deferred execution must not apply anything.
	state.program = "scene1";
	automation.observe(read(), 7, 102);
	obs_source_set_volume(source, 0.5f);
	if (automation.run(ticket, read, 7, 103, log) || obs_source_get_volume(source) != 0.5f)
		SOMA_TEST_FAIL(128);
	state.program = "scene2";
	ticket = automation.observe(read(), 7, 104);
	if (!ticket || !automation.run(ticket, read, 7, 104, log) || obs_source_get_volume(source) != 0.25f ||
	    receipts.isEmpty())
		SOMA_TEST_FAIL(129);
	state.program = "scene1";
	automation.observe(read(), 7, 105);
	obs_source_set_volume(source, 0.5f);
	state.program = "scene2";
	if (automation.observe(read(), 7, 106) || obs_source_get_volume(source) != 0.5f)
		SOMA_TEST_FAIL(130);
	state.program = "scene1";
	automation.observe(read(), 7, 5200);
	state.program = "scene2";
	ticket = automation.observe(read(), 7, 5201);
	if (!ticket || automation.run(ticket, read, 8, 5202, log) || automation.armed() ||
	    obs_source_get_volume(source) != 0.5f)
		SOMA_TEST_FAIL(131);
	if (!automation.arm(cue, "scene2", read(), 8) || automation.observe(read(), 8, 6000))
		SOMA_TEST_FAIL(132);
	state.program = "scene1";
	automation.observe(read(), 8, 6001);
	state.program = "scene2";
	ticket = automation.observe(read(), 8, 6002);
	automation.disarm("test");
	if (automation.run(ticket, read, 8, 6003, log) || obs_source_get_volume(source) != 0.5f)
		SOMA_TEST_FAIL(133);
	{
		auto second = cue;
		second.name = "Second cue";
		auto step = second.steps.first().toObject();
		step["value"] = 0.5;
		second.steps = QJsonArray{step};
		soma::SceneAutomationManager manager;
		auto managerState = original;
		auto managerRead = [&] {
			managerState.audio = soma::audio_targets();
			return managerState;
		};
		if (!manager.arm(cue, "scene2", managerRead(), 21) ||
		    !manager.arm(second, "scene1", managerRead(), 21) ||
		    manager.arm(cue, "scene2", managerRead(), 21) || manager.ruleCount() != 2)
			SOMA_TEST_FAIL(146);
		managerState.program = "scene2";
		auto managerTicket = manager.observe(managerRead(), 21, 100);
		if (!managerTicket || !manager.run(managerTicket, managerRead, 21, 101, log) ||
		    obs_source_get_volume(source) != 0.25f)
			SOMA_TEST_FAIL(147);
		managerState.program = "scene1";
		managerTicket = manager.observe(managerRead(), 21, 102);
		if (!managerTicket || !manager.run(managerTicket, managerRead, 21, 103, log) ||
		    obs_source_get_volume(source) != 0.5f || manager.ruleCount() != 2)
			SOMA_TEST_FAIL(148);
		manager.disarmRule("scene2");
		if (manager.ruleCount() != 1)
			SOMA_TEST_FAIL(149);
		manager.disarm("test");
	}
	auto bad = recipe;
	auto changed = bad[0].toObject();
	changed["op"] = "stop_stream";
	bad[0] = changed;
	if (reopened.save("Bad", original.collection, bad) || !reopened.remove(row.id) || library.remove(row.id))
		SOMA_TEST_FAIL(118);
	QFile corrupt(work.filePath("workflows.json"));
	if (!corrupt.open(QIODevice::WriteOnly | QIODevice::Truncate) || corrupt.write("invalid") != 7)
		SOMA_TEST_FAIL(119);
	corrupt.close();
	if (reopened.load() || reopened.save("Repair", original.collection, recipe))
		SOMA_TEST_FAIL(120);
	obs_source_set_volume(source, 0.5);
	// Real attached scene item and filter, independent property actions.
	auto *scene = obs_scene_create("Fixture scene");
	auto *item = obs_scene_add(scene, source);
	obs_source_info filterInfo = info;
	filterInfo.id = "soma.action.filter";
	filterInfo.type = OBS_SOURCE_TYPE_FILTER;
	obs_register_source(&filterInfo);
	auto *filter = obs_source_create_private(filterInfo.id, "Fixture filter", nullptr);
	if (!scene || !item || !filter)
		SOMA_TEST_FAIL(18);
	obs_source_filter_add(source, filter);
	auto captured = [&] {
		auto *sceneSource = obs_scene_get_source(scene);
		return soma::action_snapshot(soma::audio_targets(),
					     {{QString::fromUtf8(obs_source_get_uuid(sceneSource)), "Fixture scene"}},
					     {});
	};
	auto expanded = captured();
	if (expanded.items.size() != 1 || expanded.filters.size() != 1)
		SOMA_TEST_FAIL(19);
	if (!review.prepare(R"({"op":"set_scene_item_enabled","target":"i1","value":false})", expanded) ||
	    !obs_sceneitem_visible(item) || review.apply(captured()) != "verified" || obs_sceneitem_visible(item))
		SOMA_TEST_FAIL(20);
	if (!review.prepare(R"({"op":"set_source_filter_enabled","target":"f1","value":false})", captured()) ||
	    !obs_source_enabled(filter) || review.apply(captured()) != "verified" || obs_source_enabled(filter))
		SOMA_TEST_FAIL(21);
	soma::WorkflowReview workflow;
	if (workflow.prepare(R"([{"op":"set_scene_item_enabled","target":"i1","value":true}])", captured(), false) ||
	    workflow.prepare(
		    R"([{"op":"set_scene_item_enabled","target":"i1","value":true},{"op":"set_scene_item_enabled","target":"i1","value":true}])",
		    captured(), true) ||
	    workflow.prepare(
		    R"([{"op":"set_scene_item_enabled","target":"i1","value":true},{"op":"stopStream","target":"a1","value":true}])",
		    captured(), true) ||
	    workflow.pending())
		SOMA_TEST_FAIL(27);
	if (!workflow.prepare(
		    R"([{"op":"set_scene_item_enabled","target":"i1","value":true},{"op":"set_source_filter_enabled","target":"f1","value":true}])",
		    captured(), true) ||
	    !workflow.pending() || obs_sceneitem_visible(item) || obs_source_enabled(filter))
		SOMA_TEST_FAIL(22);
	if (!workflow.activeReviewText().startsWith("Step 1 of 2\n") ||
	    !workflow.activeReviewText().endsWith("Current: Hidden\nProposed: Visible"))
		SOMA_TEST_FAIL(22);
	if (workflow.apply(captured()) != "verified" || !workflow.pending() || !obs_sceneitem_visible(item) ||
	    obs_source_enabled(filter) || !workflow.activeReviewText().startsWith("Step 2 of 2\n") ||
	    !workflow.activeReviewText().endsWith("Current: Disabled\nProposed: Enabled"))
		SOMA_TEST_FAIL(23);
	obs_source_set_enabled(filter, true);
	if (workflow.apply(captured()) != "stale" || workflow.pending())
		SOMA_TEST_FAIL(24);
	obs_source_set_enabled(filter, false);
	if (!workflow.prepare(
		    R"([{"op":"set_input_mute","target":"a1","value":false},{"op":"set_source_filter_enabled","target":"f1","value":true}])",
		    captured(), true))
		SOMA_TEST_FAIL(25);
	obs_source_filter_remove(source, filter);
	if (workflow.apply(captured()) != "stale" || !obs_source_muted(source) || workflow.pending())
		SOMA_TEST_FAIL(26);
	// Duplicate source instances must resolve to exact scene item identity,
	// never simply the first matching source name/UUID.
	auto *duplicate = obs_scene_add(scene, source);
	if (!duplicate)
		SOMA_TEST_FAIL(28);
	const auto both = captured();
	const auto selected = both.items.size() == 2 && both.items.at(0).id == obs_sceneitem_get_id(duplicate) ? "i1"
													       : "i2";
	const auto hide =
		QStringLiteral("{\"op\":\"set_scene_item_enabled\",\"target\":\"%1\",\"value\":false}").arg(selected);
	if (both.items.size() != 2 || !review.prepare(hide, both) || review.apply(captured()) != "verified" ||
	    obs_sceneitem_visible(duplicate) || !obs_sceneitem_visible(item))
		SOMA_TEST_FAIL(29);
	obs_sceneitem_set_visible(duplicate, true);
	if (!review.prepare(hide, captured()))
		SOMA_TEST_FAIL(30);
	obs_sceneitem_remove(duplicate);
	if (review.apply(captured()) != "stale" || !obs_sceneitem_visible(item))
		SOMA_TEST_FAIL(31);
	// Without video initialization, native geometry must not be advertised.
	if (!soma::action_transform(item).isEmpty())
		SOMA_TEST_FAIL(90);
	auto layout = captured();
	layout.items[0].transform =
		QJsonObject{{"x", 0}, {"y", 0}, {"scale_x", 1}, {"scale_y", 1}, {"rotation", 0}, {"alignment", 5}};
	const auto move = QString(
		R"({"op":"set_scene_item_transform","target":"i1","value":{"x":320,"y":180,"scale_x":0.5,"scale_y":0.5,"rotation":15}})");
	if (!review.prepare(move, layout) || !review.description().contains("320"))
		SOMA_TEST_FAIL(91);
	if (review.apply(captured()) != "stale")
		SOMA_TEST_FAIL(92);
	for (const auto &bad : {R"({"x":1})", R"({"scale_x":0,"scale_y":1})", R"({"rotation":0,"crop":5})",
				R"({"rotation":361})", R"({"x":"1","y":2})", R"({})"})
		if (review.prepare(QString(R"({"op":"set_scene_item_transform","target":"i1","value":%1})").arg(bad),
				   layout))
			SOMA_TEST_FAIL(95);
	layout.items[0].transform["source_width"] = 640;
	layout.items[0].transform["source_height"] = 480;
	layout.items[0].transform["crop"] = QJsonArray{0, 0, 0, 0};
	const auto cropAction = [](const QString &value) {
		return QString(R"({"op":"set_scene_item_transform","target":"i1","value":%1})").arg(value);
	};
	if (!review.prepare(cropAction(R"({"crop":[12,24,36,48]})"), layout) ||
	    !review.description().contains("12,24,36,48") || !soma::valid_recipe(QJsonArray{review.recipe()}))
		SOMA_TEST_FAIL(102);
	for (const auto &bad : {R"({"crop":[0,0,639,0]})", R"({"crop":[640,0,0,0]})", R"({"crop":[0,0,0,480]})",
				R"({"crop":[1,2,3]})", R"({"crop":[1,2,3,4.5]})", R"({"crop":[-1,0,0,0]})"})
		if (review.prepare(cropAction(bad), layout))
			SOMA_TEST_FAIL(103);
	for (int anchor : {0, 1, 2, 4, 5, 6, 8, 9, 10}) {
		if (!review.prepare(cropAction(QString(R"({"alignment":%1,"x":400,"y":300})").arg(anchor)), layout) ||
		    !soma::valid_recipe(QJsonArray{review.recipe()}) || !review.description().contains("Anchor"))
			SOMA_TEST_FAIL(106);
	}
	for (const auto &bad : {R"({"alignment":3})", R"({"alignment":12})", R"({"alignment":1.5})",
				R"({"alignment":"center"})", R"({"alignment":-1})"})
		if (review.prepare(cropAction(bad), layout))
			SOMA_TEST_FAIL(107);
	auto tools = soma::action_tools(layout);
	auto nativeAnchor = soma::decode_action_calls(
		mutate("set_scene_item_transform", R"({"target":"i1","value":{"alignment":10,"x":640,"y":480}})"),
		tools, false);
	if (nativeAnchor.isEmpty() || !review.prepare(nativeAnchor, layout) ||
	    !review.description().contains("Bottom right"))
		SOMA_TEST_FAIL(108);
	auto nativeCrop = soma::decode_action_calls(
		mutate("set_scene_item_transform", R"({"target":"i1","value":{"crop":[12,24,36,48]}})"), tools, false);
	if (nativeCrop.isEmpty() || !review.prepare(nativeCrop, layout))
		SOMA_TEST_FAIL(104);
	auto desired =
		soma::requested_transform(layout.items[0].transform, QJsonObject{{"crop", QJsonArray{12, 24, 36, 48}}});
	if (desired.value("crop") != QJsonArray{12, 24, 36, 48} || desired.value("alignment") != 5 ||
	    desired.value("scale_x") != 1)
		SOMA_TEST_FAIL(105);
	auto inverseLayout = layout;
	inverseLayout.items[0].transform["canvas_width"] = 1920;
	inverseLayout.items[0].transform["canvas_height"] = 1080;
	inverseLayout.items[0].transform["crop_to_bounds"] = false;
	inverseLayout.items[0].transform["bounds_type"] = 0;
	soma::ActionReview transformUndo;
	if (!transformUndo.prepare(cropAction(R"({"x":400,"y":300})"), inverseLayout))
		SOMA_TEST_FAIL(109);
	const auto transformInverse = transformUndo.inverse();
	const auto inverseValue = transformInverse ? transformInverse->recipe().value("value").toObject()
						   : QJsonObject{};
	if (!transformInverse || inverseValue.size() != 2 ||
	    inverseValue.value("x") != inverseLayout.items[0].transform.value("x") ||
	    inverseValue.value("y") != inverseLayout.items[0].transform.value("y") ||
	    inverseValue.contains("canvas_width") || inverseValue.contains("crop_to_bounds") ||
	    inverseValue.contains("source_width") || inverseValue.contains("bounds_type"))
		SOMA_TEST_FAIL(109);
	auto nativeMove = soma::decode_action_calls(
		mutate("set_scene_item_transform", R"({"target":"i1","value":{"x":10,"y":20}})"), tools, false);
	if (nativeMove.isEmpty() || !review.prepare(nativeMove, layout))
		SOMA_TEST_FAIL(99);
	if (!soma::decode_action_calls(mutate("set_scene_item_transform", R"({"target":"i1","value":{"x":10}})"), tools,
				       false)
		     .isEmpty())
		SOMA_TEST_FAIL(100);
	layout.items[0].transform = {};
	if (review.prepare(move, layout) ||
	    !soma::decode_action_calls(mutate("set_scene_item_transform", R"({"target":"i1","value":{"x":10,"y":20}})"),
				       soma::action_tools(layout), false)
		     .isEmpty())
		SOMA_TEST_FAIL(101);
	obs_source_release(filter);
	obs_scene_release(scene);
	if (!review.prepare(R"({"op":"set_input_mute","target":"a1","value":false})",
			    soma::action_snapshot(soma::audio_targets(), {}, {})))
		SOMA_TEST_FAIL(11);
	obs_source_remove(source);
	if (review.apply(soma::action_snapshot(soma::audio_targets(), {}, {})) != "stale")
		SOMA_TEST_FAIL(12);
	obs_source_release(priv);
	obs_source_release(source);
	obs_shutdown();
	puts("Native action review: public inventory, strict allowlist, no mutation before confirmation, readback, stale and removed rejection PASS");
}
