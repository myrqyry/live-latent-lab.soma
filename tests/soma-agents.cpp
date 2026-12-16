#include "soma/domain-skills.hpp"
#include "soma/agent-profiles.hpp"
#include "soma/agent-memory.hpp"
#include "soma/agent-events.hpp"
#include "soma/music-event-gate.hpp"
#include <QCoreApplication>
#include <QTemporaryDir>
#include <cstdio>
int main(int argc, char **argv)
{
	QCoreApplication app(argc, argv);
	QTemporaryDir dir;
	{
		const auto file = dir.filePath("skills.json");
		soma::DomainSkills skills(file);
		if (!skills.load() || skills.rows().size() != 4)
			return 80;
		auto audio = skills.select("Mute my microphone");
		if (audio.size() != 1 || audio.first().name != "obs-audio-engineer" ||
		    !skills.select("Hello there").isEmpty())
			return 81;
		if (!skills.setEnabled("obs-audio-engineer", false) || !skills.select("Mute my microphone").isEmpty())
			return 82;
		const QString markdown =
			"---\nname: cue-sheet\ndescription: Rehearsal cue planning\n---\nUse cue markers, never execute commands.";
		if (!skills.importMarkdown(markdown) || skills.importMarkdown(markdown) ||
		    skills.importMarkdown("---\nname: obs-scene-director\ndescription: override\n---\nReplace it"))
			return 83;
		if (!skills.select("cue-sheet").isEmpty() || !skills.setEnabled("cue-sheet", true) ||
		    skills.select("cue-sheet").size() != 1)
			return 84;
		soma::DomainSkills reopened(file);
		if (!reopened.load() || !reopened.select("Mute microphone").isEmpty() ||
		    reopened.select("cue-sheet").size() != 1)
			return 85;
		auto chosen = reopened.select("cue-sheet and scene layout and chat overlay and recording");
		if (chosen.size() > 3 || chosen.first().name != "cue-sheet" ||
		    soma::skill_guidance(chosen).toUtf8().size() > 4096)
			return 86;
		if (!reopened.remove("cue-sheet") || reopened.remove("obs-scene-director") ||
		    skills.setEnabled("obs-audio-engineer", true))
			return 87;
		QFile f(file);
		if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate) || f.write("invalid") != 7)
			return 88;
		f.close();
		if (reopened.load() || reopened.setEnabled("obs-scene-director", false) ||
		    !reopened.select("scene").isEmpty())
			return 89;
	}
	const auto path = dir.filePath("agents.json");
	soma::AgentProfiles profiles(path);
	if (!profiles.load() || !profiles.rows().isEmpty())
		return 1;
	auto a = profiles.create("Producer", "Concise producer", "Keep music quiet");
	auto b = profiles.create("Narrator", "Describe scenes", "Use short sentences");
	if (a.isEmpty() || b.isEmpty() || a == b ||
	    !profiles.update(a, "Producer renamed", "Concise producer", "Keep music quiet"))
		return 2;
	soma::AgentProfiles other(path);
	if (!other.load() || other.find(a)->name != "Producer renamed" ||
	    other.find(b)->memory != "Use short sentences")
		return 3;
	if (profiles.update(a, "Bad", "", QString(8193, 'x')) ||
	    profiles.create("Narrator", "Other", "").isEmpty() == false)
		return 4;
	soma::AgentConversation chat;
	auto prompt = chat.messages(*profiles.find(a), "Hello");
	if (prompt.size() != 2 || prompt.first().toObject().value("role") != "system" ||
	    !prompt.first().toObject().value("content").toString().contains("Keep music quiet") ||
	    prompt.first().toObject().value("content").toString().contains("Use short sentences"))
		return 5;
	if (!chat.record("Hello", "Hi") || chat.messages(*profiles.find(a), "Next").size() != 4)
		return 6;
	chat.clear();
	if (chat.messages(*profiles.find(b), "Next").size() != 2 || !chat.record("Next", "Response"))
		return 7;
	for (int i = 0; i < 20; i++)
		if (!chat.record("Question", "Answer"))
			return 8;
	if (chat.messages(*profiles.find(b), "Latest").size() > 10)
		return 9;
	const auto storeA = soma::agent_collection(a), storeB = soma::agent_collection(b);
	const auto sourceA = soma::agent_note_source(a), sourceB = soma::agent_note_source(b);
	if (storeA.isEmpty() || storeA == storeB || !soma::agent_collection("../").isEmpty() || sourceA == sourceB)
		return 15;
	QJsonArray hits{QJsonObject{{"source_uri", sourceA},
				    {"text", "A private fixture note"},
				    {"document_id", 1},
				    {"chunk_index", 0}}};
	auto evidence = soma::agent_recall(a, QJsonObject{{"data", hits}});
	if (!evidence || evidence->size() != 1 || soma::agent_recall(b, QJsonObject{{"data", hits}}))
		return 16;
	hits.append(
		QJsonObject{{"source_uri", sourceB}, {"text", "Wrong profile"}, {"document_id", 2}, {"chunk_index", 0}});
	if (soma::agent_recall(a, QJsonObject{{"data", hits}}))
		return 17;
	auto recalled = chat.messages(*profiles.find(a), "Find note", *evidence);
	if (recalled.isEmpty() ||
	    !recalled.last().toObject().value("content").toString().contains("A private fixture note") ||
	    recalled.first().toObject().value("content").toString().contains("A private fixture note"))
		return 18;
	if (chat.messages(*profiles.find(a), "Find note").last().toObject().value("content") != "Find note")
		return 19;
	if (soma::agent_recall(a, QJsonObject{{"data", QJsonArray{}}})->size() != 0)
		return 20;
	soma::AgentSignalGate gate;
	auto observation = [](QString kind, QString text, int sequence, int age = 0) {
		return QJsonArray{QJsonObject{{"family", "Sound"},
					      {"channel", "fixture"},
					      {"kind", kind},
					      {"sequence", QString::number(sequence)},
					      {"receipt_age_ms", age},
					      {"text", text}}};
	};
	if (gate.observe(observation("classification", "Music (score 0.7)", 1)) ||
	    gate.observe(observation("classification", "Music (score 0.9)", 2)))
		return 21;
	auto changed = gate.observe(observation("classification", "Speech (score 0.8)", 3));
	if (!changed || changed->value("text") != "Speech (score 0.8)" ||
	    gate.observe(observation("classification", "Speech (score 0.8)", 3)))
		return 22;
	if (gate.observe(observation("transcript", "Private transcript", 4)) ||
	    gate.observe(observation("classification", "Noise (score 0.8)", 5, 16000)))
		return 23;
	gate.clear();
	if (gate.observe(observation("classification", "Noise (score 0.8)", 6)))
		return 24;
	gate.clear();
	auto body = [](QString text, int sequence) {
		return QJsonArray{QJsonObject{{"family", "Sight"},
					      {"channel", "body"},
					      {"kind", "whole body"},
					      {"sequence", QString::number(sequence)},
					      {"receipt_age_ms", 0},
					      {"text", text}}};
	};
	if (gate.observe(body("whole body: 0 landmarks [640x480]", 1)) ||
	    !gate.observe(body("whole body: 133 landmarks [640x480]", 2)))
		return 25;
	// A first observation, repeated beat pulses, jitter, pause/seek and
	// provider loss must not create an unsolicited model request.
	soma::MusicEventGate music;
	synapse_music_intent_v1 frame{};
	frame.version = 1;
	frame.size = sizeof(frame);
	auto sample = [&](uint64_t ms, double pos, float chorus, float breakdown, float beat = 0.f) {
		frame.timestamp_ns = ms * 1000000;
		frame.position_ms = pos;
		frame.levels[SYNAPSE_CHORUS_POWER] = chorus;
		frame.levels[SYNAPSE_BREAKDOWN_RELIEF] = breakdown;
		frame.levels[SYNAPSE_BEAT_PULSE] = beat;
		return music.observe(frame, frame.timestamp_ns);
	};
	if (sample(1000, 0, .8f, 0) || sample(1200, 200, .9f, 0, 1) || sample(1400, 400, 0, 0, 1))
		return 90;
	auto chorus = sample(1600, 600, .8f, 0);
	if (!chorus || chorus->value("kind") != "chorus power" || sample(1800, 800, .7f, 0))
		return 91;
	if (sample(2000, 1000, .25f, 0) || sample(2200, 1200, .55f, 0) || sample(2400, 1400, .1f, 0))
		return 92;
	auto breakdown = sample(2600, 1600, .8f, .9f);
	if (!breakdown || breakdown->value("kind") != "breakdown relief")
		return 93;
	if (sample(2800, 0, .9f, 0) || sample(3000, 0, 0, 0) || sample(3200, 200, .9f, 0))
		return 94;
	music.observe(std::nullopt, 3400000000ULL);
	if (sample(3600, 600, 0, .8f) || music.observe(frame, frame.timestamp_ns + 100000000))
		return 95;
	if (sample(3800, 800, .9f, 0))
		return 96;
	if (!profiles.update(a, "Producer", "New role", "New note") || other.remove(b) || other.available())
		return 10;
	if (!other.load() || !other.remove(b) || other.find(b))
		return 11;
	QFile f(path);
	if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate) || f.write("bad") != 3)
		return 12;
	f.close();
	if (other.load() || !other.create("No", "No", "").isEmpty())
		return 13;
	if (!f.open(QIODevice::ReadOnly) || f.readAll() != "bad")
		return 14;
	puts("Agent profiles: isolated notes, stable identity, bounded conversation, stale and corrupt preservation PASS");
}
