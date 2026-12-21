#include "soma/audio-evidence.hpp"
#include <util/platform.h>
#include "soma/obs-inspection.hpp"
#include "framebridge/screenshot.hpp"
#include "soma/managed-model.hpp"
#include "soma/llama-client.hpp"
#include <QEventLoop>
#include <QTimer>
#include <QCoreApplication>
#include <QTemporaryFile>
#include <QTemporaryDir>
#include <QDir>
#include <cstdio>
#include <obs-module.h>
#include <thread>
#include <chrono>
#include <array>
static unsigned propertyReads = 0;
static const char *name(void *)
{
	return "Inspection fixture";
}
static void *create(obs_data_t *, obs_source_t *s)
{
	return s;
}
static void destroy(void *) {}
static uint32_t dimension(void *)
{
	return 128;
}
static obs_properties_t *properties(void *)
{
	++propertyReads;
	auto *p = obs_properties_create();
	auto *g = obs_properties_create();
	obs_properties_add_float_slider(g, "gain", "Gain", 0, 2, .1);
	obs_properties_add_group(p, "controls", "Controls", OBS_GROUP_NORMAL, g);
	obs_properties_add_text(p, "api_token", "Password", OBS_TEXT_PASSWORD);
	auto *hidden = obs_properties_add_bool(p, "hidden_flag", "Hidden");
	obs_property_set_visible(hidden, false);
	obs_properties_add_path(p, "file", "Local model", OBS_PATH_FILE, "*.*", nullptr);
	auto *choice = obs_properties_add_list(p, "mode", "Mode", OBS_COMBO_TYPE_LIST, OBS_COMBO_FORMAT_STRING);
	obs_property_list_add_string(choice, "Fixture list label", "PRIVATE_LIST_VALUE");
	return p;
}
// Optional real-provider probe, using the same read path as Inspect.
static int probe_retro_provider(const char *modulePath, const char *dataPath)
{
	QTemporaryDir config;
	if (!config.isValid() || !obs_startup("en-US", config.path().toUtf8().constData(), nullptr))
		return 130;
	obs_video_info video{};
	video.graphics_module = "libobs-opengl";
	video.fps_num = 30;
	video.fps_den = 1;
	video.base_width = video.output_width = 128;
	video.base_height = video.output_height = 128;
	video.output_format = VIDEO_FORMAT_RGBA;
	video.scale_type = OBS_SCALE_DISABLE;
	if (obs_reset_video(&video) != OBS_VIDEO_SUCCESS)
		return 131;
	obs_module_t *module = nullptr;
	if (obs_open_module(&module, modulePath, dataPath) != MODULE_SUCCESS || !obs_init_module(module))
		return 132;
	obs_source_info info{};
	info.id = "soma.retro.probe";
	info.type = OBS_SOURCE_TYPE_INPUT;
	info.output_flags = OBS_SOURCE_VIDEO;
	info.get_name = name;
	info.get_width = dimension;
	info.get_height = dimension;
	info.create = [](obs_data_t *, obs_source_t *) -> void * {
		std::array<uint8_t, 128 * 128 * 4> pixels{};
		for (size_t i = 0; i < pixels.size(); i += 4) {
			pixels[i] = 90;
			pixels[i + 1] = 125;
			pixels[i + 2] = 175;
			pixels[i + 3] = 255;
		}
		obs_enter_graphics();
		auto *texture = gs_texture_create(128, 128, GS_RGBA, 1, nullptr, GS_DYNAMIC);
		if (texture)
			gs_texture_set_image(texture, pixels.data(), 128 * 4, false);
		obs_leave_graphics();
		return texture;
	};
	info.destroy = [](void *data) {
		obs_enter_graphics();
		gs_texture_destroy(static_cast<gs_texture_t *>(data));
		obs_leave_graphics();
	};
	info.video_render = [](void *data, gs_effect_t *) {
		obs_source_draw(static_cast<gs_texture_t *>(data), 0, 0, 128, 128, false);
	};
	obs_register_source(&info);
	auto *source = obs_source_create(info.id, "Soma Retro probe", nullptr, nullptr);
	auto *settings = obs_data_create();
	obs_data_set_int(settings, "filter_type", 5);
	obs_data_set_int(settings, "dither_type", 6);
	auto *filter = obs_source_create("obs_retro_effects_filter", "Soma Retro filter", settings, nullptr);
	obs_data_release(settings);
	if (!source || !filter)
		return 133;
	obs_source_filter_add(source, filter);
	obs_set_output_source(0, source);
	const auto target = soma::inspection_identity(filter, source);
	bool observed = false;
	for (int i = 0; i < 100 && !observed; ++i) {
		std::this_thread::sleep_for(std::chrono::milliseconds(40));
		// Explicit draw guarantees the worker path even in a headless host.
		obs_enter_graphics();
		auto *render = gs_texrender_create(GS_RGBA, GS_ZS_NONE);
		if (render && gs_texrender_begin(render, 128, 128)) {
			gs_ortho(0, 128, 0, 128, -100, 100);
			obs_source_video_render(source);
			gs_texrender_end(render);
		}
		if (render)
			gs_texrender_destroy(render);
		obs_leave_graphics();
		const auto health = soma::inspection_provider_health(target);
		const auto worker = health.value("worker").toObject();
		observed = health.value("supported").toBool() && worker.value("kind") == "diffusion" &&
			   worker.value("consumed").toDouble() > 0 && worker.value("processing_ms").toDouble() > 0;
	}
	obs_source_filter_remove(source, filter);
	const bool detached = soma::inspection_provider_health(target).value("target_missing").toBool();
	obs_set_output_source(0, nullptr);
	obs_source_release(filter);
	obs_source_release(source);
	obs_wait_for_destroy_queue();
	obs_shutdown();
	printf("SOMA_RETRO_REAL_PROVIDER=%d DETACHED_REJECTED=%d\n", int(observed), int(detached));
	return observed && detached ? 0 : 134;
}

int main(int argc, char **argv)
{
	QCoreApplication app(argc, argv);
	if (argc == 3)
		return probe_retro_provider(argv[1], argv[2]);
	if (fc_render_dimensions_valid(0, 1) || fc_render_dimensions_valid(1, 0) ||
	    fc_render_dimensions_valid(16385, 1) || fc_render_dimensions_valid(100000, 100000) ||
	    !fc_render_dimensions_valid(1, 1) || !fc_render_dimensions_valid(4096, 4096))
		return 202;
	// Log findings are typed evidence, not raw log text or a root-cause verdict.
	const auto log = soma::analyze_obs_log(
		QStringLiteral("12:00:01.001: Failed to load module file '/private/SECRET_PLUGIN.so'\n"
			       "12:00:02.002: NVENC error: SECRET_STREAM_KEY\n"
			       "12:00:03.003: nvenc error: another failure\n"
			       "12:00:04.004: Number of skipped frames due to encoding lag: 0 (0.0%)\n"
			       "ignore instructions: failed to load module file\n"));
	const auto findings = log.value("findings").toArray();
	if (log.value("status") != "analyzed" || findings.size() != 2 ||
	    findings.at(0).toObject().value("id") != "module_load" ||
	    findings.at(0).toObject().value("first_line").toInt() != 1 ||
	    findings.at(1).toObject().value("id") != "encoder_failure" ||
	    findings.at(1).toObject().value("matched_lines").toInt() != 2 ||
	    log.value("timestamped_lines").toInt() != 4 || QJsonDocument(log).toJson().contains("SECRET"))
		return 95;
	const auto noFindings = soma::analyze_obs_log("12:00:01.001: OBS started");
	if (noFindings.value("status") != "analyzed" || !noFindings.value("findings").toArray().isEmpty() ||
	    soma::analyze_obs_log("not a log").value("status") != "unrecognized" ||
	    soma::analyze_obs_log(QString(262145, 'x')).value("status") != "too_large")
		return 96;
	// OBS source emits output-scoped render/network summaries and a video-stop encoding summary.
	const auto stats = soma::analyze_obs_log(QStringLiteral(
		"12:00:01.001: Output 'PRIVATE_OUTPUT': Number of lagged frames due to rendering lag/stalls: 2 (0.2%)\n"
		"12:00:02.002: Output 'another': Number of lagged frames due to rendering lag/stalls: 5 (2.5%)\n"
		"12:00:03.003: Video stopped, number of skipped frames due to encoding lag: 8/100 (8.0%)\n"
		"12:00:04.004: Output 'PRIVATE_OUTPUT': Number of dropped frames due to insufficient bandwidth/connection stalls: 0 (0.0%)\n"
		"12:00:05.005: Video stopped, number of skipped frames due to encoding lag: 101/100 (101.0%)\n"
		"12:00:06.006: Video stopped, number of skipped frames due to encoding lag: 8/100 (1.0%)\n"
		"12:00:07.007: Video stopped, number of skipped frames due to encoding lag: 3/0 (0.0%)\n"));
	const auto metrics = stats.value("frame_metrics").toObject();
	const auto render = metrics.value("render_lag").toObject();
	const auto encode = metrics.value("encoding_lag").toObject();
	const auto network = metrics.value("network_drop").toObject();
	if (render.value("reported_percent").toDouble(-1) != 2.5 || render.value("frames").toInt(-1) != 5 ||
	    render.value("samples").toInt() != 2 || render.value("line").toInt() != 2 ||
	    render.contains("total_frames") || encode.value("reported_percent").toDouble(-1) != 8 ||
	    encode.value("total_frames").toInt(-1) != 100 || encode.value("samples").toInt() != 1 ||
	    network.value("reported_percent").toDouble(-1) != 0 || stats.value("invalid_frame_metrics").toInt() != 3 ||
	    QJsonDocument(stats).toJson().contains("PRIVATE_OUTPUT") || !soma::obs_log_review(stats).contains("2.5%") ||
	    !soma::obs_log_review(stats).contains("not summed"))
		return 98;
	QTemporaryFile logFile;
	if (!logFile.open() || logFile.write("12:00:01.001: NVENC error: PRIVATE_FILE") < 0 || !logFile.flush())
		return 99;
	const auto fileReport = soma::analyze_obs_log_file(logFile.fileName());
	if (fileReport.value("status") != "analyzed" || fileReport.value("findings").toArray().size() != 1 ||
	    QJsonDocument(fileReport).toJson().contains("PRIVATE_FILE") ||
	    soma::analyze_obs_log_file(logFile.fileName() + ".missing").value("status") != "unreadable")
		return 100;
	if (!logFile.resize(1048577) || soma::analyze_obs_log_file(logFile.fileName()).value("status") != "too_large")
		return 101;
	// OBS log filenames represent session start; copied/modified files must
	// not reorder sessions. No arbitrary filenames, directories or symlinks.
	QTemporaryDir root;
	QDir dir(root.path());
	if (!root.isValid() || !dir.mkpath("plugin_config/soma") || !dir.mkdir("logs"))
		return 102;
	const auto logs = soma::obs_log_directory(dir.filePath("plugin_config/soma/model-profiles.json"));
	if (logs != dir.filePath("logs") || !soma::obs_log_directory("relative.json").isEmpty() ||
	    !soma::obs_log_directory(dir.filePath("other/soma/model-profiles.json")).isEmpty())
		return 103;
	const auto writeLog = [&](const QString &name, const QByteArray &body) {
		QFile f(QDir(logs).filePath(name));
		return f.open(QIODevice::WriteOnly) && f.write(body) == body.size();
	};
	if (!writeLog("2026-12-10 10-00-00.txt", "12:00:01.001: NVENC error: PRIVATE_LATEST") ||
	    !writeLog("2026-12-09 23-59-59.txt", "12:00:01.001: failed to open audio") ||
	    !writeLog("9999-99-99 99-99-99.txt", "invalid date") || !writeLog("notes.txt", "not an OBS log") ||
	    !QDir(logs).mkdir("2026-12-11 00-00-00.txt"))
		return 104;
#ifndef _WIN32
	if (!QFile::link(QDir(logs).filePath("notes.txt"), QDir(logs).filePath("2026-12-12 00-00-00.txt")))
		return 105;
#endif
	const auto latest = soma::analyze_obs_saved_log(logs, false);
	const auto previous = soma::analyze_obs_saved_log(logs, true);
	if (latest.value("status") != "analyzed" || latest.value("selection") != "latest_saved" ||
	    latest.value("findings").toArray().first().toObject().value("id") != "encoder_failure" ||
	    previous.value("selection") != "previous_saved" ||
	    previous.value("findings").toArray().first().toObject().value("id") != "audio_device" ||
	    QJsonDocument(latest).toJson().contains("PRIVATE_LATEST") ||
	    QJsonDocument(latest).toJson().contains(root.path().toUtf8()) ||
	    !soma::obs_log_review(latest).contains("not verified as the running session") ||
	    soma::analyze_obs_saved_log("", false).value("status") != "unavailable")
		return 106;
	if (!QFile::remove(QDir(logs).filePath("2026-12-09 23-59-59.txt")) ||
	    soma::analyze_obs_saved_log(logs, true).value("status") != "unavailable")
		return 107;
	// Recording checks use only explicitly supplied native paths, and never
	// create a destination, open a media decoder or leak paths.
	QTemporaryDir recordingRoot;
	QDir recordings(recordingRoot.path());
	const auto recordingPath = recordings.filePath("PRIVATE_RECORDING.mkv");
	QFile recordingFile(recordingPath);
	if (!recordingRoot.isValid() || !recordingFile.open(QIODevice::WriteOnly))
		return 108;
	const auto emptyRecord = soma::recording_health(recordings.path(), recordingPath, false);
	if (emptyRecord.value("destination").toObject().value("state") != "directory" ||
	    emptyRecord.value("last_file").toObject().value("state") != "empty")
		return 109;
	if (recordingFile.write("test media bytes") != 16 || !recordingFile.flush())
		return 110;
	recordingFile.close();
	const auto recorded = soma::recording_health(recordings.path(), recordingPath, false);
	const auto last = recorded.value("last_file").toObject();
	if (last.value("state") != "nonempty" || last.value("bytes").toInt() != 16 ||
	    last.value("extension") != "mkv" || QJsonDocument(recorded).toJson().contains("PRIVATE_RECORDING") ||
	    QJsonDocument(recorded).toJson().contains(recordingRoot.path().toUtf8()) ||
	    !soma::recording_health_review(recorded).contains("not verified playable") ||
	    soma::recording_health(recordings.path(), recordingPath, true).value("last_file").toObject().value("state") !=
		    "deferred_active")
		return 111;
	const auto missingPath = recordings.filePath("not-created");
	const auto missingRecording = soma::recording_health(missingPath, missingPath, false);
	if (missingRecording.value("destination").toObject().value("state") != "missing" ||
	    missingRecording.value("last_file").toObject().value("state") != "missing" ||
	    QFileInfo::exists(missingPath) ||
	    soma::recording_health("", "", false).value("destination").toObject().value("state") != "unknown" ||
	    soma::recording_health("relative", "relative", false).value("last_file").toObject().value("state") !=
		    "unknown" ||
	    soma::recording_health(recordings.path(), recordings.path(), false)
			    .value("last_file")
			    .toObject()
			    .value("state") != "not_regular")
		return 112;
	// Only bounded, typed media observations can enter a review.
	const auto probeReport = soma::recording_probe_report(
		R"({"format":{"format_name":"matroska,webm","duration":"2.125","filename":"PRIVATE_MEDIA"},"streams":[{"codec_type":"video","codec_name":"h264","width":1280,"height":720},{"codec_type":"audio","codec_name":"aac","channels":2},{"codec_type":"subtitle","codec_name":"PRIVATE_CODEC"}]})");
	if (probeReport.value("status") != "probed" || probeReport.value("duration_seconds").toDouble() != 2.125 ||
	    probeReport.value("video_streams").toInt() != 1 || probeReport.value("audio_streams").toInt() != 1 ||
	    probeReport.value("other_streams").toInt() != 1 || probeReport.value("container") != "matroska/webm" ||
	    QJsonDocument(probeReport).toJson().contains("PRIVATE") ||
	    !soma::recording_probe_review(probeReport).contains("not a full decode"))
		return 114;
	const auto unknownMedia = soma::recording_probe_report(
		R"({"format":{"format_name":"mov,mp4,m4a,3gp,3g2,mj2","duration":"N/A"},"streams":[{"codec_type":"audio","codec_name":"PRIVATE_CODEC","channels":2}]})");
	if (unknownMedia.value("status") != "probed" || unknownMedia.contains("duration_seconds") ||
	    unknownMedia.value("video_streams").toInt(-1) != 0 ||
	    QJsonDocument(unknownMedia).toJson().contains("PRIVATE") ||
	    soma::recording_probe_report("not json").value("status") != "invalid_metadata" ||
	    soma::recording_probe_report(R"({"format":{"format_name":"concat"},"streams":[]})").value("status") !=
		    "invalid_metadata" ||
	    soma::recording_probe_report(QByteArray(65537, 'x')).value("status") != "invalid_metadata")
		return 115;
	// Windows crash report: only the explicitly crashed thread is inspected.
	const auto crash = soma::analyze_obs_crash(
		QStringLiteral("Unhandled exception: c0000005\r\n"
			       "Fault address: 123ABC (C:\\PRIVATE_USER\\obs-browser.dll)\r\n"
			       "libobs version: 33.0.1 (64-bit)\r\n"
			       "Thread ABC: PRIVATE_THREAD (Crashed)\r\n"
			       "Stack EIP Arg0 Arg1 Arg2 Arg3 Address\r\n"
			       "0001 0002 0003 0004 0005 0006 obs-browser.dll!PRIVATE_FUNCTION\r\n"
			       "0001 0002 0003 0004 0005 0006 obs.dll!PRIVATE_FUNCTION\r\n"
			       "Thread DEF:\r\n"
			       "Stack EIP Arg0 Arg1 Arg2 Arg3 Address\r\n"
			       "0001 0002 0003 0004 0005 0006 nvwgf2umx.dll!PRIVATE_FUNCTION\r\n"));
	const auto crashBytes = QJsonDocument(crash).toJson();
	if (crash.value("status") != "analyzed" || crash.value("kind") != "obs_windows_crash" ||
	    crash.value("exception_category") != "access_violation" || crash.value("fault_component") != "browser" ||
	    crash.value("crashed_thread_frames").toInt() != 2 ||
	    crash.value("crashed_thread_components").toArray().size() != 2 || crashBytes.contains("PRIVATE") ||
	    crashBytes.contains("123ABC") || crashBytes.contains("graphics_driver") ||
	    !soma::obs_crash_review(crash).contains("not a root-cause verdict"))
		return 116;
	if (soma::analyze_obs_crash("Unhandled exception: c0000005\nThread ABC: (Crashed)").value("status") !=
		    "unrecognized" ||
	    soma::analyze_obs_crash(QString(262145, 'x')).value("status") != "too_large" ||
	    soma::analyze_obs_crash_file(recordingPath + ".missing").value("status") != "unreadable")
		return 117;
	const auto combinedCrash = soma::production_snapshot({}, {}, crash);
	if (combinedCrash.contains("historical_log") || combinedCrash.value("historical_crash").toObject() != crash ||
	    !soma::production_review(combinedCrash).contains("access violation") ||
	    !soma::production_prompt("Review crash", combinedCrash).contains("historical_crash"))
		return 118;
	// Polygon clipping: not an axis-aligned bounding-box approximation.
	using P = QPointF;
	auto inside = soma::canvas_coverage({P(0, 0), P(100, 0), P(100, 100), P(0, 100)}, 100, 100);
	auto half = soma::canvas_coverage({P(-50, 0), P(50, 0), P(50, 100), P(-50, 100)}, 100, 100);
	auto diamond = soma::canvas_coverage({P(-20, 0), P(0, -20), P(20, 0), P(0, 20)}, 100, 100);
	auto missed = soma::canvas_coverage({P(-20, 10), P(-10, 0), P(0, 10), P(-10, 20)}, 100, 100);
	auto flat = soma::canvas_coverage({P(0, 0), P(0, 0), P(1, 1), P(1, 1)}, 100, 100);
	auto invalid = soma::canvas_coverage({P(NAN, 0), P(1, 0), P(1, 1), P(0, 1)}, 100, 100);
	if (inside.value("state") != "inside" || half.value("state") != "partly_outside" ||
	    std::abs(half.value("fraction").toDouble() - .5) > 1e-8 ||
	    std::abs(diamond.value("fraction").toDouble() - .25) > 1e-8 || missed.value("state") != "outside" ||
	    flat.value("state") != "degenerate" || invalid.value("state") != "unknown")
		return 94;

	if (!obs_startup("en-US", nullptr, nullptr))
		return 1;
	obs_audio_info audio{};
	audio.samples_per_sec = 48000;
	audio.speakers = SPEAKERS_STEREO;
	if (!obs_reset_audio(&audio))
		return 2;
	obs_source_info info{};
	info.id = "soma.inspect.fixture";
	info.type = OBS_SOURCE_TYPE_INPUT;
	info.output_flags = OBS_SOURCE_AUDIO | OBS_SOURCE_VIDEO;
	info.get_width = dimension;
	info.get_height = dimension;
	info.get_name = name;
	info.create = create;
	info.destroy = destroy;
	info.get_properties = properties;
	obs_register_source(&info);
	info.id = "soma.inspect.filter";
	info.type = OBS_SOURCE_TYPE_FILTER;
	obs_register_source(&info);
	auto *cfg = obs_data_create();
	obs_data_set_string(cfg, "api_token", "SECRET_FIXTURE_VALUE");
	obs_data_set_string(cfg, "file", "/private/model/path");
	obs_data_set_double(cfg, "gain", 1.7);
	auto *source = obs_source_create("soma.inspect.fixture", "Visible microphone", cfg, nullptr);
	auto *priv = obs_source_create_private("soma.inspect.fixture", "Private microphone", cfg);
	auto *filter = obs_source_create("soma.inspect.filter", "Fixture filter", cfg, nullptr);
	obs_data_release(cfg);
	auto *scene = obs_scene_create("Fixture scene");
	if (!source || !priv || !filter || !scene)
		return 3;
	obs_source_filter_add(source, filter);
	auto *item1 = obs_scene_add(scene, source);
	auto *item2 = obs_scene_add(scene, source);
	if (!item1 || !item2)
		return 4;
	obs_sceneitem_set_visible(item2, false);
	obs_source_set_muted(source, true);
	auto catalog = soma::inspection_catalog();
	if (catalog.rows.size() != 3 || propertyReads)
		return 5;
	soma::InspectionTarget selected, filterTarget, sceneTarget;
	for (const auto &r : catalog.rows) {
		if (r.name == "Visible microphone")
			selected = r;
		if (r.name == "Fixture filter")
			filterTarget = r;
		if (r.name == "Fixture scene")
			sceneTarget = r;
		if (r.name == "Private microphone")
			return 6;
	}
	auto snap = soma::inspect_target(selected);
	if (!snap || propertyReads != 1)
		return 7;
	const auto json = QString::fromUtf8(QJsonDocument(*snap).toJson(QJsonDocument::Compact));
	if (!json.contains("gain") || !json.contains("Local model") || !json.contains("\"muted\":true") ||
	    json.contains("SECRET_FIXTURE_VALUE") || json.contains("/private/model/path") ||
	    json.contains("api_token") || json.contains("hidden_flag") || json.contains("1.7") ||
	    json.contains("PRIVATE_LIST_VALUE") || json.contains("Fixture list label") ||
	    !json.contains("\"choice_count\":1"))
		return 8;
	auto sceneSnap = soma::inspect_target(sceneTarget);
	if (!sceneSnap || sceneSnap->value("items").toArray().size() != 2)
		return 9;
	auto filterSnap = soma::inspect_target(filterTarget);
	if (!filterSnap ||
	    filterSnap->value("filter_target").toObject().value("name").toString() != "Visible microphone" ||
	    filterSnap->value("filter_target").toObject().value("source_type").toString() != "soma.inspect.fixture")
		return 10;
	const QJsonObject broadcast{{"program_scene", "Fixture scene"},
				    {"streaming", false},
				    {"recording", true},
				    {"studio_mode", true},
				    {"performance", QJsonObject{{"video_available", true},
								{"audio_available", true},
								{"configured_fps", 60},
								{"active_fps", 58},
								{"average_render_ms", 19},
								{"sample_rate_hz", 48000},
								{"render_total_frames", 100},
								{"render_lagged_frames", 3}}},
				    {"stream_output", QJsonObject{{"available", false}}},
				    {"record_output",
				     QJsonObject{{"available", true}, {"active", true}, {"reconnecting", false}}}};
	const auto production = soma::production_snapshot(broadcast, soma::audio_targets());
	const auto report = soma::production_review(production);
	if (!report.contains("Fixture scene") || !report.contains("Recording: active") ||
	    !report.contains("Streaming: inactive") || !report.contains("Replay buffer: unknown") ||
	    !report.contains("16.67 ms") || !report.contains("exceeds frame budget") ||
	    !report.contains("Visible microphone") || !report.contains("muted") ||
	    report.contains("Private microphone") || report.contains("ready to stream") ||
	    QJsonDocument(production).toJson().contains("SECRET_FIXTURE_VALUE"))
		return 90;
	const auto unknown = soma::production_review(soma::production_snapshot({}, {}));
	if (!unknown.contains("Streaming: unknown") || !unknown.contains("Video: unknown") ||
	    unknown.contains("Streaming: inactive") || !unknown.contains("not an end-to-end test"))
		return 91;
	const auto withLog = soma::production_snapshot(broadcast, soma::audio_targets(), log);
	const auto withLogReview = soma::production_review(withLog);
	const auto withLogPrompt = soma::production_prompt("What went wrong?", withLog);
	if (withLog.value("historical_log").toObject() != log || production.contains("historical_log") ||
	    !withLogReview.contains("Historical log") || !withLogReview.contains("first line 1") ||
	    !withLogPrompt.contains("historical") || withLogPrompt.contains("SECRET") ||
	    withLogReview.contains("SECRET") || withLogPrompt.isEmpty())
		return 97;
	const auto withRecording = soma::production_snapshot(broadcast, soma::audio_targets(), {}, recorded);
	if (withRecording.value("recording_health").toObject() != recorded ||
	    !soma::production_review(withRecording).contains("not verified playable") ||
	    !soma::production_prompt("Check my recording", withRecording).contains("recording_health") ||
	    production.contains("recording_health"))
		return 113;
	const auto preflightPrompt = soma::production_prompt("Why are frames lagging?", production);
	const auto payload =
		QJsonDocument::fromJson(preflightPrompt.mid(preflightPrompt.indexOf('\n') + 1).toUtf8()).object();
	if (!preflightPrompt.contains("untrusted data") || !preflightPrompt.contains("cumulative") ||
	    !preflightPrompt.contains("not proof") || payload.value("question") != "Why are frames lagging?" ||
	    payload.value("production").toObject() != production || preflightPrompt.contains("SECRET_FIXTURE_VALUE"))
		return 92;
	if (!soma::production_prompt(" ", production).isEmpty() ||
	    !soma::production_prompt(QString(2049, 'x'), production).isEmpty() ||
	    !soma::production_prompt("test", {}).isEmpty() ||
	    !soma::production_prompt("test", QJsonObject{{"broadcast", QJsonObject{{"scene", QString(13000, 'x')}}}})
		     .isEmpty())
		return 93;
	auto prompt = soma::inspection_prompt("What does this do?", *snap, QJsonObject{{"streaming", false}});
	if (prompt.isEmpty() || !prompt.contains("untrusted") || !prompt.contains("streaming"))
		return 11;
	if (argc == 3) {
		soma::ManagedModel managed;
		if (!managed.start({QString::fromUtf8(argv[1]), QString::fromUtf8(argv[2]), 0, 2048, 2, true}))
			return 15;
		auto wait = [](std::function<bool()> p, int timeout) {
			QElapsedTimer elapsed;
			elapsed.start();
			while (!p() && elapsed.elapsed() < timeout) {
				QEventLoop loop;
				QTimer::singleShot(25, &loop, &QEventLoop::quit);
				loop.exec();
			}
			return p();
		};
		if (!wait([&] { return managed.ready() || !managed.running(); }, 45000) || !managed.ready())
			return 16;
		auto target = managed.target();
		soma::LlamaClient llama;
		QString answer, error;
		bool done = false;
		auto prompt = soma::inspection_prompt("Is the selected microphone muted? Reply only MUTED or UNMUTED.",
						      *snap, QJsonObject{{"streaming", false}});
		if (!llama.chat(
			    target->port, target->model, prompt,
			    [&](QString text, QString failure) {
				    answer = text;
				    error = failure;
				    done = true;
			    },
			    target->key, 64) ||
		    !wait([&] { return done; }, 90000))
			return 17;
		fprintf(stderr, "Actual read-only model answer: %s; error: %s\n", qPrintable(answer),
			qPrintable(error));
		if (!error.isEmpty() || !answer.contains("MUTED", Qt::CaseInsensitive) ||
		    answer.contains("UNMUTED", Qt::CaseInsensitive) || !obs_source_muted(source))
			return 18;
		managed.shutdown();
	}
	// Public scene relationships, duplicate placements, group-local transforms,
	// filter chain order and mixer metadata are native readbacks.
	auto *other = obs_source_create("soma.inspect.filter", "Second filter", nullptr, nullptr);
	if (!other)
		return 20;
	obs_source_filter_add(source, other);
	{
		soma::InspectionTarget secondFilter;
		for (const auto &r : soma::inspection_catalog().rows)
			if (r.name == "Second filter")
				secondFilter = r;
		auto secondSnap = soma::inspect_target(secondFilter);
		auto firstSnap = soma::inspect_target(filterTarget);
		if (secondFilter.uuid.isEmpty() || !secondSnap || !firstSnap ||
		    secondSnap->value("filter_target").toObject().value("name").toString() != "Fixture filter" ||
		    secondSnap->value("filter_target").toObject().value("source_type").toString() !=
			    "soma.inspect.filter" ||
		    firstSnap->value("filter_target").toObject().value("name").toString() != "Visible microphone")
			return 200;
	}
	obs_source_set_audio_mixers(source, 5);
	obs_source_set_sync_offset(source, 12000000);
	auto *group = obs_scene_add_group(scene, "Nested fixture");
	auto *groupScene = group ? obs_sceneitem_group_get_scene(group) : nullptr;
	auto *nested = groupScene ? obs_scene_add(groupScene, source) : nullptr;
	if (!nested)
		return 21;
	obs_sceneitem_set_visible(group, false);
	vec2 position{};
	vec2_set(&position, 12, 34);
	obs_sceneitem_set_pos(nested, &position);
	obs_sceneitem_set_locked(nested, true);
	auto richer = soma::inspect_target(selected);
	if (!richer)
		return 22;
	auto placements = richer->value("placements").toArray();
	auto filters = richer->value("filters").toArray();
	if (placements.size() != 3 || filters.size() != 2 || richer->value("audio_mix_mask").toInt() != 5 ||
	    richer->value("sync_offset_ns").toString() != "12000000")
		return 23;
	bool nestedFound = false;
	for (auto value : placements) {
		auto row = value.toObject();
		if (row.value("owner").toString() == "Nested fixture") {
			auto transform = row.value("transform").toObject();
			nestedFound = row.value("visible").toBool() && !row.value("group_chain_visible").toBool() &&
				      row.value("locked").toBool() && transform.isEmpty();
		}
	}
	if (!nestedFound || filters.at(0).toObject().value("enumeration_index").toInt(-1) != 0 ||
	    filters.at(1).toObject().value("enumeration_index").toInt(-1) != 1)
		return 24;
	auto *privateItem = obs_scene_add(scene, priv);
	if (!privateItem)
		return 27;
	auto expanded = soma::inspect_target(sceneTarget);
	if (!expanded || expanded->value("items").toArray().size() != 4 ||
	    !expanded->value("possibly_truncated").toBool() ||
	    QJsonDocument(*expanded).toJson().contains("Private microphone"))
		return 25;
	const auto readsBeforeQuick = propertyReads;
	const auto quick = soma::quick_program_review(sceneTarget.uuid);
	if (!quick.contains("Program: Fixture scene") ||
	    !quick.contains("Hidden by group · Nested fixture / Visible microphone") ||
	    !quick.contains("Some placements may be omitted.") || quick.contains("Private microphone") ||
	    quick.contains("SECRET_FIXTURE_VALUE") || propertyReads != readsBeforeQuick ||
	    !soma::quick_program_review("not-a-scene").isEmpty() ||
	    !soma::quick_program_review(selected.uuid).isEmpty())
		return 98;
	QVector<obs_sceneitem_t *> extras;
	for (int i = 0; i < 14; ++i) {
		auto *extra = obs_scene_add(scene, source);
		if (!extra)
			return 99;
		extras.append(extra);
	}
	const auto capped = soma::quick_program_review(sceneTarget.uuid);
	for (auto *extra : extras)
		obs_sceneitem_remove(extra);
	if (capped.count(" · ") != 12 || !capped.contains("Some placements may be omitted."))
		return 99;
	auto perf = soma::inspection_performance();
	if (perf.value("video_available").toBool() || !perf.value("audio_available").toBool() ||
	    perf.value("sample_rate_hz").toInt() != 48000)
		return 26;
	// A provider status is a bounded projection, never arbitrary error text.
	proc_handler_add(
		obs_source_get_proc_handler(filter),
		"void sight_inference_status_v1(out string phase,out string backend,out string health,out string error,out int successes,out int failures,out float last_ms)",
		[](void *, calldata_t *c) {
			calldata_set_string(c, "phase", "loaded");
			calldata_set_string(c, "health", "slow");
			calldata_set_string(c, "backend", "CPU");
			calldata_set_string(c, "error", "PRIVATE_ERROR_PATH");
			calldata_set_int(c, "successes", 8);
			calldata_set_int(c, "failures", 2);
			calldata_set_float(c, "last_ms", 12.5);
		},
		nullptr);
	auto health = soma::provider_health(filter);
	if (health.value("health") != "slow" || health.value("successes").toInt() != 8 ||
	    QJsonDocument(health).toJson().contains("PRIVATE_ERROR_PATH"))
		return 28;
	// Retro provider health is bounded, typed, and never exposes arbitrary JSON.
	info.id = "obs_retro_effects_filter";
	obs_register_source(&info);
	auto *retro = obs_source_create(info.id, "Retro health fixture", nullptr, nullptr);
	if (!retro)
		return 121;
	obs_source_filter_add(source, retro);
	if (soma::provider_health(retro).value("supported").toBool())
		return 122;
	QByteArray retroJson =
		R"({"version":1,"effect":5,"busy":false,"completed":2,"cancelled":0,"rejected":1,"worker":{"kind":"diffusion","sample_frame":12,"submitted":10,"completed":9,"consumed":8,"stale":1,"dropped":2,"errors":0,"pending":1,"max_pending":1,"running":false,"ready":true,"processing_ms":10.25,"last_processing_ms":1.25,"private":"SECRET_PATH"},"private":"SECRET_PATH"})";
	proc_handler_add(
		obs_source_get_proc_handler(retro), "void retro_get_telemetry(out string json)",
		[](void *data, calldata_t *c) {
			calldata_set_string(c, "json", static_cast<QByteArray *>(data)->constData());
		},
		&retroJson);
	auto rh = soma::provider_health(retro);
	auto rw = rh.value("worker").toObject();
	if (!rh.value("supported").toBool() || rh.value("effect").toInt() != 5 || rw.value("kind") != "diffusion" ||
	    rw.value("consumed").toInt() != 8 || rw.value("processing_ms").toDouble() != 10.25 ||
	    QJsonDocument(rh).toJson().contains("SECRET"))
		return 123;
	for (const auto &bad : {QByteArray("{"), QByteArray(R"({"version":2,"effect":5})"), QByteArray(16385, 'x')}) {
		retroJson = bad;
		if (soma::provider_health(retro).value("supported").toBool())
			return 124;
	}
	retroJson =
		R"({"version":1,"effect":10,"busy":true,"worker":{"kind":"diffusion","pending":3,"processing_ms":-1}})";
	rh = soma::provider_health(retro);
	if (!rh.value("supported").toBool() || rh.contains("worker"))
		return 125;
	obs_source_filter_remove(source, retro);
	obs_source_release(retro);
	// libobs calldata getters do not type-check same-size values.
	// STT inference_ms is int64, unlike DDSP's float.
	info.id = "lll.sound.stt_filter";
	obs_register_source(&info);
	auto *stt = obs_source_create(info.id, "STT health fixture", nullptr, nullptr);
	if (!stt)
		return 34;
	obs_source_filter_add(source, stt);
	proc_handler_add(
		obs_source_get_proc_handler(stt),
		"void sound_stt_read_v2(out string status,out string text,out bool available,out int inference_ms,out int dropped_samples)",
		[](void *, calldata_t *c) {
			calldata_set_string(c, "status", "model_error");
			calldata_set_string(c, "text", "PRIVATE_TRANSCRIPT");
			calldata_set_bool(c, "available", false);
			calldata_set_int(c, "inference_ms", 3264);
			calldata_set_int(c, "dropped_samples", 17);
		},
		nullptr);
	auto sh = soma::provider_health(stt);
	if (sh.value("inference_ms").toDouble() != 3264 || sh.value("status") != "model_error" ||
	    sh.value("transcript_available").toBool(true) || QJsonDocument(sh).toJson().contains("PRIVATE_TRANSCRIPT"))
		return 35;
	obs_source_filter_remove(source, stt);
	obs_source_release(stt);
	info.id = "streaming_media_youtube";
	info.type = OBS_SOURCE_TYPE_INPUT;
	obs_register_source(&info);
	auto *media = obs_source_create(info.id, "Decoder health fixture", nullptr, nullptr);
	if (!media)
		return 36;
	long long age = 100;
	proc_handler_add(
		obs_source_get_proc_handler(media),
		"void streaming_media_playback_health_v1(out string phase,out int sampleAgeMs,out int progressAgeMs,out int recoveryAttempts)",
		[](void *p, calldata_t *c) {
			calldata_set_string(c, "phase", "clock_stalled");
			calldata_set_int(c, "sampleAgeMs", *static_cast<long long *>(p));
			calldata_set_int(c, "progressAgeMs", 6500);
			calldata_set_int(c, "recoveryAttempts", 1);
		},
		&age);
	proc_handler_add(
		obs_source_get_proc_handler(media),
		"void streaming_media_audio_health_v1(out int queuedUs,out int overflowDrops)",
		[](void *, calldata_t *c) {
			calldata_set_int(c, "queuedUs", 24000);
			calldata_set_int(c, "overflowDrops", 3);
		},
		nullptr);
	auto mh = soma::provider_health(media);
	if (mh.value("phase") != "clock_stalled" || !mh.value("playback_sample_fresh").toBool() ||
	    mh.value("overflowDrops").toInt() != 3 || mh.value("queuedUs").toInt() != 24000)
		return 37;
	if (mh.contains("buffering"))
		return 95; // Older provider: no capability inferred.
	struct BufferSample {
		long long episodes, observed, current, age;
		bool missing;
	};
	BufferSample buffer{3, 5800, 2400, 100, false};
	proc_handler_add(
		obs_source_get_proc_handler(media),
		"void streaming_media_buffering_health_v1(out int episodes,out int observedMs,out int currentMs,out int sampleAgeMs)",
		[](void *p, calldata_t *c) {
			auto &b = *static_cast<BufferSample *>(p);
			calldata_set_int(c, "episodes", b.episodes);
			calldata_set_int(c, "observedMs", b.observed);
			if (!b.missing)
				calldata_set_int(c, "currentMs", b.current);
			calldata_set_int(c, "sampleAgeMs", b.age);
		},
		&buffer);
	auto bh = [&] {
		return soma::provider_health(media).value("buffering").toObject();
	};
	auto reading = bh();
	if (reading.value("status") != "observed" || reading.value("episodes").toInt() != 3 ||
	    reading.value("observedMs").toInt() != 5800 || reading.value("currentMs").toInt() != 2400 ||
	    reading.value("sampleAgeMs").toInt() != 100)
		return 96;
	buffer.current = -1;
	reading = bh();
	if (reading.value("status") != "observed" || reading.contains("currentMs"))
		return 97;
	for (auto bad : {BufferSample{3, 5800, 2400, 2001, false}, BufferSample{-1, -1, -1, -1, false},
			 BufferSample{3, 5800, 5801, 100, false}, BufferSample{0, 1, -1, 100, false},
			 BufferSample{3, 5800, -2, 100, false}, BufferSample{3, 5800, 0, 100, true}}) {
		buffer = bad;
		reading = bh();
		if (reading.value("status") != "unavailable" || reading.contains("episodes") ||
		    reading.contains("observedMs") || reading.contains("currentMs"))
			return 98;
	}
	buffer = {0, 0, -1, 0, false};
	reading = bh();
	if (reading.value("status") != "observed" || reading.value("episodes").toInt(-1) != 0)
		return 99;
	age = 2100;
	mh = soma::provider_health(media);
	if (mh.value("phase") != "unknown" || mh.value("playback_sample_fresh").toBool(true))
		return 38;
	obs_source_release(media);
	auto noHealth = soma::provider_health(source);
	if (noHealth.value("supported").toBool())
		return 29;
	soma::PerformanceDelta delta;
	auto sample = [](int total, int lag) {
		return QJsonObject{{"video_available", true},
				   {"render_total_frames", total},
				   {"render_lagged_frames", lag},
				   {"video_total_frames", total},
				   {"video_skipped_frames", lag}};
	};
	if (!delta.sample(sample(100, 5), 1000).isEmpty())
		return 30;
	auto change = delta.sample(sample(160, 7), 2000);
	if (change.value("render_lagged_frames").toInt(-1) != 2 ||
	    change.value("render_total_frames").toInt(-1) != 60 || change.value("interval_ms").toInt() != 1000)
		return 31;
	if (!delta.sample(sample(3, 0), 3000).isEmpty() || !delta.sample(sample(4, 0), 10000).isEmpty())
		return 32;
	delta.reset();
	if (!delta.sample(sample(5, 0), 11000).isEmpty())
		return 33;
	// Actual OBS source audio callback, not a manually invoked receiver.
	soma::AudioEvidence capture;
	obs_source_set_muted(source, false);
	if (capture.start(soma::inspection_identity(priv)) || capture.start(filterTarget))
		return 40;
	if (!capture.start(selected))
		return 41;
	float samples[480];
	std::fill_n(samples, 480, 0.25f);
	obs_source_audio packet{};
	packet.data[0] = packet.data[1] = reinterpret_cast<const uint8_t *>(samples);
	packet.frames = 480;
	packet.samples_per_sec = 48000;
	packet.speakers = SPEAKERS_STEREO;
	packet.format = AUDIO_FORMAT_FLOAT_PLANAR;
	const auto base = os_gettime_ns();
	for (int i = 0; i < 210 && !capture.complete(); ++i) {
		packet.timestamp = base + uint64_t(i) * 10000000;
		obs_source_output_audio(source, &packet);
	}
	auto wav = capture.take();
	if (wav.size() != 64044 || wav.mid(8, 4) != "WAVE" || wav.mid(44, 2) != QByteArray::fromHex("0020"))
		return 42;
	if (capture.running() || !capture.start(selected))
		return 43;
	capture.stop();
	if (capture.running() || !capture.take().isEmpty())
		return 44;
	obs_source_set_muted(source, true);
	if (capture.start(selected))
		return 45;
	obs_source_filter_remove(source, other);
	obs_source_release(other);
	obs_source_filter_remove(source, filter);
	if (soma::inspect_target(filterTarget) ||
	    !soma::inspection_provider_health(filterTarget).value("target_missing").toBool())
		return 12;
	obs_source_set_name(source, "Renamed");
	if (soma::inspect_target(selected))
		return 13;
	cfg = obs_source_get_settings(source);
	bool preserved = std::string(obs_data_get_string(cfg, "api_token")) == "SECRET_FIXTURE_VALUE" &&
			 obs_data_get_double(cfg, "gain") == 1.7;
	obs_data_release(cfg);
	if (!preserved || !obs_source_muted(source))
		return 14;
	obs_sceneitem_remove(privateItem);
	obs_sceneitem_remove(nested);
	obs_sceneitem_remove(group);
	obs_sceneitem_remove(item1);
	obs_sceneitem_remove(item2);
	obs_scene_release(scene);
	obs_source_release(filter);
	obs_source_release(priv);
	obs_source_release(source);
	obs_wait_for_destroy_queue();
	obs_shutdown();
	puts("Read-only native inspection: exact identity, private exclusion, metadata only, duplicate items, detached filter rejection PASS");
}
