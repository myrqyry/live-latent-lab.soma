#include "soma/context.hpp"
#include <obs-module.h>
#include <util/platform.h>
#include <array>
#include <chrono>
#include <cstdio>
#include <fstream>
#include <thread>
#include <vector>
using namespace std::chrono_literals;
static const char *name(void *)
{
	return "Soma VAD fixture";
}
static void *create(obs_data_t *, obs_source_t *)
{
	return reinterpret_cast<void *>(1);
}
static void destroy(void *) {}
int main(int argc, char **argv)
{
	if (argc != 4 || !obs_startup("en-US", nullptr, nullptr))
		return 2;
	obs_audio_info ai{};
	ai.samples_per_sec = 48000;
	ai.speakers = SPEAKERS_STEREO;
	if (!obs_reset_audio(&ai))
		return 3;
	obs_module_t *module = nullptr;
	if (obs_open_module(&module, argv[1], argv[2]) != MODULE_SUCCESS || !obs_init_module(module))
		return 4;
	obs_source_info info{};
	info.id = "soma_micro_vad_fixture";
	info.type = OBS_SOURCE_TYPE_INPUT;
	info.output_flags = OBS_SOURCE_AUDIO;
	info.get_name = name;
	info.create = create;
	info.destroy = destroy;
	obs_register_source(&info);
	auto *mic = obs_source_create(info.id, "Fixture microphone", nullptr, nullptr);
	auto *filter = obs_source_create("lll.sound.micro_vad", "Micro VAD", nullptr, nullptr);
	if (!mic || !filter)
		return 5;
	obs_source_filter_add(mic, filter);
	obs_set_output_source(1, mic);
	obs_source_inc_active(mic);
	obs_source_set_audio_active(mic, true);
	obs_source_set_async_unbuffered(mic, true);
	std::string channel = std::string(obs_source_get_uuid(mic)) + "/" + obs_source_get_uuid(filter);
	auto discovery = soma::discover();
	soma::Endpoint selected;
	for (const auto &row : discovery.sound.rows)
		if (row.channel == channel && row.kind == "classification" && row.enabled)
			selected = row;
	bool found = discovery.sound.valid && !selected.channel.empty();
	if (!found) {
		printf("SOMA_MICRO_VAD_DISCOVERY_MISSING\n");
		return 6;
	}
	std::ifstream file(argv[3], std::ios::binary);
	std::vector<int16_t> pcm(48000);
	file.read(reinterpret_cast<char *>(pcm.data()), 96000);
	if (file.gcount() != 96000)
		return 7;
	auto read = [&] {
		return soma::read_selected(soma::Family::Sound, selected);
	};
	soma::ContextWindow window;
	bool new_observation = false, duplicate = false;
	uint64_t last = 0;
	std::string peak;
	auto start = os_gettime_ns();
	auto deadline = std::chrono::steady_clock::now();
	std::array<float, 480> audio{};
	for (int block = 0; block < 300; ++block) {
		for (size_t i = 0; i < audio.size(); ++i)
			audio[i] = pcm[(block * 480 + i) / 3] / 32768.f;
		obs_source_audio a{};
		a.data[0] = a.data[1] = reinterpret_cast<uint8_t *>(audio.data());
		a.frames = 480;
		a.speakers = SPEAKERS_STEREO;
		a.format = AUDIO_FORMAT_FLOAT_PLANAR;
		a.samples_per_sec = 48000;
		a.timestamp = start + uint64_t(block) * 10000000;
		obs_source_output_audio(mic, &a);
		std::this_thread::sleep_until(deadline + 10ms * (block + 1));
		if (block % 5 != 0)
			continue;
		auto value = read();
		if (!value)
			continue;
		if (value->text == "Voice activity (score 1)")
			peak = value->text;
		if (value->sequence > last) {
			last = value->sequence;
			new_observation |= window.accept(*value, soma::ContextWindow::Clock::now()) ==
					   soma::Admission::New;
			duplicate |= window.accept(*value, soma::ContextWindow::Clock::now()) ==
				     soma::Admission::Duplicate;
		}
	}
	obs_source_set_enabled(filter, false);
	bool disabled = !read();
	obs_source_set_enabled(filter, true);
	std::this_thread::sleep_for(700ms);
	bool expired = !read();
	obs_source_filter_remove(mic, filter);
	bool removed = !read() && !soma::discover().sound.valid;
	obs_set_output_source(1, nullptr);
	obs_source_dec_active(mic);
	obs_source_release(filter);
	obs_source_release(mic);
	obs_wait_for_destroy_queue();
	obs_shutdown();
	bool ok = found && !peak.empty() && new_observation && duplicate && disabled && expired && removed;
	printf("SOMA_MICRO_VAD found=%d text=%s sequence=%llu new=%d duplicate=%d disabled=%d expired=%d removed=%d pass=%d\n",
	       found, peak.c_str(), (unsigned long long)last, new_observation, duplicate, disabled, expired, removed,
	       ok);
	return ok ? 0 : 1;
}
