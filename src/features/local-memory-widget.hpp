#pragma once
#include "output-panel.hpp"
#include "quick-model-widget.hpp"
#include "../soma/synapse.hpp"
#include <QComboBox>
#include <QFileDialog>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPointer>
#include <QPushButton>
#include <QTimer>
#include <QSignalBlocker>
#include <QHBoxLayout>
#include <QShowEvent>
#include <QHideEvent>
#include <QVBoxLayout>
class SomaLocalMemoryWidget final : public QWidget {
public:
	explicit SomaLocalMemoryWidget(std::shared_ptr<soma::Synapse> runtime, QWidget *parent = nullptr)
		: QWidget(parent),
		  runtime_(std::move(runtime))
	{
		auto *layout = new QVBoxLayout(this);
		auto *note = new QLabel(
			"Local semantic index (separate from Chimera). Stores vectors, your notes and provenance; not original media. Start and bind a managed embedding model first.",
			this);
		note->setWordWrap(true);
		layout->addWidget(note);
		layout->addWidget(new SomaQuickModelWidget(runtime_, this, true));
		auto *setup = new QPushButton("Configure embedding models…", this);
		setup->setObjectName("soma-local-index-setup");
		layout->addWidget(setup);
		bind_ = new QPushButton("Bind current embedding space", this);
		bind_->setObjectName("soma-local-index-bind");
		layout->addWidget(bind_);
		status_ = new QLabel(this);
		status_->setWordWrap(true);
		status_->setTextFormat(Qt::PlainText);
		status_->setObjectName("soma-local-index-status");
		layout->addWidget(status_);
		source_ = new QLineEdit(this);
		source_->setPlaceholderText("Source / provenance");
		source_->setText("Manual entry");
		source_->setToolTip(
			"Editable provenance saved with the note. Manual entry does not imply an external source.");
		source_->setObjectName("soma-local-index-source");
		layout->addWidget(source_);
		input_ = new QPlainTextEdit(this);
		input_->setPlaceholderText("Note to remember, media description, or search query");
		input_->setObjectName("soma-local-index-input");
		layout->addWidget(input_, 1);
		auto *row = new QHBoxLayout;
		layout->addLayout(row);
		store_ = new QPushButton("Remember text", this);
		store_->setObjectName("soma-local-index-store");
		row->addWidget(store_);
		media_ = new QPushButton("Remember media…", this);
		media_->setObjectName("soma-local-index-media");
		row->addWidget(media_);
		search_ = new QPushButton("Search", this);
		search_->setObjectName("soma-local-index-search");
		row->addWidget(search_);
		entries_ = new QComboBox(this);
		entries_->setObjectName("soma-local-index-entries");
		layout->addWidget(entries_);
		auto *manage = new QHBoxLayout;
		layout->addLayout(manage);
		refresh_ = new QPushButton("Refresh records", this);
		manage->addWidget(refresh_);
		remove_ = new QPushButton("Delete selected record…", this);
		remove_->setObjectName("soma-local-index-remove");
		manage->addWidget(remove_);
		result_ = new QPlainTextEdit(this);
		result_->setReadOnly(true);
		result_->setObjectName("soma-local-index-result");
		layout->addWidget(soma_output_panel(result_, "Local memory result", "soma-local-index-copy"), 1);
		connect(bind_, &QPushButton::clicked, this, [this] {
			if (runtime_->localIndex().bind()) {
				result_->setPlainText("Verifying model, projector and runtime hashes locally…");
				entries_->clear();
			} else
				result_->setPlainText(runtime_->localIndex().status());
			sync();
		});
		connect(store_, &QPushButton::clicked, this, [this] { store("text", {}); });
		connect(media_, &QPushButton::clicked, this, [this] {
			const auto identity = runtime_->localIndex().identity();
			const auto rev = runtime_->embeddingModel().revision();
			const auto path = QFileDialog::getOpenFileName(this, "Select local media to remember", {},
								       "Media (*.png *.jpg *.jpeg *.wav)");
			if (path.isEmpty())
				return;
			if (identity.isEmpty() || identity != runtime_->localIndex().identity() ||
			    rev != runtime_->embeddingModel().revision()) {
				result_->setPlainText("Embedding model changed; nothing stored.");
				return;
			}
			QFile file(path);
			if (!file.open(QIODevice::ReadOnly) || file.size() > 180000) {
				result_->setPlainText("Media must be readable and at most 180000 bytes.");
				return;
			}
			auto bytes = file.read(180001);
			store(soma::local_media_mime(bytes), bytes);
		});
		connect(search_, &QPushButton::clicked, this, [this] {
			QPointer<SomaLocalMemoryWidget> guard(this);
			if (runtime_->searchLocal(input_->toPlainText(), [guard](QJsonObject r, QString e) {
				    if (!guard)
					    return;
				    if (!e.isEmpty()) {
					    guard->result_->setPlainText(e);
					    guard->sync();
					    return;
				    }
				    QString output;
				    for (const auto &v : r.value("data").toArray()) {
					    auto h = v.toObject();
					    output += QStringLiteral("%1 · cosine %2\n%3 · %4\n%5\n\n")
							      .arg(h.value("mime").toString())
							      .arg(h.value("score").toDouble(), 0, 'f', 4)
							      .arg(h.value("source").toString(),
								   h.value("created").toString(),
								   h.value("note").toString());
				    }
				    guard->result_->setPlainText(
					    output.isEmpty() ? "No records in this embedding space." : output);
				    guard->sync();
			    }))
				result_->setPlainText("Searching local vectors…");
			else
				result_->setPlainText("Bind a ready idle embedding model and enter a query.");
			sync();
		});
		connect(refresh_, &QPushButton::clicked, this, [this] { refresh(); });
		connect(entries_, &QComboBox::currentIndexChanged, this, [this] { sync(); });
		connect(remove_, &QPushButton::clicked, this, [this] {
			const auto id = entries_->currentData().toString(), space = runtime_->localIndex().identity();
			if (id.isEmpty() || space.isEmpty())
				return;
			if (QMessageBox::question(this, "Delete memory",
						  "Delete the selected vector and note from this local index?") !=
			    QMessageBox::Yes)
				return;
			auto index = runtime_->localIndex().index();
			if (!index || space != runtime_->localIndex().identity()) {
				result_->setPlainText("Embedding space changed; nothing deleted.");
				return;
			}
			const bool ok = index->remove(id);
			result_->setPlainText(ok ? "Record deleted." : index->error());
			refresh();
		});
		timer_.setInterval(250);
		connect(&timer_, &QTimer::timeout, this, [this] {
			auto space = runtime_->localIndex().identity();
			if (space != lastSpace_) {
				lastSpace_ = space;
				refresh();
			}
			sync();
		});
		sync();
	}

protected:
	void showEvent(QShowEvent *e) override
	{
		lastSpace_ = runtime_->localIndex().identity();
		refresh();
		timer_.start();
		QWidget::showEvent(e);
	}
	void hideEvent(QHideEvent *e) override
	{
		timer_.stop();
		QWidget::hideEvent(e);
	}

private:
	void store(const QString &mime, const QByteArray &bytes)
	{
		QPointer<SomaLocalMemoryWidget> guard(this);
		if (runtime_->storeLocal(mime, source_->text(), input_->toPlainText(), bytes,
					 [guard](QJsonObject, QString e) {
						 if (!guard)
							 return;
						 guard->result_->setPlainText(
							 e.isEmpty() ? "Stored local vector and provenance." : e);
						 guard->refresh();
						 guard->sync();
					 }))
			result_->setPlainText("Embedding and storing explicitly selected evidence…");
		else
			result_->setPlainText(
				"Check model binding, input, provenance and media; one embedding request at a time.");
		sync();
	}
	void refresh()
	{
		auto old = entries_->currentData();
		QSignalBlocker blocker(entries_);
		entries_->clear();
		auto index = runtime_->localIndex().index();
		if (index) {
			auto rows = index->rows();
			if (!rows) {
				result_->setPlainText(index->error());
			} else
				for (const auto &r : *rows)
					entries_->addItem(r.mime + " · " + r.source + " · " + r.created, r.id);
		}
		const auto i = entries_->findData(old);
		if (i >= 0)
			entries_->setCurrentIndex(i);
		sync();
	}
	void sync()
	{
		auto &binding = runtime_->localIndex();
		status_->setText(binding.status());
		const bool idle = binding.usable() && !runtime_->embeddingBusy();
		const auto target = runtime_->embeddingModel().target();
		bind_->setEnabled(runtime_->active() && !binding.busy() && target && !runtime_->embeddingBusy());
		bind_->setToolTip(binding.busy() ? "Wait for artifact verification."
				  : !target      ? "Start an embedding profile above or configure one in Models."
				  : runtime_->embeddingBusy()
					  ? "Wait for the current embedding request."
					  : "Verify the running model artifacts and explicitly bind its local index.");
		store_->setEnabled(idle);
		search_->setEnabled(idle);
		media_->setEnabled(idle && target && target->projectorConfigured);
		refresh_->setEnabled(binding.usable());
		remove_->setEnabled(idle && entries_->currentIndex() >= 0);
	}
	std::shared_ptr<soma::Synapse> runtime_;
	QTimer timer_;
	QString lastSpace_;
	QPushButton *bind_, *store_, *media_, *search_, *refresh_, *remove_;
	QLabel *status_;
	QLineEdit *source_;
	QPlainTextEdit *input_, *result_;
	QComboBox *entries_;
};
