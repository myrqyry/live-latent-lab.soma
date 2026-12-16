#pragma once
#include "foreground-provider-widget.hpp"
#include "../soma/audio-evidence.hpp"
#include "output-panel.hpp"
#include <QShowEvent>
#include "../soma/video-evidence.hpp"
#include "../soma/temporal-evidence.hpp"
#include <QPainter>
#include "../soma/synapse.hpp"
#include <QComboBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QVBoxLayout>
#include <QTimer>
#include <QHideEvent>
#include <QPixmap>
#include <QSignalBlocker>
#include <QDateTime>
#include <QPointer>
class SomaEvidenceWidget final : public QWidget {
public:
	explicit SomaEvidenceWidget(std::shared_ptr<soma::Synapse> runtime, QWidget *parent = nullptr)
		: QWidget(parent),
		  runtime_(std::move(runtime))
	{
		auto *layout = new QVBoxLayout(this);
		auto *note = new QLabel(
			"Capture a frame or a three-frame sequence from a showing video source and/or two seconds of an unmuted audio source. Review, then explicitly send to the selected model. External Connections vision models accept images/contact sheets only; server routing is outside Soma. No background recording. Remember buttons explicitly store vectors and notes, not raw media.",
			this);
		note->setWordWrap(true);
		layout->addWidget(note);
		video_ = new QComboBox(this);
		audio_ = new QComboBox(this);
		video_->setObjectName("soma-evidence-video");
		audio_->setObjectName("soma-evidence-audio");
		auto *refresh = new QPushButton("Refresh source choices", this);
		refresh->setObjectName("soma-evidence-refresh");
		layout->addWidget(refresh);
		layout->addWidget(video_);
		frame_ = new QPushButton("Capture frame", this);
		frame_->setObjectName("soma-evidence-frame");
		layout->addWidget(frame_);
		sequenceButton_ = new QPushButton("Capture sequence (3 frames)", this);
		sequenceButton_->setObjectName("soma-evidence-sequence");
		layout->addWidget(sequenceButton_);
		connect(sequenceButton_, &QPushButton::clicked, this, [this] { startSequence(); });
		preview_ = new QLabel(this);
		preview_->setObjectName("soma-evidence-preview");
		preview_->setAlignment(Qt::AlignCenter);
		layout->addWidget(preview_);
		layout->addWidget(audio_);
		clip_ = new QPushButton("Capture 2 seconds of audio", this);
		clip_->setObjectName("soma-evidence-clip");
		layout->addWidget(clip_);
		status_ = new QLabel(this);
		status_->setObjectName("soma-evidence-status");
		status_->setWordWrap(true);
		status_->setTextFormat(Qt::PlainText);
		layout->addWidget(status_);
		countdown_ = new QLabel(this);
		countdown_->setObjectName("soma-evidence-review-countdown");
		countdown_->setWordWrap(true);
		layout->addWidget(countdown_);
		reviewClock_.start();
		memoryNote_ = new QLineEdit(this);
		memoryNote_->setObjectName("soma-evidence-memory-note");
		memoryNote_->setPlaceholderText("Describe evidence to remember");
		layout->addWidget(memoryNote_);
		auto *rememberRow = new QHBoxLayout;
		layout->addLayout(rememberRow);
		rememberFrame_ = new QPushButton("Remember frame", this);
		rememberFrame_->setObjectName("soma-evidence-remember-frame");
		rememberRow->addWidget(rememberFrame_);
		rememberAudio_ = new QPushButton("Remember audio", this);
		rememberAudio_->setObjectName("soma-evidence-remember-audio");
		rememberRow->addWidget(rememberAudio_);
		memoryStatus_ = new QLabel(this);
		memoryStatus_->setObjectName("soma-evidence-memory-status");
		memoryStatus_->setTextFormat(Qt::PlainText);
		memoryStatus_->setWordWrap(true);
		layout->addWidget(memoryStatus_);
		connect(memoryNote_, &QLineEdit::textChanged, this, [this] { sync(); });
		connect(rememberFrame_, &QPushButton::clicked, this, [this] { remember(true); });
		connect(rememberAudio_, &QPushButton::clicked, this, [this] { remember(false); });
		question_ = new QLineEdit(this);
		question_->setObjectName("soma-evidence-question");
		question_->setPlaceholderText("Ask about captured evidence");
		layout->addWidget(question_);
		provider_ = new SomaForegroundProvider(runtime_, "soma-evidence", this);
		layout->addWidget(provider_);

		send_ = new QPushButton("Send captured evidence to local model", this);
		send_->setObjectName("soma-evidence-send");
		layout->addWidget(send_);
		auto *clear = new QPushButton("Discard evidence / cancel", this);
		clear->setObjectName("soma-evidence-clear");
		layout->addWidget(clear);
		answer_ = new QPlainTextEdit(this);
		answer_->setObjectName("soma-evidence-answer");
		answer_->setReadOnly(true);
		layout->addWidget(soma_output_panel(answer_, "Response", "soma-evidence-copy"), 1);
		timer_.setInterval(200);
		connect(&timer_, &QTimer::timeout, this, [this] { tick(); });
		connect(refresh, &QPushButton::clicked, this, [this] { refreshCatalog(); });
		connect(video_, &QComboBox::currentIndexChanged, this, [this] { reset(); });
		connect(audio_, &QComboBox::currentIndexChanged, this, [this] { reset(); });
		connect(question_, &QLineEdit::textChanged, this, [this] { sync(); });
		connect(clear, &QPushButton::clicked, this, [this] { reset(); });
		connect(frame_, &QPushButton::clicked, this, [this] { capture(true); });
		connect(clip_, &QPushButton::clicked, this, [this] { capture(false); });
		connect(send_, &QPushButton::clicked, this, [this] { send(); });
		// Enter may submit already visible evidence, never capture or store it.
		connect(question_, &QLineEdit::returnPressed, this, [this] {
			if (send_->isEnabled() && reviewRemaining() > 0)
				send_->click();
		});
		provider_->onChanged = [this] {
			reset();
		};
		reset();
	}
	void setExternalTarget(SomaForegroundProvider::Target target)
	{
		provider_->setExternalTarget(std::move(target));
	}
	~SomaEvidenceWidget() override { reset(); }
	void reset()
	{
		++reviewRevision_;
		providerStamp_ = provider_->stamp();
		timer_.stop();
		videoCapture_.stop();
		audioCapture_.stop();
		sequence_.clear();
		sequenceSheet_.clear();
		sequenceRunning_ = false;
		sequenceAge_.invalidate();
		image_ = {};
		wav_ = {};
		imageLabel_.clear();
		audioLabel_.clear();
		preview_->clear();
		if (own_ && runtime_->chatRevision() == ownRevision_)
			runtime_->cancelChat();
		own_ = false;
		review_.clear();
		status_->setText("No captured evidence.");
		memoryNote_->clear();
		memoryStatus_->clear();
		answer_->clear();
		sync();
	}

	void refreshCatalog()
	{
		if (runtime_->active() && !videoCapture_.running() && !audioCapture_.running() && !sequenceRunning_ &&
		    !own_)
			refreshSources();
	}

protected:
	void showEvent(QShowEvent *e) override
	{
		QWidget::showEvent(e);
		refreshCatalog();
	}
	void hideEvent(QHideEvent *e) override
	{
		reset();
		QWidget::hideEvent(e);
	}

private:
	const soma::InspectionTarget *selected(QComboBox *box) const
	{
		if (box->currentIndex() < 0)
			return nullptr;
		int i = box->currentData().toInt();
		return i >= 0 && i < rows_.size() ? &rows_[i] : nullptr;
	}
	void refreshSources()
	{
		const auto priorVideo = selected(video_) ? std::optional<soma::InspectionTarget>(*selected(video_))
							 : std::nullopt;
		const auto priorAudio = selected(audio_) ? std::optional<soma::InspectionTarget>(*selected(audio_))
							 : std::nullopt;
		const auto catalog = soma::inspection_catalog();
		rows_ = catalog.rows;
		QSignalBlocker vb(video_), ab(audio_);
		video_->clear();
		audio_->clear();
		video_->addItem("Select showing video source", -1);
		audio_->addItem("Select audio source", -1);
		int restoreVideo = 0, restoreAudio = 0;
		for (int i = 0; i < rows_.size(); ++i) {
			auto &r = rows_[i];
			if (!r.owner.isEmpty())
				continue;
			auto s = soma::inspection_resolve(r, catalog);
			if (!s)
				continue;
			auto flags = obs_source_get_output_flags(s.get());
			if (flags & OBS_SOURCE_VIDEO) {
				video_->addItem(r.name, i);
				if (priorVideo && r == *priorVideo)
					restoreVideo = video_->count() - 1;
			}
			if (flags & OBS_SOURCE_AUDIO) {
				audio_->addItem(r.name, i);
				if (priorAudio && r == *priorAudio)
					restoreAudio = audio_->count() - 1;
			}
		}
		video_->setCurrentIndex(restoreVideo);
		audio_->setCurrentIndex(restoreAudio);
		if ((priorVideo && !restoreVideo) || (priorAudio && !restoreAudio)) {
			reset();
			status_->setText("Selected source changed or disappeared. Choose again.");
		}
		sync();
	}
	qint64 reviewRemaining() const { return review_.remainingMs(reviewClock_.elapsed()); }
	void sync()
	{
		provider_->sync();
		const auto remaining = reviewRemaining();
		countdown_->setText(remaining > 0 ? QString("Review expires in %1 s (oldest retained capture).")
							    .arg((remaining + 999) / 1000)
						  : QString{});
		countdown_->setVisible(remaining > 0);
		bool busy = videoCapture_.running() || audioCapture_.running() || own_ || sequenceRunning_;
		frame_->setEnabled(!busy && selected(video_));
		sequenceButton_->setEnabled(!busy && selected(video_));
		clip_->setEnabled(!busy && selected(audio_));
		const auto t = runtime_->managed().target();
		const bool hasImage = !image_.isEmpty() || sequence_.complete();
		const bool hasAudio = !wav_.isEmpty();
		const bool modelReady = provider_->ready() && (provider_->external() || (t && t->projectorConfigured));
		const bool supported = provider_->external() ? !hasAudio
							     : t && (!hasImage || t->media.permits("image/jpeg")) &&
								       (!hasAudio || t->media.permits("audio/wav"));
		send_->setEnabled(!busy && remaining > 0 && modelReady && supported &&
				  providerStamp_ == provider_->stamp() && runtime_->canInteract() &&
				  (hasImage || hasAudio) && !question_->text().trimmed().isEmpty());
		const auto embedding = runtime_->embeddingModel().target();
		const bool ready = !busy && runtime_->localIndex().usable() && !runtime_->embeddingBusy() &&
				   embedding && embedding->projectorConfigured &&
				   !memoryNote_->text().trimmed().isEmpty() && remaining > 0;
		rememberFrame_->setEnabled(ready && !image_.isEmpty() && embedding->media.permits("image/jpeg"));
		rememberAudio_->setEnabled(ready && !wav_.isEmpty() && embedding->media.permits("audio/wav"));
		const auto rememberHint = [&](bool frame) -> QString {
			if (busy || runtime_->embeddingBusy())
				return "Wait for the current capture or embedding request.";
			if (!runtime_->localIndex().usable() || !embedding)
				return "Start and bind an embedding model in Local memory.";
			if (!embedding->projectorConfigured ||
			    !embedding->media.permits(frame ? "image/jpeg" : "audio/wav"))
				return "Choose an embedding model with the required media support.";
			if ((frame ? image_.isEmpty() : wav_.isEmpty()) || reviewRemaining() <= 0)
				return "Capture fresh evidence first.";
			if (memoryNote_->text().trimmed().isEmpty())
				return "Describe the evidence to remember.";
			return "Explicitly store the evidence vector and note.";
		};
		rememberFrame_->setToolTip(rememberHint(true));
		rememberAudio_->setToolTip(rememberHint(false));
		send_->setToolTip(
			busy                       ? "Wait for the current capture or request."
			: !modelReady              ? (provider_->external() ? provider_->unavailable()
									    : "Start a compatible multimodal generation model.")
			: !runtime_->canInteract() ? "Wait for the local model."
			: !hasImage && !hasAudio   ? "Capture evidence first."
			: !supported
				? (provider_->external()
					   ? "External vision does not accept captured audio; use managed multimodal inference."
					   : "Model does not support the captured media.")
			: providerStamp_ != provider_->stamp() ? "Model changed; capture again."
			: question_->text().trimmed().isEmpty()
				? "Enter a question."
				: "Send the visible reviewed evidence locally (Enter).");
	}
	bool current(QComboBox *box) const
	{
		auto *r = selected(box);
		return r && bool(soma::inspection_resolve(*r, soma::inspection_catalog()));
	}
	void capture(bool frame)
	{
		if (providerStamp_ != provider_->stamp())
			reset();
		if (videoCapture_.running() || audioCapture_.running() || own_ || sequenceRunning_)
			return;
		auto *r = selected(frame ? video_ : audio_);
		if (!r)
			return;
		if (frame) {
			review_.discard(true);
			sequence_.clear();
			sequenceSheet_.clear();
			image_.clear();
			imageLabel_.clear();
			preview_->clear();
		} else {
			review_.discard(false);
			wav_.clear();
			audioLabel_.clear();
		}
		bool accepted = frame ? videoCapture_.start(*r) : audioCapture_.start(*r);
		if (!accepted) {
			status_->setText("Source unavailable, hidden, muted, or unsupported.");
			sync();
			return;
		}
		captureAge_.start();
		status_->setText(frame ? "Capturing one frame…" : "Capturing two seconds of source audio…");
		timer_.start();
		sync();
	}
	void startSequence()
	{
		if (providerStamp_ != provider_->stamp())
			reset();
		if (!sequenceButton_->isEnabled())
			return;
		auto *r = selected(video_);
		if (!r)
			return;
		review_.discard(true);
		sequence_.clear();
		sequenceSheet_.clear();
		image_.clear();
		imageLabel_.clear();
		preview_->clear();
		if (!videoCapture_.start(*r)) {
			status_->setText("Source unavailable for sequence.");
			sync();
			return;
		}
		sequenceRunning_ = true;
		sequenceAge_.start();
		status_->setText("Sequence: capturing 0/3");
		timer_.start();
		sync();
	}
	void failSequence()
	{
		videoCapture_.stop();
		sequence_.clear();
		sequenceSheet_.clear();
		sequenceRunning_ = false;
		sequenceAge_.invalidate();
		preview_->clear();
		imageLabel_.clear();
		status_->setText("Sequence incomplete or over budget; all sequence frames discarded.");
		sync();
	}
	void tickSequence()
	{
		if (!sequenceRunning_)
			return;
		const auto elapsed = sequenceAge_.elapsed();
		if (elapsed > soma::TemporalEvidence::deadline || !current(video_)) {
			failSequence();
			return;
		}
		if (videoCapture_.running()) {
			if (!videoCapture_.complete())
				return;
			auto image = videoCapture_.take();
			auto bytes = soma::VideoEvidence::encode(image);
			// Reduce only the explicitly requested sequence resolution/quality
			// when the per-frame budget is exceeded; no partial send.
			if (bytes.size() > soma::TemporalEvidence::frameBudget)
				bytes = soma::VideoEvidence::encode(
					image.scaled(192, 192, Qt::KeepAspectRatio, Qt::SmoothTransformation));
			if (!sequence_.append(bytes, sequenceAge_.elapsed())) {
				failSequence();
				return;
			}
			QImage strip(576, 224, QImage::Format_RGB32);
			strip.fill(Qt::white);
			QPainter painter(&strip);
			painter.setPen(Qt::black);
			auto font = painter.font();
			font.setPixelSize(22);
			font.setBold(true);
			painter.setFont(font);
			for (int i = 0; i < sequence_.size(); ++i) {
				auto thumb = QImage::fromData(sequence_.frames()[i], "JPEG")
						     .scaled(192, 192, Qt::KeepAspectRatio, Qt::SmoothTransformation);
				painter.drawText(QRect(i * 192, 0, 192, 32), Qt::AlignCenter,
						 QString("Frame %1").arg(i + 1));
				painter.drawImage(i * 192 + (192 - thumb.width()) / 2, 32 + (192 - thumb.height()) / 2,
						  thumb);
			}
			painter.end();
			preview_->setPixmap(QPixmap::fromImage(
				strip.scaled(240, 94, Qt::IgnoreAspectRatio, Qt::SmoothTransformation)));
			status_->setText(QString("Sequence: %1/3 captured").arg(sequence_.size()));
			if (sequence_.complete()) {
				sequenceSheet_ = soma::VideoEvidence::encode(strip);
				if (sequenceSheet_.isEmpty()) {
					failSequence();
					return;
				}
				sequenceRunning_ = false;
				sequenceAge_.invalidate();
				review_.completed(true, reviewClock_.elapsed());
				imageLabel_ = "Three chronological frames from " + selected(video_)->name;
				status_->setText("Sequence: 3/3 captured · " + imageLabel_ +
						 (audioLabel_.isEmpty() ? QString{} : "\n" + audioLabel_));
			}
		} else if (elapsed - sequence_.lastTime() >= soma::TemporalEvidence::spacing) {
			if (!videoCapture_.start(*selected(video_))) {
				failSequence();
				return;
			}
		}
		sync();
	}
	void tick()
	{
		if (providerStamp_ != provider_->stamp()) {
			reset();
			status_->setText("Model changed; captured evidence and pending reply discarded.");
			return;
		}
		if (own_) {
			if (ownRevision_ != runtime_->chatRevision() || !runtime_->chatBusy()) {
				own_ = false;
				answer_->setPlainText("Request ended or was cancelled locally.");
				timer_.stop();
				sync();
			}
			return;
		}
		if (reviewRemaining() == 0 || (videoCapture_.running() && !current(video_)) ||
		    (audioCapture_.running() && !current(audio_)) ||
		    ((!image_.isEmpty() || sequence_.size() > 0 || sequenceRunning_) && !current(video_)) ||
		    (!wav_.isEmpty() && !current(audio_))) {
			reset();
			status_->setText("Evidence expired or source changed.");
			return;
		}
		if (sequenceRunning_) {
			tickSequence();
			return;
		}
		if (videoCapture_.running() && (videoCapture_.complete() || captureAge_.elapsed() > 3000)) {
			auto img = videoCapture_.take();
			image_ = soma::VideoEvidence::encode(img);
			if (!image_.isEmpty()) {
				review_.completed(true, reviewClock_.elapsed());
				preview_->setPixmap(QPixmap::fromImage(img));
			}
			imageLabel_ = image_.isEmpty() ? QString{}
						       : "Frame captured: " + selected(video_)->name + " · " +
								 QDateTime::currentDateTimeUtc().toString(Qt::ISODate);
			status_->setText((imageLabel_.isEmpty() ? "No frame received." : imageLabel_) +
					 (audioLabel_.isEmpty() ? QString{} : "\n" + audioLabel_));
		}
		if (audioCapture_.running() &&
		    (audioCapture_.complete() || audioCapture_.failed() || captureAge_.elapsed() > 4000)) {
			wav_ = audioCapture_.take();
			if (!wav_.isEmpty())
				review_.completed(false, reviewClock_.elapsed());
			audioLabel_ = wav_.isEmpty()
					      ? QString{}
					      : "Audio captured: " + selected(audio_)->name + " (2 seconds, mono) · " +
							QDateTime::currentDateTimeUtc().toString(Qt::ISODate);
			status_->setText((imageLabel_.isEmpty() ? QString{} : imageLabel_ + "\n") +
					 (audioLabel_.isEmpty() ? "No complete audio window." : audioLabel_));
		}
		if (!videoCapture_.running() && !audioCapture_.running() && !sequenceRunning_ && reviewRemaining() < 0)
			timer_.stop();
		sync();
	}
	void remember(bool frame)
	{
		auto *button = frame ? rememberFrame_ : rememberAudio_;
		auto *box = frame ? video_ : audio_;
		if (!button->isEnabled() || reviewRemaining() <= 0 || !current(box))
			return;
		const auto *row = selected(box);
		if (!row)
			return;
		const auto source = "obs-source://" + row->uuid + " | " + (frame ? imageLabel_ : audioLabel_);
		const auto revision = reviewRevision_;
		QPointer<SomaEvidenceWidget> guard(this);
		if (runtime_->storeLocal(frame ? "image/jpeg" : "audio/wav", source, memoryNote_->text(),
					 frame ? image_ : wav_, [guard, revision](QJsonObject r, QString e) {
						 if (!guard || guard->reviewRevision_ != revision)
							 return;
						 guard->memoryStatus_->setText(
							 e.isEmpty()
								 ? "Stored local memory: " + r.value("id").toString()
								 : e);
						 guard->sync();
					 }))
			memoryStatus_->setText("Storing selected evidence vector…");
		else
			memoryStatus_->setText("Bind a ready compatible embedding model in Local memory.");
		sync();
	}
	void send()
	{
		if (!send_->isEnabled() || reviewRemaining() <= 0 || providerStamp_ != provider_->stamp() ||
		    ((!image_.isEmpty() || sequence_.complete()) && !current(video_)) ||
		    (!wav_.isEmpty() && !current(audio_))) {
			reset();
			return;
		}
		QList<soma::LocalMedia> inputs;
		QString prompt = question_->text();
		if (sequence_.complete()) {
			inputs = sequence_.media(sequenceSheet_, wav_);
			prompt = sequence_.prompt(prompt);
		} else {
			if (!image_.isEmpty())
				inputs.append({"image/jpeg", image_});
			if (!wav_.isEmpty())
				inputs.append({"audio/wav", wav_});
		}
		QPointer<SomaEvidenceWidget> guard(this);
		const auto revision = reviewRevision_;
		const auto stamp = providerStamp_;
		if (provider_->submitMedia(
			    prompt, inputs,
			    [guard, revision, stamp](QString text, QString error) {
				    if (!guard || guard->reviewRevision_ != revision)
					    return;
				    if (guard->provider_->stamp() != stamp) {
					    guard->reset();
					    guard->status_->setText("Model changed; reply discarded.");
					    return;
				    }
				    guard->own_ = false;
				    guard->timer_.stop();
				    guard->answer_->setPlainText(error.isEmpty() ? text : error);
				    guard->sync();
			    },
			    256)) {
			own_ = true;
			ownRevision_ = runtime_->chatRevision();
			image_.clear();
			sequence_.clear();
			sequenceSheet_.clear();
			wav_.clear();
			preview_->clear();
			review_.clear();
			imageLabel_.clear();
			audioLabel_.clear();
			timer_.start();
			status_->setText("Sent selected evidence locally; capture discarded.");
			answer_->setPlainText("Generating…");
		} else
			status_->setText("Model refused evidence; no fallback.");
		sync();
	}
	std::shared_ptr<soma::Synapse> runtime_;
	QVector<soma::InspectionTarget> rows_;
	soma::VideoEvidence videoCapture_;
	soma::AudioEvidence audioCapture_;
	QComboBox *video_, *audio_;
	QPushButton *frame_, *clip_, *send_, *rememberFrame_, *rememberAudio_, *sequenceButton_;
	QLabel *preview_, *status_, *memoryStatus_, *countdown_;
	QLineEdit *question_, *memoryNote_;
	QPlainTextEdit *answer_;
	QByteArray image_, wav_, sequenceSheet_;
	QString imageLabel_, audioLabel_;
	QTimer timer_;
	QElapsedTimer reviewClock_, captureAge_, sequenceAge_;
	soma::EvidenceReviewWindow review_;
	soma::TemporalEvidence sequence_;
	bool sequenceRunning_ = false;
	bool own_ = false;
	SomaForegroundProvider *provider_;
	SomaForegroundProvider::Stamp providerStamp_{};
	uint64_t ownRevision_ = 0, reviewRevision_ = 0;
};
