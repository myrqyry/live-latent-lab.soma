#include "soma/inventory.hpp"
#include <cstdio>
#include <cstring>

static void inventory(void *opaque, calldata_t *call)
{
	auto *out = static_cast<obs_data_t *>(calldata_ptr(call, "inventory"));
	obs_data_set_int(out, "version", *static_cast<int *>(opaque));
	auto *rows = obs_data_array_create();
	for (int i = 0; i < 2; ++i) {
		auto *row = obs_data_create();
		obs_data_set_string(row, "channel", i ? "b" : "a");
		obs_data_set_string(row, "label", i ? "Disabled" : "<b>Literal</b>");
		obs_data_set_string(row, "kind", "transcript");
		obs_data_set_bool(row, "enabled", !i);
		obs_data_array_push_back(rows, row);
		obs_data_release(row);
	}
	obs_data_set_array(out, "channels", rows);
	obs_data_array_release(rows);
}
static void sight_inventory(void *, calldata_t *call)
{
	auto *out = static_cast<obs_data_t *>(calldata_ptr(call, "inventory"));
	obs_data_set_int(out, "version", 1);
	auto *rows = obs_data_array_create();
	auto *row = obs_data_create();
	obs_data_set_string(row, "channel", "face");
	obs_data_set_string(row, "label", "Camera");
	obs_data_set_int(row, "kind", 1);
	obs_data_set_bool(row, "enabled", true);
	obs_data_set_bool(row, "ambiguous", true);
	obs_data_array_push_back(rows, row);
	obs_data_release(row);
	obs_data_set_array(out, "channels", rows);
	obs_data_array_release(rows);
}
static const char *fixture_name(void *)
{
	return "Soma inventory fixture";
}
static void *fixture_create(obs_data_t *, obs_source_t *source)
{
	auto *version = new int(1);
	proc_handler_add(obs_source_get_proc_handler(source), "void sound_signal_list_v1(in ptr inventory)", inventory,
			 version);
	return version;
}
static void fixture_destroy(void *data)
{
	delete static_cast<int *>(data);
}

static bool discovery_test()
{
	if (soma::discover().sound.valid)
		return false;
	obs_audio_info audio{};
	audio.samples_per_sec = 48000;
	audio.speakers = SPEAKERS_STEREO;
	if (!obs_reset_audio(&audio))
		return false;
	obs_source_info info{};
	info.id = "lll.sound.tts_source";
	info.type = OBS_SOURCE_TYPE_INPUT;
	info.output_flags = OBS_SOURCE_AUDIO;
	info.get_name = fixture_name;
	info.create = fixture_create;
	info.destroy = fixture_destroy;
	obs_register_source(&info);
	auto *source = obs_source_create(info.id, "Soma test Sound endpoint", nullptr, nullptr);
	if (!source)
		return false;
	auto found = soma::discover();
	obs_source_remove(source);
	const bool removed = !soma::discover().sound.valid;
	obs_source_release(source);
	return found.sound.valid && found.sound.rows.size() == 2 && !found.sight.valid && removed;
}

int main()
{
	if (!obs_startup("en-US", nullptr, nullptr))
		return 1;
	auto *handler = proc_handler_create();
	int version = 1;
	proc_handler_add(handler, "void sound_signal_list_v1(in ptr inventory)", inventory, &version);
	proc_handler_add(handler, "void sight_tracking_list_v1(in ptr inventory)", sight_inventory, nullptr);
	auto sound = soma::read_inventory(handler, soma::Family::Sound);
	auto sight = soma::read_inventory(handler, soma::Family::Sight);
	version = 2;
	auto unsupported = soma::read_inventory(handler, soma::Family::Sound);
	auto absent = soma::read_inventory(nullptr, soma::Family::Sight);
	const bool ok = sound.valid && sound.rows.size() == 2 && sound.rows[0].label == "<b>Literal</b>" &&
			sound.rows[0].enabled && !sound.rows[1].enabled && sight.valid && sight.rows.size() == 1 &&
			sight.rows[0].kind == "face" && sight.rows[0].ambiguous && !unsupported.valid &&
			unsupported.rows.empty() && !absent.valid;
	proc_handler_destroy(handler);
	const bool discovered = discovery_test();
	obs_shutdown();
	if (!ok || !discovered)
		std::fprintf(stderr, "Soma inventory contract failed\n");
	return ok && discovered ? 0 : 2;
}
