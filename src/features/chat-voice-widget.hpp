#pragma once
#include "../soma/chat-voice.hpp"
#include <QWidget>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QComboBox>
#include <QCheckBox>
#include <QPushButton>
#include <QLabel>
#include <QTimer>
#include <QElapsedTimer>
#include <QSignalBlocker>
#include <QHideEvent>
#include <QMessageBox>
#include <QPointer>
#include <functional>

class SomaChatVoiceWidget final : public QWidget {
public:
	explicit SomaChatVoiceWidget(QWidget *parent = nullptr) : QWidget(parent)
	{
		auto *l = new QVBoxLayout(this);
		l->setContentsMargins(0, 0, 0, 0);
		auto *row = new QHBoxLayout;
		auto *refresh = new QPushButton("Discover speech sources", this);
		refresh->setObjectName("soma-voice-refresh");
		row->addWidget(refresh);
		l->addLayout(row);
		stt_ = new QComboBox(this);
		stt_->setObjectName("soma-voice-stt");
		stt_->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
		stt_->addItem("Choose Sound transcript");
		l->addWidget(stt_);
		dictate_ = new QPushButton("Start dictation", this);
		dictate_->setObjectName("soma-voice-dictate");
		l->addWidget(dictate_);
		tts_ = new QComboBox(this);
		tts_->setObjectName("soma-voice-tts");
		tts_->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
		tts_->addItem("Choose Sound voice");
		l->addWidget(tts_);
		automatic_ = new QCheckBox("Read replies aloud (monitor-only source)", this);
		automatic_->setObjectName("soma-voice-auto");
		automatic_->setToolTip(
			"Requires Monitor Only and no mixer tracks at submission. Desktop audio capture or later routing changes may still broadcast the voice.");
		l->addWidget(automatic_);
		status_ = new QLabel(
			"Speech uses configured Sound sources. Monitor-only may still be captured by desktop audio.",
			this);
		status_->setObjectName("soma-voice-status");
		status_->setTextFormat(Qt::PlainText);
		status_->setWordWrap(true);
		l->addWidget(status_);
		connect(refresh, &QPushButton::clicked, this, [this] { discover(); });
		connect(stt_, qOverload<int>(&QComboBox::currentIndexChanged), this, [this] {
			cancelDictation();
			sync();
		});
		connect(tts_, qOverload<int>(&QComboBox::currentIndexChanged), this, [this] {
			++routeRevision_;
			automatic_->setChecked(false);
			sync();
		});
		connect(dictate_, &QPushButton::clicked, this, [this] {
			if (window_.active()) {
				finish();
				return;
			}
			if (!allowed_ || stt_->currentIndex() < 1)
				return;
			if (!window_.start(soma::dictation_sample(inputs_[stt_->currentIndex() - 1]))) {
				status_->setText("Selected STT not ready. Check Sound filter.");
				return;
			}
			age_.start();
			timer_.start(250);
			status_->setText("Collecting new finalized transcripts. Wait for words, then insert.");
			sync();
		});
		connect(&timer_, &QTimer::timeout, this, [this] { poll(); });
		sync();
	}
	std::function<void(QString)> onInsert;
	void setAllowed(bool allowed)
	{
		allowed_ = allowed;
		if (!allowed_)
			cancelDictation();
		sync();
	}
	bool dictating() const { return window_.active(); }
	void reset()
	{
		++routeRevision_;
		cancelDictation();
		automatic_->setChecked(false);
		stt_->setCurrentIndex(0);
		tts_->setCurrentIndex(0);
	}
	void cancelDictation()
	{
		if (window_.active()) {
			window_.cancel();
			status_->setText("Dictation cancelled.");
		}
		timer_.stop();
		sync();
	}
	void discover()
	{
		++routeRevision_;
		cancelDictation();
		const auto sttKey = stt_->currentData().toString(), ttsKey = tts_->currentData().toString();
		QSignalBlocker a(stt_), b(tts_);
		stt_->clear();
		tts_->clear();
		inputs_.clear();
		outputs_.clear();
		stt_->addItem("Choose Sound transcript");
		tts_->addItem("Choose Sound voice");
		if (obs_initialized()) {
			auto inventory = soma::discover().sound;
			if (inventory.valid)
				for (const auto &r : inventory.rows)
					if (r.kind == "transcript" && r.enabled && !r.ambiguous) {
						inputs_.push_back(r);
						stt_->addItem(QString::fromStdString(r.label),
							      QString::fromStdString(r.channel));
					}
			for (const auto &r : soma::creative_targets())
				if (r.kind == soma::CreativeKind::Speech) {
					outputs_.append(r);
					tts_->addItem(r.name + (soma::monitor_only_target(r) ? " · monitor only"
											     : " · OBS output"),
						      r.uuid);
				}
		}
		stt_->setCurrentIndex(qMax(0, stt_->findData(sttKey)));
		tts_->setCurrentIndex(qMax(0, tts_->findData(ttsKey)));
		automatic_->setChecked(false);
		status_->setText(
			inputs_.empty() && outputs_.isEmpty()
				? "No compatible Sound (lll.sound) transcript or speech sources found. Install Sound or add its sources/filters to use voice."
				: "Select existing STT/TTS sources. Configure recognition engine or voice in Sound properties.");
		sync();
	}
	bool speak(const QString &text, bool automatic = false, bool output = false)
	{
		if (tts_->currentIndex() < 1 || tts_->currentIndex() > outputs_.size()) {
			status_->setText("Choose a Sound voice in Voice settings.");
			return false;
		}
		const auto target = outputs_[tts_->currentIndex() - 1];
		// Automatic speech and ordinary Read aloud never use an OBS program
		// output. Monitor-only is checked again at the point of submission.
		if (!output && !soma::monitor_only_target(target)) {
			automatic_->setChecked(false);
			status_->setText(
				"Read aloud requires Monitor Only and no enabled mixer tracks. Desktop capture may still rebroadcast monitoring.");
			return false;
		}
		if (window_.active() || (!automatic && !allowed_)) {
			status_->setText("Finish dictation or the current request first.");
			return false;
		}
		if (output) {
			const int selection = tts_->currentIndex();
			const auto revision = routeRevision_;
			QPointer<SomaChatVoiceWidget> guard(this);
			if (QMessageBox::question(this, "Speak on OBS source?",
						  "Send this reply to " + target.name +
							  "? Its audio may be included in your stream or recording.",
						  QMessageBox::Yes | QMessageBox::No,
						  QMessageBox::No) != QMessageBox::Yes)
				return false;
			if (!guard || revision != routeRevision_ || !allowed_ || window_.active() ||
			    selection != tts_->currentIndex() || selection < 1 || selection > outputs_.size() ||
			    outputs_[selection - 1].uuid != target.uuid)
				return false;
		}
		const auto result = soma::creative_speak_ticket(target, text);
		status_->setText(result.outcome.startsWith("accepted")
					 ? "Sound accepted speech; playback not yet verified."
					 : result.outcome);
		return result.outcome.startsWith("accepted");
	}
	void reply(const QString &text)
	{
		if (automatic_->isChecked() && isVisible())
			speak(text, true);
	}

protected:
	void hideEvent(QHideEvent *e) override
	{
		++routeRevision_;
		cancelDictation();
		automatic_->setChecked(false);
		QWidget::hideEvent(e);
	}

private:
	void poll()
	{
		if (!window_.active())
			return;
		if (age_.elapsed() >= 60000) {
			finish(false);
			return;
		}
		const int i = stt_->currentIndex() - 1;
		if (i < 0 || i >= int(inputs_.size()) ||
		    window_.accept(soma::dictation_sample(inputs_[i])) == soma::DictationResult::Invalid) {
			timer_.stop();
			status_->setText("Transcript interrupted, skipped or too long. Dictation discarded; retry.");
			sync();
			return;
		}
		status_->setText(window_.text().isEmpty()      ? "Waiting for a new finalized transcript…"
				 : window_.text().size() > 240 ? QString("…") + window_.text().right(240)
							       : window_.text());
	}
	void finish(bool sample = true)
	{
		if (sample)
			poll();
		if (!window_.active())
			return;
		timer_.stop();
		const auto text = window_.finish();
		status_->setText(text.isEmpty() ? "No new finalized transcript."
						: "Dictation inserted; review before sending.");
		if (!text.isEmpty() && onInsert)
			onInsert(text);
		sync();
	}
	void sync()
	{
		dictate_->setEnabled(window_.active() || (allowed_ && stt_->currentIndex() > 0));
		dictate_->setText(window_.active() ? "Insert dictation" : "Start dictation");
		stt_->setEnabled(!window_.active());
		tts_->setEnabled(!window_.active());
		automatic_->setEnabled(tts_->currentIndex() > 0 && !window_.active());
	}
	QComboBox *stt_, *tts_;
	QPushButton *dictate_;
	QCheckBox *automatic_;
	QLabel *status_;
	std::vector<soma::Endpoint> inputs_;
	QVector<soma::CreativeTarget> outputs_;
	soma::DictationWindow window_;
	QTimer timer_;
	QElapsedTimer age_;
	bool allowed_ = true;
	uint64_t routeRevision_ = 0;
};
