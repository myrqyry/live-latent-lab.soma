// Independent native consumer, actual local OBS provider modules and fixtures.
#include "soma/synapse.hpp"
#include "soma/obs-inspection.hpp"
#include "soma/agent-events.hpp"
#include "soma/event-prompt.hpp"
#include <obs-module.h>
#include <graphics/graphics.h>
#include <util/platform.h>
#include <QApplication>
#include <QCoreApplication>
#include <QImage>
#include <atomic>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QTimer>
#include <chrono>
#include <thread>
#include <fstream>
#include <mutex>
#include <cstdio>
using namespace std::chrono_literals;
static std::mutex uiMutex;
static std::vector<std::pair<obs_task_t, void *>> tasks;
static void queue(obs_task_t task, void *ptr, bool wait)
{
	if (wait) {
		std::abort();
	}
	std::lock_guard lock(uiMutex);
	tasks.emplace_back(task, ptr);
}
static void pump()
{
	std::vector<std::pair<obs_task_t, void *>> batch;
	{
		std::lock_guard lock(uiMutex);
		batch.swap(tasks);
	}
	for (auto &p : batch)
		p.first(p.second);
	QCoreApplication::processEvents(QEventLoop::AllEvents, 5);
}
static bool load(const char *bin, const char *data)
{
	obs_module_t *m = nullptr;
	return obs_open_module(&m, bin, data) == MODULE_SUCCESS && obs_init_module(m);
}
template<class F> static bool wait(F fn, int ms)
{
	QElapsedTimer age;
	age.start();
	while (age.elapsed() < ms) {
		pump();
		if (fn())
			return true;
		std::this_thread::sleep_for(30ms);
	}
	return false;
}
static std::optional<soma::Endpoint> endpoint(soma::Family family, const std::string &kind)
{
	auto inventory = soma::discover();
	const auto &rows = family == soma::Family::Sight ? inventory.sight.rows : inventory.sound.rows;
	for (auto &r : rows)
		if (r.kind == kind && r.enabled && !r.ambiguous)
			return r;
	return {};
}
struct CameraFixture {
	gs_texture_t *portrait = nullptr, *blank = nullptr;
};
static std::atomic<bool> blankFrame{false};
static const char *cameraName(void *)
{
	return "Soma controlled camera";
}
static uint32_t cameraSize(void *)
{
	return 512;
}
static void *cameraCreate(obs_data_t *cfg, obs_source_t *)
{
	QImage image(QString::fromUtf8(obs_data_get_string(cfg, "file")));
	if (image.width() != 512 || image.height() != 512)
		return nullptr;
	image = image.convertToFormat(QImage::Format_RGBA8888);
	QImage blank(512, 512, QImage::Format_RGBA8888);
	blank.fill(Qt::gray);
	auto *p = new CameraFixture;
	const uint8_t *a = image.constBits(), *b = blank.constBits();
	obs_enter_graphics();
	p->portrait = gs_texture_create(512, 512, GS_RGBA, 1, &a, 0);
	p->blank = gs_texture_create(512, 512, GS_RGBA, 1, &b, 0);
	obs_leave_graphics();
	return p;
}
static void cameraDestroy(void *opaque)
{
	auto *p = static_cast<CameraFixture *>(opaque);
	obs_enter_graphics();
	if (p->portrait)
		gs_texture_destroy(p->portrait);
	if (p->blank)
		gs_texture_destroy(p->blank);
	obs_leave_graphics();
	delete p;
}
static void cameraRender(void *opaque, gs_effect_t *)
{
	auto *p = static_cast<CameraFixture *>(opaque);
	auto *t = blankFrame.load() ? p->blank : p->portrait;
	if (t)
		obs_source_draw(t, 0, 0, 512, 512, false);
}
// Optional actual local model qualification on the same background lane
// used by Agents. Input is the actual gate result, not fabricated text.
struct SuggestionProbe {
	bool enabled = !qEnvironmentVariableIsEmpty("SOMA_PROBE_LLAMA") ||
		       !qEnvironmentVariableIsEmpty("SOMA_PROBE_GGUF");
	bool ready = false, submitted = false, done = false;
	QString answer, error;
	bool start(soma::Synapse &runtime)
	{
		if (!enabled)
			return true;
		if (!runtime.startManaged({qEnvironmentVariable("SOMA_PROBE_LLAMA"),
					   qEnvironmentVariable("SOMA_PROBE_GGUF"), 0, 2048, 2, true}))
			return false;
		ready = wait([&] { return runtime.managed().ready() || !runtime.managed().running(); }, 45000) &&
			runtime.managed().ready();
		return ready;
	}
	void submit(soma::Synapse &runtime, const QJsonObject &event)
	{
		if (!enabled || !ready || submitted)
			return;
		const auto prompt = soma::sensory_prompt(event);
		soma::AgentProfile agent{
			"fixture",
			"Producer",
			"Give one specific practical suggestion about the observed signal. Address the broadcaster. Do not claim any action has occurred.",
			{}};
		submitted = runtime.suggestManagedMessages(
			soma::AgentConversation{}.messages(agent, prompt),
			[this](QString t, QString e) {
				answer = t;
				error = e;
				done = true;
			},
			128);
		fprintf(stderr, "Actual sensory prompt: %s\n", qPrintable(prompt));
	}
	bool result(const QStringList &terms)
	{
		if (!enabled)
			return true;
		const bool received = submitted && wait([&] { return done; }, 45000) && error.isEmpty() &&
				      !answer.trimmed().isEmpty();
		bool topic = false;
		for (const auto &term : terms)
			topic = topic || answer.contains(term, Qt::CaseInsensitive);
		fprintf(stderr, "Actual sensory suggestion: %s / %s\n", qPrintable(answer), qPrintable(error));
		printf("SOMA_SUGGESTION_REAL ready=%d submitted=%d received=%d topic=%d\n", ready, submitted, received,
		       topic);
		return received && topic;
	}
};
static bool sight(char **argv, bool strictTransition)
{
	if (!load(argv[2], argv[3]))
		return false;
	obs_source_info info{};
	info.id = "soma_camera_fixture";
	info.type = OBS_SOURCE_TYPE_INPUT;
	info.output_flags = OBS_SOURCE_VIDEO;
	info.get_name = cameraName;
	info.create = cameraCreate;
	info.destroy = cameraDestroy;
	info.get_width = cameraSize;
	info.get_height = cameraSize;
	info.video_render = cameraRender;
	obs_register_source(&info);
	auto *cfg = obs_data_create();
	obs_data_set_string(cfg, "file", argv[4]);
	auto *image = obs_source_create(info.id, "Soma camera fixture", cfg, nullptr);
	obs_data_release(cfg);
	cfg = obs_data_create();
	obs_data_set_string(cfg, "model_path", argv[5]);
	obs_data_set_string(cfg, "mediapipe_runtime", argv[6]);
	obs_data_set_string(cfg, "signal_channel", "soma-face-fixture");
	obs_data_set_bool(cfg, "draw_overlay", false);
	obs_data_set_int(cfg, "inference_edge", 512);
	obs_data_set_int(cfg, "inference_cadence", 1);
	auto *face = obs_source_create("lll.sight.face_motion_filter", "Soma face producer", cfg, nullptr);
	obs_data_release(cfg);
	cfg = obs_data_create();
	obs_data_set_string(cfg, "signal_channel", "soma-face-fixture");
	auto *receiver = obs_source_create("lll.sight.tracking_receiver_filter", "Soma receiver", cfg, nullptr);
	obs_data_release(cfg);
	if (!image || !face || !receiver)
		return false;
	obs_source_filter_add(image, face);
	obs_source_filter_add(image, receiver);
	obs_source_inc_showing(image);
	obs_set_output_source(0, image);
	auto selected = endpoint(soma::Family::Sight, "face");
	SuggestionProbe probe;
	soma::Synapse runtime(soma::read_selected);
	bool modelReady = probe.start(runtime);
	bool started = modelReady && selected && runtime.startPerception(selected, {});
	soma::AgentSignalGate gate;
	bool seen = started &&
		    wait(
			    [&] {
				    auto e = runtime.evidence();
				    gate.observe(e);
				    return !e.isEmpty() &&
					   e.first().toObject().value("text").toString().contains("478 landmarks");
			    },
			    18000);
	bool changed = false, recovered = false, modelResult = true;
	if (strictTransition) {
		blankFrame.store(true);
		QString previous;
		changed =
			seen &&
			wait(
				[&] {
					auto e = runtime.evidence();
					const auto direct =
						selected ? soma::read_selected(soma::Family::Sight, *selected)
							 : std::nullopt;
					const auto summary = direct ? QString::fromStdString(direct->text)
								    : QString("unavailable");
					if (summary != previous) {
						previous = summary;
						fprintf(stderr, "Sight direct observation: %s\n", qPrintable(summary));
					}
					auto signal = gate.observe(e);
					if (signal && signal->value("text").toString().contains("0 landmarks")) {
						probe.submit(runtime, *signal);
						return true;
					}
					return false;
				},
				14000);
		modelResult = probe.result({"face", "camera", "subject", "frame"});
		blankFrame.store(false);
		recovered = changed &&
			    wait(
				    [&] {
					    auto signal = gate.observe(runtime.evidence());
					    return signal && signal->value("text").toString().contains("478 landmarks");
				    },
				    14000);
	}
	const auto faceIdentity = soma::inspection_identity(face, image);
	const auto health = soma::inspection_provider_health(faceIdentity);
	const bool healthOk = health.value("supported").toBool() && health.value("phase") == "loaded" &&
			      health.value("successes").toInt() > 0;
	printf("SOMA_PROVIDER_HEALTH_REAL sight=%d %s\n", healthOk,
	       QJsonDocument(health).toJson(QJsonDocument::Compact).constData());
	obs_source_filter_remove(image, face);
	const bool healthWithdrawn = soma::inspection_provider_health(faceIdentity).value("target_missing").toBool();
	bool withdrawn =
		wait([&] { return runtime.evidence().isEmpty() && runtime.status().contains("unavailable"); }, 4000);
	printf("SOMA_SIGHT_REAL discovered=%d positive=%d zero_transition_tested=%d zero_transition=%d recovered=%d withdrawal=%d\n",
	       started, seen, strictTransition, changed, recovered, withdrawn);
	runtime.shutdown();
	obs_set_output_source(0, nullptr);
	obs_source_dec_showing(image);
	obs_source_filter_remove(image, receiver);
	obs_source_release(face);
	obs_source_release(receiver);
	obs_source_release(image);
	obs_wait_for_destroy_queue();
	pump();
	return started && seen && withdrawn && healthOk && healthWithdrawn && modelResult &&
	       (!strictTransition || (changed && recovered));
}
static const char *audioName(void *)
{
	return "Soma audio fixture";
}
static void *audioCreate(obs_data_t *, obs_source_t *)
{
	return reinterpret_cast<void *>(1);
}
static void audioDestroy(void *) {}
static bool sound(char **argv)
{
	if (!load(argv[2], argv[3]))
		return false;
	obs_source_info info{};
	info.id = "soma_probe_audio";
	info.type = OBS_SOURCE_TYPE_INPUT;
	info.output_flags = OBS_SOURCE_AUDIO;
	info.get_name = audioName;
	info.create = audioCreate;
	info.destroy = audioDestroy;
	obs_register_source(&info);
	auto *mic = obs_source_create(info.id, "Soma microphone fixture", nullptr, nullptr);
	auto *cfg = obs_data_create();
	obs_data_set_string(cfg, "backend", "whisper");
	obs_data_set_string(cfg, "model_path", argv[4]);
	obs_data_set_string(cfg, "whisper_device", "cpu");
	obs_data_set_string(cfg, "language", "en");
	obs_data_set_int(cfg, "silence_ms", 800);
	obs_data_set_int(cfg, "caption_hold_ms", 15000);
	obs_data_set_int(cfg, "threads", 2);
	auto *stt = obs_source_create("lll.sound.stt_filter", "Soma transcript producer", cfg, nullptr);
	obs_data_release(cfg);
	if (!mic || !stt)
		return false;
	obs_source_filter_add(mic, stt);
	obs_set_output_source(1, mic);
	obs_source_set_audio_active(mic, true);
	bool ready = wait(
		[&] {
			calldata_t d{};
			proc_handler_call(obs_source_get_proc_handler(stt), "sound_stt_read_v1", &d);
			const bool ok = std::string(calldata_string(&d, "status") ? calldata_string(&d, "status")
										  : "") == "ready";
			calldata_free(&d);
			return ok;
		},
		20000);
	auto selected = endpoint(soma::Family::Sound, "transcript");
	soma::Synapse runtime(soma::read_selected);
	bool started = ready && selected && runtime.startPerception({}, selected);
	std::ifstream f(argv[5], std::ios::binary | std::ios::ate);
	auto size = f.tellg();
	if (size <= 0 || size % 4 || size > 48000 * 4 * 30)
		return false;
	std::vector<float> pcm(size_t(size) / 4);
	f.seekg(0);
	f.read(reinterpret_cast<char *>(pcm.data()), size);
	pcm.resize(pcm.size() + 96000, 0);
	auto feed = [&] {
		auto start = os_gettime_ns();
		auto wall = std::chrono::steady_clock::now();
		float data[480]{};
		for (size_t pos = 0; pos < pcm.size(); pos += 480) {
			for (size_t i = 0; i < 480; ++i)
				data[i] = pos + i < pcm.size() ? pcm[pos + i] : 0;
			obs_source_audio a{};
			a.data[0] = a.data[1] = reinterpret_cast<const uint8_t *>(data);
			a.frames = 480;
			a.speakers = SPEAKERS_STEREO;
			a.format = AUDIO_FORMAT_FLOAT_PLANAR;
			a.samples_per_sec = 48000;
			a.timestamp = start + pos * 1000000000ULL / 48000;
			obs_source_output_audio(mic, &a);
			pump();
			std::this_thread::sleep_until(wall +
						      std::chrono::nanoseconds((pos + 480) * 1000000000ULL / 48000));
		}
	};
	auto hasFinal = [&] {
		return selected && soma::read_selected(soma::Family::Sound, *selected).has_value();
	};
	if (started) {
		feed();
		wait(hasFinal, 10000);
		wait([&] { return runtime.status().contains("baseline"); }, 1500);
		feed();
	}
	bool recorded = started && wait([&] { return !runtime.evidence().isEmpty(); }, 15000);
	auto evidence = runtime.evidence();
	bool transcript = recorded &&
			  evidence.first().toObject().value("text").toString().contains("ask", Qt::CaseInsensitive);
	soma::AgentSignalGate gate;
	bool excluded = !gate.observe(evidence);
	const auto sttIdentity = soma::inspection_identity(stt, mic);
	const auto health = soma::inspection_provider_health(sttIdentity);
	const bool healthOk = health.value("supported").toBool() && health.value("status") == "ready" &&
			      health.value("sequence").toInt() > 0 && health.contains("inference_ms") &&
			      health.contains("dropped_samples") && !health.contains("text");
	printf("SOMA_PROVIDER_HEALTH_REAL sound=%d %s\n", healthOk,
	       QJsonDocument(health).toJson(QJsonDocument::Compact).constData());
	obs_source_filter_remove(mic, stt);
	const bool healthWithdrawn = soma::inspection_provider_health(sttIdentity).value("target_missing").toBool();
	bool withdrawn = wait([&] { return runtime.evidence().isEmpty(); }, 3500);
	printf("SOMA_SOUND_REAL ready=%d discovered=%d final=%d fixture_text=%d excluded=%d withdrawal=%d\n", ready,
	       started, recorded, transcript, excluded, withdrawn);
	runtime.shutdown();
	obs_set_output_source(1, nullptr);
	obs_source_release(stt);
	obs_source_release(mic);
	obs_wait_for_destroy_queue();
	pump();
	return ready && started && recorded && transcript && excluded && withdrawn && healthOk && healthWithdrawn;
}
static bool classification(char **argv)
{
	if (!load(argv[2], argv[3]))
		return false;
	obs_source_info info{};
	info.id = "soma_probe_audio";
	info.type = OBS_SOURCE_TYPE_INPUT;
	info.output_flags = OBS_SOURCE_AUDIO;
	info.get_name = audioName;
	info.create = audioCreate;
	info.destroy = audioDestroy;
	obs_register_source(&info);
	auto *mic = obs_source_create(info.id, "Soma classifier input", nullptr, nullptr);
	auto *cfg = obs_data_create();
	obs_data_set_string(cfg, "mediapipe_library", argv[4]);
	obs_data_set_string(cfg, "yamnet_model", argv[5]);
	obs_data_set_string(cfg, "yamnet_device", "cpu");
	auto *yamnet = obs_source_create("lll.sound.yamnet_classifier_source", "Soma class producer", cfg, nullptr);
	obs_data_release(cfg);
	if (!mic || !yamnet)
		return false;
	obs_source_filter_add(mic, yamnet);
	obs_set_output_source(1, mic);
	obs_source_set_audio_active(mic, true);
	bool ready = wait(
		[&] {
			calldata_t d{};
			proc_handler_call(obs_source_get_proc_handler(yamnet), "sound_yamnet_device_v1", &d);
			const auto status = calldata_string(&d, "status");
			bool ok = status && std::string(status) == "ready";
			calldata_free(&d);
			return ok;
		},
		15000);
	auto selected = endpoint(soma::Family::Sound, "classification");
	SuggestionProbe probe;
	soma::Synapse runtime(soma::read_selected);
	bool modelReady = probe.start(runtime);
	bool started = modelReady && ready && selected && runtime.startPerception({}, selected);
	std::ifstream f(argv[6], std::ios::binary | std::ios::ate);
	auto size = f.tellg();
	if (size <= 0 || size % 4 || size > 48000 * 4 * 30)
		return false;
	std::vector<float> speech(size_t(size) / 4);
	f.seekg(0);
	f.read(reinterpret_cast<char *>(speech.data()), size);
	std::vector<float> silence(48000 * 4, 0);
	soma::AgentSignalGate gate;
	bool baseline = false, transition = false, returned = false;
	QString previous;
	auto feed = [&](const std::vector<float> &pcm, int phase) {
		auto start = os_gettime_ns();
		auto wall = std::chrono::steady_clock::now();
		float data[480]{};
		for (size_t pos = 0; pos < pcm.size(); pos += 480) {
			for (size_t i = 0; i < 480; ++i)
				data[i] = pos + i < pcm.size() ? pcm[pos + i] : 0;
			obs_source_audio a{};
			a.data[0] = a.data[1] = reinterpret_cast<const uint8_t *>(data);
			a.frames = 480;
			a.speakers = SPEAKERS_STEREO;
			a.format = AUDIO_FORMAT_FLOAT_PLANAR;
			a.samples_per_sec = 48000;
			a.timestamp = start + pos * 1000000000ULL / 48000;
			obs_source_output_audio(mic, &a);
			pump();
			auto evidence = runtime.evidence();
			if (!evidence.isEmpty()) {
				auto text = evidence.first().toObject().value("text").toString();
				if (text != previous) {
					previous = text;
					fprintf(stderr, "YAMNet observed: %s\n", qPrintable(text));
				}
				if (phase == 0 && text.startsWith("Silence ("))
					baseline = true;
			}
			if (auto changed = gate.observe(evidence)) {
				auto text = changed->value("text").toString();
				if (phase == 1 && text.startsWith("Speech (")) {
					transition = true;
					probe.submit(runtime, *changed);
				}
				if (phase == 2 && text.startsWith("Silence ("))
					returned = true;
			}
			std::this_thread::sleep_until(wall +
						      std::chrono::nanoseconds((pos + 480) * 1000000000ULL / 48000));
		}
	};
	bool modelResult = true;
	if (started) {
		feed(silence, 0);
		feed(speech, 1);
		modelResult = probe.result({"speech", "voice", "audio", "speaking", "microphone"});
		feed(silence, 2);
	}
	obs_source_filter_remove(mic, yamnet);
	bool withdrawn =
		wait([&] { return runtime.evidence().isEmpty() && runtime.status().contains("unavailable"); }, 3500);
	printf("SOMA_YAMNET_REAL ready=%d discovered=%d silence=%d speech_event=%d silence_event=%d withdrawal=%d\n",
	       ready, started, baseline, transition, returned, withdrawn);
	runtime.shutdown();
	obs_set_output_source(1, nullptr);
	obs_source_release(yamnet);
	obs_source_release(mic);
	obs_wait_for_destroy_queue();
	pump();
	return started && baseline && transition && returned && withdrawn && modelResult;
}
static bool media(char **argv)
{
	if (!load("/usr/lib/x86_64-linux-gnu/obs-plugins/obs-ffmpeg.so", "/usr/share/obs/obs-plugins/obs-ffmpeg") ||
	    !load(argv[2], argv[3]))
		return false;
	auto *cfg = obs_data_create();
	obs_data_set_string(cfg, "url", "");
	auto *source = obs_source_create("streaming_media_youtube", "Soma idle media fixture", cfg, nullptr);
	obs_data_release(cfg);
	if (!source)
		return false;
	auto id = soma::inspection_identity(source);
	const auto health = soma::inspection_provider_health(id);
	const bool ok = health.value("supported").toBool() &&
			(health.value("phase") == "idle" || health.value("phase") == "unknown") &&
			health.value("queuedUs").toInt(-1) == 0 && health.value("overflowDrops").toInt(-1) == 0;
	printf("SOMA_PROVIDER_HEALTH_REAL media_idle=%d %s\n", ok,
	       QJsonDocument(health).toJson(QJsonDocument::Compact).constData());
	obs_source_remove(source);
	const bool withdrawn = soma::inspection_provider_health(id).value("target_missing").toBool();
	obs_source_release(source);
	obs_wait_for_destroy_queue();
	pump();
	return ok && withdrawn;
}
int main(int argc, char **argv)
{
	QApplication app(argc, argv);
	if (!((argc == 7 && (std::string(argv[1]) == "sight" || std::string(argv[1]) == "sight-read")) ||
	      (argc == 6 && std::string(argv[1]) == "sound") || (argc == 7 && std::string(argv[1]) == "yamnet") ||
	      (argc == 4 && std::string(argv[1]) == "media")))
		return 2;
	if (!obs_startup("en-US", std::getenv("SOMA_PROBE_CONFIG_ROOT"), nullptr))
		return 3;
	obs_set_ui_task_handler(queue);
	obs_audio_info a{};
	a.samples_per_sec = 48000;
	a.speakers = SPEAKERS_STEREO;
	obs_video_info v{};
	v.graphics_module = "libobs-opengl";
	v.fps_num = 30;
	v.fps_den = 1;
	v.base_width = v.output_width = 512;
	v.base_height = v.output_height = 512;
	v.output_format = VIDEO_FORMAT_RGBA;
	v.colorspace = VIDEO_CS_DEFAULT;
	v.range = VIDEO_RANGE_DEFAULT;
	v.scale_type = OBS_SCALE_DISABLE;
	if (!obs_reset_audio(&a) || obs_reset_video(&v) != OBS_VIDEO_SUCCESS)
		return 4;
	bool result = std::string(argv[1]) == "media"    ? media(argv)
		      : std::string(argv[1]) == "sound"  ? sound(argv)
		      : std::string(argv[1]) == "yamnet" ? classification(argv)
							 : sight(argv, std::string(argv[1]) == "sight");
	obs_shutdown();
	return result ? 0 : 1;
}
