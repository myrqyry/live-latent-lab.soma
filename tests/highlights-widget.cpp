#include "features/highlights-widget.hpp"
#include <QApplication>
#include <QTemporaryDir>
#include <QFile>
#include <QJsonDocument>
#include <cstdlib>
#include <cstdio>
#define CHECK(x) do {if(!(x)){std::fprintf(stderr,"failed at %d: %s\n",__LINE__,#x);return 1;}}while(0)
int main(int argc, char **argv)
{
	QApplication app(argc, argv);
	QTemporaryDir dir;
	CHECK(dir.isValid());
	SomaHighlightsWidget widget;
	bool active = false;
	int requests = 0;
	widget.setBackend([&] { return active; }, [&] { ++requests; });
	auto *save = widget.findChild<QPushButton *>("soma-highlight-save");
	auto *list = widget.findChild<QListWidget *>("soma-highlight-list");
	auto *note = widget.findChild<QLineEdit *>("soma-highlight-note");
	auto *annotate = widget.findChild<QPushButton *>("soma-highlight-annotate");
	CHECK(save && list && note && annotate && !save->isEnabled());
	active = true;
	widget.refresh();
	CHECK(save->isEnabled());
	save->click();
	save->click();
	CHECK(requests == 1 && !save->isEnabled() && list->count() == 0);
	widget.saved(dir.filePath("missing.mkv"));
	CHECK(list->count() == 0 && save->isEnabled());
	auto path = dir.filePath("real.mkv");
	QFile f(path);
	CHECK(f.open(QIODevice::WriteOnly));
	CHECK(f.write("fixture", 7) == 7);
	f.close();
	widget.saved(path);
	CHECK(list->count() == 1);
	note->setText("Opening moment");
	annotate->click();
	auto output = dir.filePath("manifest.json");
	CHECK(widget.exportManifest(output));
	QFile mf(output);
	CHECK(mf.open(QIODevice::ReadOnly));
	auto root = QJsonDocument::fromJson(mf.readAll()).object();
	auto entries = root.value("clips").toArray();
	CHECK(root.value("version").toInt() == 1 && entries.size() == 1);
	auto clip = entries[0].toObject();
	CHECK(clip.value("path").toString() == path && clip.value("note").toString() == "Opening moment" &&
	      clip.value("bytes").toString() == "7");
	CHECK(!widget.exportManifest(path)); // Never overwrite a clip.
	// The montage selection is explicit and separate from the annotation row.
	auto *assemble = widget.findChild<QPushButton *>("soma-highlight-assemble");
	CHECK(assemble && !assemble->isEnabled() && widget.selectedClipPaths().isEmpty());
	list->item(0)->setCheckState(Qt::Checked);
	CHECK(widget.selectedClipPaths() == QStringList{path});
	auto second = dir.filePath("second clip's.mkv");
	QFile g(second);
	CHECK(g.open(QIODevice::WriteOnly));
	CHECK(g.write("second", 6) == 6);
	g.close();
	widget.saved(second);
	CHECK(widget.selectedClipPaths() == QStringList{path});
	list->item(1)->setCheckState(Qt::Checked);
	CHECK(assemble->isEnabled() && widget.selectedClipPaths() == (QStringList{path, second}));
	const auto snapshot = widget.chatSnapshot();
	CHECK(snapshot.size() == 2);
	const auto publicRows = soma::highlight_chat_rows(snapshot);
	CHECK(publicRows.size() == 2 && publicRows[0].toObject().value("note") == "Opening moment");
	CHECK(!QJsonDocument(publicRows).toJson().contains(dir.path().toUtf8()));
	auto plan = soma::highlight_chat_reply(
		R"({"text":"Start with clip 2, finish with clip 1","clips":["H2","H1"]})", snapshot);
	CHECK(plan && plan->clips == QJsonArray({"H2", "H1"}));
	CHECK(widget.chatPlanPaths(snapshot, plan->clips) == (QStringList{second, path}));
	CHECK(!soma::highlight_chat_reply(R"({"text":"invalid","clips":["H1","H1"]})", snapshot));
	CHECK(!soma::highlight_chat_reply(R"({"text":"invalid","clips":["H1","H9"]})", snapshot));
	CHECK(soma::highlight_chat_reply(R"({"text":"No content available"})", snapshot)->clips.isEmpty());
	note->setText("Changed note");
	annotate->click();
	CHECK(widget.chatPlanPaths(snapshot, plan->clips).isEmpty());
	const auto fresh = widget.chatSnapshot();
	CHECK(widget.chatPlanPaths(fresh, plan->clips) == (QStringList{second, path}));
	CHECK(QFile::remove(second));
	CHECK(widget.chatPlanPaths(fresh, plan->clips).isEmpty());
	CHECK(widget.selectedClipPaths().size() == 2); // Missing selections are not silently dropped.
	CHECK(!widget.assembleChecked(dir.filePath("missing-montage.mkv")));

	for (int i = 0; i < 140; ++i)
		widget.saved(path);
	CHECK(list->count() == 128);
	active = false;
	widget.refresh();
	CHECK(!save->isEnabled());
	// A completed save and its note survive a fresh widget/process.
	const auto journal = dir.filePath("journal.json");
	{
		SomaHighlightsWidget first;
		CHECK(first.setJournalFile(journal));
		first.saved(path);
		first.findChild<QLineEdit *>("soma-highlight-note")->setText("Keep this");
		first.findChild<QPushButton *>("soma-highlight-annotate")->click();
		QFile oldLock(journal + ".lock");
		CHECK(oldLock.open(QIODevice::ReadOnly));
		CHECK(oldLock.setFileTime(QDateTime::currentDateTimeUtc().addSecs(-120),
					  QFileDevice::FileModificationTime));
		oldLock.close();
		SomaHighlightsWidget competing;
		CHECK(!competing.setJournalFile(journal));
		competing.saved(path); // Must not replace another writer's journal.
	}
	{
		SomaHighlightsWidget reopened;
		CHECK(reopened.setJournalFile(journal));
		auto *rows = reopened.findChild<QListWidget *>("soma-highlight-list");
		CHECK(rows->count() == 1 && rows->item(0)->text().contains("Keep this"));
		CHECK(QFile::remove(path));
	}
	{
		SomaHighlightsWidget reopened;
		CHECK(reopened.setJournalFile(journal));
		auto *rows = reopened.findChild<QListWidget *>("soma-highlight-list");
		CHECK(rows->count() == 1 && rows->item(0)->text().contains("Missing") &&
		      rows->item(0)->text().contains("Keep this"));
		CHECK(reopened.exportManifest(dir.filePath("missing-media.json")));
	}
	const auto corrupt = dir.filePath("corrupt.json");
	QFile bad(corrupt);
	CHECK(bad.open(QIODevice::WriteOnly));
	CHECK(bad.write("broken") == 6);
	bad.close();
	{
		SomaHighlightsWidget damaged;
		CHECK(!damaged.setJournalFile(corrupt));
		auto *rows = damaged.findChild<QListWidget *>("soma-highlight-list");
		CHECK(rows->count() == 0);
		CHECK(bad.open(QIODevice::ReadOnly) && bad.readAll() == "broken");
		bad.close();
	}
	puts("Highlights: explicit save, completion only, notes, bounded manifest, clip preservation PASS");
}
