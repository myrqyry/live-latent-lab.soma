#include "soma/audience-inbox.hpp"
#include "soma/event-prompt.hpp"
#include <QCoreApplication>
#include <cstdio>
int main(int argc, char **argv)
{
	QCoreApplication app(argc, argv);
	auto *handler = signal_handler_create();
	if (!handler)
		return 1;
	{
		soma::AudienceInbox inbox;
		if (inbox.start(handler, "twitch", "../room", true) || !inbox.start(handler, "twitch", "room", true))
			return 2;
		// The consumer can subscribe before the producer registers its signal.
		if (!signal_handler_add(
			    handler,
			    "void chatterino7_chat_event_v1(int sequence, string type, string platform, string channel, string json)"))
			return 3;
		auto emitEvent = [&](QString type, QString room, QString id, QString origin = "live",
				     QString text = "Hello audience", QString envelopeRoom = {}) {
			QJsonObject event{{"type", type},
					  {"platform", "twitch"},
					  {"channelName", envelopeRoom.isEmpty() ? room : envelopeRoom},
					  {"origin", origin},
					  {"id", id},
					  {"message",
					   QJsonObject{{"id", id},
						       {"text", text},
						       {"user", QJsonObject{{"username", "not retained"}}}}}};
			auto body = QJsonDocument(event).toJson(QJsonDocument::Compact);
			calldata_t c{};
			calldata_set_int(&c, "sequence", 1);
			calldata_set_string(&c, "type", type.toUtf8().constData());
			calldata_set_string(&c, "platform", "twitch");
			calldata_set_string(&c, "channel", room.toUtf8().constData());
			calldata_set_string(&c, "json", body.constData());
			signal_handler_signal(handler, "chatterino7_chat_event_v1", &c);
			calldata_free(&c);
		};
		emitEvent("message", "elsewhere", "a");
		emitEvent("message", "room", "b", "replay");
		emitEvent("message", "room", "c", "live", "Bad", "wrong");
		if (inbox.take())
			return 4;
		emitEvent("message", "room", "d");
		auto event = inbox.take();
		if (!event || event->value("text") != "Hello audience" || event->contains("user"))
			return 5;
		const auto prompt = soma::audience_prompt(*event);
		if (!prompt.contains("Hello audience") || !prompt.contains("concrete suggestion") ||
		    !soma::audience_prompt(QJsonObject{{"text", QString(2048, 'x')}}).isEmpty())
			return 12;
		emitEvent("message", "room", "d");
		if (inbox.take())
			return 6;
		emitEvent("message", "room", "e");
		auto revision = inbox.revision();
		emitEvent("message-delete", "room", "e");
		if (inbox.take() || inbox.revision() == revision)
			return 7;
		inbox.stop();
		emitEvent("message", "room", "f");
		if (inbox.take())
			return 8;
		if (!inbox.start(handler, "twitch", "room", false))
			return 9;
		emitEvent("message", "room", "g");
		event = inbox.take();
		if (!event || event->contains("text"))
			return 10;
		emitEvent("message", "room", "h", "live", QString(2000, 'x'));
		event = inbox.take();
		if (!event || event->contains("text"))
			return 11;
		inbox.stop();
	}
	signal_handler_destroy(handler);
	puts("Audience inbox: exact scope, late registration, live-only, dedup, moderation invalidation and text opt-in PASS");
}
