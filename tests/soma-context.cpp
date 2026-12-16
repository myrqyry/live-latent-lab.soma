#include "soma/context.hpp"
#include <cstdio>
#include <limits>

struct Fixture {
	long long seq = 1;
	bool available = true, final = true;
	bool bad_abi = false;
	bool classification = false;
	double score = 0.8;
};
static void sound(void *opaque, calldata_t *call)
{
	auto &f = *static_cast<Fixture *>(opaque);
	calldata_set_string(call, "kind", f.classification ? "classification" : "transcript");
	calldata_set_string(call, "label", "Music");
	calldata_set_float(call, "score", f.score);
	calldata_set_bool(call, "connected", true);
	calldata_set_bool(call, "available", f.available);
	calldata_set_bool(call, "final", f.final);
	calldata_set_int(call, "sequence", f.seq);
	calldata_set_string(call, "text", "<b>literal speech</b>");
}
static void sight(void *opaque, calldata_t *call)
{
	auto &f = *static_cast<Fixture *>(opaque);
	auto *s = static_cast<sight_snapshot_v1 *>(calldata_ptr(call, "snapshot"));
	s->abi_version = f.bad_abi ? 2 : 1;
	s->kind = SIGHT_SNAPSHOT_HAND;
	s->source_width = 640;
	s->source_height = 480;
	s->sequence = static_cast<uint64_t>(f.seq);
	s->point_count = 21;
	s->hands_count = 1;
	s->gesture_score[0] = 0.9f;
	strcpy(s->gesture[0], "Open_Palm");
	calldata_set_bool(call, "available", f.available && calldata_int(call, "max_age_ms") == 750);
}
int main()
{
	auto *handler = proc_handler_create();
	Fixture f;
	proc_handler_add(
		handler,
		"void sound_signal_read_v1(in string channel, in string stream, in string category, out string kind, out bool connected, out bool available, out bool final, out int sequence, out string text, out string label, out float score)",
		sound, &f);
	proc_handler_add(
		handler,
		"void sight_tracking_read_v1(in string channel, in int max_age_ms, in ptr snapshot, out bool available)",
		sight, &f);
	soma::Endpoint mic{"mic", "Mic", "transcript", true, false};
	soma::Endpoint hand{"hand", "Camera", "hand", true, false};
	auto a = soma::read_observation(handler, soma::Family::Sound, mic);
	auto b = soma::read_observation(handler, soma::Family::Sight, hand);
	bool ok = a && a->text == "<b>literal speech</b>" && b && b->text.find("Open_Palm") != std::string::npos;
	f.final = false;
	ok &= !soma::read_observation(handler, soma::Family::Sound, mic);
	f.bad_abi = true;
	ok &= !soma::read_observation(handler, soma::Family::Sight, hand);
	f.bad_abi = false;
	hand.ambiguous = true;
	ok &= !soma::read_observation(handler, soma::Family::Sight, hand);
	f.classification = true;
	soma::Endpoint audio{"audio", "Audio", "classification", true, false};
	auto c = soma::read_observation(handler, soma::Family::Sound, audio);
	ok &= c && c->text.find("Music") != std::string::npos;
	f.score = std::numeric_limits<double>::infinity();
	ok &= !soma::read_observation(handler, soma::Family::Sound, audio);
	soma::ContextWindow window;
	using Clock = soma::ContextWindow::Clock;
	auto now = Clock::now();
	if (a && b) {
		ok &= window.accept(*a, now) == soma::Admission::Baseline;
		ok &= window.accept(*a, now) == soma::Admission::Duplicate;
		a->sequence++;
		ok &= window.accept(*a, now) == soma::Admission::New;
		ok &= window.accept(*b, now) == soma::Admission::Baseline;
		ok &= window.recent(now).size() == 1;
		for (int i = 0; i < 40; ++i) {
			a->sequence++;
			window.accept(*a, now);
		}
		ok &= window.recent(now).size() == 32;
		window.disconnected(a->family, a->channel);
		ok &= window.recent(now).empty();
		ok &= window.accept(*a, now) == soma::Admission::Baseline;
		a->sequence++;
		ok &= window.accept(*a, now) == soma::Admission::New;
		ok &= window.recent(now + std::chrono::seconds(31)).empty();
		a->sequence = 1;
		ok &= window.accept(*a, now + std::chrono::seconds(31)) == soma::Admission::Reset;
		window.clear();
		ok &= window.recent(now).empty();
		ok &= window.accept(*a, now) == soma::Admission::Baseline;
	}
	proc_handler_destroy(handler);
	if (!ok)
		fprintf(stderr, "Context contract failed\n");
	return ok ? 0 : 1;
}
