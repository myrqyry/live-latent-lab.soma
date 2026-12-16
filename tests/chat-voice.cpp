#include "soma/chat-voice.hpp"
#include <QCoreApplication>
#include <cstdio>
#define CHECK(x) do {if(!(x)){fprintf(stderr,"failed line %d: %s\n",__LINE__,#x);return 1;}}while(0)
int main(int argc, char **argv)
{
	QCoreApplication app(argc, argv);
	soma::DictationWindow w;
	CHECK(w.start({true, 7, "old"}));
	CHECK(w.accept({true, 7, "old"}) == soma::DictationResult::Unchanged);
	CHECK(w.accept({true, 8, "hello"}) == soma::DictationResult::Added);
	CHECK(w.accept({true, 8, "hello"}) == soma::DictationResult::Unchanged);
	CHECK(w.accept({true, 9, "world"}) == soma::DictationResult::Added);
	CHECK(w.finish() == "hello world");
	CHECK(w.accept({true, 10, "late"}) == soma::DictationResult::Invalid);
	CHECK(w.start({true, 0, {}}));
	CHECK(w.accept({true, 1, "first"}) == soma::DictationResult::Added);
	CHECK(w.accept({true, 3, "missed"}) == soma::DictationResult::Invalid);
	CHECK(w.finish().isEmpty());
	CHECK(w.start({true, 7, {}}));
	CHECK(w.accept({true, 6, "reset"}) == soma::DictationResult::Invalid);
	CHECK(w.start({true, 7, {}}));
	CHECK(w.accept({false, 7, {}}) == soma::DictationResult::Invalid);
	CHECK(w.start({true, 7, {}}));
	CHECK(w.accept({true, 8, QString(2049, 'x')}) == soma::DictationResult::Invalid);
	CHECK(!w.start({false, 0, {}}));
	CHECK(soma::monitor_only_route(OBS_MONITORING_TYPE_MONITOR_ONLY, 0));
	CHECK(!soma::monitor_only_route(OBS_MONITORING_TYPE_MONITOR_ONLY, 1));
	CHECK(!soma::monitor_only_route(OBS_MONITORING_TYPE_MONITOR_AND_OUTPUT, 0));
	CHECK(!soma::monitor_only_route(OBS_MONITORING_TYPE_NONE, 0));
	puts("CHAT_VOICE boundaries PASS");
}
