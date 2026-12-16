#pragma once
#include "../soma/creative-client.hpp"
#include "../soma/synapse.hpp"
#include "overlay-kit-widget.hpp"
#include "foreground-provider-widget.hpp"
#include <QComboBox>
#include <QShowEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPointer>
#include <QPushButton>
#include <QTimer>
#include <QVBoxLayout>
#include <optional>

class SomaCreativeWidget final : public QWidget {
public:
	explicit SomaCreativeWidget(std::shared_ptr<soma::Synapse> runtime, QWidget *parent = nullptr)
		: QWidget(parent),
		  runtime_(std::move(runtime))
	{
		auto *layout = new QVBoxLayout(this);
		auto *note = new QLabel(
			"Delegate to existing Sound or Sight sources. Models remain owned by those plugins. Speech is local-only; opted-in Sight and Sound generators accept one-shot prompts without changing saved properties.",
			this);
		note->setWordWrap(true);
		layout->addWidget(note);
		prerequisite_ = new QLabel("No compatible Sound or Sight creative source found. Install the relevant plugin and add a speech, image, or audio generator source, then refresh.", this);
		prerequisite_->setObjectName("soma-creative-prerequisite");
		prerequisite_->setWordWrap(true);
		prerequisite_->setTextFormat(Qt::PlainText);
		layout->addWidget(prerequisite_);
		target_ = new QComboBox(this);
		target_->setObjectName("soma-creative-target");
		layout->addWidget(target_);
		auto *refresh = new QPushButton("Refresh creative destinations", this);
		refresh->setObjectName("soma-creative-refresh");
		layout->addWidget(refresh);
		status_ = new QLabel(this);
		status_->setObjectName("soma-creative-status");
		status_->setTextFormat(Qt::PlainText);
		status_->setWordWrap(true);
		layout->addWidget(status_);
		prompt_ = new QLineEdit(this);
		prompt_->setPlaceholderText("Optional speech drafting instruction");
		prompt_->setObjectName("soma-creative-prompt");
		layout->addWidget(prompt_);
		provider_ = new SomaForegroundProvider(runtime_, "soma-creative", this);
		layout->addWidget(provider_);
		draft_ = new QPushButton("Draft speech with local model", this);
		draft_->setObjectName("soma-creative-draft");
		layout->addWidget(draft_);
		text_ = new QPlainTextEdit(this);
		text_->setObjectName("soma-creative-text");
		text_->setPlaceholderText("Type or review speech before sending");
		layout->addWidget(text_, 1);
		send_ = new QPushButton("Send reviewed speech locally", this);
		send_->setObjectName("soma-creative-send");
		layout->addWidget(send_);
		start_ = new QPushButton("Start / restart configured image generator", this);
		start_->setObjectName("soma-creative-start");
		stop_ = new QPushButton("Stop configured image generator", this);
		stop_->setObjectName("soma-creative-stop");
		layout->addWidget(start_);
		layout->addWidget(stop_);
		result_ = new QLabel(this);
		result_->setObjectName("soma-creative-result");
		result_->setTextFormat(Qt::PlainText);
		result_->setWordWrap(true);
		layout->addWidget(result_);
		ticket_ = new QLabel(this);
		ticket_->setObjectName("soma-creative-ticket");
		ticket_->setTextFormat(Qt::PlainText);
		ticket_->setWordWrap(true);
		layout->addWidget(ticket_);
		connect(refresh, &QPushButton::clicked, this, [this] { refreshTargets(); });
		connect(target_, &QComboBox::currentIndexChanged, this, [this] {
			invalidate();
			text_->clear();
			prompt_->clear();
			sync();
		});
		connect(prompt_, &QLineEdit::textChanged, this, [this] {
			retireDraft();
			sync();
		});
		connect(text_, &QPlainTextEdit::textChanged, this, [this] {
			retireDraft();
			sent_ = false;
			sync();
		});
		connect(draft_, &QPushButton::clicked, this, [this] { makeDraft(); });
		connect(send_, &QPushButton::clicked, this, [this] {
			const auto target = selected();
			if (!target || sent_ || !runtime_->active())
				return;
			const auto text = text_->toPlainText();
			if (target->kind != soma::CreativeKind::Speech) {
				const bool image = target->kind == soma::CreativeKind::Image;
				const auto epoch = epoch_;
				if (QMessageBox::question(
					    this, image ? "Generate one image?" : "Generate one audio clip?",
					    image ? "Submit the reviewed prompt to the selected Sight generator using its configured model?"
						  : "Submit the reviewed prompt to the selected Sound diffusion source using its configured model?") !=
					    QMessageBox::Yes ||
				    epoch != epoch_ || !runtime_->active())
					return;
				const auto reply = soma::creative_prompt(*target, text);
				sent_ = reply.outcome.startsWith("accepted");
				if (sent_ && reply.request > 0) {
					ticketTarget_ = *target;
					ticketId_ = reply.request;
					ticketState_.clear();
				} else if (sent_) {
					ticketTarget_.reset();
					ticketId_ = 0;
					ticketState_.clear();
					ticket_->setText("Accepted without individual tracking.");
				}
				result_->setText(
					sent_ && reply.request <= 0
						? QStringLiteral(
							  "%1 accepted; request ID unavailable. Media output not yet verified.")
							  .arg(image ? "Sight" : "Sound")
					: sent_ ? QStringLiteral(
							  "%1 accepted request %2; media output not yet verified.")
							  .arg(image ? "Sight" : "Sound")
							  .arg(reply.request)
						: reply.outcome);
			} else {
				const auto reply = soma::creative_speak_ticket(*target, text);
				sent_ = reply.outcome.startsWith("accepted");
				if (sent_ && reply.request > 0) {
					ticketTarget_ = *target;
					ticketId_ = reply.request;
					ticketState_.clear();
				} else if (sent_) {
					ticketTarget_.reset();
					ticketId_ = 0;
					ticketState_.clear();
					ticket_->setText("Speech accepted without individual tracking.");
				}
				result_->setText(
					sent_ ? "Accepted by Sound; synthesis/playback not yet verified. Edit the draft to submit another message."
					      : reply.outcome);
			}
			sync();
		});
		connect(start_, &QPushButton::clicked, this, [this] { imageAction("start"); });
		connect(stop_, &QPushButton::clicked, this, [this] { imageAction("stop"); });
		auto *timer = new QTimer(this);
		connect(timer, &QTimer::timeout, this, [this] {
			if (isVisible())
				sync();
		});
		provider_->onChanged = [this] { retireDraft(); sync(); };
		timer->start(500);
		sync();
	}
	void setExternalTarget(SomaForegroundProvider::Target target)
	{
		provider_->setExternalTarget(std::move(target));
	}
	void reset()
	{
		ticketTarget_.reset();
		ticketId_ = 0;
		ticketState_.clear();
		ticket_->clear();
		invalidate();
		rows_.clear();
		target_->clear();
		text_->clear();
		prompt_->clear();
		result_->clear();
		sync();
	}

	void refreshCatalog()
	{
		if (runtime_->active()) {
			refreshTargets();
		}
	}
protected:
	void showEvent(QShowEvent *e) override
	{
		QWidget::showEvent(e);
		refreshCatalog();
	}
private:
	std::optional<soma::CreativeTarget> selected() const
	{
		const int i = target_->currentIndex() - 1;
		if (i < 0 || i >= rows_.size())
			return {};
		return rows_.at(i);
	}
	void retireDraft()
	{
		++epoch_;
		if (draftPending_) {
			draftPending_ = false;
			result_->setText("Draft request retired; existing text retained.");
		}
	}
	void invalidate()
	{
		retireDraft();
		result_->clear();
	}
	void refreshTargets()
	{
		const auto prior = selected();
		rows_ = soma::creative_targets();
		target_->blockSignals(true);
		target_->clear();
		target_->addItem("Choose destination");
		int restore = 0;
		for (qsizetype i = 0; i < rows_.size(); ++i) {
			const auto &r = rows_.at(i);
			target_->addItem((r.kind == soma::CreativeKind::Speech  ? "Sound speech: "
					  : r.kind == soma::CreativeKind::Image ? "Sight image: "
										: "Sound music/SFX: ") +
					 r.name);
			if (prior && r.uuid == prior->uuid && r.name == prior->name && r.kind == prior->kind)
				restore = static_cast<int>(i + 1);
		}
		target_->setCurrentIndex(restore);
		target_->blockSignals(false);
		if (prior && !restore) {
			invalidate();
			text_->clear();
			prompt_->clear();
			sent_ = false;
		}
		sync();
	}
	void syncTicket()
	{
		if (!ticketTarget_ || ticketId_ <= 0)
			return;
		// Preserve a terminal receipt even if the provider later evicts it.
		const bool terminal = ticketState_ == "image_published" || ticketState_ == "audio_submitted" ||
				      ticketState_ == "failed" || ticketState_ == "cancelled";
		if (!terminal)
			ticketState_ = soma::creative_request_status(*ticketTarget_, ticketId_);
		QString detail = ticketState_;
		if (detail == "image_published")
			detail = "Image published to source (not proof of on-air rendering)";
		else if (detail == "audio_ready")
			detail = "Audio generated; playback not finished";
		else if (detail == "audio_submitted")
			detail = "Audio submitted to OBS (not proof of audibility)";
		else if (detail == "unsupported")
			detail = "Provider does not expose request outcomes";
		else if (detail == "unknown")
			detail = "Outcome unknown / source removed or receipt expired";
		ticket_->setText(QStringLiteral("Latest tracked request %1 · %2: %3")
					 .arg(ticketId_)
					 .arg(ticketTarget_->name, detail));
	}
	void sync()
	{
		provider_->sync();
		prerequisite_->setVisible(rows_.isEmpty());
		if (draftPending_ && (draftStamp_ != provider_->stamp() || !runtime_->chatBusy()))
			retireDraft();
		syncTicket();
		const auto target = selected();
		const auto state = target ? soma::creative_status(*target) : soma::CreativeStatus{};
		const bool speech = target && target->kind == soma::CreativeKind::Speech;
		const bool image = target && target->kind == soma::CreativeKind::Image;
		const bool music = target && target->kind == soma::CreativeKind::Music;
		const auto bytes = text_->toPlainText().toUtf8();
		prompt_->setEnabled(bool(target));
		text_->setEnabled(bool(target));
		prompt_->setPlaceholderText(image   ? "Optional image prompt drafting instruction"
					    : music ? "Optional music/SFX prompt drafting instruction"
						    : "Optional speech drafting instruction");
		text_->setPlaceholderText(image   ? "Type or review a one-shot image prompt"
					  : music ? "Type or review a one-shot audio prompt"
						  : "Type or review speech before sending");
		draft_->setText(image   ? "Draft image prompt with local model"
				: music ? "Draft audio prompt with local model"
					: "Draft speech with local model");
		send_->setText(image   ? "Generate reviewed image prompt"
			       : music ? "Generate reviewed audio prompt"
				       : "Send reviewed speech locally");
		draft_->setEnabled(target && runtime_->active() && provider_->ready() &&
				   runtime_->canInteract() && !prompt_->text().trimmed().isEmpty() &&
				   prompt_->text().toUtf8().size() <= 2048);
		send_->setEnabled(
			runtime_->active() && !sent_ && !bytes.trimmed().isEmpty() && !bytes.contains('\0') &&
			(speech || (!bytes.contains('<') && !bytes.contains('>'))) &&
			((speech && state.available && bytes.size() <= 16384) ||
			 ((image || music) && state.promptAvailable && bytes.size() <= (image ? 8192 : 7500))));
		start_->setEnabled(image && runtime_->active() && state.actions.contains("start"));
		stop_->setEnabled(image && runtime_->active() && state.actions.contains("stop"));
		if (!target)
			status_->setText("Refresh and select a configured destination.");
		else if (!state.connected)
			status_->setText("Destination removed or renamed; refresh explicitly.");
		else if (speech)
			status_->setText(QStringLiteral("%1 · %2 · completed %3 / failed %4 (source-wide counters)")
						 .arg(state.status, state.backend)
						 .arg(state.completed)
						 .arg(state.failed));
		else if (music)
			status_->setText(QStringLiteral("%1 · %2% · completed %3 / played %4 / failed %5 (source-wide)")
						 .arg(state.status)
						 .arg(state.progress)
						 .arg(state.completed)
						 .arg(state.played)
						 .arg(state.failed) +
					 (state.promptAvailable ? " · one-shot prompt ready"
								: " · one-shot prompt unavailable"));
		else
			status_->setText(QStringLiteral("%1 · running %2 · loaded %3 · frames %4")
						 .arg(state.status)
						 .arg(state.running ? "yes" : "no", state.loaded ? "yes" : "no")
						 .arg(state.frames) +
					 (state.promptAvailable ? " · one-shot prompt ready"
								: " · one-shot prompt unavailable"));
	}
	void makeDraft()
	{
		const auto target = selected();
		const auto request = prompt_->text().trimmed();
		if (!draft_->isEnabled() || !target || request.isEmpty() || request.toUtf8().size() > 2048)
			return;
		const bool image = target->kind == soma::CreativeKind::Image;
		const bool music = target->kind == soma::CreativeKind::Music;
		const auto epoch = ++epoch_;
		draftStamp_ = provider_->stamp();
		const auto stamp = draftStamp_;
		QPointer<SomaCreativeWidget> guard(this);
		draftPending_ = provider_->submit(
			    (image ? "Write only a plain-text image generation prompt, no model tags, formatting or tool calls. Request: "
			     : music ? "Write only a plain-text music or sound effect generation prompt, no model tags, formatting or tool calls. Request: "
				     : "Write only the spoken text, no formatting or tool calls. Request: ") +
				    request,
			    [guard, epoch, stamp, image, music](QString text, QString error) {
				    if (!guard || guard->epoch_ != epoch)
					    return;
				    if (guard->provider_->stamp() != stamp || !guard->runtime_->active()) {
					    guard->retireDraft();
					    guard->sync();
					    return;
				    }
				    guard->draftPending_ = false;
				    if (error.isEmpty() && text.toUtf8().size() <= (image   ? 8192
										    : music ? 7500
											    : 16384)) {
					    guard->text_->setPlainText(text);
					    guard->result_->setText("Draft ready. Review before sending.");
				    } else
					    guard->result_->setText(
						    error.isEmpty() ? "Draft exceeds destination budget." : error);
				    guard->sync();
			    },
			    512);
		if (draftPending_)
			result_->setText("Drafting locally…");
		else
			result_->setText("Selected model unavailable or busy.");
		sync();
	}
	void imageAction(const QString &id)
	{
		const auto target = selected();
		if (!target || target->kind != soma::CreativeKind::Image)
			return;
		const auto epoch = epoch_;
		if (id == "start" &&
		    QMessageBox::question(
			    this, "Start configured generation?",
			    QStringLiteral(
				    "Start or restart %1 using its existing Sight settings? This may consume GPU resources.")
				    .arg(target->name.toHtmlEscaped())) != QMessageBox::Yes)
			return;
		if (epoch != epoch_ || !runtime_->active())
			return;
		const auto outcome = soma::creative_action(*target, id);
		result_->setText(outcome == "accepted" ? "Command accepted by Sight; generation outcome not verified."
						       : outcome);
		sync();
	}
	std::shared_ptr<soma::Synapse> runtime_;
	QVector<soma::CreativeTarget> rows_;
	QComboBox *target_;
	QLabel *prerequisite_;
	QLabel *status_, *result_, *ticket_;
	std::optional<soma::CreativeTarget> ticketTarget_;
	qint64 ticketId_ = 0;
	QString ticketState_;
	QLineEdit *prompt_;
	QPlainTextEdit *text_;
	QPushButton *draft_, *send_, *start_, *stop_;
	SomaForegroundProvider *provider_;
	SomaForegroundProvider::Stamp draftStamp_{};
	bool draftPending_ = false;
	uint64_t epoch_ = 0;
	bool sent_ = false;
};
