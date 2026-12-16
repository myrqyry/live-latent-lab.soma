// Built using the actual Chatterino native-host test target's compile/link
// environment. Uses real Channel/ChatBridge publication, no provider account.
#include "obs/ChatBridge.hpp"
#include "obs/DockContents.hpp"
#include "common/Args.hpp"
#include "common/Modes.hpp"
#include "common/network/NetworkManager.hpp"
#include "providers/IvrApi.hpp"
#include "providers/twitch/api/Helix.hpp"
#include "singletons/Paths.hpp"
#include "singletons/Resources.hpp"
#include "singletons/Settings.hpp"
#include "singletons/Updates.hpp"
#include "singletons/WindowManager.hpp"
#include "util/AsyncRuntime.hpp"
#include "soma/audience-inbox.hpp"
#include "soma/event-prompt.hpp"
#include "soma/synapse.hpp"
#include <QApplication>
#include <QThread>
#include <QTemporaryDir>
#include <QFile>
#include <cstdio>
using namespace chatterino;
using namespace chatterino::obschat;
template<class F> bool until(F test, int ms = 3000)
{
	QElapsedTimer age;
	age.start();
	while (age.elapsed() < ms) {
		QCoreApplication::processEvents();
		if (test())
			return true;
		QThread::msleep(5);
	}
	return false;
}
#define CHECK(x) do {if(!(x)){fprintf(stderr,"FAIL %s\\n",#x);return false;}}while(false)
static bool qualify(const QString &dir, const QString &exe, const QString &model)
{
	auto *handler = signal_handler_create();
	if (!handler)
		return false;
	struct Handler {
		signal_handler_t *h;
		~Handler() { signal_handler_destroy(h); }
	} cleanup{handler};
	soma::AudienceInbox inbox;
	CHECK(inbox.start(handler, "twitch", "room", true));
	CHECK(registerSignals(handler));
	const auto path = dir + "/bridge.json";
	QFile f(path);
	CHECK(f.open(QIODevice::WriteOnly));
	f.write(QJsonDocument(QJsonObject{{"version", 1},
					  {"channels", QJsonArray{"twitch:room", "kick:room"}},
					  {"signals", true},
					  {"stream", false},
					  {"actions", false}})
			.toJson());
	f.close();
	ChatBridge bridge(path, handler);
	auto channel = std::make_shared<Channel>("room", Channel::Type::Twitch);
	auto other = std::make_shared<Channel>("other", Channel::Type::Twitch);
	auto kick = std::make_shared<Channel>("room", Channel::Type::Kick);
	auto make = [](QString id, QString body, MessageFlags flags = {}) {
		auto m = std::make_shared<Message>();
		m->id = id;
		m->loginName = "fixtureviewer";
		m->messageText = body;
		m->flags = flags;
		m->timestamp = QDateTime::currentDateTime();
		return m;
	};
	channel->addMessage(make("whisper", "private fixture", MessageFlag::Whisper), MessageContext::Original);
	channel->addMessage(make("held", "held fixture", MessageFlag::AutoMod), MessageContext::Original);
	channel->addMessage(make("repost", "history fixture"), MessageContext::Repost);
	channel->addMessage(make("mirror", "mirrored fixture", MessageFlag::SharedMessage), MessageContext::Original);
	other->addMessage(make("other", "other room fixture"), MessageContext::Original);
	kick->addMessage(make("kick", "other platform fixture"), MessageContext::Original);
	CHECK(!until([&] { return inbox.take().has_value(); }, 500));
	channel->addMessage(make("public", "Please lower the music volume."), MessageContext::Original);
	std::optional<QJsonObject> event;
	CHECK(until([&] {
		event = inbox.take();
		return event.has_value();
	}));
	CHECK(event->value("text") == "Please lower the music volume." && !event->contains("user"));
	channel->addMessage(make("public", "Duplicate fixture"), MessageContext::Original);
	CHECK(!until([&] { return inbox.take().has_value(); }, 500));
	const auto revision = inbox.revision();
	channel->disableMessage("public");
	CHECK(until([&] { return inbox.revision() != revision; }));
	CHECK(!inbox.take());
	CHECK(inbox.start(handler, "twitch", "room", false));
	channel->addMessage(make("meta", "Private-to-model fixture"), MessageContext::Original);
	CHECK(until([&] {
		event = inbox.take();
		return event.has_value();
	}));
	CHECK(!event->contains("text"));
	CHECK(inbox.start(handler, "twitch", "room", true));
	channel->addMessage(make("model", "Please lower the music volume."), MessageContext::Original);
	CHECK(until([&] {
		event = inbox.take();
		return event.has_value();
	}));
	const auto prompt = soma::audience_prompt(*event);
	CHECK(prompt.contains("Please lower the music volume.") && !prompt.contains("fixtureviewer"));
	if (!exe.isEmpty()) {
		soma::Synapse runtime({}, dir + "/profiles.json", dir + "/agents.json");
		CHECK(runtime.startManaged({exe, model, 0, 2048, 2, true}));
		CHECK(until([&] { return runtime.managed().ready() || !runtime.managed().running(); }, 60000) &&
		      runtime.managed().ready());
		soma::AgentProfile profile{"fixture",
					   "Producer",
					   "Offer concise actionable suggestions. Do not execute any action.",
					   {}};
		auto messages = soma::AgentConversation{}.messages(profile, prompt);
		QString answer, error;
		bool done = false;
		CHECK(runtime.chatManagedMessages(
			messages,
			[&](QString t, QString e) {
				answer = t;
				error = e;
				done = true;
			},
			128));
		CHECK(until([&] { return done; }, 90000));
		fprintf(stderr, "Actual audience-to-agent response: %s / %s\\n", qPrintable(answer), qPrintable(error));
		CHECK(error.isEmpty() && answer.contains("music", Qt::CaseInsensitive) &&
		      answer.contains("volume", Qt::CaseInsensitive));
		runtime.shutdown();
	}
	inbox.stop();
	channel->addMessage(make("off", "Disabled fixture"), MessageContext::Original);
	CHECK(!until([&] { return inbox.take().has_value(); }, 500));
	puts("PASS actual Chatterino Channel -> ChatBridge -> Soma audience inbox, privacy, dedup, moderation, metadata-only, optional local model");
	return true;
}
int main(int argc, char **argv)
{
	QApplication host(argc, argv);
	host.setQuitOnLastWindowClosed(false);
	QTemporaryDir config;
	if (!config.isValid())
		return 1;
	const auto args = Args::forEmbeddedHost(config.path());
	const Modes modes(args);
	const Paths paths(args, modes);
	Settings settings(modes, args, paths.settingsDirectory);
	Updates updates(modes, paths, settings);
	initResources();
	IvrApi::initialize();
	Helix::initialize();
	AsyncRuntime::beginEmbedded();
	NetworkManager::init();
	DockContents contents;
	Application app(settings, paths, args, modes, updates);
	app.getWindows()->setEmbeddedParent(&contents);
	app.initialize(settings, paths);
	const bool ok = qualify(config.path(), argc == 3 ? QString::fromUtf8(argv[1]) : QString{},
				argc == 3 ? QString::fromUtf8(argv[2]) : QString{});
	app.aboutToQuit();
	settings.disableSave();
	app.stop();
	return ok ? 0 : 1;
}
