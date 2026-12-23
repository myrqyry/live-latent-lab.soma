#pragma once
#include "foreground-provider-widget.hpp"
#include "../soma/instrument-recipe.hpp"
#include "../soma/synapse.hpp"
#include <QComboBox>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPointer>
#include <QPushButton>
#include <QShowEvent>
#include <QSignalBlocker>
#include <QTimer>
#include <QVBoxLayout>

class SomaInstrumentWidget final : public QWidget {
public:
	using Snapshot = std::function<soma::ActionSnapshot()>;
	SomaInstrumentWidget(std::shared_ptr<soma::Synapse> runtime, Snapshot snapshot, QWidget *parent = nullptr)
		: QWidget(parent),
		  runtime_(std::move(runtime)),
		  snapshot_(std::move(snapshot))
	{
		auto *layout = new QVBoxLayout(this);
		layout->setContentsMargins(0, 0, 0, 0);
		auto *note = new QLabel(
			"Describe a datamosh look for an existing enabled Framerot Instrument filter. Only selected effect controls change; codec format, mix, alpha and audio routing stay intact.",
			this);
		note->setWordWrap(true);
		layout->addWidget(note);
		prerequisite_ = new QLabel(
			"No compatible Framerot Instrument filter found. Install Framerot and add an enabled Instrument filter to a source, then refresh.",
			this);
		prerequisite_->setObjectName("soma-instrument-prerequisite");
		prerequisite_->setWordWrap(true);
		prerequisite_->setTextFormat(Qt::PlainText);
		layout->addWidget(prerequisite_);
		targets_ = new QComboBox(this);
		targets_->setObjectName("soma-instrument-target");
		layout->addWidget(targets_);
		auto *refresh = new QPushButton("Refresh instruments", this);
		layout->addWidget(refresh);
		load_ = new QPushButton("Load current instrument", this);
		load_->setObjectName("soma-instrument-load");
		layout->addWidget(load_);
		request_ = new QLineEdit(this);
		request_->setObjectName("soma-instrument-request");
		request_->setPlaceholderText("Describe movement, decay, texture…");
		request_->setMaxLength(2048);
		layout->addWidget(request_);
		provider_ = new SomaForegroundProvider(runtime_, "soma-instrument", this);
		layout->addWidget(provider_);
		compose_ = new QPushButton("Compose with local model", this);
		compose_->setObjectName("soma-instrument-compose");
		layout->addWidget(compose_);
		editor_ = new QPlainTextEdit(this);
		editor_->setObjectName("soma-instrument-draft");
		editor_->setPlaceholderText("Changed fields as JSON");
		editor_->setMaximumHeight(150);
		layout->addWidget(editor_);
		review_ = new QLabel(this);
		review_->setWordWrap(true);
		review_->setTextFormat(Qt::PlainText);
		layout->addWidget(review_);
		validate_ = new QPushButton("Validate patch (no live change)", this);
		validate_->setObjectName("soma-instrument-validate");
		layout->addWidget(validate_);
		apply_ = new QPushButton("Apply validated patch", this);
		apply_->setObjectName("soma-instrument-apply");
		layout->addWidget(apply_);
		status_ = new QLabel("Select a Framerot Instrument filter.", this);
		status_->setObjectName("soma-instrument-status");
		status_->setWordWrap(true);
		status_->setTextFormat(Qt::PlainText);
		layout->addWidget(status_);
		connect(refresh, &QPushButton::clicked, this, [this] { refreshCatalog(); });
		connect(targets_, &QComboBox::currentIndexChanged, this, [this] {
			clearTarget();
			sync();
		});
		connect(load_, &QPushButton::clicked, this, [this] { load(); });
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
		QPointer<SomaInstrumentWidget> guard(this);
		stateListener_ = runtime_->listeners().add([guard] {
			if (guard)
				guard->sync();
		});
		sync();
	}
	~SomaInstrumentWidget() override { runtime_->listeners().remove(stateListener_); }
	void setExternalTarget(SomaForegroundProvider::Target target)
	{
		provider_->setExternalTarget(std::move(target));
	}
	void reset()
	{
		clearTarget();
		rows_.clear();
		targets_->clear();
		collection_.clear();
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
		auto label = targets_->currentText();
		QSignalBlocker blocker(targets_);
		targets_->clear();
		rows_.clear();
		int selected = -1;
		for (const auto &f : now.filters) {
			auto ref = soma::instrument_resolve(f);
			if (!ref || !soma::instrument_schema(ref.get()).available())
				continue;
			QStringList id{f.owner, f.uuid};
			targets_->addItem(soma::review_label(f.ownerName) + " / " + soma::review_label(f.name), id);
			rows_.append(f);
			if (id == prior)
				selected = rows_.size() - 1;
		}
		targets_->setCurrentIndex(selected);
		if (collection_ != now.collection || selected < 0 || targets_->currentText() != label)
			clearTarget();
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
	void clearTarget()
	{
		invalidate();
		baseline_.clear();
		schema_ = {};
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
	void load()
	{
		if (!currentTarget())
			return;
		auto f = soma::instrument_resolve(*target());
		clearTarget();
		schema_ = soma::instrument_schema(f.get());
		baseline_ = soma::graph_settings(f.get());
		editor_->setPlainText("{}");
		status_->setText(schema_.available() ? "Loaded current instrument. Draft only."
						     : "Instrument authoring unavailable.");
		sync();
	}
	QJsonObject patch() const
	{
		auto raw = editor_->toPlainText().toUtf8();
		return raw.size() <= 16 * 1024 ? QJsonDocument::fromJson(raw).object() : QJsonObject{};
	}
	void compose()
	{
		if (!compose_->isEnabled() || !currentTarget())
			return;
		auto prompt = soma::instrument_prompt(schema_, request_->text());
		if (prompt.isEmpty() || prompt.toUtf8().size() > 32768)
			return;
		invalidate();
		const auto epoch = epoch_;
		const auto revision = provider_->stamp();
		QPointer<SomaInstrumentWidget> guard(this);
		bool ok = provider_->submit(
			prompt,
			[guard, epoch, revision](QString answer, QString error) {
				if (!guard || guard->epoch_ != epoch || guard->provider_->stamp() != revision ||
				    !guard->currentTarget())
					return;
				auto obj = answer.toUtf8().size() <= 16 * 1024
						   ? QJsonDocument::fromJson(answer.toUtf8()).object()
						   : QJsonObject{};
				auto why = soma::instrument_error(guard->schema_, obj);
				if (!error.isEmpty() || !why.isEmpty()) {
					guard->status_->setText(error.isEmpty() ? "Model patch rejected: " + why
										: error.left(512));
					guard->sync();
					return;
				}
				guard->editor_->setPlainText(
					QString::fromUtf8(QJsonDocument(obj).toJson(QJsonDocument::Indented)));
				guard->status_->setText("Draft generated. Validate before applying.");
				guard->sync();
			},
			1024, true);
		status_->setText(ok ? "Composing locally…" : "Local model unavailable or busy.");
		sync();
	}
	void transaction(bool validate)
	{
		if (!runtime_->active() || !currentTarget() || baseline_.isEmpty())
			return;
		auto raw = editor_->toPlainText();
		if (!validate && validated_ != raw)
			return;
		invalidate();
		auto result = soma::instrument_transaction(*target(), schema_, patch(), baseline_, validate);
		if (result.ok && validate)
			validated_ = raw;
		if (result.ok && !validate) {
			auto f = soma::instrument_resolve(*target());
			schema_ = soma::instrument_schema(f.get());
			baseline_ = soma::graph_settings(f.get());
		}
		status_->setText(result.status);
		sync();
	}
	void sync()
	{
		provider_->sync();
		prerequisite_->setVisible(rows_.isEmpty());
		auto obj = patch();
		auto error = soma::instrument_error(schema_, obj);
		review_->setText(error.isEmpty() ? soma::instrument_review(schema_, obj) : error);
		bool ready = target() && !baseline_.isEmpty() && schema_.available() && runtime_->active();
		load_->setEnabled(target() && runtime_->active());
		compose_->setEnabled(ready && provider_->ready() && runtime_->canInteract() &&
				     !request_->text().trimmed().isEmpty());
		validate_->setEnabled(ready && error.isEmpty());
		apply_->setEnabled(ready && error.isEmpty() && !validated_.isEmpty() &&
				   validated_ == editor_->toPlainText());
	}
	std::shared_ptr<soma::Synapse> runtime_;
	Snapshot snapshot_;
	QComboBox *targets_;
	QPushButton *load_, *compose_, *validate_, *apply_;
	QLineEdit *request_;
	QPlainTextEdit *editor_;
	QLabel *prerequisite_;
	QLabel *review_, *status_;
	QVector<soma::FilterTarget> rows_;
	QString collection_, validated_;
	QByteArray baseline_;
	soma::InstrumentRecipe schema_;
	SomaForegroundProvider *provider_;
	uint64_t epoch_ = 0;
	quint64 stateListener_ = 0;
};
