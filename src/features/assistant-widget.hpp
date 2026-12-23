#pragma once
#include "output-panel.hpp"
#include "manual-workflow-widget.hpp"
#include "../soma/obs-actions.hpp"
#include "../soma/interop/cue_recipe_v1.hpp"
#include "../soma/scene-automation.hpp"
#include "../soma/synapse.hpp"
#include <QLabel>
#include <QAction>
#include "domain-skills-widget.hpp"
#include <QCheckBox>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QPointer>
#include <QTimer>
#include <QComboBox>
#include <QToolButton>
#include <QHBoxLayout>
#include <QSignalBlocker>
#include <QMessageBox>
#include <QVBoxLayout>
#include <memory>

class SomaAssistantWidget final : public QWidget {
public:
	using Snapshot = std::function<soma::ActionSnapshot()>;
	SomaAssistantWidget(std::shared_ptr<soma::Synapse> runtime, Snapshot snapshot,
			    soma::ActionReview::SwitchScene switchScene, soma::ActionReview::CurrentScene current,
			    QWidget *parent = nullptr)
		: QWidget(parent),
		  runtime_(std::move(runtime)),
		  snapshot_(std::move(snapshot)),
		  switchScene_(std::move(switchScene)),
		  current_(std::move(current))
	{
		auto *layout = new QVBoxLayout(this);
		auto *note = new QLabel(
			"Use a managed or explicitly selected Connections model to propose scene, audio, visibility, transform or filter changes. Bounded target names and state are sent; optionally review recent selected perception context. No automatic memory or capture. Review each step before applying.",
			this);
		note->setWordWrap(true);
		layout->addWidget(note);
		provider_ = new QComboBox(this);
		provider_->setObjectName("soma-action-provider");
		provider_->setAccessibleName("Assistant model provider");
		provider_->addItem("Managed local model");
		provider_->addItem("External model from Connections");
		layout->addWidget(provider_);
		providerStatus_ = new QLabel(this);
		providerStatus_->setTextFormat(Qt::PlainText);
		providerStatus_->setWordWrap(true);
		layout->addWidget(providerStatus_);

		question_ = new QLineEdit(this);
		question_->setObjectName("soma-action-question");
		question_->setPlaceholderText("e.g. Mute the microphone");
		layout->addWidget(question_);
		multi_ = new QCheckBox("Allow a workflow (up to four actions)", this);
		multi_->setObjectName("soma-action-multi");
		layout->addWidget(multi_);
		connect(multi_, &QCheckBox::toggled, this, [this] {
			clearRejectedProposal();
			reset();
		});
		native_ = new QCheckBox("Native function calls (compatible local models)", this);
		native_->setObjectName("soma-action-native-tools");
		layout->addWidget(native_);
		usePerception_ = new QCheckBox("Include selected perception summaries", this);
		usePerception_->setObjectName("soma-action-perception");
		layout->addWidget(usePerception_);
		prepareContext_ = new QPushButton("Review context before proposing", this);
		prepareContext_->setObjectName("soma-action-prepare-context");
		layout->addWidget(prepareContext_);
		connect(usePerception_, &QCheckBox::toggled, this, [this] {
			clearRejectedProposal();
			reset();
		});
		connect(prepareContext_, &QPushButton::clicked, this, [this] { prepareContext(); });
		auto *skills = new SomaDomainSkillsWidget(runtime_, this);
		layout->addWidget(skills);
		skillLabel_ = new QLabel(this);
		skillLabel_->setObjectName("soma-action-skills");
		skillLabel_->setWordWrap(true);
		skillLabel_->setTextFormat(Qt::PlainText);
		layout->addWidget(skillLabel_);
		connect(native_, &QCheckBox::toggled, this, [this] {
			clearRejectedProposal();
			reset();
		});
		auto *inspect = new QPushButton("Inspect available tools and targets", this);
		layout->addWidget(inspect);
		propose_ = new QPushButton("Propose action", this);
		propose_->setObjectName("soma-action-propose");
		layout->addWidget(propose_);
		auto *toggle = new QToolButton(this);
		toggle->setText("Saved workflows");
		toggle->setObjectName("soma-workflow-toggle");
		toggle->setCheckable(true);
		toggle->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
		toggle->setArrowType(Qt::RightArrow);
		layout->addWidget(toggle);
		auto *panel = new QWidget(this);
		auto *body = new QVBoxLayout(panel);
		body->setContentsMargins(0, 0, 0, 0);
		layout->addWidget(panel);
		panel->hide();
		connect(toggle, &QToolButton::toggled, this, [toggle, panel](bool on) {
			toggle->setArrowType(on ? Qt::DownArrow : Qt::RightArrow);
			panel->setVisible(on);
		});
		workflowName_ = new QLineEdit(panel);
		workflowName_->setObjectName("soma-workflow-name");
		workflowName_->setPlaceholderText("Name pending steps");
		body->addWidget(workflowName_);
		saveWorkflow_ = new QPushButton("Save pending steps", panel);
		saveWorkflow_->setObjectName("soma-workflow-save");
		body->addWidget(saveWorkflow_);
		workflowList_ = new QComboBox(panel);
		workflowList_->setObjectName("soma-workflow-list");
		body->addWidget(workflowList_);
		auto *buttons = new QHBoxLayout;
		body->addLayout(buttons);
		loadWorkflow_ = new QPushButton("Prepare saved", panel);
		loadWorkflow_->setObjectName("soma-workflow-prepare");
		buttons->addWidget(loadWorkflow_);
		removeWorkflow_ = new QPushButton("Remove…", panel);
		removeWorkflow_->setObjectName("soma-workflow-remove");
		buttons->addWidget(removeWorkflow_);
		auto *reload = new QPushButton("Reload", panel);
		buttons->addWidget(reload);
		auto *cueNote = new QLabel(
			"Use Aftermarket Cue Deck for timed sequences, hotkeys, layouts and Action Strip playback. Soma recipes remain for typed, separately reviewed actions.",
			panel);
		cueNote->setWordWrap(true);
		body->addWidget(cueNote);
		openCueDeck_ = new QPushButton("Open Aftermarket Cue Deck", panel);
		openCueDeck_->setObjectName("soma-open-cue-deck");
		body->addWidget(openCueDeck_);
		sendPendingCue_ = new QPushButton("Save pending steps as Aftermarket cue", panel);
		sendPendingCue_->setObjectName("soma-send-pending-cue");
		body->addWidget(sendPendingCue_);
		sendSavedCue_ = new QPushButton("Copy selected recipe to Cue Deck", panel);
		sendSavedCue_->setObjectName("soma-send-saved-cue");
		body->addWidget(sendSavedCue_);
		connect(sendPendingCue_, &QPushButton::clicked, this, [this] {
			if (!sendPendingCue_->isEnabled() || !snapshot_ || !reviewValid())
				return;
			const auto now = snapshot_();
			if (now.collection != reviewCollection_ || !review_.current(now)) {
				reset();
				status_->setText("Reviewed state changed; prepare again.");
				return;
			}
			sendCue(workflowName_->text().trimmed(), reviewCollection_, review_.recipe());
		});
		connect(sendSavedCue_, &QPushButton::clicked, this, [this] {
			if (!sendSavedCue_->isEnabled())
				return;
			const auto saved = runtime_->workflows().find(workflowList_->currentData().toString());
			if (saved)
				sendCue(saved->name, saved->collection, saved->steps);
		});
		connect(openCueDeck_, &QPushButton::clicked, this, [this] {
			if (auto *action = cueDeckAction())
				action->trigger();
			sync();
		});
		manual_ = new SomaManualWorkflowWidget(
			snapshot_,
			[this](const QString &name, const QString &collection, const QJsonArray &steps) -> QString {
				if (!runtime_->active() || !runtime_->workflows().available())
					return "Workflow storage unavailable.";
				if (!runtime_->workflows().save(name, collection, steps))
					return runtime_->workflows().error();
				reset();
				refreshWorkflows();
				workflowList_->setCurrentIndex(
					workflowList_->findData(runtime_->workflows().rows().last().id));
				return {};
			},
			panel);
		body->addWidget(manual_);
		connect(workflowName_, &QLineEdit::textChanged, this, [this] { sync(); });
		connect(workflowList_, &QComboBox::currentIndexChanged, this, [this] {
			if (savedReview_)
				reset();
			else
				sync();
		});
		connect(saveWorkflow_, &QPushButton::clicked, this, [this] { saveWorkflow(); });
		connect(loadWorkflow_, &QPushButton::clicked, this, [this] { loadWorkflow(); });
		connect(removeWorkflow_, &QPushButton::clicked, this, [this] {
			auto id = workflowList_->currentData().toString();
			if (id.isEmpty())
				return;
			if (QMessageBox::question(this, "Remove workflow", "Remove selected saved workflow?") !=
			    QMessageBox::Yes)
				return;
			reset();
			bool ok = runtime_->workflows().remove(id);
			refreshWorkflows();
			status_->setText(ok ? "Saved workflow removed." : runtime_->workflows().error());
		});
		connect(reload, &QPushButton::clicked, this, [this] {
			reset();
			bool ok = runtime_->workflows().load();
			refreshWorkflows();
			status_->setText(ok ? "Saved workflows reloaded." : runtime_->workflows().error());
		});
		auto *automationPanel = new QToolButton(this);
		automationPanel->setText("Scene-entry automation");
		automationPanel->setCheckable(true);
		automationPanel->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
		automationPanel->setArrowType(Qt::RightArrow);
		layout->addWidget(automationPanel);
		auto *autoBody = new QWidget(this);
		auto *autoLayout = new QVBoxLayout(autoBody);
		autoLayout->setContentsMargins(0, 0, 0, 0);
		layout->addWidget(autoBody);
		autoBody->hide();
		connect(automationPanel, &QToolButton::toggled, this, [automationPanel, autoBody](bool on) {
			automationPanel->setArrowType(on ? Qt::DownArrow : Qt::RightArrow);
			autoBody->setVisible(on);
		});
		auto *explanation = new QLabel(
			"Use saved workflows when entering scenes. No scene-switch actions. Up to eight session-only rules with independent cooldowns; runs even when this dock is hidden.",
			autoBody);
		explanation->setWordWrap(true);
		autoLayout->addWidget(explanation);
		triggerScene_ = new QComboBox(autoBody);
		triggerScene_->setObjectName("soma-automation-scene");
		autoLayout->addWidget(triggerScene_);
		auto *refreshScenes = new QPushButton("Refresh trigger scenes", autoBody);
		refreshScenes->setObjectName("soma-automation-refresh");
		autoLayout->addWidget(refreshScenes);
		arm_ = new QPushButton("Review and arm selected workflow…", autoBody);
		arm_->setObjectName("soma-automation-arm");
		autoLayout->addWidget(arm_);
		automationRules_ = new QComboBox(autoBody);
		automationRules_->setObjectName("soma-automation-rules");
		autoLayout->addWidget(automationRules_);
		disarmRule_ = new QPushButton("Disarm selected rule", autoBody);
		disarmRule_->setObjectName("soma-automation-disarm-rule");
		autoLayout->addWidget(disarmRule_);
		connect(disarmRule_, &QPushButton::clicked, this, [this] {
			automation_.disarmRule(automationRules_->currentData().toString());
			syncAutomation();
		});
		autoStatus_ = new QLabel("Not armed.", this);
		autoStatus_->setObjectName("soma-automation-status");
		autoStatus_->setTextFormat(Qt::PlainText);
		autoStatus_->setWordWrap(true);
		layout->addWidget(autoStatus_);
		disarm_ = new QPushButton("Disarm automation", this);
		disarm_->setObjectName("soma-automation-disarm");
		layout->addWidget(disarm_);
		connect(refreshScenes, &QPushButton::clicked, this, [this] { refreshTriggerScenes(); });
		connect(automationPanel, &QToolButton::toggled, this, [this](bool on) {
			if (on)
				refreshTriggerScenes();
		});
		connect(triggerScene_, &QComboBox::currentIndexChanged, this, [this] { sync(); });
		connect(arm_, &QPushButton::clicked, this, [this] { armAutomation(); });
		connect(disarm_, &QPushButton::clicked, this, [this] { disarmAutomation(); });
		autoClock_.start();
		preview_ = new QPlainTextEdit(this);
		preview_->setObjectName("soma-action-preview");
		preview_->setReadOnly(true);
		layout->addWidget(preview_, 1);
		countdown_ = new QLabel(this);
		countdown_->setObjectName("soma-action-review-countdown");
		countdown_->setWordWrap(true);
		layout->addWidget(countdown_);
		apply_ = new QPushButton("Confirm and apply", this);
		apply_->setObjectName("soma-action-apply");
		layout->addWidget(apply_);
		undoButton_ = new QPushButton("Undo last verified action", this);
		undoButton_->setObjectName("soma-action-undo");
		layout->addWidget(undoButton_);
		connect(undoButton_, &QPushButton::clicked, this, [this] {
			if (!snapshot_ || !runtime_->active())
				return;
			const auto result = undo_.apply(snapshot_());
			receipts_->appendPlainText("Undo: " + result);
			status_->setText(result == "verified"
						 ? "Last action undone and verified."
						 : "Undo is no longer current; manual changes were preserved.");
			sync();
		});
		auto *discard = new QPushButton("Discard proposal", this);
		discard->setObjectName("soma-action-discard");
		layout->addWidget(discard);
		status_ = new QLabel(this);
		status_->setObjectName("soma-action-status");
		status_->setTextFormat(Qt::PlainText);
		status_->setWordWrap(true);
		layout->addWidget(status_);
		receipts_ = new QPlainTextEdit(this);
		receipts_->setReadOnly(true);
		receipts_->document()->setMaximumBlockCount(32);
		receipts_->setObjectName("soma-action-receipts");
		receipts_->setPlaceholderText("Session workflow results");
		receipts_->setMaximumHeight(100);
		layout->addWidget(soma_output_panel(receipts_, "Workflow receipts", "soma-action-copy-receipts"), 1);
		connect(question_, &QLineEdit::textChanged, this, [this] {
			captureRejectedProposal();
			reset();
		});
		connect(provider_, &QComboBox::currentIndexChanged, this, [this] {
			clearRejectedProposal();
			reset();
		});
		connect(discard, &QPushButton::clicked, this, [this] {
			captureRejectedProposal();
			reset();
		});
		connect(inspect, &QPushButton::clicked, this, [this] {
			reset();
			if (snapshot_)
				preview_->setPlainText(soma::action_prompt("Inspect only", snapshot_()));
		});
		connect(propose_, &QPushButton::clicked, this, [this] { propose(); });
		connect(question_, &QLineEdit::returnPressed, this, [this] {
			if (usePerception_->isChecked() && !preparedValid() && prepareContext_->isEnabled()) {
				prepareContext_->click();
				return;
			}
			if (propose_->isEnabled() && !review_.pending() && !question_->text().trimmed().isEmpty())
				propose_->click();
		});
		connect(apply_, &QPushButton::clicked, this, [this] {
			if (!snapshot_ || !runtime_->active() || !reviewValid()) {
				reset();
				return;
			}
			const auto now = snapshot_();
			if (now.collection != reviewCollection_) {
				reset();
				status_->setText("Scene collection changed; prepare again.");
				return;
			}
			const auto request = generation_;
			const auto description = review_.description().section(QChar(10), 0, 0);
			auto inverse = review_.nextInverse();
			undo_.clear();
			// Consume the reviewed step before mutating. Ignore UI updates if a
			// synchronous frontend event invalidated this review.
			apply_->setEnabled(false);
			const auto result = review_.apply(now, switchScene_, current_);
			if (result == "verified" && inverse && !review_.pending())
				undo_.set(std::move(inverse), now);
			if (request != generation_)
				return;
			receipts_->appendPlainText(description + ": " + result);
			reviewing_ = review_.pending();
			status_->setText(reviewing_ ? result + "; confirm next step." : result);
			preview_->setPlainText(review_.description());
			sync();
		});
		auto *timer = new QTimer(this);
		connect(timer, &QTimer::timeout, this, [this] {
			if (!preparedPrompt_.isEmpty() && !preparedValid()) {
				reset();
				status_->setText("Context expired or selection changed; review again.");
				return;
			}
			if ((pending_ || review_.pending()) && !reviewValid()) {
				reset();
				return;
			}
			if (pending_ && !runtime_->chatBusy())
				reset();
			if (!pending_ && !review_.pending() && reviewing_) {
				reviewing_ = false;
				preview_->clear();
				status_->setText("Proposal expired.");
			}
			sync();
		});
		timer->start(200);
		refreshWorkflows();
		sync();
	}
	void captureRejectedProposal()
	{
		if (!review_.pending() || proposedQuestion_.isEmpty() || proposedQuestion_.toUtf8().size() > 2048)
			return;
		const auto recipe = review_.recipe();
		if (recipe.isEmpty() || QJsonDocument(recipe).toJson(QJsonDocument::Compact).size() > 4096)
			return;
		rejectedProposal_ = QJsonObject{{"previous_question", proposedQuestion_}, {"rejected_actions", recipe}};
	}
	void clearRejectedProposal()
	{
		rejectedProposal_ = {};
		proposedQuestion_.clear();
	}
	void reset()
	{
		++generation_;
		preparedPrompt_.clear();
		preparedSnapshot_.reset();
		preparedAge_.invalidate();
		contextualReview_ = false;
		pending_ = reviewing_ = savedReview_ = false;
		reviewCollection_.clear();
		review_.clear();
		preview_->clear();
		status_->setText("No pending proposal.");
		sync();
	}

	void setExternalTarget(std::function<std::optional<soma::ExternalGenerationTarget>()> target)
	{
		clearRejectedProposal();
		externalTarget_ = std::move(target);
		reset();
	}
	void setCueDeckHost(QObject *host)
	{
		cueDeckHost_ = host;
		sync();
	}
	void clearManualWorkflow()
	{
		if (manual_)
			manual_->clearDraft();
	}
	void disarmAutomation()
	{
		automation_.disarm("Not armed.");
		syncAutomation();
	}
	void sceneChanged()
	{
		if (!automation_.armed() || !snapshot_ || !runtime_->active())
			return;
		auto ticket = automation_.observe(snapshot_(), runtime_->workflows().revision(), autoClock_.elapsed());
		syncAutomation();
		if (!ticket)
			return;
		QTimer::singleShot(0, this, [this, ticket] {
			if (!runtime_->active() || !runtime_->workflows().available()) {
				disarmAutomation();
				return;
			}
			if (!automation_.pending(ticket))
				return;
			// Retire any overlapping manual review before automatic mutation.
			// The model reply, if still in flight, cannot become a new review.
			reset();
			automation_.run(
				ticket, [this] { return snapshot_(); }, runtime_->workflows().revision(),
				autoClock_.elapsed(),
				[this](QString r) { receipts_->appendPlainText("Automation: " + r); });
			syncAutomation();
		});
	}

private:
	void refreshTriggerScenes()
	{
		QSignalBlocker block(triggerScene_);
		auto id = triggerScene_->currentData();
		triggerScene_->clear();
		if (snapshot_ && runtime_->active()) {
			auto now = snapshot_();
			for (const auto &s : now.scenes)
				triggerScene_->addItem(soma::review_label(s.name), s.uuid);
		}
		int i = triggerScene_->findData(id);
		triggerScene_->setCurrentIndex(i < 0 ? 0 : i);
		sync();
	}
	void syncAutomation()
	{
		if (automation_.armed() && (!runtime_->active() || !runtime_->workflows().available() ||
					    runtime_->workflows().revision() != automation_.revision()))
			automation_.disarm("Disarmed: workflow library changed or runtime stopped.");
		autoStatus_->setText(automation_.status());
		disarm_->setEnabled(automation_.armed());
		disarm_->setVisible(automation_.armed());
		const auto selectedRule = automationRules_->currentData().toString();
		const QSignalBlocker ruleBlocker(automationRules_);
		automationRules_->clear();
		for (const auto &rule : automation_.ruleStatuses())
			automationRules_->addItem(soma::review_label(rule.workflowName) + " → " +
							  soma::review_label(rule.triggerName),
						  rule.trigger);
		const int ruleIndex = automationRules_->findData(selectedRule);
		automationRules_->setCurrentIndex(ruleIndex < 0 ? 0 : ruleIndex);
		disarmRule_->setEnabled(automationRules_->count() > 0);
		disarmRule_->setVisible(automationRules_->count() > 0);
		arm_->setEnabled(automation_.canArm() && runtime_->active() && snapshot_ &&
				 runtime_->workflows().available() && workflowList_->currentIndex() >= 0 &&
				 triggerScene_->currentIndex() >= 0);
	}
	void armAutomation()
	{
		if (!arm_->isEnabled())
			return;
		auto selected = runtime_->workflows().find(workflowList_->currentData().toString());
		if (!selected)
			return;
		auto trigger = triggerScene_->currentData().toString();
		auto now = snapshot_();
		auto revision = runtime_->workflows().revision();
		const auto generation = generation_;
		soma::SceneAutomation candidate;
		if (!candidate.arm(*selected, trigger, now, revision)) {
			automation_.disarm(candidate.status());
			syncAutomation();
			return;
		}
		QString text = candidate.status() + "\n\nAuthorized actions (absolute desired values):";
		for (const auto v : selected->steps) {
			auto r = v.toObject();
			auto value = r.value("value");
			auto shown = QString::fromUtf8(QJsonDocument(QJsonArray{value}).toJson(QJsonDocument::Compact));
			text += "\n" + r.value("op").toString() + ": " +
				soma::review_label(r.value("name").toString()) +
				(r.value("owner_name").toString().isEmpty()
					 ? QString{}
					 : " in/on " + soma::review_label(r.value("owner_name").toString()) +
						   " (item " + r.value("item_id").toString() + ")") +
				" = " + shown.mid(1, shown.size() - 2);
		}
		text += "\n\nRuns on future scene entries without another confirmation. Does not run immediately. Disarm at any time.";
		QMessageBox box(QMessageBox::Question, "Arm scene-entry automation", text,
				QMessageBox::Yes | QMessageBox::Cancel, this);
		box.setTextFormat(Qt::PlainText);
		box.setDefaultButton(QMessageBox::Cancel);
		if (box.exec() != QMessageBox::Yes)
			return;
		if (!runtime_->active() || !runtime_->workflows().available() ||
		    revision != runtime_->workflows().revision() || !automation_.canArm() || generation != generation_)
			return;
		auto fresh = snapshot_();
		// Don't silently authorize a different trigger after the modal dialog.
		auto sceneName = [&](const soma::ActionSnapshot &s) {
			for (const auto &r : s.scenes)
				if (r.uuid == trigger)
					return r.name;
			return QString{};
		};
		if (fresh.collection != now.collection || sceneName(fresh) != sceneName(now)) {
			automation_.disarm("Scene changed during review; arm again.");
			syncAutomation();
			return;
		}
		if (automation_.arm(*selected, trigger, fresh, revision))
			reset();
		syncAutomation();
	}
	bool externalSelected() const { return provider_->currentIndex() == 1; }
	std::optional<soma::ExternalGenerationTarget> externalTarget() const
	{
		return externalTarget_ ? externalTarget_() : std::nullopt;
	}
	bool modelReady() const
	{
		if (!externalSelected())
			return runtime_->managed().ready();
		const auto target = externalTarget();
		return target &&
		       soma::LlamaClient::validRequest(target->port, target->model,
						       QJsonArray{QJsonObject{{"role", "user"}, {"content", "probe"}}},
						       target->key, 1);
	}
	uint64_t providerRevision() const
	{
		if (!externalSelected())
			return runtime_->managed().revision();
		const auto target = externalTarget();
		return target ? target->revision : 0;
	}
	bool reviewValid() const
	{
		if (contextualReview_ && contextRevision_ != runtime_->contextRevision())
			return false;
		return savedReview_ ? runtime_->workflows().available() &&
					      workflowRevision_ == runtime_->workflows().revision()
				    : revision_ == providerRevision() && modelReady() &&
					      skillRevision_ == runtime_->skills().revision();
	}
	void refreshWorkflows()
	{
		QSignalBlocker block(workflowList_);
		auto id = workflowList_->currentData();
		workflowList_->clear();
		for (const auto &r : runtime_->workflows().rows())
			workflowList_->addItem(soma::review_label(r.name) + " · " + soma::review_label(r.collection),
					       r.id);
		int i = workflowList_->findData(id);
		workflowList_->setCurrentIndex(i < 0 ? 0 : i);
		sync();
	}
	void saveWorkflow()
	{
		if (!saveWorkflow_->isEnabled() || !snapshot_ || !reviewValid())
			return;
		auto now = snapshot_();
		if (now.collection != reviewCollection_ || !review_.current(now)) {
			reset();
			status_->setText("Reviewed state changed; prepare again.");
			return;
		}
		const auto recipe = review_.recipe();
		bool ok = runtime_->workflows().save(workflowName_->text(), reviewCollection_, recipe);
		if (ok && savedReview_)
			workflowRevision_ = runtime_->workflows().revision();
		refreshWorkflows();
		status_->setText(ok ? "Saved pending steps. Nothing executed by saving."
				    : runtime_->workflows().error());
	}
	void loadWorkflow()
	{
		auto selected = runtime_->workflows().find(workflowList_->currentData().toString());
		reset();
		if (!selected || !snapshot_ || !runtime_->active() || !runtime_->workflows().available())
			return;
		const auto now = snapshot_();
		int skipped = 0;
		if (!review_.prepareSaved(*selected, now, skipped)) {
			status_->setText(
				"Saved targets unavailable, changed or wrong scene collection. Nothing executed.");
			return;
		}
		if (!review_.pending()) {
			status_->setText("All saved steps already satisfied. Nothing executed.");
			return;
		}
		savedReview_ = reviewing_ = true;
		reviewCollection_ = now.collection;
		workflowRevision_ = runtime_->workflows().revision();
		preview_->setPlainText(review_.description());
		status_->setText(
			QString("Saved workflow prepared; %1 already satisfied. Confirm each remaining step within 30 seconds.")
				.arg(skipped));
		sync();
	}
	void sendCue(const QString &name, const QString &collection, const QJsonArray &steps)
	{
		const auto payload = synapse::cue_v1::encode(collection, steps);
		if (payload.isEmpty() || !soma::valid_recipe(steps)) {
			status_->setText("Invalid recipe; nothing saved.");
			return;
		}
		const auto result =
			synapse::cue_v1::call(cueDeckHost_, synapse::cue_v1::import_endpoint, "save", payload, name);
		status_->setText(result.message);
		sync();
	}
	QAction *cueDeckAction() const
	{
		if (!cueDeckHost_ || !runtime_->active())
			return nullptr;
		const auto actions = cueDeckHost_->findChildren<QAction *>("aftermarket-tools-cue-deck");
		return actions.size() == 1 && actions.first()->isEnabled() && actions.first()->isVisible()
			       ? actions.first()
			       : nullptr;
	}
	bool preparedValid() const
	{
		return !preparedPrompt_.isEmpty() && preparedSnapshot_ && preparedAge_.isValid() &&
		       preparedAge_.elapsed() < preparedLifetime_ && contextRevision_ == runtime_->contextRevision() &&
		       revision_ == providerRevision() && skillRevision_ == runtime_->skills().revision() &&
		       modelReady();
	}
	void prepareContext()
	{
		reset();
		if (!snapshot_ || !modelReady() || !usePerception_->isChecked())
			return;
		const auto evidence = runtime_->evidence();
		if (evidence.isEmpty()) {
			status_->setText(
				"No recent selected perception summaries. Configure Perception or uncheck context.");
			return;
		}
		qint64 oldest = 0;
		for (const auto row : evidence)
			oldest = qMax(oldest, row.toObject().value("receipt_age_ms").toInteger());
		preparedLifetime_ = 15000 - oldest;
		const auto snapshot = snapshot_();
		const auto prompt =
			soma::action_prompt(question_->text(), snapshot, multi_->isChecked(), native_->isChecked(),
					    soma::skill_guidance(runtime_->skills().select(question_->text())),
					    evidence, false, rejectedProposal_);
		if (prompt.isEmpty() || preparedLifetime_ <= 0) {
			status_->setText("Context or catalog exceeds the action prompt budget, or is too old.");
			return;
		}
		preparedPrompt_ = prompt;
		preparedSnapshot_ = snapshot;
		contextRevision_ = runtime_->contextRevision();
		revision_ = providerRevision();
		skillRevision_ = runtime_->skills().revision();
		preparedAge_.start();
		preview_->setPlainText(prompt);
		status_->setText("Review the frozen proposal input, then click Propose. Nothing sent yet.");
		sync();
	}
	void sync()
	{
		if (openCueDeck_) {
			const bool available = cueDeckAction() != nullptr;
			openCueDeck_->setEnabled(available);
			const bool import = available &&
					    synapse::cue_v1::endpoint(cueDeckHost_, synapse::cue_v1::import_endpoint);
			sendPendingCue_->setEnabled(import && reviewValid() && review_.pending() &&
						    !reviewCollection_.isEmpty() &&
						    !workflowName_->text().trimmed().isEmpty());
			sendSavedCue_->setEnabled(import && runtime_->workflows().available() &&
						  workflowList_->currentIndex() >= 0);
			sendPendingCue_->setToolTip(import ? "Save exact pending actions in Cue Deck; nothing executes."
							   : "Compatible Aftermarket recipe import unavailable.");
			sendSavedCue_->setToolTip(import ? "Copy exact saved actions; existing recipe stays intact."
							 : "Compatible Aftermarket recipe import unavailable.");
			openCueDeck_->setToolTip(
				available ? "Open the existing cue editor. Nothing runs."
					  : "Aftermarket Cue Deck is not available in this OBS session.");
		}
		const auto external = externalSelected() ? externalTarget() : std::nullopt;
		providerStatus_->setVisible(externalSelected());
		providerStatus_->setText(external && modelReady()
						 ? QString("127.0.0.1:%1 · %2 (external server controls routing)")
							   .arg(external->port)
							   .arg(external->model)
						 : "Set a model ID and port in Setup → Connections.");
		skillLabel_->setText("Selected skills: " +
				     soma::skill_names(runtime_->skills().select(question_->text())));
		const bool canDraft = snapshot_ && runtime_->active() && modelReady() && runtime_->canInteract() &&
				      !pending_;
		prepareContext_->setVisible(usePerception_->isChecked());
		prepareContext_->setEnabled(canDraft && usePerception_->isChecked() &&
					    !question_->text().trimmed().isEmpty() && !runtime_->evidence().isEmpty());
		propose_->setEnabled(canDraft && (!usePerception_->isChecked() || preparedValid()));
		apply_->setText(review_.remaining() > 1 ? "Confirm next step" : "Confirm and apply");
		apply_->setEnabled(runtime_->active() && reviewValid() && review_.pending());
		const bool reviewHasPendingSteps = review_.pending() && review_.remaining() > 1;
		const bool undoAvailable = !reviewHasPendingSteps && snapshot_ && runtime_->active() &&
					   undo_.available(snapshot_());
		undoButton_->setEnabled(undoAvailable);
		undoButton_->setToolTip(undoAvailable ? "Restore the prior value with live readback verification."
						      : "No current reversible action is available for Undo.");
		const auto remaining = reviewValid() ? review_.remainingMs() : 0;
		const auto contextRemaining = preparedValid() ? preparedLifetime_ - preparedAge_.elapsed() : 0;
		countdown_->setText(
			contextRemaining > 0
				? QString("Context review expires in %1 s.").arg((contextRemaining + 999) / 1000)
			: remaining > 0 ? QString("Review expires in %1 s.").arg((remaining + 999) / 1000)
					: QString{});
		countdown_->setVisible(remaining > 0 || contextRemaining > 0);
		propose_->setToolTip(!snapshot_            ? "OBS action catalog unavailable."
				     : !runtime_->active() ? "Soma is shutting down."
				     : !modelReady()
					     ? (externalSelected() ? "Configure the external model in Connections."
								   : "Start a managed generation model.")
				     : !runtime_->canInteract() || pending_ ? "Wait for the active request."
				     : usePerception_->isChecked() && !preparedValid()
					     ? "Review selected context first."
					     : "Draft a proposal (Enter); no OBS action is applied.");
		apply_->setToolTip(apply_->isEnabled() ? "Explicitly confirm the reviewed OBS action."
						       : "Prepare a current proposal or saved workflow first.");
		saveWorkflow_->setEnabled(runtime_->active() && runtime_->workflows().available() && reviewValid() &&
					  review_.pending() && !reviewCollection_.isEmpty() &&
					  !workflowName_->text().trimmed().isEmpty());
		loadWorkflow_->setEnabled(runtime_->active() && snapshot_ && runtime_->workflows().available() &&
					  workflowList_->currentIndex() >= 0 && !pending_);
		removeWorkflow_->setEnabled(runtime_->workflows().available() && workflowList_->currentIndex() >= 0);
		syncAutomation();
	}
	void propose()
	{
		if (!snapshot_ || (usePerception_->isChecked() && !preparedValid()))
			return;
		const bool contextual = usePerception_->isChecked();
		const auto snapshot = contextual ? *preparedSnapshot_ : snapshot_();
		const bool multi = multi_->isChecked();
		const auto prompt =
			contextual ? preparedPrompt_
				   : soma::action_prompt(
					     question_->text(), snapshot, multi, native_->isChecked(),
					     soma::skill_guidance(runtime_->skills().select(question_->text())), {},
					     false, rejectedProposal_);
		const auto contextRevision = contextRevision_;
		reset();
		contextualReview_ = contextual;
		contextRevision_ = contextRevision;
		reviewCollection_ = snapshot.collection;
		if (contextual && snapshot_().collection != snapshot.collection) {
			reset();
			status_->setText("Scene collection changed; review context again.");
			return;
		}
		skillRevision_ = runtime_->skills().revision();
		if (prompt.isEmpty()) {
			status_->setText("Question or catalog exceeds the action prompt budget.");
			return;
		}
		proposedQuestion_ = question_->text();
		const auto request = generation_;
		revision_ = providerRevision();
		QPointer<SomaAssistantWidget> guard(this);
		auto complete = [guard, request, snapshot, multi](QString text, QString error) {
			if (!guard || request != guard->generation_)
				return;
			guard->pending_ = false;
			if (guard->skillRevision_ != guard->runtime_->skills().revision() ||
			    (guard->contextualReview_ &&
			     guard->contextRevision_ != guard->runtime_->contextRevision())) {
				guard->reset();
				return;
			}
			if (!error.isEmpty())
				guard->status_->setText(error);
			else if (guard->revision_ != guard->providerRevision() || !guard->modelReady() ||
				 !guard->review_.prepare(text, snapshot, multi))
				guard->status_->setText("No valid supported action proposed. Nothing executed.");
			else {
				guard->reviewing_ = true;
				guard->rejectedProposal_ = {};
				guard->preview_->setPlainText(guard->review_.description());
				guard->status_->setText(
					"Review the proposed change(s). Confirm each step within 30 seconds; nothing has executed.");
			}
			guard->sync();
		};
		// External servers may count reasoning tokens against max_tokens.
		// Preserve the managed budget and allow a bounded larger external
		// completion; never accept a truncated native call or retry it.
		const int tokens = externalSelected() ? (multi ? 2048 : 1536) : (multi ? 512 : 256);
		if (externalSelected()) {
			const auto target = externalTarget();
			pending_ = target && (native_->isChecked()
						      ? runtime_->chatExternalActionTools(*target, prompt,
											  soma::action_tools(snapshot),
											  multi, complete, tokens)
						      : runtime_->chat(target->port, target->model, prompt, complete,
								       target->key, tokens));
		} else {
			pending_ = native_->isChecked()
					   ? runtime_->chatManagedActionTools(prompt, soma::action_tools(snapshot),
									      multi, complete, tokens)
					   : runtime_->chatManaged(prompt, complete, tokens);
		}
		status_->setText(pending_ ? "Generating proposal on selected server…"
					  : "Selected model unavailable or busy.");
		sync();
	}
	std::shared_ptr<soma::Synapse> runtime_;
	Snapshot snapshot_;
	soma::ActionReview::SwitchScene switchScene_;
	soma::ActionReview::CurrentScene current_;
	soma::WorkflowReview review_;
	soma::SceneAutomationManager automation_;
	soma::ActionUndo undo_;
	QElapsedTimer autoClock_;
	QComboBox *triggerScene_, *automationRules_;
	QPushButton *arm_, *disarm_, *disarmRule_;
	QLabel *autoStatus_;
	QLineEdit *question_, *workflowName_;
	QComboBox *workflowList_;
	SomaManualWorkflowWidget *manual_ = nullptr;
	QPointer<QObject> cueDeckHost_;
	QPushButton *openCueDeck_ = nullptr;
	QPushButton *sendPendingCue_ = nullptr, *sendSavedCue_ = nullptr;
	QPushButton *saveWorkflow_, *loadWorkflow_, *removeWorkflow_;
	QString reviewCollection_;
	uint64_t workflowRevision_ = 0;
	bool savedReview_ = false;
	QPlainTextEdit *preview_, *receipts_;
	QCheckBox *multi_, *native_, *usePerception_;
	QComboBox *provider_;
	QLabel *providerStatus_;
	std::function<std::optional<soma::ExternalGenerationTarget>()> externalTarget_;
	QPushButton *prepareContext_;
	QString preparedPrompt_;
	std::optional<soma::ActionSnapshot> preparedSnapshot_;
	QElapsedTimer preparedAge_;
	qint64 preparedLifetime_ = 0;
	uint64_t contextRevision_ = 0;
	bool contextualReview_ = false;
	QPushButton *propose_, *apply_, *undoButton_;
	QLabel *status_, *skillLabel_, *countdown_;
	uint64_t generation_ = 0, revision_ = 0, skillRevision_ = 0;
	bool pending_ = false, reviewing_ = false;
	QString proposedQuestion_;
	QJsonObject rejectedProposal_;
};
