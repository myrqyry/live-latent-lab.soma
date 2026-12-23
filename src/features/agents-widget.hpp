#pragma once
#include "output-panel.hpp"
#include "review-panel.hpp"
#include "foreground-provider-widget.hpp"
#include "../soma/synapse.hpp"
#include "../soma/agent-memory.hpp"
#include "../soma/agent-events.hpp"
#include "../soma/event-prompt.hpp"
#include "../soma/music-event-gate.hpp"
#include "../soma/interop/music-intent-reader.hpp"
#include "../soma/audience-inbox.hpp"
#include "memory-widget.hpp"
#include <QGroupBox>
#include <QComboBox>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QCheckBox>
#include <QMessageBox>
#include <QPointer>
#include <QElapsedTimer>
#include <QHideEvent>
#include <QTimer>
#include <QVBoxLayout>
#include <QHBoxLayout>
class SomaAgentsWidget final : public QWidget {
public:
	explicit SomaAgentsWidget(std::shared_ptr<soma::Synapse> runtime, std::function<QString()> scene,
				  SomaMemoryWidget *memory, QWidget *parent = nullptr)
		: QWidget(parent),
		  runtime_(std::move(runtime)),
		  currentScene_(std::move(scene)),
		  memoryTarget_(memory)
	{
		auto *layout = new QVBoxLayout(this);
		auto *note = new QLabel(
			"Local assistant profiles. Save personality and approved notes explicitly. Conversations and scene suggestions are temporary; no OBS actions are executed.",
			this);
		note->setWordWrap(true);
		layout->addWidget(note);
		auto row = [&](QWidget *a, QWidget *b) {
			auto *l = new QHBoxLayout;
			l->addWidget(a);
			l->addWidget(b);
			layout->addLayout(l);
		};
		auto button = [&](const char *label, const char *id) {
			auto *b = new QPushButton(label, this);
			b->setObjectName(id);
			return b;
		};
		list_ = new QComboBox(this);
		list_->setObjectName("soma-agent-list");
		auto *reload = button("Reload", "soma-agent-reload");
		row(list_, reload);
		editProfile_ = button("Edit profile…", "soma-agent-edit-profile");
		editProfile_->setCheckable(true);
		layout->addWidget(editProfile_);
		profilePanel_ = new QWidget(this);
		auto *profileLayout = new QVBoxLayout(profilePanel_);
		profileLayout->setContentsMargins(0, 0, 0, 0);
		layout->addWidget(profilePanel_);
		name_ = new QLineEdit(profilePanel_);
		name_->setObjectName("soma-agent-name");
		name_->setPlaceholderText("Assistant name");
		profileLayout->addWidget(name_);
		persona_ = new QPlainTextEdit(profilePanel_);
		persona_->setObjectName("soma-agent-persona");
		persona_->setPlaceholderText("Personality and role");
		persona_->setMaximumHeight(85);
		profileLayout->addWidget(persona_);
		notes_ = new QPlainTextEdit(profilePanel_);
		notes_->setObjectName("soma-agent-notes");
		notes_->setPlaceholderText("User-approved long-term notes (local plaintext)");
		notes_->setMaximumHeight(85);
		profileLayout->addWidget(notes_);
		save_ = button("Save profile", "soma-agent-save");
		remove_ = button("Delete profile", "soma-agent-delete");
		auto *profileActions = new QHBoxLayout;
		profileActions->addWidget(save_);
		profileActions->addWidget(remove_);
		profileLayout->addLayout(profileActions);
		connect(editProfile_, &QPushButton::toggled, this,
			[this](bool open) { profilePanel_->setVisible(open); });
		event_ = new QCheckBox("Suggest on program scene changes while this tab is visible", this);
		event_->setObjectName("soma-agent-events");
		layout->addWidget(event_);
		sensors_ = new QCheckBox("Suggest on tracking or sound-class changes (no transcript text)", this);
		sensors_->setObjectName("soma-agent-sensor-events");
		layout->addWidget(sensors_);
		musicEvents_ = new QCheckBox("Suggest on musical structure changes", this);
		musicEvents_->setObjectName("soma-agent-music-events");
		musicEvents_->setToolTip(
			"Uses the optional Timeline authored cue track: chorus, breakdown, transition fill and silence tension. No audio or lyric text is sent.");
		layout->addWidget(musicEvents_);
		musicStatus_ = new QLabel("Music cues not selected.", this);
		musicStatus_->setObjectName("soma-agent-music-status");
		musicStatus_->setTextFormat(Qt::PlainText);
		musicStatus_->setWordWrap(true);
		layout->addWidget(musicStatus_);
		auto *audienceToggle = button("Audience events…", "soma-agent-audience-toggle");
		audienceToggle->setCheckable(true);
		layout->addWidget(audienceToggle);
		auto *audiencePanel = new QGroupBox("Chatterino native shared chat · read-only", this);
		auto *al = new QVBoxLayout(audiencePanel);
		audiencePlatform_ = new QComboBox(audiencePanel);
		audiencePlatform_->setObjectName("soma-agent-audience-platform");
		audiencePlatform_->addItems({"twitch", "kick"});
		audienceRoom_ = new QLineEdit(audiencePanel);
		audienceRoom_->setObjectName("soma-agent-audience-room");
		audienceRoom_->setPlaceholderText("Exact shared channel name");
		audienceRoom_->setMaxLength(100);
		auto *ar = new QHBoxLayout;
		ar->addWidget(audiencePlatform_);
		ar->addWidget(audienceRoom_);
		al->addLayout(ar);
		audienceText_ = new QCheckBox("Include public message text in local suggestions", audiencePanel);
		audienceText_->setObjectName("soma-agent-audience-text");
		al->addWidget(audienceText_);
		audienceEnabled_ = new QCheckBox("Listen to this room while Agents is visible", audiencePanel);
		audienceEnabled_->setObjectName("soma-agent-audience-enabled");
		al->addWidget(audienceEnabled_);
		audienceStatus_ = new QLabel(
			"Enable native event sharing for the same room in Chatterino. Soma does not connect to chat itself.",
			audiencePanel);
		audienceStatus_->setTextFormat(Qt::PlainText);
		audienceStatus_->setWordWrap(true);
		al->addWidget(audienceStatus_);
		layout->addWidget(audiencePanel);
		audiencePanel->hide();
		connect(audienceToggle, &QPushButton::toggled, this, [this, audiencePanel](bool on) {
			audiencePanel->setVisible(on);
			if (!on)
				audienceEnabled_->setChecked(false);
		});
		connect(audienceRoom_, &QLineEdit::textChanged, this, [this] {
			audienceEnabled_->setChecked(false);
			sync();
		});
		connect(audiencePlatform_, &QComboBox::currentIndexChanged, this, [this] {
			audienceEnabled_->setChecked(false);
			sync();
		});
		connect(audienceText_, &QCheckBox::toggled, this, [this] { audienceEnabled_->setChecked(false); });
		auto *memoryToggle = button("Semantic memory…", "soma-agent-memory-toggle");
		memoryToggle->setCheckable(true);
		layout->addWidget(memoryToggle);
		memoryPanel_ = new QGroupBox("Reviewed semantic recall", this);
		auto *ml = new QVBoxLayout(memoryPanel_);
		collection_ = new QLabel(memoryPanel_);
		collection_->setTextFormat(Qt::PlainText);
		collection_->setWordWrap(true);
		ml->addWidget(collection_);
		memoryNote_ = new QPlainTextEdit(memoryPanel_);
		memoryNote_->setObjectName("soma-agent-memory-note");
		memoryNote_->setPlaceholderText("Explicit note to index (not the conversation)");
		memoryNote_->setMaximumHeight(80);
		ml->addWidget(memoryNote_);
		createMemory_ = button("Create collection", "soma-agent-memory-create");
		storeMemory_ = button("Index note", "soma-agent-memory-store");
		auto *mr = new QHBoxLayout;
		mr->addWidget(createMemory_);
		mr->addWidget(storeMemory_);
		ml->addLayout(mr);
		sharedLocal_ = new QCheckBox("Recall shared Local memory instead of private collection", memoryPanel_);
		sharedLocal_->setObjectName("soma-agent-shared-local");
		ml->addWidget(sharedLocal_);
		sharedLocal_->setToolTip(
			"Explicit read-only recall of your shared local observations. Private agent collection remains separate.");
		connect(sharedLocal_, &QCheckBox::toggled, this, [this] {
			invalidateRecall();
			sync();
		});
		useRecall_ = new QCheckBox("Use reviewed recall for next message", memoryPanel_);
		useRecall_->setObjectName("soma-agent-use-recall");
		ml->addWidget(useRecall_);
		prepareRecall_ = button("Prepare recall", "soma-agent-prepare-recall");
		ml->addWidget(prepareRecall_);
		recallPreview_ = new QPlainTextEdit(memoryPanel_);
		recallPreview_->setObjectName("soma-agent-recall-preview");
		recallPreview_->setReadOnly(true);
		recallPreview_->setMaximumHeight(110);
		recallSummary_ = new QPlainTextEdit(memoryPanel_);
		recallSummary_->setObjectName("soma-agent-recall-summary");
		recallSummary_->setReadOnly(true);
		recallSummary_->setMaximumHeight(160);
		recallSummary_->setPlaceholderText("Prepare recall to review retrieved evidence.");
		ml->addWidget(soma_review_panel(recallPreview_, recallSummary_, "soma-agent-recall", "Prepared recall",
						"soma-agent-recall-copy-exact"));
		memoryStatus_ = new QLabel(memoryPanel_);
		memoryStatus_->setObjectName("soma-agent-memory-status");
		memoryStatus_->setTextFormat(Qt::PlainText);
		memoryStatus_->setWordWrap(true);
		ml->addWidget(memoryStatus_);
		layout->addWidget(memoryPanel_);
		memoryPanel_->hide();
		connect(memoryToggle, &QPushButton::toggled, this, [this](bool shown) {
			memoryPanel_->setVisible(shown);
			if (!shown)
				useRecall_->setChecked(false);
			sync();
		});
		connect(useRecall_, &QCheckBox::toggled, this, [this] {
			invalidateRecall();
			sync();
		});
		connect(createMemory_, &QPushButton::clicked, this, [this] { memoryWrite(false); });
		connect(storeMemory_, &QPushButton::clicked, this, [this] { memoryWrite(true); });
		connect(prepareRecall_, &QPushButton::clicked, this, [this] { prepareRecall(); });
		connect(memoryNote_, &QPlainTextEdit::textChanged, this, [this] { sync(); });
		question_ = new QLineEdit(this);
		question_->setObjectName("soma-agent-question");
		question_->setPlaceholderText("Talk to the saved assistant");
		layout->addWidget(question_);
		provider_ = new SomaForegroundProvider(runtime_, "soma-agent", this);
		layout->addWidget(provider_);
		skillLabel_ = new QLabel(this);
		skillLabel_->setObjectName("soma-agent-skills");
		skillLabel_->setTextFormat(Qt::PlainText);
		skillLabel_->setWordWrap(true);
		layout->addWidget(skillLabel_);
		send_ = button("Send", "soma-agent-send");
		auto *clear = button("Clear conversation", "soma-agent-clear");
		row(send_, clear);
		transcript_ = new QPlainTextEdit(this);
		transcript_->setObjectName("soma-agent-transcript");
		transcript_->setReadOnly(true);
		transcript_->document()->setMaximumBlockCount(80);
		layout->addWidget(soma_output_panel(transcript_, "Conversation", "soma-agent-copy"), 1);
		suggestion_ = new QPlainTextEdit(this);
		suggestion_->setReadOnly(true);
		suggestion_->setObjectName("soma-agent-suggestion");
		suggestion_->setPlaceholderText("Latest event suggestion (not an action)");
		suggestion_->setMaximumHeight(80);
		layout->addWidget(suggestion_);
		status_ = new QLabel(this);
		status_->setObjectName("soma-agent-status");
		status_->setTextFormat(Qt::PlainText);
		status_->setWordWrap(true);
		layout->addWidget(status_);
		dispatch_ = new QLabel(this);
		dispatch_->setTextFormat(Qt::PlainText);
		dispatch_->setWordWrap(true);
		layout->addWidget(dispatch_);
		connect(list_, &QComboBox::currentIndexChanged, this, [this] {
			if ((dirtyFor(editingId_) || !memoryNote_->toPlainText().trimmed().isEmpty()) &&
			    QMessageBox::question(this, "Discard edits?",
						  "Switch assistants and discard unsaved edits or indexing draft?") !=
				    QMessageBox::Yes) {
				list_->blockSignals(true);
				list_->setCurrentIndex(std::max(0, list_->findData(editingId_)));
				list_->blockSignals(false);
				return;
			}
			select();
		});
		connect(reload, &QPushButton::clicked, this, [this] {
			if ((dirty() || !memoryNote_->toPlainText().trimmed().isEmpty()) &&
			    QMessageBox::question(
				    this, "Discard edits?",
				    "Reload saved profiles and discard unsaved edits or indexing draft?") !=
				    QMessageBox::Yes)
				return;
			reset();
			runtime_->agents().load();
			refresh({});
		});
		auto edited = [this] {
			if (loading_)
				return;
			reset(false);
			status_->setText(
				dirty() ? "Unsaved profile edits. Conversation retained; save or restore the original profile to chat."
					: "Profile unchanged; continue chatting.");
			sync();
		};
		connect(name_, &QLineEdit::textChanged, this, edited);
		connect(persona_, &QPlainTextEdit::textChanged, this, edited);
		connect(notes_, &QPlainTextEdit::textChanged, this, edited);
		connect(question_, &QLineEdit::textChanged, this, [this] {
			invalidateRecall();
			sync();
		});
		connect(save_, &QPushButton::clicked, this, [this] {
			const auto id = selected();
			auto &store = runtime_->agents();
			QString saved = id;
			if (id.isEmpty())
				saved = store.create(name_->text(), persona_->toPlainText(), notes_->toPlainText());
			else if (!store.update(id, name_->text(), persona_->toPlainText(), notes_->toPlainText()))
				saved.clear();
			if (saved.isEmpty()) {
				status_->setText(store.error());
				sync();
				return;
			}
			reset();
			refresh(saved);
			status_->setText("Profile and approved notes saved locally.");
		});
		connect(remove_, &QPushButton::clicked, this, [this] {
			const auto id = selected();
			if (id.isEmpty() ||
			    QMessageBox::question(
				    this, "Delete assistant?",
				    "Delete this saved personality and notes? Its separate semantic collection will remain in the memory provider.") !=
				    QMessageBox::Yes)
				return;
			if (runtime_->agents().remove(id)) {
				reset();
				refresh({});
				status_->setText("Profile deleted.");
			} else
				status_->setText(runtime_->agents().error());
		});
		connect(clear, &QPushButton::clicked, this, [this] {
			reset();
			sync();
		});
		connect(send_, &QPushButton::clicked, this, [this] {
			auto q = question_->text();
			if (submit(q, false))
				question_->clear();
		});
		connect(question_, &QLineEdit::returnPressed, this, [this] {
			if (useRecall_->isChecked()) {
				if (!recallValid() && prepareRecall_->isEnabled())
					prepareRecall_->click();
			} else if (send_->isEnabled()) {
				send_->click();
			}
		});
		connect(event_, &QCheckBox::toggled, this, [this](bool enabled) {
			runtime_->cancelSuggestion();
			musicContext_ = false;
			pendingEvent_.clear();
			lastScene_ = enabled && currentScene_ ? currentScene_() : QString{};
			suggestion_->clear();
			++eventEpoch_;
			if (enabled) {
				eventClock_.invalidate();
				status_->setText(
					"Scene suggestions enabled for this visible tab. First scene is a baseline.");
			}
		});
		connect(sensors_, &QCheckBox::toggled, this, [this](bool on) {
			runtime_->cancelSuggestion();
			musicContext_ = false;
			signalGate_.clear();
			pendingEvent_.clear();
			suggestion_->clear();
			++eventEpoch_;
			sensorRevision_ = runtime_->contextRevision();
			if (on) {
				signalGate_.observe(runtime_->evidence());
				status_->setText("Selected non-transcript perception changes may trigger suggestions.");
			}
		});
		connect(musicEvents_, &QCheckBox::toggled, this, [this](bool on) {
			if (on && (!isVisible() || !runtime_->active() || dirty() || selected().isEmpty())) {
				musicEvents_->setChecked(false);
				return;
			}
			musicGate_.clear();
			retireMusicEvent();
			musicStatus_->setText(on ? "Waiting for a fresh Timeline cue track."
						 : "Music cues not selected.");
			if (on)
				musicGate_.observe(soma::read_music_intent(), os_gettime_ns());
		});
		connect(audienceEnabled_, &QCheckBox::toggled, this, [this](bool on) {
			runtime_->cancelSuggestion();
			musicContext_ = false;
			pendingEvent_.clear();
			suggestion_->clear();
			++eventEpoch_;
			if (on && (!isVisible() || !runtime_->active() || dirty() || selected().isEmpty() ||
				   !audience_.start(obs_get_signal_handler(), audiencePlatform_->currentText(),
						    audienceRoom_->text(), audienceText_->isChecked()))) {
				audienceEnabled_->setChecked(false);
				audienceStatus_->setText("Invalid room or native event handler unavailable.");
				return;
			}
			if (!on)
				audience_.stop();
			audienceRevision_ = audience_.revision();
			audienceStatus_->setText(
				on ? "Listening for shared events; waiting for an eligible event from the provider."
				   : "Not listening.");
			sync();
		});
		auto *timer = new QTimer(this);
		connect(timer, &QTimer::timeout, this, [this] {
			if (modelRevision_ != provider_->stamp()) {
				modelRevision_ = provider_->stamp();
				reset();
			}
			if (!isVisible() || !runtime_->active()) {
				event_->setChecked(false);
				sensors_->setChecked(false);
				musicEvents_->setChecked(false);
				audienceEnabled_->setChecked(false);
			}
			if (prepared_.size() && !recallValid()) {
				const bool expired = recallAge_.isValid() && recallAge_.elapsed() >= 60000;
				invalidateRecall();
				memoryStatus_->setText(expired ? "Recall review expired; prepare again."
							       : "Recall context changed; prepare again.");
			}
			if (recallFetching_ &&
			    (!sameEndpoint() || recallSkillRevision_ != runtime_->skills().revision() ||
			     (recallLocal_ && !runtime_->embeddingBusy())))
				invalidateRecall();
			if (sensors_->isChecked() && isVisible()) {
				const auto revision = runtime_->contextRevision();
				if (revision != sensorRevision_) {
					runtime_->cancelSuggestion();
					musicContext_ = false;
					sensorRevision_ = revision;
					signalGate_.clear();
					pendingEvent_.clear();
					++eventEpoch_;
					suggestion_->clear();
				}
				if (auto signal = signalGate_.observe(runtime_->evidence())) {
					retireMusicEvent();
					pendingEvent_ = soma::sensory_prompt(*signal);
					pendingAge_.start();
					++eventEpoch_;
					suggestion_->clear();
				}
			}
			if (audienceEnabled_->isChecked() && isVisible()) {
				auto event = audience_.take();
				const auto revision = audience_.revision();
				if (revision != audienceRevision_) {
					runtime_->cancelSuggestion();
					musicContext_ = false;
					audienceRevision_ = revision;
					pendingEvent_.clear();
					++eventEpoch_;
					suggestion_->clear();
				}
				if (event) {
					const auto prompt = soma::audience_prompt(*event);
					if (!prompt.isEmpty()) {
						retireMusicEvent();
						pendingEvent_ = prompt;
						pendingAge_.start();
						audienceStatus_->setText("Received a scoped live event.");
					}
				}
			}
			if (musicEvents_->isChecked() && isVisible()) {
				const auto frame = soma::read_music_intent();
				const auto signal = musicGate_.observe(frame, os_gettime_ns());
				musicStatus_->setText(frame ? "Following authored musical structure."
							    : "Waiting for a fresh Timeline cue track.");
				if (musicGate_.discontinuous())
					retireMusicEvent();
				if (signal && (pendingEvent_.isEmpty() || musicContext_) &&
				    (!eventBusy_ || musicContext_)) {
					const auto prompt = soma::music_prompt(*signal);
					if (!prompt.isEmpty()) {
						musicContext_ = true;
						pendingEvent_ = prompt;
						pendingAge_.start();
						++eventEpoch_;
						suggestion_->clear();
					}
				}
			}
			if (busy_ && !runtime_->chatBusy()) {
				busy_ = eventBusy_ = false;
				status_->setText("Request retired.");
			}
			if (!pendingEvent_.isEmpty() && pendingAge_.isValid() &&
			    pendingAge_.elapsed() > (musicContext_ ? 3000 : 30000))
				pendingEvent_.clear();
			if ((event_->isChecked() || sensors_->isChecked() || audienceEnabled_->isChecked() ||
			     musicEvents_->isChecked()) &&
			    !provider_->external() && !pendingEvent_.isEmpty() && ready() && !busy_ &&
			    runtime_->canSuggest() && (!eventClock_.isValid() || eventClock_.elapsed() >= 15000)) {
				const auto event = std::exchange(pendingEvent_, QString{});
				eventClock_.start();
				submit(event, true);
			}
			sync();
		});
		provider_->onChanged = [this] {
			modelRevision_ = provider_->stamp();
			reset();
			status_->setText("Model provider changed; conversation and recall cleared.");
			sync();
		};
		timer->start(200);
		modelRevision_ = provider_->stamp();
		refresh({});
		QPointer<SomaAgentsWidget> guard(this);
		modelListener_ = runtime_->managed().listeners().add([guard] {
			if (!guard)
				return;
			const auto stamp = guard->provider_->stamp();
			if (guard->modelRevision_ == stamp)
				return;
			guard->modelRevision_ = stamp;
			guard->reset();
			guard->sync();
		});
	}
	~SomaAgentsWidget() override { runtime_->managed().listeners().remove(modelListener_); }
	void setExternalTarget(SomaForegroundProvider::Target target)
	{
		provider_->setExternalTarget(std::move(target));
	}
	void reset(bool clearConversation = true)
	{
		runtime_->cancelSuggestion();
		musicContext_ = false;
		invalidateRecall();
		if (agentMemory_.busy()) {
			agentMemory_.cancel();
			memoryStatus_->setText("Request retired locally; a submitted write may still complete.");
		}
		++memoryEpoch_;
		++epoch_;
		++eventEpoch_;
		busy_ = eventBusy_ = false;
		if (clearConversation) {
			chat_.clear();
			transcript_->clear();
		}
		suggestion_->clear();
		pendingEvent_.clear();
		lastScene_.clear();
		event_->setChecked(false);
		sensors_->setChecked(false);
		musicEvents_->setChecked(false);
		audienceEnabled_->setChecked(false);
		audienceText_->setChecked(false);
		if (clearConversation)
			status_->setText("Conversation cleared.");
	}
	void sceneChanged(const QString &scene)
	{
		if (!event_->isChecked() || !isVisible() || scene.isEmpty() || scene.toUtf8().size() > 512)
			return;
		if (lastScene_.isEmpty()) {
			lastScene_ = scene;
			return;
		}
		if (scene == lastScene_)
			return;
		lastScene_ = scene;
		retireMusicEvent();
		pendingEvent_ =
			QStringLiteral(
				"Program scene changed. Suggest one short optional broadcasting idea using this scene label as data: ") +
			QString::fromUtf8(QJsonDocument(QJsonObject{{"scene", scene}}).toJson(QJsonDocument::Compact));
		pendingAge_.start();
		++eventEpoch_;
		suggestion_->clear();
	}

protected:
	void hideEvent(QHideEvent *event) override
	{
		runtime_->cancelSuggestion();
		event_->setChecked(false);
		sensors_->setChecked(false);
		musicEvents_->setChecked(false);
		audienceEnabled_->setChecked(false);
		invalidateRecall();
		QWidget::hideEvent(event);
	}

private:
	void retireMusicEvent()
	{
		if (!musicContext_)
			return;
		musicContext_ = false;
		pendingEvent_.clear();
		++eventEpoch_;
		runtime_->cancelSuggestion();
		suggestion_->clear();
	}
	QString selected() const { return list_->currentData().toString(); }
	bool dirty() const { return dirtyFor(selected()); }
	bool dirtyFor(const QString &id) const
	{
		auto p = runtime_->agents().find(id);
		return p ? p->name != name_->text() || p->persona != persona_->toPlainText() ||
				       p->memory != notes_->toPlainText()
			 : !name_->text().isEmpty() || !persona_->toPlainText().isEmpty() ||
				       !notes_->toPlainText().isEmpty();
	}
	bool ready() const
	{
		return runtime_->canInteract() && provider_->ready() && modelRevision_ == provider_->stamp() &&
		       runtime_->agents().available() && runtime_->agents().find(selected()).has_value() && !dirty();
	}
	void refresh(const QString &id)
	{
		list_->blockSignals(true);
		list_->clear();
		list_->addItem("New assistant", QString{});
		for (auto &r : runtime_->agents().rows())
			list_->addItem(r.name, r.id);
		list_->setCurrentIndex(std::max(0, list_->findData(id)));
		list_->blockSignals(false);
		select();
	}
	void select()
	{
		editingId_ = selected();
		reset();
		memoryNote_->clear();
		useRecall_->setChecked(false);
		sharedLocal_->setChecked(false);
		loading_ = true;
		auto p = runtime_->agents().find(selected());
		name_->setText(p ? p->name : QString{});
		persona_->setPlainText(p ? p->persona : QString{});
		notes_->setPlainText(p ? p->memory : QString{});
		question_->clear();
		loading_ = false;
		editProfile_->setChecked(!p);
		profilePanel_->setVisible(!p);
		status_->setText(runtime_->agents().available() ? "Save edits before chatting."
								: runtime_->agents().error());
		sync();
	}
	void sync()
	{
		provider_->sync();
		dispatch_->setText(runtime_->dispatchStatus());
		skillLabel_->setText("Selected skills: " +
				     soma::skill_names(runtime_->skills().select(question_->text())));
		const bool active = runtime_->active() && runtime_->agents().available();
		save_->setEnabled(active && dirty());
		remove_->setEnabled(active && !selected().isEmpty());
		send_->setEnabled(ready() && (!busy_ || eventBusy_) && !question_->text().trimmed().isEmpty());
		event_->setEnabled(!provider_->external() && active && !selected().isEmpty() && !dirty());
		sensors_->setEnabled(!provider_->external() && active && !selected().isEmpty() && !dirty());
		musicEvents_->setEnabled(!provider_->external() && active && !selected().isEmpty() && !dirty());
		audienceEnabled_->setEnabled(!provider_->external() && active && !selected().isEmpty() && !dirty() &&
					     !audienceRoom_->text().trimmed().isEmpty());
		for (auto *control : {event_, sensors_, musicEvents_, audienceEnabled_})
			if (provider_->external())
				control->setToolTip(
					"Automatic suggestions require the managed runtime's resource admission.");
		if (!provider_->external()) {
			event_->setToolTip("Suggest on program scene changes while visible.");
			sensors_->setToolTip("Suggest on selected non-transcript perception changes.");
			musicEvents_->setToolTip(
				"Uses the optional Timeline authored cue track: chorus, breakdown, transition fill and silence tension. No audio or lyric text is sent.");
			audienceEnabled_->setToolTip("Suggest on selected native audience events.");
		}
		const bool memoryReady = active && !selected().isEmpty() && !dirty() && memoryTarget_ &&
					 !memoryTarget_->target().key.trimmed().isEmpty();
		const bool shared = sharedLocal_->isChecked();
		const bool localReady = active && !selected().isEmpty() && !dirty() && runtime_->localIndex().usable();
		collection_->setText(selected().isEmpty() ? "Save or select an assistant."
				     : shared             ? "Shared Local memory · read-only recall"
							  : soma::agent_collection(selected()));
		createMemory_->setEnabled(!shared && memoryReady && !agentMemory_.busy());
		storeMemory_->setEnabled(!shared && memoryReady && !agentMemory_.busy() &&
					 !memoryNote_->toPlainText().trimmed().isEmpty());
		memoryNote_->setEnabled(!shared);
		sharedLocal_->setEnabled(active && !selected().isEmpty() && !dirty());
		prepareRecall_->setEnabled(
			(shared ? localReady && !runtime_->embeddingBusy() : memoryReady && !agentMemory_.busy()) &&
			ready() && (!busy_ || eventBusy_) && !recallFetching_ && useRecall_->isChecked() &&
			!question_->text().trimmed().isEmpty());
		useRecall_->setEnabled(shared ? localReady : memoryReady);
		if (useRecall_->isChecked() && !recallValid())
			send_->setEnabled(false);
		if (recallValid()) {
			const auto seconds = (60000 - recallAge_.elapsed() + 999) / 1000;
			memoryStatus_->setText(
				QString("Review recalled message. Click Send within %1 s.").arg(seconds));
		}
		send_->setToolTip(!active                ? "Assistant storage unavailable or Soma is shutting down."
				  : selected().isEmpty() ? "Save or select an assistant."
				  : dirty()              ? "Save profile edits before chatting."
				  : !provider_->ready()  ? provider_->unavailable()
				  : !runtime_->canInteract() || (busy_ && !eventBusy_) ? "Wait for the current request."
				  : question_->text().trimmed().isEmpty()              ? "Enter a question."
				  : useRecall_->isChecked() && !recallValid() ? "Prepare recall and review it first."
				  : useRecall_->isChecked() ? "Click Send to submit the reviewed recall."
							    : "Send the message (Enter).");
	}
	bool submit(const QString &q, bool event)
	{
		if (!ready() || (busy_ && (event || !eventBusy_)) ||
		    (event && (provider_->external() || !runtime_->canSuggest())))
			return false;
		auto p = runtime_->agents().find(selected());
		if (!p)
			return false;
		const bool recall = !event && useRecall_->isChecked();
		if (recall && (!recallValid() ||
			       (recallLocal_ && (!localReview_ || !runtime_->localRecallCurrent(*localReview_))))) {
			invalidateRecall();
			sync();
			status_->setText("Prepare and review fresh recall first.");
			return false;
		}
		const auto messages =
			event    ? soma::AgentConversation{}.messages(*p, q)
			: recall ? prepared_
				 : chat_.messages(*p, q, {}, soma::skill_guidance(runtime_->skills().select(q)));
		if (messages.isEmpty()) {
			status_->setText("Question exceeds budget.");
			return false;
		}
		const auto epoch = ++epoch_, eventEpoch = eventEpoch_, audienceRevision = audience_.revision();
		const auto rev = provider_->stamp();
		QPointer<SomaAgentsWidget> guard(this);
		auto completion = [guard, epoch, eventEpoch, rev, audienceRevision, q, event](QString text,
											      QString error) {
			if (!guard || guard->epoch_ != epoch)
				return;
			guard->busy_ = guard->eventBusy_ = false;
			if (rev != guard->provider_->stamp() ||
			    (event && ((!guard->event_->isChecked() && !guard->sensors_->isChecked() &&
					!guard->audienceEnabled_->isChecked() && !guard->musicEvents_->isChecked()) ||
				       eventEpoch != guard->eventEpoch_ ||
				       audienceRevision != guard->audience_.revision() || !guard->isVisible()))) {
				guard->sync();
				return;
			}
			if (!error.isEmpty())
				guard->status_->setText(error);
			else if (event) {
				guard->suggestion_->setPlainText(text.left(4096));
				guard->status_->setText("Suggestion only; nothing executed.");
			} else {
				const auto answer = text.left(4096);
				const bool retained = guard->chat_.record(q, answer);
				guard->transcript_->appendPlainText("You: " + q + "\n" + guard->name_->text() + ": " +
								    answer + "\n");
				guard->status_->setText(retained
								? "Response received. Recent conversation is temporary."
								: "Response displayed; too large for context.");
			}
			guard->sync();
		};
		busy_ = event ? runtime_->suggestManagedMessages(messages, std::move(completion), 128)
			      : provider_->submitMessages(messages, std::move(completion), 256);
		eventBusy_ = busy_ && event;
		if (busy_ && !event) {
			musicContext_ = false;
			pendingEvent_.clear();
		}
		if (busy_ && recall)
			invalidateRecall();
		status_->setText(busy_ ? (event ? "Drafting event suggestion…" : "Thinking locally…")
				       : "Local model unavailable or busy.");
		sync();
		return busy_;
	}
	bool sameEndpoint() const
	{
		if (recallLocal_)
			return sharedLocal_->isChecked() && runtime_->localIndex().usable() &&
			       runtime_->localIndex().bindingRevision() == recallBinding_ &&
			       runtime_->localIndex().identity() == recallSpace_;
		if (sharedLocal_->isChecked())
			return false;
		if (!memoryTarget_)
			return false;
		const auto now = memoryTarget_->target();
		return now.port == recallPort_ && now.key == recallKey_ &&
		       now.endpointRevision == recallEndpointRevision_;
	}
	bool recallValid() const
	{
		return useRecall_->isChecked() && !prepared_.isEmpty() && recallAge_.isValid() &&
		       recallAge_.elapsed() < 60000 && recallId_ == selected() &&
		       recallQuestion_ == question_->text() && recallModelRevision_ == provider_->stamp() &&
		       recallSkillRevision_ == runtime_->skills().revision() && sameEndpoint() && !dirty();
	}
	void invalidateRecall()
	{
		++recallEpoch_;
		if (recallFetching_ && !recallLocal_)
			agentMemory_.cancel();
		recallFetching_ = false;
		localReview_.reset();
		recallSpace_.clear();
		recallLocal_ = false;
		prepared_ = {};
		recallKey_.clear();
		recallAge_.invalidate();
		recallPreview_->clear();
	}
	void prepareRecall()
	{
		if (!prepareRecall_->isEnabled() || (!sharedLocal_->isChecked() && !memoryTarget_))
			return;
		invalidateRecall();
		recallLocal_ = sharedLocal_->isChecked();
		recallId_ = selected();
		recallQuestion_ = question_->text();
		recallModelRevision_ = provider_->stamp();
		recallSkillRevision_ = runtime_->skills().revision();
		recallBinding_ = runtime_->localIndex().bindingRevision();
		recallSpace_ = runtime_->localIndex().identity();
		if (!recallLocal_) {
			const auto target = memoryTarget_->target();
			recallEndpointRevision_ = target.endpointRevision;
			recallPort_ = target.port;
			recallKey_ = target.key;
		}
		const auto epoch = recallEpoch_;
		QPointer<SomaAgentsWidget> guard(this);
		auto complete = [guard, epoch](QJsonObject result, QString error) {
			if (!guard || epoch != guard->recallEpoch_)
				return;
			guard->recallFetching_ = false;
			if (!guard->sameEndpoint() || guard->selected() != guard->recallId_ ||
			    guard->question_->text() != guard->recallQuestion_ ||
			    guard->provider_->stamp() != guard->recallModelRevision_ ||
			    guard->runtime_->skills().revision() != guard->recallSkillRevision_ || guard->dirty()) {
				guard->invalidateRecall();
				guard->memoryStatus_->setText("Recall retired: context changed.");
				guard->sync();
				return;
			}
			const auto p = guard->runtime_->agents().find(guard->recallId_);
			auto hits = result.value("data").toArray();
			if (error.isEmpty() && guard->recallLocal_) {
				guard->localReview_ = guard->runtime_->prepareLocalRecall(result);
				if (!guard->localReview_)
					error = "No valid shared Local memory recall.";
				else
					hits = guard->localReview_->evidence();
			}
			if (!error.isEmpty())
				guard->memoryStatus_->setText(error);
			else if (!p || hits.isEmpty())
				guard->memoryStatus_->setText(
					"No matching agent notes. Disable recall to send without them.");
			else {
				guard->prepared_ = guard->chat_.messages(
					*p, guard->recallQuestion_, hits,
					soma::skill_guidance(guard->runtime_->skills().select(guard->recallQuestion_)));
				if (guard->prepared_.isEmpty())
					guard->memoryStatus_->setText(
						"Retrieved evidence exceeds the message budget. No context prepared.");
				else {
					guard->recallAge_.start();
					const auto user =
						guard->prepared_.last().toObject().value("content").toString();
					guard->recallPreview_->setPlainText(QString::fromUtf8(
						QJsonDocument(guard->prepared_).toJson(QJsonDocument::Indented)));
					guard->recallSummary_->setPlainText(
						soma::context_review(soma::review_payload(user)) +
						QString("\n\nPrepared message list: %1 messages including system profile and conversation history. Open exact data to review all messages.")
							.arg(guard->prepared_.size()));
					guard->memoryStatus_->setText(
						"Review recalled evidence and prepared messages. Send within 60 seconds.");
				}
			}
			guard->sync();
		};
		recallFetching_ = recallLocal_ ? runtime_->searchLocal(recallQuestion_, complete)
					       : agentMemory_.search(recallPort_, recallKey_, recallId_,
								     recallQuestion_, complete);
		memoryStatus_->setText(recallFetching_
					       ? (recallLocal_ ? "Retrieving shared Local memory…"
							       : "Retrieving from the selected agent collection…")
					       : "Recall unavailable.");
		sync();
	}
	void memoryWrite(bool note)
	{
		if (!memoryTarget_ || !(note ? storeMemory_ : createMemory_)->isEnabled())
			return;
		invalidateRecall();
		const auto target = memoryTarget_->target();
		const auto id = selected();
		const auto draft = memoryNote_->toPlainText();
		const auto epoch = ++memoryEpoch_;
		QPointer<SomaAgentsWidget> guard(this);
		auto complete = [guard, id, epoch, note, draft, revision = target.endpointRevision](QJsonObject result,
												    QString error) {
			if (!guard || guard->selected() != id || guard->memoryEpoch_ != epoch)
				return;
			guard->memoryStatus_->setText(
				!error.isEmpty() ? error + "; write outcome may be unknown. Check before retrying."
				: note           ? QStringLiteral("Provider accepted note; %1 chunks inserted.")
						 .arg(result.value("chunks_inserted").toInt())
				       : "Collection created.");
			if (!guard->memoryTarget_ || guard->memoryTarget_->target().endpointRevision != revision)
				guard->memoryStatus_->setText("Previous endpoint: " + guard->memoryStatus_->text());
			if (error.isEmpty() && note && guard->memoryNote_->toPlainText() == draft)
				guard->memoryNote_->clear();
			guard->sync();
		};
		const bool started = note ? agentMemory_.store(target.port, target.key, id, draft, complete)
					  : agentMemory_.create(target.port, target.key, id, complete);
		memoryStatus_->setText(started ? "Submitting explicit local write…" : "Memory request unavailable.");
		sync();
	}
	std::shared_ptr<soma::Synapse> runtime_;
	std::function<QString()> currentScene_;
	QPointer<SomaMemoryWidget> memoryTarget_;
	soma::AgentMemory agentMemory_;
	soma::AgentSignalGate signalGate_;
	soma::MusicEventGate musicGate_;
	QCheckBox *musicEvents_;
	QLabel *musicStatus_;
	bool musicContext_ = false;
	soma::AudienceInbox audience_;
	QComboBox *audiencePlatform_;
	QLineEdit *audienceRoom_;
	QCheckBox *audienceText_, *audienceEnabled_;
	QLabel *audienceStatus_;
	uint64_t audienceRevision_ = 0;
	QGroupBox *memoryPanel_;
	QLabel *collection_, *memoryStatus_;
	QPlainTextEdit *memoryNote_, *recallPreview_, *recallSummary_;
	QPushButton *createMemory_, *storeMemory_, *prepareRecall_;
	QCheckBox *useRecall_, *sensors_, *sharedLocal_;
	std::optional<soma::LocalRecall> localReview_;
	QString recallSpace_;
	uint64_t recallBinding_ = 0;
	bool recallLocal_ = false;
	QJsonArray prepared_;
	QString recallId_, recallQuestion_, recallKey_;
	quint16 recallPort_ = 0;
	uint64_t recallEndpointRevision_ = 0;
	SomaForegroundProvider::Stamp recallModelRevision_{};
	uint64_t recallEpoch_ = 0, memoryEpoch_ = 0, sensorRevision_ = 0, recallSkillRevision_ = 0;
	QElapsedTimer recallAge_;
	bool recallFetching_ = false;
	soma::AgentConversation chat_;
	QComboBox *list_;
	QLineEdit *name_, *question_;
	QPlainTextEdit *persona_, *notes_, *transcript_, *suggestion_;
	QPushButton *save_, *remove_, *send_, *editProfile_;
	QWidget *profilePanel_;
	QCheckBox *event_;
	QLabel *status_, *dispatch_, *skillLabel_;
	bool loading_ = false, busy_ = false, eventBusy_ = false;
	SomaForegroundProvider *provider_;
	SomaForegroundProvider::Stamp modelRevision_{};
	quint64 modelListener_ = 0;
	uint64_t epoch_ = 0, eventEpoch_ = 0;
	QString lastScene_, pendingEvent_, editingId_;
	QElapsedTimer eventClock_, pendingAge_;
};
