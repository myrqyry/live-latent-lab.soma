// Optional real-provider qualification. No source settings are changed by
// Soma's client; this test constructs its own isolated sources.
#include "soma/creative-client.hpp"
#include <obs-module.h>
#include <graphics/graphics.h>
#include <vector>
#include <algorithm>
#include <QCoreApplication>
#include <atomic>
#include <chrono>
#include <thread>
#include <cmath>
#include <cstdio>
using namespace std::chrono_literals;
static void capture(void *opaque, obs_source_t *, const audio_data *data, bool)
{
	auto &count = *static_cast<std::atomic<uint64_t> *>(opaque);
	const auto *samples = reinterpret_cast<const float *>(data->data[0]);
	if (samples)
		for (unsigned i = 0; i < data->frames; ++i)
			if (std::isfinite(samples[i]) && std::abs(samples[i]) > .001f)
				++count;
}
static bool load(const char *module, const char *data)
{
	obs_module_t *m = nullptr;
	return obs_open_module(&m, module, data) == MODULE_SUCCESS && obs_init_module(m);
}
static std::vector<uint8_t> pixels(obs_source_t *source)
{
	const unsigned w = obs_source_get_width(source), h = obs_source_get_height(source);
	if (w != 128 || h != 128)
		return {};
	std::vector<uint8_t> result;
	obs_enter_graphics();
	auto *target = gs_texrender_create(GS_RGBA, GS_ZS_NONE);
	auto *stage = gs_stagesurface_create(w, h, GS_RGBA);
	if (target && stage && gs_texrender_begin(target, w, h)) {
		gs_projection_push();
		gs_matrix_push();
		gs_matrix_identity();
		gs_ortho(0, float(w), 0, float(h), -100, 100);
		obs_source_video_render(source);
		gs_matrix_pop();
		gs_projection_pop();
		gs_texrender_end(target);
		gs_stage_texture(stage, gs_texrender_get_texture(target));
		uint8_t *data = nullptr;
		uint32_t stride = 0;
		if (gs_stagesurface_map(stage, &data, &stride)) {
			if (stride >= w * 4) {
				result.resize(w * h * 4);
				for (unsigned y = 0; y < h; ++y)
					std::memcpy(result.data() + y * w * 4, data + y * stride, w * 4);
			}
			gs_stagesurface_unmap(stage);
		}
	}
	if (stage)
		gs_stagesurface_destroy(stage);
	if (target)
		gs_texrender_destroy(target);
	obs_leave_graphics();
	return result;
}
int main(int argc, char **argv)
{
	QCoreApplication app(argc, argv);
	if (argc != 5 || !obs_startup("en-US", std::getenv("SOMA_PROBE_CONFIG_ROOT"), nullptr))
		return 1;
	obs_audio_info ai{};
	ai.samples_per_sec = 48000;
	ai.speakers = SPEAKERS_STEREO;
	if (!obs_reset_audio(&ai))
		return 2;
	obs_video_info video{};
	video.graphics_module = "libobs-opengl";
	video.fps_num = 30;
	video.fps_den = 1;
	video.base_width = video.output_width = 320;
	video.base_height = video.output_height = 240;
	video.output_format = VIDEO_FORMAT_RGBA;
	video.colorspace = VIDEO_CS_DEFAULT;
	video.range = VIDEO_RANGE_DEFAULT;
	video.scale_type = OBS_SCALE_DISABLE;
	if (obs_reset_video(&video) != OBS_VIDEO_SUCCESS)
		return 3;
	if (!load(argv[1], argv[2]) || !load(argv[3], argv[4]))
		return 4;
	auto *cfg = obs_data_create();
	obs_data_set_string(cfg, "backend", "piper");
	obs_data_set_string(cfg, "voice_piper", "en_US-amy-low");
	obs_data_set_string(cfg, "speech_input", "plugin");
	auto *tts = obs_source_create("lll.sound.tts_source", "Soma speech fixture", cfg, nullptr);
	obs_data_release(cfg);
	cfg = obs_data_create();
	obs_data_set_string(cfg, "prompt", "Local fixture, do not load weights");
	auto *image = obs_source_create("lll.sight.generator", "Soma image fixture", cfg, nullptr);
	obs_data_release(cfg);
	if (!tts || !image)
		return 5;
	const auto rows = soma::creative_targets();
	soma::CreativeTarget speech, generator;
	for (const auto &row : rows) {
		if (row.name == "Soma speech fixture")
			speech = row;
		if (row.name == "Soma image fixture")
			generator = row;
	}
	std::atomic<uint64_t> nonzero{0};
	obs_source_add_audio_capture_callback(tts, capture, &nonzero);
	obs_set_output_source(1, tts);
	obs_source_set_audio_mixers(tts, 1);
	obs_source_set_audio_active(tts, true);
	std::this_thread::sleep_for(350ms);
	const auto speechReply = soma::creative_speak_ticket(speech, "A local Soma speech test.");
	bool audioOk = speechReply.outcome == "accepted" && speechReply.request > 0;
	for (int i = 0; audioOk && i < 400; ++i) {
		const auto state = soma::creative_status(speech);
		if (state.failed) {
			audioOk = false;
			break;
		}
		if (state.completed == 1 && nonzero.load() > 0)
			break;
		std::this_thread::sleep_for(50ms);
	}
	audioOk = audioOk && soma::creative_status(speech).completed == 1 && nonzero.load() > 0 &&
		  soma::creative_request_status(speech, speechReply.request) == "audio_submitted";
	auto cancelled1 = soma::creative_speak_ticket(speech, "One queued phrase to cancel.");
	auto cancelled2 = soma::creative_speak_ticket(speech, "Another queued phrase to cancel.");
	obs_source_set_enabled(tts, false);
	audioOk = audioOk && cancelled1.request > 0 && cancelled2.request > cancelled1.request &&
		  soma::creative_request_status(speech, cancelled1.request) == "cancelled" &&
		  soma::creative_request_status(speech, cancelled2.request) == "cancelled" &&
		  soma::creative_request_status(speech, speechReply.request) == "audio_submitted";
	obs_source_set_enabled(tts, true);
	cfg = obs_source_get_settings(tts);
	obs_data_set_string(cfg, "voice_piper", "invalid-fixture-voice");
	obs_source_update(tts, cfg);
	obs_data_release(cfg);
	auto failure = soma::creative_speak_ticket(speech, "This voice is unavailable.");
	for (int i = 0;
	     i < 100 && failure.request > 0 && soma::creative_request_status(speech, failure.request) != "failed"; ++i)
		std::this_thread::sleep_for(50ms);
	audioOk = audioOk && failure.request > 0 &&
		  soma::creative_request_status(speech, failure.request) == "failed" &&
		  soma::creative_request_status(speech, speechReply.request) == "audio_submitted";
	printf("Soma -> Sound: individual speech completion/cancel/failure and retention=%d\n", audioOk);
	cfg = obs_source_get_settings(tts);
	obs_data_set_string(cfg, "backend", "edge");
	obs_data_set_bool(cfg, "stt_allow_cloud", true);
	obs_source_update(tts, cfg);
	obs_data_release(cfg);
	const bool cloudBlocked =
		!soma::creative_status(speech).available &&
		!soma::creative_speak_ticket(speech, "Never send this to cloud.").outcome.startsWith("accepted");
	const auto state = soma::creative_status(generator);
	// No model path is configured: verify real command admission/stop, not pixels.
	const bool imageOk = state.connected && state.actions.contains("start") && state.actions.contains("stop") &&
			     soma::creative_action(generator, "start") == "accepted" &&
			     soma::creative_action(generator, "stop") == "accepted";
	const auto after = soma::creative_status(generator);
	bool promptOk = true;
	if (const auto model = qEnvironmentVariable("SOMA_SIGHT_MODEL"); !model.isEmpty()) {
		cfg = obs_source_get_settings(image);
		obs_data_set_string(cfg, "model_path", model.toUtf8().constData());
		obs_data_set_string(cfg, "device", "cpu");
		obs_data_set_string(cfg, "taesd_path", qEnvironmentVariable("SOMA_SIGHT_TAE").toUtf8().constData());
		obs_data_set_string(cfg, "sampler_name", "lcm");
		obs_data_set_string(cfg, "scheduler_name", "lcm");
		obs_data_set_int(cfg, "width", 128);
		obs_data_set_int(cfg, "height", 128);
		obs_data_set_int(cfg, "steps", 1);
		obs_data_set_int(cfg, "seed", 42);
		obs_data_set_double(cfg, "cfg_scale", 1.);
		obs_data_set_bool(cfg, "allow_external_prompt", true);
		obs_source_update(image, cfg);
		obs_data_release(cfg);
		obs_set_output_source(0, image);
		std::this_thread::sleep_for(250ms);
		qint64 prior = 0;
		auto generate = [&](const QString &prompt) {
			const auto result = soma::creative_prompt(generator, prompt);
			if (result.outcome != "accepted" || result.request <= 0) {
				fprintf(stderr, "Prompt refused: %s\n", qPrintable(result.outcome));
				return std::vector<uint8_t>{};
			}
			for (int i = 0; i < 1000; ++i) {
				const auto now = soma::creative_status(generator);
				if (!now.running) {
					if (now.frames != 1 ||
					    soma::creative_request_status(generator, result.request) !=
						    "image_published" ||
					    (prior &&
					     soma::creative_request_status(generator, prior) != "image_published")) {
						fprintf(stderr, "Prompt failed: %s\n", qPrintable(now.status));
						return std::vector<uint8_t>{};
					}
					std::this_thread::sleep_for(300ms);
					prior = result.request;
					return pixels(image);
				}
				std::this_thread::sleep_for(100ms);
			}
			soma::creative_action(generator, "stop");
			return std::vector<uint8_t>{};
		};
		auto first = generate("A red flower in a green garden, bright illustration");
		auto second = generate("A blue sailboat on a calm ocean, bright illustration");
		cfg = obs_source_get_settings(image);
		const bool unchanged = QString::fromUtf8(obs_data_get_string(cfg, "prompt")) ==
				       "Local fixture, do not load weights";
		obs_data_release(cfg);
		auto valid = [](const std::vector<uint8_t> &rgba) {
			if (rgba.size() != 128 * 128 * 4)
				return false;
			unsigned low = 255, high = 0, opaque = 0;
			for (size_t i = 0; i < rgba.size(); i += 4) {
				low = std::min(low, unsigned(rgba[i]));
				high = std::max(high, unsigned(rgba[i]));
				opaque += rgba[i + 3] == 255;
			}
			return high > low + 20 && opaque > 128 * 128 / 2;
		};
		promptOk = valid(first) && valid(second) && first != second && unchanged;
		auto cancelled = soma::creative_prompt(generator, "Cancel this request");
		promptOk = promptOk && cancelled.request > 0 &&
			   soma::creative_action(generator, "stop") == "accepted" &&
			   soma::creative_request_status(generator, cancelled.request) == "cancelled" &&
			   soma::creative_request_status(generator, prior) == "image_published";
		cfg = obs_source_get_settings(image);
		obs_data_set_string(cfg, "model_path", "/nonexistent/soma-test-model.gguf");
		obs_source_update(image, cfg);
		obs_data_release(cfg);
		auto failed = soma::creative_prompt(generator, "Missing model");
		for (int i = 0; failed.request > 0 && i < 150 &&
				soma::creative_request_status(generator, failed.request) != "failed";
		     ++i)
			std::this_thread::sleep_for(100ms);
		promptOk = promptOk && failed.request > 0 &&
			   soma::creative_request_status(generator, failed.request) == "failed";
		printf("Soma -> Sight: ticket completion/cancel/failure and prior retention=%d\n", promptOk);
		printf("Soma -> Sight: actual prompt renders=%d distinct=%d original settings unchanged=%d\n",
		       valid(first) && valid(second), first != second, unchanged);
		obs_set_output_source(0, nullptr);
	}
	printf("Soma -> Sound: actual Piper audio=%d nonzero=%llu, cloud blocked=%d\n", audioOk,
	       static_cast<unsigned long long>(nonzero.load()), cloudBlocked);
	printf("Soma -> Sight: actual start/stop admission=%d, status=%s frames=%lld\n", imageOk,
	       qPrintable(after.status), static_cast<long long>(after.frames));
	bool musicOk = true;
	if (const auto models = qEnvironmentVariable("SOMA_SOUND_MODELS"); !models.isEmpty()) {
		cfg = obs_data_create();
		obs_data_set_string(cfg, "models_dir", models.toUtf8().constData());
		obs_data_set_string(cfg, "prompt", "Original audio prompt");
		obs_data_set_string(cfg, "device", qEnvironmentVariableIsSet("SOMA_PROBE_GPU") ? "auto" : "cpu");
		obs_data_set_double(cfg, "duration", 2.);
		obs_data_set_int(cfg, "seed", 42);
		obs_data_set_bool(cfg, "allow_external_prompt", true);
		auto *music = obs_source_create("lll.sound.audio_diffusion_source", "Soma music fixture", cfg, nullptr);
		obs_data_release(cfg);
		if (!music)
			return 7;
		soma::CreativeTarget dest;
		for (const auto &row : soma::creative_targets())
			if (row.name == "Soma music fixture")
				dest = row;
		std::atomic<uint64_t> samples{0};
		obs_source_add_audio_capture_callback(music, capture, &samples);
		obs_set_output_source(2, music);
		obs_source_set_audio_mixers(music, 1);
		obs_source_set_audio_active(music, true);
		std::this_thread::sleep_for(350ms);
		auto submitted =
			soma::creative_prompt(dest, "Mellow instrumental toy keyboard, soft drums, bedroom pop");
		const bool admitted = submitted.outcome == "accepted" && submitted.request > 0;
		for (int i = 0; admitted && i < 1200; ++i) {
			const auto now = soma::creative_status(dest);
			if (now.failed || now.played >= 1)
				break;
			std::this_thread::sleep_for(100ms);
		}
		const auto now = soma::creative_status(dest);
		cfg = obs_source_get_settings(music);
		const bool unchanged = QString::fromUtf8(obs_data_get_string(cfg, "prompt")) == "Original audio prompt";
		obs_data_release(cfg);
		musicOk = admitted && now.completed == 1 && now.played == 1 && !now.failed && samples.load() > 1000 &&
			  unchanged && soma::creative_request_status(dest, submitted.request) == "audio_submitted";
		printf("Soma -> Sound: actual music synthesis/playback=%d nonzero=%llu saved prompt unchanged=%d status=%s\n",
		       musicOk, static_cast<unsigned long long>(samples.load()), unchanged, qPrintable(now.status));
		auto cancelled = soma::creative_prompt(dest, "Cancel this clip");
		obs_source_set_enabled(music, false);
		musicOk = musicOk && cancelled.request > 0 &&
			  soma::creative_request_status(dest, cancelled.request) == "cancelled" &&
			  soma::creative_request_status(dest, submitted.request) == "audio_submitted";
		obs_source_set_enabled(music, true);
		cfg = obs_source_get_settings(music);
		obs_data_set_string(cfg, "models_dir", "/nonexistent/soma-test-audio-model");
		obs_source_update(music, cfg);
		obs_data_release(cfg);
		for (int i = 0; i < 100 && !soma::creative_status(dest).promptAvailable; ++i)
			std::this_thread::sleep_for(100ms);
		auto failed = soma::creative_prompt(dest, "Missing model");
		for (int i = 0;
		     i < 150 && failed.request > 0 && soma::creative_request_status(dest, failed.request) != "failed";
		     ++i)
			std::this_thread::sleep_for(100ms);
		musicOk = musicOk && failed.request > 0 &&
			  soma::creative_request_status(dest, failed.request) == "failed";
		printf("Soma -> Sound: ticket completion/cancel/failure and prior retention=%d\n", musicOk);
		obs_source_remove_audio_capture_callback(music, capture, &samples);
		obs_set_output_source(2, nullptr);
		obs_source_release(music);
	}
	obs_source_remove_audio_capture_callback(tts, capture, &nonzero);
	obs_set_output_source(1, nullptr);
	obs_source_release(tts);
	obs_source_release(image);
	obs_shutdown();
	return audioOk && cloudBlocked && imageOk && !after.running && promptOk && musicOk ? 0 : 6;
}
