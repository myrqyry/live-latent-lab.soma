#pragma once
#include <QWidget>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QListWidget>
#include <QLineEdit>
#include <QFileInfo>
#include <QFileDialog>
#include <QJsonObject>
#include <QJsonArray>
#include <QJsonDocument>
#include <QTemporaryFile>
#include <QSaveFile>
#include <QLockFile>
#include <QDir>
#include <QApplication>
#include <QClipboard>
#include <memory>
#include <QDateTime>
#include <QTimer>
#include <functional>
#include "../soma/highlight-montage.hpp"
#include "../soma/highlight-chat.hpp"

// A local journal of OBS-completed replay files, not a second recorder.
class SomaHighlightsWidget final : public QWidget {
public:
	explicit SomaHighlightsWidget(QWidget *parent = nullptr) : QWidget(parent)
	{
		setObjectName("soma-highlights");
		auto *l = new QVBoxLayout(this);
		auto *hint = new QLabel(
			"Save a moment using OBS's active replay buffer. Completed replay files appear here, including saves from OBS hotkeys. Add notes, tick clips to assemble them in journal order, or export a local manifest.",
			this);
		hint->setWordWrap(true);
		l->addWidget(hint);
		save = new QPushButton("Save replay", this);
		save->setObjectName("soma-highlight-save");
		l->addWidget(save);
		status = new QLabel("Replay buffer unavailable", this);
		status->setObjectName("soma-highlight-status");
		status->setWordWrap(true);
		status->setTextFormat(Qt::PlainText);
		l->addWidget(status);
		journalStatus = new QLabel("Session only", this);
		journalStatus->setObjectName("soma-highlight-journal-status");
		journalStatus->setWordWrap(true);
		journalStatus->setTextFormat(Qt::PlainText);
		l->addWidget(journalStatus);
		list = new QListWidget(this);
		list->setObjectName("soma-highlight-list");
		list->setMinimumHeight(100);
		l->addWidget(list);
		note = new QLineEdit(this);
		note->setObjectName("soma-highlight-note");
		note->setMaxLength(512);
		note->setPlaceholderText("Note for selected clip");
		auto *row = new QHBoxLayout;
		row->addWidget(note, 1);
		annotate = new QPushButton("Set note", this);
		annotate->setObjectName("soma-highlight-annotate");
		row->addWidget(annotate);
		l->addLayout(row);
		copy = new QPushButton("Copy selected clip path", this);
		copy->setObjectName("soma-highlight-copy");
		l->addWidget(copy);
		connect(copy, &QPushButton::clicked, this, [this] {
			const int i = list->currentRow();
			if (i >= 0 && i < entries.size())
				QApplication::clipboard()->setText(entries[i].value("path").toString());
		});
		exportButton = new QPushButton("Export clip manifest…", this);
		exportButton->setObjectName("soma-highlight-export");
		l->addWidget(exportButton);
		auto *montageRow = new QHBoxLayout;
		assemble = new QPushButton("Assemble checked clips…", this);
		assemble->setObjectName("soma-highlight-assemble");
		cancelMontage = new QPushButton("Cancel", this);
		cancelMontage->setObjectName("soma-highlight-cancel-montage");
		montageRow->addWidget(assemble, 1);
		montageRow->addWidget(cancelMontage);
		l->addLayout(montageRow);
		montageStatus = new QLabel("Check 2–32 compatible clips to join without re-encoding.", this);
		montageStatus->setObjectName("soma-highlight-montage-status");
		montageStatus->setWordWrap(true);
		montageStatus->setTextFormat(Qt::PlainText);
		l->addWidget(montageStatus);
		connect(list, &QListWidget::itemChanged, this, [this] { refresh(); });
		connect(assemble, &QPushButton::clicked, this, [this] {
			const auto paths = selectedClipPaths();
			if (paths.size() < 2 || paths.size() > 32 || montage.busy())
				return;
			auto target = QFileDialog::getSaveFileName(this, "Save highlight montage", QString(),
								   "Matroska video (*.mkv)", nullptr,
								   QFileDialog::DontConfirmOverwrite);
			if (target.isEmpty())
				return;
			if (QFileInfo(target).suffix().isEmpty())
				target += ".mkv";
			startMontage(paths, target);
		});
		connect(cancelMontage, &QPushButton::clicked, this, [this] { montage.cancel(); });
		montage.onFinished = [this](bool, const QString &message) {
			montageStatus->setText(message);
			refresh();
			auto callback = std::move(chatFinished);
			chatFinished = {};
			if (callback)
				callback(message);
		};
		connect(save, &QPushButton::clicked, this, [this] {
			if (pending || !active || !request || !active())
				return;
			pending = true;
			status->setText("Replay save requested; waiting for OBS completion.");
			deadline.start(10000);
			refresh();
			request();
		});
		deadline.setSingleShot(true);
		connect(&deadline, &QTimer::timeout, this, [this] {
			pending = false;
			status->setText("No replay completion observed. Check OBS before retrying.");
			refresh();
		});
		connect(list, &QListWidget::currentRowChanged, this, [this](int i) {
			note->setText(i >= 0 && i < entries.size() ? entries[i].value("note").toString() : QString());
			refresh();
		});
		connect(annotate, &QPushButton::clicked, this, [this] {
			const int i = list->currentRow();
			if (i < 0 || i >= entries.size())
				return;
			entries[i]["note"] = note->text().trimmed();
			updateRow(i);
			persist();
		});
		connect(exportButton, &QPushButton::clicked, this, [this] {
			const auto path = QFileDialog::getSaveFileName(this, "Export highlight manifest", QString(),
								       "JSON (*.json)", nullptr,
								       QFileDialog::DontConfirmOverwrite);
			if (path.isEmpty())
				return;
			status->setText(exportManifest(path) ? "Clip manifest exported. Media files remain in place."
							     : "Export failed. Choose a new JSON filename.");
		});
		poll.setInterval(500);
		connect(&poll, &QTimer::timeout, this, [this] {
			if (isVisible())
				refresh();
		});
		poll.start();
		refresh();
	}
	void setBackend(std::function<bool()> isActive, std::function<void()> saveReplay)
	{
		active = std::move(isActive);
		request = std::move(saveReplay);
		refresh();
	}
	void refresh()
	{
		save->setEnabled(!pending && active && request && active());
		annotate->setEnabled(list->currentRow() >= 0);
		copy->setEnabled(list->currentRow() >= 0);
		note->setEnabled(annotate->isEnabled());
		exportButton->setEnabled(!entries.isEmpty());
		const auto count = selectedClipPaths().size();
		assemble->setEnabled(!montage.busy() && count >= 2 && count <= 32);
		cancelMontage->setEnabled(montage.busy());
		if (entries.isEmpty() && !pending && status->text() == "Replay buffer unavailable" && save->isEnabled())
			status->setText("Replay buffer active. Ready to save.");
	}
	void saved(const QString &path)
	{
		pending = false;
		deadline.stop();
		const QFileInfo info(path);
		if (path.size() > 4096 || !info.isAbsolute() || !info.isFile() || info.size() <= 0) {
			status->setText("OBS reported a replay save, but the local file could not be verified.");
			refresh();
			return;
		}
		if (entries.size() >= 128) {
			entries.removeFirst();
			delete list->takeItem(0);
		}
		entries.append(
			QJsonObject{{"path", info.absoluteFilePath()},
				    {"bytes", QString::number(info.size())},
				    {"observed_utc", QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs)},
				    {"note", QString()}});
		appendRow(entries.size() - 1);
		list->setCurrentRow(entries.size() - 1);
		status->setText("OBS replay file verified. Journal holds the latest 128 completed saves.");
		persist();
		refresh();
	}
	// The config file is assigned once by the native dock. A second OBS
	// process may collect session notes but never replace the owner's journal.
	bool setJournalFile(const QString &path)
	{
		if (journalLock || !entries.isEmpty() || path.isEmpty())
			return false;
		const QFileInfo dest(path);
		if (!dest.isAbsolute() || dest.isSymLink() || !QDir().mkpath(dest.absolutePath())) {
			journalStatus->setText("Journal unavailable; export this session manually.");
			return false;
		}
		auto lock = std::make_unique<QLockFile>(path + ".lock");
		lock->setStaleLockTime(0); // A live session can hold this lock indefinitely.
		if (!lock->tryLock(0)) {
			journalStatus->setText("Journal in use or inaccessible; session only.");
			return false;
		}
		QFile file(path);
		QList<QJsonObject> loaded;
		if (file.exists()) {
			bool valid = file.open(QIODevice::ReadOnly) && file.size() <= maxJournalBytes;
			QJsonParseError error{};
			const auto bytes = valid ? file.read(maxJournalBytes + 1) : QByteArray();
			const auto root = QJsonDocument::fromJson(bytes, &error).object();
			valid = valid && bytes.size() <= maxJournalBytes && error.error == QJsonParseError::NoError &&
				root.value("version").toInt() == 1 && root.value("clips").isArray() &&
				root.value("clips").toArray().size() <= 128;
			if (valid)
				for (const auto &v : root.value("clips").toArray()) {
					const auto e = v.toObject();
					const auto clipPath = e.value("path").toString(),
						   timestamp = e.value("observed_utc").toString();
					bool sizeOK = false;
					const auto count = e.value("bytes").toString().toLongLong(&sizeOK);
					if (!v.isObject() || clipPath.isEmpty() || clipPath.size() > 4096 ||
					    !QFileInfo(clipPath).isAbsolute() || !sizeOK || count <= 0 ||
					    timestamp.size() > 64 ||
					    !QDateTime::fromString(timestamp, Qt::ISODateWithMs).isValid() ||
					    !e.value("note").isString() || e.value("note").toString().size() > 512) {
						valid = false;
						break;
					}
					loaded.append(QJsonObject{{"path", clipPath},
								  {"bytes", QString::number(count)},
								  {"observed_utc", timestamp},
								  {"note", e.value("note")}});
				}
			if (!valid) {
				journalStatus->setText("Unreadable journal preserved; export this session manually.");
				return false;
			}
		}
		journalPath = path;
		journalLock = std::move(lock);
		entries = std::move(loaded);
		for (int i = 0; i < entries.size(); ++i)
			appendRow(i);
		if (!entries.isEmpty())
			list->setCurrentRow(entries.size() - 1);
		journalStatus->setText("Local journal · saved automatically");
		refresh();
		return true;
	}
	QStringList selectedClipPaths() const
	{
		QStringList paths;
		for (int i = 0; i < list->count() && i < entries.size(); ++i)
			if (list->item(i)->checkState() == Qt::Checked)
				paths.append(entries[i].value("path").toString());
		return paths;
	}
	QJsonArray chatSnapshot() const
	{
		QJsonArray result;
		const auto selected = selectedClipPaths();
		if (selected.size() > 8)
			return {};
		for (int i = selected.isEmpty() ? qMax(0, int(entries.size()) - 8) : 0; i < entries.size(); ++i)
			if (selected.isEmpty() || list->item(i)->checkState() == Qt::Checked)
				result.append(soma::highlight_chat_record(entries[i]));
		return result;
	}
	QStringList chatPlanPaths(const QJsonArray &snapshot, const QJsonArray &ids) const
	{
		const auto paths = soma::highlight_chat_paths(snapshot, ids);
		if (paths.isEmpty())
			return {};
		for (const auto &id : ids) {
			const int index = id.toString().mid(1).toInt() - 1;
			const auto record = snapshot[index].toObject();
			const auto entry = record.value("entry").toObject();
			if (!entries.contains(entry) || soma::highlight_chat_record(entry) != record)
				return {};
		}
		return paths;
	}
	QString assembleChat(const QJsonArray &snapshot, const QJsonArray &ids, QWidget *parent,
			     std::function<bool()> current, std::function<void(QString)> finished)
	{
		const auto paths = chatPlanPaths(snapshot, ids);
		if (paths.isEmpty() || montage.busy() || !current())
			return "Highlight plan changed or renderer busy. Refresh attachment.";
		auto target = QFileDialog::getSaveFileName(parent, "Save highlight montage", {},
							   "Matroska video (*.mkv)", nullptr,
							   QFileDialog::DontConfirmOverwrite);
		if (target.isEmpty())
			return "Cancelled; nothing exported.";
		if (QFileInfo(target).suffix().isEmpty())
			target += ".mkv";
		if (!current() || chatPlanPaths(snapshot, ids) != paths || montage.busy())
			return "Highlight plan changed; nothing exported.";
		if (!startMontage(paths, target))
			return montage.lastError();
		chatFinished = std::move(finished);
		return "Joining selected clips locally…";
	}
	bool assembleChecked(const QString &target) { return startMontage(selectedClipPaths(), target); }
	bool exportManifest(const QString &path) const
	{
		QFileInfo dest(path);
		if (entries.isEmpty() || path.isEmpty() || dest.suffix().compare("json", Qt::CaseInsensitive) != 0 ||
		    dest.exists() || dest.isSymLink())
			return false;
		const auto bytes = journalBytes();
		// Same-directory temporary file; QFile::rename refuses existing targets.
		QTemporaryFile file(dest.absolutePath() + "/.soma-highlight-XXXXXX");
		if (!file.open() || file.write(bytes) != bytes.size() || !file.flush())
			return false;
		file.close();
		return file.rename(dest.absoluteFilePath()) && (file.setAutoRemove(false), true);
	}

private:
	static constexpr qint64 maxJournalBytes = 4 * 1024 * 1024;
	QByteArray journalBytes() const
	{
		QJsonArray clips;
		for (const auto &e : entries)
			clips.append(e);
		return QJsonDocument(QJsonObject{{"version", 1}, {"clips", clips}}).toJson();
	}
	void persist()
	{
		if (!journalLock)
			return;
		QSaveFile file(journalPath);
		file.setDirectWriteFallback(false);
		const auto bytes = journalBytes();
		if (bytes.size() <= maxJournalBytes && file.open(QIODevice::WriteOnly) &&
		    file.write(bytes) == bytes.size() && file.commit())
			journalStatus->setText("Local journal · saved automatically");
		else
			journalStatus->setText("Journal write failed; export this session manually.");
	}
	bool startMontage(const QStringList &paths, const QString &target)
	{
		if (montage.busy())
			return false;
		if (!montage.start(paths, target)) {
			montageStatus->setText(montage.lastError());
			refresh();
			return false;
		}
		montageStatus->setText("Checking streams and joining locally…");
		refresh();
		return true;
	}
	void appendRow(int i)
	{
		auto *item = new QListWidgetItem;
		item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
		item->setCheckState(Qt::Unchecked);
		list->addItem(item);
		updateRow(i);
	}
	void updateRow(int i)
	{
		const auto &e = entries[i];
		const auto n = e.value("note").toString();
		auto *item = list->item(i);
		const QFileInfo info(e.value("path").toString());
		item->setText((info.isFile() && info.size() > 0 ? QString() : QString("[Missing] ")) + info.fileName() +
			      (n.isEmpty() ? QString() : " · " + n));
		item->setToolTip(e.value("path").toString());
	}
	std::function<bool()> active;
	std::function<void()> request;
	bool pending = false;
	QTimer deadline, poll;
	QList<QJsonObject> entries;
	QString journalPath;
	std::unique_ptr<QLockFile> journalLock;
	std::function<void(QString)> chatFinished;
	soma::HighlightMontage montage;
	QPushButton *save, *annotate, *exportButton, *copy, *assemble, *cancelMontage;
	QLabel *status, *journalStatus, *montageStatus;
	QListWidget *list;
	QLineEdit *note;
};
