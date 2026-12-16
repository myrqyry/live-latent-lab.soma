#include "soma/overlay-kit.hpp"
#include "soma/creative-client.hpp"
#include <QCoreApplication>
#include <cstdio>
struct Fixture {
	int calls = 0;
	bool accept = true;
	bool manifest = true;
	bool ticketAccept = true;
	int ticketCalls = 0;
};
static Fixture sound, sight, music;
static const char *name(void *)
{
	return "Creative fixture";
}
static void destroy(void *) {}
static void *create(obs_data_t *, obs_source_t *source)
{
	auto *h = obs_source_get_proc_handler(source);
	if (QString::fromUtf8(obs_source_get_unversioned_id(source)) == "lll.sound.tts_source") {
		proc_handler_add(
			h, "void sound_tts_local_route_v1(out bool available, out string backend)",
			[](void *, calldata_t *c) {
				calldata_set_bool(c, "available", sound.accept);
				calldata_set_string(c, "backend", "piper");
			},
			nullptr);
		proc_handler_add(
			h, "void sound_tts_enqueue_local_v1(in string text, out bool accepted)",
			[](void *, calldata_t *c) {
				++sound.calls;
				calldata_set_bool(c, "accepted",
						  sound.accept &&
							  QString::fromUtf8(calldata_string(c, "text")) == "Hello");
			},
			nullptr);
		if (QString::fromUtf8(obs_source_get_name(source)) != "Legacy") {
			proc_handler_add(
				h,
				"void sound_tts_enqueue_local_ticket_v1(in string text, out bool accepted, out int request)",
				[](void *, calldata_t *c) {
					++sound.ticketCalls;
					calldata_set_bool(c, "accepted",
							  sound.ticketAccept &&
								  QString::fromUtf8(calldata_string(c, "text")) ==
									  "Hello");
					calldata_set_int(c, "request", 55);
				},
				nullptr);
			proc_handler_add(
				h, "void sound_tts_request_status_v1(in int request,out string state)",
				[](void *, calldata_t *c) {
					calldata_set_string(c, "state",
							    calldata_int(c, "request") == 55 ? "audio_submitted"
											     : "unknown");
				},
				nullptr);
		}
		proc_handler_add(
			h, "void sound_tts_status_v1(out int completed, out int failed)",
			[](void *, calldata_t *c) {
				calldata_set_int(c, "completed", 4);
				calldata_set_int(c, "failed", 1);
			},
			nullptr);
	} else if (QString::fromUtf8(obs_source_get_unversioned_id(source)) == "lll.sound.audio_diffusion_source") {
		proc_handler_add(
			h, "void sound_diffusion_prompt_route_v1(out bool available)",
			[](void *, calldata_t *c) { calldata_set_bool(c, "available", music.accept); }, nullptr);
		proc_handler_add(
			h,
			"void sound_diffusion_enqueue_prompt_v1(in string prompt, out bool accepted, out int request)",
			[](void *, calldata_t *c) {
				++music.calls;
				calldata_set_bool(c, "accepted",
						  music.accept && QString::fromUtf8(calldata_string(c, "prompt")) ==
									  "Toy piano");
				calldata_set_int(c, "request", 43);
			},
			nullptr);
		proc_handler_add(
			h,
			"void sound_diffusion_status_v1(out int started,out int completed,out int played,out int failed,out int progress,out string message)",
			[](void *, calldata_t *c) {
				calldata_set_int(c, "started", 3);
				calldata_set_int(c, "completed", 2);
				calldata_set_int(c, "played", 1);
				calldata_set_int(c, "progress", 50);
				calldata_set_string(c, "message", "Generating");
			},
			nullptr);
	} else {
		proc_handler_add(
			h, "void sight_generator_prompt_route_v1(out bool available)",
			[](void *, calldata_t *c) { calldata_set_bool(c, "available", sight.accept); }, nullptr);
		proc_handler_add(
			h,
			"void sight_generator_enqueue_prompt_v1(in string prompt, out bool accepted, out int request)",
			[](void *, calldata_t *c) {
				++sight.calls;
				calldata_set_bool(c, "accepted",
						  sight.accept && QString::fromUtf8(calldata_string(c, "prompt")) ==
									  "A forest");
				calldata_set_int(c, "request", 42);
			},
			nullptr);
		proc_handler_add(
			h, "void sight_generator_request_status_v1(in int request, out string state)",
			[](void *, calldata_t *c) {
				calldata_set_string(c, "state",
						    calldata_int(c, "request") == 42 ? "image_published" : "unknown");
			},
			nullptr);
		proc_handler_add(
			h, "void mqr_source_actions_v1(out string json)",
			[](void *, calldata_t *c) {
				calldata_set_string(
					c, "json",
					sight.manifest
						? R"([{"id":"start","label":"Start / restart generation"},{"id":"stop","label":"Stop generation"}])"
						: R"([{"id":"start"},{"id":"start"}])");
			},
			nullptr);
		proc_handler_add(
			h, "void mqr_source_action_v1(string id, out bool accepted)",
			[](void *, calldata_t *c) {
				++sight.calls;
				calldata_set_bool(c, "accepted", sight.accept);
			},
			nullptr);
		proc_handler_add(
			h,
			"void sight_generator_stats_v1(out int frames,out int feedback,out int guided,out bool running,out bool loaded,out string status)",
			[](void *, calldata_t *c) {
				calldata_set_int(c, "frames", 7);
				calldata_set_bool(c, "running", true);
				calldata_set_bool(c, "loaded", true);
				calldata_set_string(c, "status", "Generating");
			},
			nullptr);
	}
	return source;
}
int main(int argc, char **argv)
{
	QCoreApplication app(argc, argv);
	if (!obs_startup("en-US", nullptr, nullptr))
		return 1;
	obs_audio_info ai{};
	ai.samples_per_sec = 48000;
	ai.speakers = SPEAKERS_STEREO;
	if (!obs_reset_audio(&ai))
		return 2;
	obs_source_info info{};
	info.id = "lll.sound.tts_source";
	info.type = OBS_SOURCE_TYPE_INPUT;
	info.output_flags = OBS_SOURCE_AUDIO;
	info.get_name = name;
	info.create = create;
	info.destroy = destroy;
	obs_register_source(&info);
	info.id = "lll.sight.generator";
	info.output_flags = 0;
	obs_register_source(&info);
	info.id = "lll.sound.audio_diffusion_source";
	info.output_flags = OBS_SOURCE_AUDIO;
	obs_register_source(&info);
	auto *musicSource = obs_source_create(info.id, "Music", nullptr, nullptr);
	auto *tts = obs_source_create("lll.sound.tts_source", "Speech", nullptr, nullptr);
	auto *image = obs_source_create("lll.sight.generator", "Image", nullptr, nullptr);
	auto *priv = obs_source_create_private("lll.sound.tts_source", "Private", nullptr);
	if (!tts || !image || !priv || !musicSource)
		return 3;
	auto rows = soma::creative_targets();
	if (rows.size() != 3)
		return 4;
	soma::CreativeTarget speech, generator, audio;
	for (const auto &r : rows)
		(r.kind == soma::CreativeKind::Speech  ? speech
		 : r.kind == soma::CreativeKind::Image ? generator
						       : audio) = r;
	if (!soma::creative_status(speech).available || soma::creative_status(speech).completed != 4 ||
	    soma::creative_status(generator).frames != 7)
		return 5;
	if (soma::creative_speak(speech, "") != "refused" ||
	    soma::creative_speak(speech, QString(17000, 'a')) != "refused" || sound.calls)
		return 6;
	if (soma::creative_speak(speech, "Hello") != "accepted" || sound.calls != 1)
		return 7;
	auto spoken = soma::creative_speak_ticket(speech, "Hello");
	if (spoken.outcome != "accepted" || spoken.request != 55 || sound.ticketCalls != 1 || sound.calls != 1 ||
	    soma::creative_request_status(speech, 55) != "audio_submitted")
		return 20;
	sound.ticketAccept = false;
	if (soma::creative_speak_ticket(speech, "Hello").outcome != "refused" || sound.ticketCalls != 2 ||
	    sound.calls != 1)
		return 21;
	sound.accept = false;
	if (soma::creative_speak(speech, "Hello") == "accepted" || sound.calls != 1)
		return 8;
	if (!soma::creative_status(generator).promptAvailable ||
	    soma::creative_prompt(generator, "").outcome != "refused" ||
	    soma::creative_prompt(generator, QString(8193, 'x')).outcome != "refused" ||
	    soma::creative_prompt(generator, "<lora:test>").outcome != "refused" || sight.calls)
		return 13;
	auto submitted = soma::creative_prompt(generator, "A forest");
	if (submitted.outcome != "accepted" || submitted.request != 42 || sight.calls != 1)
		return 14;
	if (soma::creative_request_status(generator, 42) != "image_published" ||
	    soma::creative_request_status(generator, 999) != "unknown" ||
	    soma::creative_request_status(speech, 42) != "unknown" ||
	    soma::creative_request_status(audio, 43) != "unsupported")
		return 19;
	sight.accept = false;
	if (soma::creative_prompt(generator, "A forest").outcome == "accepted" || sight.calls != 1)
		return 15;
	sight.accept = true;
	sight.calls = 0;
	if (soma::creative_action(generator, "start") != "accepted" || sight.calls != 1)
		return 9;
	sight.manifest = false;
	if (soma::creative_action(generator, "start") == "accepted" || sight.calls != 1)
		return 10;
	sight.manifest = true;
	obs_source_set_enabled(image, false);
	if (soma::creative_action(generator, "start") == "accepted" || sight.calls != 1)
		return 11;
	obs_source_set_enabled(image, true);
	obs_source_remove(image);
	if (soma::creative_action(generator, "stop") == "accepted" || sight.calls != 1)
		return 12;
	if (audio.kind != soma::CreativeKind::Music || !soma::creative_status(audio).promptAvailable ||
	    soma::creative_status(audio).played != 1 || soma::creative_status(audio).completed != 2 ||
	    soma::creative_prompt(audio, QString(7501, 'x')).outcome != "refused" || music.calls)
		return 16;
	auto musicReply = soma::creative_prompt(audio, "Toy piano");
	if (musicReply.outcome != "accepted" || musicReply.request != 43 || music.calls != 1)
		return 17;
	music.accept = false;
	if (soma::creative_prompt(audio, "Toy piano").outcome == "accepted" || music.calls != 1)
		return 18;
	sound.accept = true;
	auto *legacy = obs_source_create("lll.sound.tts_source", "Legacy", nullptr, nullptr);
	if (!legacy)
		return 22;
	soma::CreativeTarget old;
	for (auto r : soma::creative_targets())
		if (r.name == "Legacy")
			old = r;
	auto legacyReply = soma::creative_speak_ticket(old, "Hello");
	if (legacyReply.outcome != "accepted; request ID unavailable" || legacyReply.request || sound.calls != 2 ||
	    sound.ticketCalls != 2 || soma::creative_request_status(old, 55) != "unsupported")
		return 23;
	// Composition uses actual option keys, never arbitrary model URLs.
	auto draft = soma::overlay_draft(
		"wall", R"({"wallStyle":"ink-wash","wallColor":"warm","motion":"orbit","wallSize":48})");
	if (!draft || !soma::overlay_draft("chat", R"({"font":24,"showNames":true})") ||
	    soma::overlay_draft("wall", R"({"font":24})") || soma::overlay_draft("wall", R"({"motion":"invented"})") ||
	    soma::overlay_draft("wall", R"({"wallSize":181})") || soma::overlay_draft("wall", R"({"wallSize":48.5})") ||
	    soma::overlay_draft("wall", R"({"url":"https://example.com"})"))
		return 30;
	auto studio = soma::overlay_studio_url(*draft, false);
	if (!studio.startsWith("http://127.0.0.1:5219/?") || !studio.contains("wallStyle=ink-wash") ||
	    studio.contains("channel=") || studio.contains("preview=") || studio.contains("live="))
		return 39;
	auto preview = soma::overlay_url(*draft, false, "twitch", "", true);
	if (preview.isEmpty() || !preview.contains("preview=1") || !preview.contains("live=0") ||
	    preview.contains("channel="))
		return 31;
	if (!soma::overlay_url(*draft, false, "twitch", "", false).isEmpty() ||
	    !soma::overlay_url(*draft, false, "twitch", "bad/name", false).isEmpty())
		return 32;
	auto url = soma::overlay_url(*draft, false, "kick", "example-room", false);
	if (!url.startsWith("http://127.0.0.1:5219/wall.html?") || !url.contains("platform=kick") ||
	    !url.contains("channel=example-room") || url.contains("preview="))
		return 33;
	auto *scene = obs_scene_create("Overlay fixture scene");
	if (!scene)
		return 34;
	auto *sceneSource = obs_scene_get_source(scene);
	soma::SceneTarget destination{QString::fromUtf8(obs_source_get_uuid(sceneSource)), "Overlay fixture scene"};
	if (soma::install_overlay(*draft, false, "kick", "example-room", destination) != "Browser Source unavailable.")
		return 35;
	obs_source_info browser{};
	browser.id = "browser_source";
	browser.type = OBS_SOURCE_TYPE_INPUT;
	browser.output_flags = OBS_SOURCE_VIDEO;
	browser.get_width = [](void *) -> uint32_t {
		return 1920;
	};
	browser.get_height = [](void *) -> uint32_t {
		return 1080;
	};
	browser.get_name = name;
	browser.create = [](obs_data_t *, obs_source_t *s) -> void * {
		return s;
	};
	browser.destroy = destroy;
	obs_register_source(&browser);
	if (soma::install_overlay(*draft, false, "kick", "example-room", destination) != "verified")
		return 36;
	auto *installed = obs_get_source_by_name("Overlay Kit Emote Wall");
	if (!installed || !obs_scene_find_source(scene, "Overlay Kit Emote Wall"))
		return 37;
	auto *settings = obs_source_get_settings(installed);
	bool correct = QString::fromUtf8(obs_data_get_string(settings, "url")) == url &&
		       obs_data_get_int(settings, "width") == 1920 && obs_data_get_int(settings, "height") == 1080;
	obs_data_release(settings);
	obs_source_release(installed);
	if (!correct || soma::install_overlay(*draft, false, "kick", "example-room", destination) !=
				"Source name already exists; not overwritten.")
		return 38;
	// Existing source update: preserve connection and opaque parameters byte for byte,
	// preserve settings and placements; refuse stale or profile-driven sources.
	const QString originalUrl =
		"https://myrqyry.github.io/overlay-kit/wall.html?source=kick%3Aone&source=twitch%3Atwo&wallStyle=ink-wash&wallSize=48&unknown=a%2Bb%20c#chatterino=opaque%2Fvalue";
	auto parsed = soma::read_overlay_url(originalUrl);
	auto patch = soma::overlay_draft("wall", R"({"wallSize":72,"motion":"orbit"})");
	if (!parsed || !patch || parsed->settings.value("wallSize") != 48)
		return 40;
	const auto updated = soma::patch_overlay_url(originalUrl, *patch);
	const auto editPreview = soma::overlay_edit_studio_url(originalUrl, *patch);
	if (!editPreview.startsWith("https://myrqyry.github.io/overlay-kit/?") ||
	    !editPreview.contains("wallStyle=ink-wash") || !editPreview.contains("wallSize=72") ||
	    !editPreview.contains("motion=orbit") || editPreview.contains("source=") ||
	    editPreview.contains("unknown=") || editPreview.contains('#'))
		return 48;
	if (!soma::overlay_edit_studio_url(originalUrl, *soma::overlay_draft("chat", R"({"font":28})")).isEmpty())
		return 49;
	if (updated !=
	    "https://myrqyry.github.io/overlay-kit/wall.html?source=kick%3Aone&source=twitch%3Atwo&wallStyle=ink-wash&wallSize=72&unknown=a%2Bb%20c&motion=orbit#chatterino=opaque%2Fvalue")
		return 41;
	if (soma::read_overlay_url("https://example.com/wall.html?wallSize=48") ||
	    soma::read_overlay_url("http://127.0.0.1:5219/wall.html?profile=live") ||
	    soma::read_overlay_url("http://127.0.0.1:5219/wall.html?preview=1") ||
	    soma::read_overlay_url("http://127.0.0.1:5219/wall.html?wallSize=48&wall%53ize=72") ||
	    !soma::patch_overlay_url(originalUrl, *soma::overlay_draft("chat", R"({"font":28})")).isEmpty())
		return 42;
	installed = obs_get_source_by_name("Overlay Kit Emote Wall");
	auto *custom = obs_data_create();
	obs_data_set_string(custom, "url", originalUrl.toUtf8().constData());
	obs_data_set_int(custom, "width", 1234);
	obs_data_set_string(custom, "css", "body { opacity: 0.8; }");
	obs_source_update(installed, custom);
	obs_data_release(custom);
	auto targets = soma::overlay_targets();
	if (targets.size() != 1)
		return 43;
	auto before = targets.first();
	auto *placement = obs_scene_find_source(scene, "Overlay Kit Emote Wall");
	obs_sceneitem_set_visible(placement, false);
	obs_sceneitem_set_locked(placement, true);
	if (soma::update_overlay(before, *patch) != "verified" ||
	    soma::update_overlay(before, *patch) != "Source changed; reload.")
		return 44;
	auto *after = obs_source_get_settings(installed);
	bool preserved = QString::fromUtf8(obs_data_get_string(after, "url")) == updated &&
			 obs_data_get_int(after, "width") == 1234 &&
			 QString::fromUtf8(obs_data_get_string(after, "css")) == "body { opacity: 0.8; }";
	obs_data_release(after);
	if (!preserved || obs_sceneitem_visible(placement) || !obs_sceneitem_locked(placement) ||
	    obs_scene_find_source(scene, "Overlay Kit Emote Wall") != placement)
		return 45;
	auto current = soma::overlay_targets().first();
	if (soma::update_overlay(current, *patch) != "No appearance changes.")
		return 46;
	obs_source_set_name(installed, "Renamed overlay");
	if (soma::update_overlay(current, *patch) != "Source changed; reload.")
		return 47;
	{
		// ScopedProcCall owns its calldata and exposes bounded fields; an
		// absent procedure is called=false rather than a fake success.
		proc_handler_t *ph = proc_handler_create();
		proc_handler_add(ph, "void soma_test_echo(in string text, out string reply, out int n, out bool ok)",
				 [](void *, calldata_t *c) {
					 const auto in = QString::fromUtf8(calldata_string(c, "text"));
					 calldata_set_string(c, "reply", in.toUtf8().constData());
					 calldata_set_int(c, "n", 7);
					 calldata_set_bool(c, "ok", true);
				 }, nullptr);
		soma::ScopedProcCall echo;
		echo.access().setString("text", "hello");
		if (!echo.call(ph, "soma_test_echo") || echo.access().stringValue("reply") != "hello" ||
		    echo.access().intValue("n") != 7 || !echo.access().boolValue("ok") ||
		    !echo.access().has("ok") || echo.access().has("absent"))
			return 50;
		soma::ScopedProcCall missing;
		if (missing.call(ph, "soma_test_absent") || missing.access().boolValue("ok"))
			return 51;
		proc_handler_destroy(ph);
	}
	obs_source_release(installed);
	obs_scene_release(scene);
	obs_source_release(legacy);
	obs_source_release(musicSource);
	obs_source_release(priv);
	obs_source_release(image);
	obs_source_release(tts);
	obs_shutdown();
	puts("Creative delegation: local-only, bounded text, exact targets, manifest, disabled/removed refusal PASS");
}
