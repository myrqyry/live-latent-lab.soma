#pragma once
#include "foreground-provider-widget.hpp"
#include "../soma/audio-graph.hpp"
#include "../soma/synapse.hpp"
#include <QComboBox>
#include <QFileDialog>
#include <QFile>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPlainTextEdit>
#include <QPointer>
#include <QProcess>
#include <QPushButton>
#include <QShowEvent>
#include <QSignalBlocker>
#include <QTimer>
#include <QVBoxLayout>
class SomaAudioGraphWidget final : public QWidget {
public:
	using Snapshot = std::function<soma::ActionSnapshot()>;
	using CatalogFilePicker = std::function<QString(QWidget *)>;
	SomaAudioGraphWidget(std::shared_ptr<soma::Synapse> runtime, Snapshot snapshot, QWidget *parent = nullptr,
			     CatalogFilePicker pickCatalog = {})
		: QWidget(parent),
		  runtime_(std::move(runtime)),
		  snapshot_(std::move(snapshot))
	{
		auto *layout = new QVBoxLayout(this);
		layout->setContentsMargins(0, 0, 0, 0);
		auto *note = new QLabel(
			"Compose a native HyperDSP graph for an existing Graph filter. Select up to eight effects, describe the sound, review the draft and validate before applying. Applying replaces the entire graph; existing routes/macros are not copied.",
			this);
		note->setWordWrap(true);
		layout->addWidget(note);
		prerequisite_ = new QLabel(
			"No compatible HyperDSP Graph filter found. Install HyperDSP and add a Graph filter to a source, then refresh.",
			this);
		prerequisite_->setObjectName("soma-graph-prerequisite");
		prerequisite_->setWordWrap(true);
		prerequisite_->setTextFormat(Qt::PlainText);
		layout->addWidget(prerequisite_);
		targets_ = new QComboBox(this);
		targets_->setObjectName("soma-graph-target");
		layout->addWidget(targets_);
		auto *refresh = new QPushButton("Refresh Graph filters", this);
		layout->addWidget(refresh);
		load_ = new QPushButton("Load selected graph", this);
		load_->setObjectName("soma-graph-load");
		layout->addWidget(load_);
		auto *catalog = new QPushButton("Read HyperDSP effect catalog", this);
		catalog->setObjectName("soma-graph-catalog");
		layout->addWidget(catalog);
		auto *import = new QPushButton("Import exported catalog…", this);
		import->setObjectName("soma-graph-import");
		layout->addWidget(import);
		auto *search = new QLineEdit(this);
		search->setPlaceholderText("Filter available effects");
		layout->addWidget(search);
		effects_ = new QListWidget(this);
		effects_->setObjectName("soma-graph-effects");
		effects_->setSelectionMode(QAbstractItemView::ExtendedSelection);
		effects_->setMaximumHeight(140);
		layout->addWidget(effects_);
		request_ = new QLineEdit(this);
		request_->setObjectName("soma-graph-request");
		request_->setPlaceholderText("Describe the sound");
		request_->setMaxLength(2048);
		layout->addWidget(request_);
		provider_ = new SomaForegroundProvider(runtime_, "soma-graph", this);
		layout->addWidget(provider_);
		compose_ = new QPushButton("Compose with local model", this);
		compose_->setObjectName("soma-graph-compose");
		layout->addWidget(compose_);
		editor_ = new QPlainTextEdit(this);
		editor_->setObjectName("soma-graph-draft");
		editor_->setPlaceholderText("Schema 1 JSON draft");
		editor_->setMinimumHeight(120);
		layout->addWidget(editor_);
		summary_ = new QLabel(this);
		summary_->setWordWrap(true);
		summary_->setTextFormat(Qt::PlainText);
		layout->addWidget(summary_);
		validate_ = new QPushButton("Validate draft (no live change)", this);
		validate_->setObjectName("soma-graph-validate");
		layout->addWidget(validate_);
		apply_ = new QPushButton("Apply validated draft", this);
		apply_->setObjectName("soma-graph-apply");
		layout->addWidget(apply_);
		status_ = new QLabel("Select a Graph filter and load the effect catalog.", this);
		status_->setObjectName("soma-graph-status");
		status_->setWordWrap(true);
		status_->setTextFormat(Qt::PlainText);
		layout->addWidget(status_);
		connect(refresh, &QPushButton::clicked, this, [this] { refreshCatalog(); });
		connect(targets_, &QComboBox::currentIndexChanged, this, [this] {
			invalidate();
			baseline_.clear();
			sync();
		});
		connect(load_, &QPushButton::clicked, this, [this] { loadTarget(); });
		connect(catalog, &QPushButton::clicked, this, [this] { readCatalog(); });
		connect(import, &QPushButton::clicked, this, [this, pickCatalog = std::move(pickCatalog)] {
			const auto file = pickCatalog ? pickCatalog(this)
						      : QFileDialog::getOpenFileName(this, "HyperDSP exported catalog",
										     {}, "JSON (*.json)");
			if (file.isEmpty())
				return;
			QFile f(file);
			if (!f.open(QIODevice::ReadOnly) || f.size() > 512 * 1024) {
				status_->setText("Catalog unreadable or oversized.");
				return;
			}
			installCatalog(f.read(512 * 1024 + 1));
		});
		connect(search, &QLineEdit::textChanged, this, [this](const QString &q) {
			for (int i = 0; i < effects_->count(); ++i)
				effects_->item(i)->setHidden(
					!effects_->item(i)->text().contains(q, Qt::CaseInsensitive));
		});
		connect(effects_, &QListWidget::itemSelectionChanged, this, [this] {
			invalidate();
			sync();
		});
		connect(request_, &QLineEdit::textChanged, this, [this] {
			invalidate();
			sync();
		});
		connect(editor_, &QPlainTextEdit::textChanged, this, [this] {
			invalidate();
			sync();
		});
		connect(compose_, &QPushButton::clicked, this, [this] { compose(); });
		connect(validate_, &QPushButton::clicked, this, [this] { transaction(true); });
		connect(apply_, &QPushButton::clicked, this, [this] { transaction(false); });
		provider_->onChanged = [this] {
			++epoch_;
			sync();
		};
		QPointer<SomaAudioGraphWidget> guard(this);
		stateListener_ = runtime_->listeners().add([guard] {
			if (guard)
				guard->sync();
		});
		sync();
	}
	~SomaAudioGraphWidget() override { runtime_->listeners().remove(stateListener_); }
	void setExternalTarget(SomaForegroundProvider::Target target)
	{
		provider_->setExternalTarget(std::move(target));
	}
	void reset()
	{
		invalidate();
		baseline_.clear();
		collection_.clear();
		targets_->clear();
		editor_->clear();
		status_->setText("Selection cleared.");
		sync();
	}
	void refreshCatalog()
	{
		if (!snapshot_)
			return;
		auto now = snapshot_();
		auto prior = targets_->currentData().toStringList();
		const QString priorLabel = targets_->currentText();
		QSignalBlocker blocker(targets_);
		targets_->clear();
		rows_.clear();
		int selected = -1;
		for (const auto &f : now.filters) {
			if (!soma::graph_resolve(f))
				continue;
			QStringList id{f.owner, f.uuid};
			targets_->addItem(soma::review_label(f.ownerName) + " / " + soma::review_label(f.name), id);
			rows_.append(f);
			if (prior == id)
				selected = rows_.size() - 1;
		}
		targets_->setCurrentIndex(selected);
		if (collection_ != now.collection || selected < 0 || targets_->currentText() != priorLabel) {
			invalidate();
			baseline_.clear();
		}
		collection_ = now.collection;
		sync();
	}

protected:
	void showEvent(QShowEvent *e) override
	{
		QWidget::showEvent(e);
		refreshCatalog();
	}

private:
	void invalidate()
	{
		++epoch_;
		validated_.clear();
	}
	const soma::FilterTarget *target() const
	{
		int i = targets_->currentIndex();
		return i >= 0 && i < rows_.size() ? &rows_[i] : nullptr;
	}
	bool currentTarget() const
	{
		if (!target() || !snapshot_ || collection_.isEmpty())
			return false;
		auto now = snapshot_();
		if (now.collection != collection_)
			return false;
		for (const auto &f : now.filters)
			if (f.owner == target()->owner && f.uuid == target()->uuid && f.name == target()->name &&
			    f.ownerName == target()->ownerName && f.enabled)
				return true;
		return false;
	}
	soma::GraphCatalog selected() const
	{
		soma::GraphCatalog out;
		for (auto *item : effects_->selectedItems()) {
			auto id = item->data(Qt::UserRole).toString();
			if (catalog_.contains(id))
				out.insert(id, catalog_.value(id));
		}
		return out;
	}
	void installCatalog(const QByteArray &data)
	{
		auto next = soma::graph_catalog(data);
		if (next.isEmpty()) {
			status_->setText("Invalid or empty native effect catalog.");
			return;
		}
		invalidate();
		catalog_ = std::move(next);
		effects_->clear();
		for (const auto &e : catalog_) {
			auto *item = new QListWidgetItem(e.category + " · " + e.name, effects_);
			item->setData(Qt::UserRole, e.id);
		}
		status_->setText(QString("Loaded %1 native effects and utilities. Select up to eight for composition.")
					 .arg(catalog_.size()));
		sync();
	}
	void readCatalog()
	{
		if (process_)
			return;
		auto path = soma::graph_catalog_tool();
		if (path.isEmpty()) {
			status_->setText(
				"Packaged HyperDSP catalog tool unavailable. Import its --format native --json export.");
			return;
		}
		obs_audio_info ai{};
		if (!obs_get_audio_info(&ai)) {
			status_->setText("OBS audio format unavailable.");
			return;
		}
		auto *p = new QProcess(this);
		process_ = p;
		catalogBytes_.clear();
		catalogOverflow_ = false;
		p->setProgram(path);
		p->setArguments({"--format", "native", "--json", "--channels",
				 QString::number(get_audio_channels(ai.speakers)), "--rate",
				 QString::number(ai.samples_per_sec)});
		p->setStandardErrorFile(QProcess::nullDevice());
		connect(p, &QProcess::readyReadStandardOutput, this, [this, p] {
			catalogBytes_ += p->readAllStandardOutput();
			if (catalogBytes_.size() > 512 * 1024) {
				catalogOverflow_ = true;
				p->kill();
			}
		});
		connect(p, &QProcess::errorOccurred, this, [this, p](QProcess::ProcessError e) {
			if (e == QProcess::FailedToStart) {
				process_ = nullptr;
				p->deleteLater();
				status_->setText("Could not start the installed catalog tool.");
			}
		});
		connect(p, qOverload<int, QProcess::ExitStatus>(&QProcess::finished), this,
			[this, p](int code, QProcess::ExitStatus exit) {
				catalogBytes_ += p->readAllStandardOutput();
				process_ = nullptr;
				p->deleteLater();
				if (code == 0 && exit == QProcess::NormalExit && !catalogOverflow_)
					installCatalog(catalogBytes_);
				else
					status_->setText("Catalog tool failed, timed out or exceeded size limit.");
				catalogBytes_.clear();
			});
		QTimer::singleShot(5000, p, [p] {
			if (p->state() != QProcess::NotRunning)
				p->kill();
		});
		status_->setText("Reading installed HyperDSP catalog…");
		p->start();
	}
	void loadTarget()
	{
		if (!currentTarget())
			return;
		auto f = soma::graph_resolve(*target());
		if (!f)
			return;
		auto baseline = soma::graph_settings(f.get());
		auto raw = soma::graph_current(f.get());
		if (baseline.isEmpty() || raw.toUtf8().size() > 64 * 1024) {
			status_->setText("Target settings unavailable or oversized.");
			return;
		}
		editor_->setPlainText(raw);
		baseline_ = baseline;
		invalidate();
		status_->setText("Loaded current graph. Draft edits do not change audio.");
		sync();
	}
	void compose()
	{
		auto allowed = selected();
		auto prompt = soma::graph_prompt(request_->text(), allowed);
		if (prompt.isEmpty() || !compose_->isEnabled())
			return;
		const auto epoch = ++epoch_;
		const auto revision = provider_->stamp();
		validated_.clear();
		QPointer<SomaAudioGraphWidget> guard(this);
		bool ok = provider_->submit(
			prompt,
			[guard, epoch, revision, allowed](QString answer, QString error) {
				if (!guard || guard->epoch_ != epoch || guard->provider_->stamp() != revision ||
				    !guard->currentTarget())
					return;
				if (!error.isEmpty()) {
					guard->status_->setText(error.left(512));
					guard->sync();
					return;
				}
				auto invalid = soma::graph_draft_error(answer, allowed);
				if (!invalid.isEmpty()) {
					guard->status_->setText("Model draft rejected: " + invalid);
					guard->sync();
					return;
				}
				guard->editor_->setPlainText(answer);
				guard->status_->setText("Draft generated. Validate against HyperDSP before applying.");
				guard->sync();
			},
			1024, true);
		status_->setText(ok ? "Composing locally…" : "Local model unavailable or busy.");
		sync();
	}
	void transaction(bool validateOnly)
	{
		if (!runtime_->active() || !currentTarget() || baseline_.isEmpty() || !target() || catalog_.isEmpty())
			return;
		auto raw = editor_->toPlainText();
		if (!validateOnly && validated_ != raw)
			return;
		++epoch_; // Supersede any in-flight draft before validating or applying.
		auto result = soma::graph_transaction(*target(), raw, catalog_, baseline_, validateOnly);
		validated_.clear();
		if (result.ok && validateOnly)
			validated_ = raw;
		if (result.ok && !validateOnly) {
			auto f = soma::graph_resolve(*target());
			baseline_ = soma::graph_settings(f.get());
		}
		status_->setText(result.status);
		sync();
	}
	void sync()
	{
		provider_->sync();
		prerequisite_->setVisible(rows_.isEmpty());
		auto raw = editor_->toPlainText();
		auto error = soma::graph_draft_error(raw, catalog_);
		QStringList names;
		if (error.isEmpty()) {
			auto root = QJsonDocument::fromJson(raw.toUtf8()).object();
			int index = 0;
			for (const auto v : root.value("nodes").toArray()) {
				auto node = v.toObject();
				QStringList inputs, params;
				for (const auto edge : node.value("inputs").toArray()) {
					auto e = edge.toObject();
					int from = e.value("source").toInt();
					inputs.append((from < 0 ? QString("input") : QString::number(from)) + " × " +
						      QString::number(e.value("weight").toDouble()));
				}
				auto values = node.value("params").toObject();
				for (auto i = values.begin(); i != values.end(); ++i)
					params.append(i.key() + "=" + QString::number(i.value().toDouble()));
				names.append(QString("%1. %2 — from %3%4")
						     .arg(index++)
						     .arg(catalog_.value(node.value("effect").toString()).name,
							  inputs.join(", "),
							  params.isEmpty() ? QString{}
									   : QString("\n    ") + params.join(", ")));
			}
			if (!names.isEmpty())
				names.append("Output node: " + QString::number(root.value("output").toInt()));
		}
		summary_->setText(error.isEmpty() ? (names.isEmpty() ? "Pass-through graph (removes all graph nodes)"
								     : names.join("\n"))
						  : error);
		const bool ready = target() && !baseline_.isEmpty() && runtime_->active() && !catalog_.isEmpty();
		load_->setEnabled(target() && runtime_->active());
		compose_->setEnabled(ready && provider_->ready() && runtime_->canInteract() &&
				     !soma::graph_prompt(request_->text(), selected()).isEmpty());
		validate_->setEnabled(ready && error.isEmpty());
		apply_->setEnabled(ready && error.isEmpty() && !validated_.isEmpty() && validated_ == raw);
	}
	std::shared_ptr<soma::Synapse> runtime_;
	Snapshot snapshot_;
	QComboBox *targets_;
	QListWidget *effects_;
	QLineEdit *request_;
	QPlainTextEdit *editor_;
	QPushButton *load_, *compose_, *validate_, *apply_;
	QLabel *prerequisite_;
	QLabel *summary_, *status_;
	QVector<soma::FilterTarget> rows_;
	soma::GraphCatalog catalog_;
	QString collection_, validated_;
	QByteArray baseline_, catalogBytes_;
	QPointer<QProcess> process_;
	bool catalogOverflow_ = false;
	SomaForegroundProvider *provider_;
	uint64_t epoch_ = 0;
	quint64 stateListener_ = 0;
};
