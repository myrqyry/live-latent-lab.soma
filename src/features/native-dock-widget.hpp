#pragma once

#include <QLabel>
#include <QTabWidget>
#include <QTabBar>
#include <QStackedWidget>
#include <QComboBox>
#include "memory-widget.hpp"
#include "perception-widget.hpp"
#include "generation-widget.hpp"
#include "models-widget.hpp"
#include "quick-model-widget.hpp"
#include "assistant-widget.hpp"
#include "copilot-widget.hpp"
#include "workspace-palette.hpp"
#include <QShortcut>
#include "creative-widget.hpp"
#include "highlights-widget.hpp"
#include "audio-graph-widget.hpp"
#include "instrument-widget.hpp"
#include "agents-widget.hpp"
#include "inspection-widget.hpp"
#include "evidence-widget.hpp"
#include "local-memory-widget.hpp"
#include "mcp-widget.hpp"
#include <QLineEdit>
#include <QSpinBox>
#include "../soma/llama-client.hpp"
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSizePolicy>
#include <QScrollArea>
#include <QHBoxLayout>
#include <QVBoxLayout>
#include <QWidget>
#include <functional>
#include <utility>

// Plain Qt content: inherits the host style, font, palette and DPI.
// OBS owns the outer dock, toggle action and layout persistence.
class SomaDockWidget final : public QWidget {
public:
	explicit SomaDockWidget(const QString &heading, const QString &empty, const QString &refreshText,
				std::function<QString()> getScene, std::function<QString()> getInputs = {},
				SomaPerceptionWidget::Discover discover = {}, SomaPerceptionWidget::Read read = {},
				std::shared_ptr<soma::Synapse> runtime = {}, SomaAssistantWidget::Snapshot actions = {},
				soma::ActionReview::SwitchScene switchScene = {},
				soma::ActionReview::CurrentScene current = {},
				SomaInspectionWidget::Broadcast broadcast = {}, QWidget *visual = nullptr)
		: getScene_(std::move(getScene)),
		  empty_(empty),
		  getInputs_(std::move(getInputs))
	{
		setObjectName(QStringLiteral("soma-dock-content"));
		auto *layout = new QVBoxLayout(this);
		auto *title = new QLabel(heading, this);
		title->setWordWrap(true);
		auto *header = new QHBoxLayout;
		header->addWidget(title, 1);
		scene_ = new QLabel(empty_, this);
		scene_->setObjectName(QStringLiteral("soma-current-scene"));
		scene_->setTextFormat(Qt::PlainText);
		scene_->setWordWrap(true);
		scene_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
		scene_->setTextInteractionFlags(Qt::TextSelectableByMouse | Qt::TextSelectableByKeyboard);
		auto *refresh = new QPushButton(refreshText, this);
		refresh->setObjectName(QStringLiteral("soma-refresh"));
		connect(refresh, &QPushButton::clicked, this, [this] { refreshScene(); });
		header->addWidget(refresh);
		layout->addLayout(header);
		layout->addWidget(scene_);
		if (getInputs_) {
			inputs_ = new QPlainTextEdit(this);
			inputs_->setObjectName(QStringLiteral("soma-perception-inputs"));
			inputs_->setReadOnly(true);
			inputs_->setPlaceholderText(QStringLiteral("Perception endpoints"));
			auto *tabs = new QTabWidget(this);
			tabs->setObjectName("soma-workspaces");
			tabs->setUsesScrollButtons(true);
			auto addWorkspace = [tabs](const QString &name,
						   std::initializer_list<std::pair<QString, QWidget *>> views) {
				auto *page = new QWidget(tabs);
				auto *column = new QVBoxLayout(page);
				column->setContentsMargins(0, 0, 0, 0);
				auto *selector = new QComboBox(page);
				selector->setObjectName("soma-workspace-view");
				selector->setAccessibleName(name + " view");
				auto *stack = new QStackedWidget(page);
				stack->setObjectName("soma-workspace-stack");
				for (const auto &entry : views) {
					if (entry.second->objectName() == "soma-copilot") {
						stack->addWidget(entry.second);
						selector->addItem(entry.first);
						continue;
					}
					auto *scroll = new QScrollArea(stack);
					scroll->setFrameShape(QFrame::NoFrame);
					scroll->setWidgetResizable(true);
					scroll->setWidget(entry.second);
					stack->addWidget(scroll);
					selector->addItem(entry.first);
				}
				column->addWidget(selector);
				selector->setVisible(views.size() > 1);
				if (name == "Context & Tools") {
					auto *description = new QLabel(page);
					description->setWordWrap(true);
					description->setObjectName("soma-workspace-description");
					const QStringList descriptions{
						"Direct model generation and explicit context review.",
						"Persona-based chat and optional proactive suggestions.",
						"Optional Chimera vector server.",
						"Built-in local semantic memory and embedding setup.",
						"Select observations from Sight & Sound.",
						"Capture and review evidence before sharing with a model.",
						"Read-only inspection and production preflight.",
						"Discover, draft and review local MCP tool calls."};
					auto update = [=](int index) {
						description->setText(descriptions.value(index));
					};
					connect(selector, &QComboBox::currentIndexChanged, description, update);
					update(selector->currentIndex());
					column->addWidget(description);
				}
				column->addWidget(stack, 1);
				connect(selector, &QComboBox::currentIndexChanged, stack,
					&QStackedWidget::setCurrentIndex);
				tabs->addTab(page, name);
			};
			if (!runtime)
				runtime = std::make_shared<soma::Synapse>(std::move(read));
			auto *quick = new SomaQuickModelWidget(runtime, this);
			layout->addWidget(quick);
			auto *memory = new SomaMemoryWidget(runtime, tabs);
			perception_ = new SomaPerceptionWidget(discover, runtime, tabs);
			generation_ = new SomaGenerationWidget(memory, runtime, tabs);
			auto *perceptionPage = new QWidget(tabs);
			auto *perceptionTabs = new QTabWidget(perceptionPage);
			perceptionTabs->setObjectName("soma-perception-views");
			auto *perceptionRoot = new QVBoxLayout(perceptionPage);
			perceptionRoot->setContentsMargins(0, 0, 0, 0);
			perceptionRoot->addWidget(perceptionTabs);
			auto *sensoryPage = new QWidget(perceptionTabs);
			perceptionTabs->addTab(sensoryPage, "Sight & Sound");
			if (!visual)
				visual = new QLabel("Visual capture is available in the native OBS host.",
						    perceptionTabs);
			perceptionTabs->addTab(visual, "Visual");
			auto *perceptionLayout = new QVBoxLayout(sensoryPage);
			perceptionLayout->setContentsMargins(0, 0, 0, 0);
			perceptionLayout->addWidget(perception_, 1);
			perceptionLayout->addWidget(
				new QLabel(QStringLiteral("Available perception endpoints"), perceptionPage));
			perceptionLayout->addWidget(inputs_, 1);
			copilot_ = new SomaCopilotWidget(runtime, actions, switchScene, current, tabs);
			copilot_->onDiscover = std::move(discover);
			assistant_ = new SomaAssistantWidget(runtime, actions, std::move(switchScene),
							     std::move(current), tabs);
			auto externalTarget = [generation = QPointer<SomaGenerationWidget>(generation_)]()
				-> std::optional<soma::ExternalGenerationTarget> {
				return generation ? std::optional(generation->externalTarget()) : std::nullopt;
			};
			assistant_->setExternalTarget(externalTarget);
			copilot_->setExternalTarget(externalTarget);
			generation_->onUseExternalChat = [this, tabs] {
				copilot_->setExternal(true);
				tabs->setCurrentIndex(0);
			};
			graphs_ = new SomaAudioGraphWidget(runtime, actions, tabs);
			instrument_ = new SomaInstrumentWidget(runtime, actions, tabs);
			overlay_ = new SomaOverlayKitWidget(runtime, std::move(actions), tabs);
			creative_ = new SomaCreativeWidget(runtime, tabs);
			highlights_ = new SomaHighlightsWidget(tabs);
			copilot_->onHighlightSnapshot = [h = QPointer<SomaHighlightsWidget>(highlights_)] {
				return h ? h->chatSnapshot() : QJsonArray{};
			};
			copilot_->onHighlightMontage = [h = QPointer<SomaHighlightsWidget>(highlights_)](
							       const QJsonArray &snapshot, const QJsonArray &ids,
							       QWidget *parent, std::function<bool()> current,
							       std::function<void(QString)> finished) {
				return h ? h->assembleChat(snapshot, ids, parent, std::move(current),
							   std::move(finished))
					 : QString("Highlights unavailable.");
			};

			evidence_ = new SomaEvidenceWidget(runtime, tabs);
			inspection_ = new SomaInspectionWidget(runtime, std::move(broadcast), tabs);
			agents_ = new SomaAgentsWidget(runtime, getScene_, memory, tabs);
			mcp_ = new SomaMcpWidget(runtime, tabs);
			mcp_->setExternalTarget(externalTarget);
			inspection_->setExternalTarget(externalTarget);
			creative_->setExternalTarget(externalTarget);
			agents_->setExternalTarget(externalTarget);
			overlay_->setExternalTarget(externalTarget);
			graphs_->setExternalTarget(externalTarget);
			instrument_->setExternalTarget(externalTarget);
			evidence_->setExternalTarget(externalTarget);
			addWorkspace("Stagehand", {{"Soma Stagehand", copilot_}});
			tabs->setTabToolTip(0, "Soma Stagehand");
			addWorkspace("Workflows", {{"Assistant", assistant_}});
			addWorkspace("Create", {{"Overlay Kit", overlay_},
						{"Media", creative_},
						{"Highlights", highlights_},
						{"Audio graphs", graphs_},
						{"Datamosh", instrument_}});
			auto *localMemory = new SomaLocalMemoryWidget(runtime, tabs);
			addWorkspace("Context & Tools", {{"Generate", generation_},
							 {"Agents", agents_},
							 {"Memory", memory},
							 {"Local memory", localMemory},
							 {"Perception", perceptionPage},
							 {"Evidence", evidence_},
							 {"Inspect", inspection_},
							 {"MCP", mcp_}});
			auto *models = new SomaModelsWidget(runtime, tabs);
			addWorkspace("Setup", {{"Models", models}, {"Connections", generation_->connectionSettings()}});
			auto navigate = [tabs](const QString &name) {
				for (int i = 0; i < tabs->count(); ++i) {
					auto *selector = tabs->widget(i)->findChild<QComboBox *>("soma-workspace-view");
					if (!selector)
						continue;
					const int index = selector->findText(name);
					if (index >= 0) {
						selector->setCurrentIndex(index);
						tabs->setCurrentIndex(i);
						return;
					}
				}
			};
			auto *palette = new SomaWorkspacePalette(
				tabs,
				[tabs, navigate](const QString &name) {
					navigate(name);
					if (auto *composer = tabs->currentWidget()->findChild<QPlainTextEdit *>(
						    "soma-copilot-composer"))
						composer->setFocus(Qt::ShortcutFocusReason);
					else
						tabs->tabBar()->setFocus(Qt::ShortcutFocusReason);
				},
				this);
			const auto navigationKey = QKeySequence(Qt::CTRL | Qt::Key_K);
			auto *shortcut = new QShortcut(navigationKey, this);
			shortcut->setObjectName("soma-navigation-shortcut");
			shortcut->setContext(Qt::WidgetWithChildrenShortcut);
			connect(shortcut, &QShortcut::activated, palette, &SomaWorkspacePalette::openPalette);
			copilot_->onNavigate = [palette] {
				palette->openPalette();
			};
			connect(localMemory->findChild<QPushButton *>("soma-local-index-setup"), &QPushButton::clicked,
				this, [models, navigate] {
					navigate("Models");
					if (auto *role = models->findChild<QComboBox *>("soma-model-role"))
						role->setCurrentIndex(1);
				});
			connect(models->findChild<QPushButton *>("soma-setup-external"), &QPushButton::clicked, this,
				[navigate] { navigate("Connections"); });
			connect(models->findChild<QPushButton *>("soma-setup-workflows"), &QPushButton::clicked, this,
				[this, navigate] {
					navigate("Assistant");
					if (auto *toggle = assistant_->findChild<QToolButton *>("soma-workflow-toggle"))
						toggle->setChecked(true);
				});
			copilot_->onSetup = [navigate](bool external) {
				navigate(external ? "Connections" : "Models");
			};
			connect(tabs, &QTabWidget::currentChanged, this, [=](int i) {
				const bool chat = i == 0;
				quick->setVisible(!chat);
				title->setVisible(!chat);
				refresh->setVisible(!chat);
				scene_->setVisible(!chat);
			});
			tabs->setCurrentIndex(0);
			quick->hide();
			title->hide();
			refresh->hide();
			scene_->hide();
			layout->insertWidget(0, tabs, 1);
		} else {
			layout->addStretch();
		}
	}
	void refreshScene()
	{
		const QString value = getScene_();
		scene_->setText(value.isEmpty() ? empty_ : value);
		if (inputs_)
			inputs_->setPlainText(getInputs_());
		refreshPublicTargets();
	}

	void refreshPublicTargets()
	{
		if (copilot_ && copilot_->isVisible())
			copilot_->refreshVoiceActions();
		if (evidence_ && evidence_->isVisible())
			evidence_->refreshCatalog();
		if (inspection_ && inspection_->isVisible())
			inspection_->refreshCatalog();
		if (creative_ && creative_->isVisible())
			creative_->refreshCatalog();
		if (instrument_ && instrument_->isVisible())
			instrument_->refreshCatalog();
		if (graphs_ && graphs_->isVisible())
			graphs_->refreshCatalog();
		if (overlay_ && overlay_->isVisible())
			overlay_->refreshDestinationCatalog();
	}

	void setReplayBackend(std::function<bool()> active, std::function<void()> save)
	{
		if (highlights_)
			highlights_->setBackend(std::move(active), std::move(save));
	}
	void replaySaved(const QString &path)
	{
		if (highlights_)
			highlights_->saved(path);
	}
	void replayStateChanged()
	{
		if (highlights_)
			highlights_->refresh();
	}
	void setCueDeckHost(QObject *host)
	{
		if (assistant_)
			assistant_->setCueDeckHost(host);
	}
	void setLogDirectory(const QString &directory)
	{
		if (copilot_)
			copilot_->setLogDirectory(directory);
		if (inspection_)
			inspection_->setLogDirectory(directory);
	}
	void setRecordingHealth(SomaInspectionWidget::Broadcast read)
	{
		if (inspection_)
			inspection_->setRecordingHealth(std::move(read));
	}
	void setRecordingProbeBackend(std::function<QString()> last, std::function<bool()> active)
	{
		if (inspection_)
			inspection_->setRecordingProbeBackend(std::move(last), std::move(active));
	}
	void setLedgerBackend(std::function<QJsonObject(const QJsonObject &)> backend)
	{
		if (inspection_)
			inspection_->setLedgerBackend(std::move(backend));
	}
	void recordingStarted()
	{
		if (inspection_)
			inspection_->recordingStarted();
	}
	void invalidateActions()
	{
		if (copilot_)
			copilot_->reset();
		if (mcp_)
			mcp_->reset();
		if (evidence_)
			evidence_->reset();
		if (inspection_)
			inspection_->reset();
		if (assistant_) {
			assistant_->disarmAutomation();
			assistant_->reset();
			assistant_->clearManualWorkflow();
		}
		if (creative_)
			creative_->reset();
		if (overlay_)
			overlay_->reset();
		if (graphs_)
			graphs_->reset();
		if (instrument_)
			instrument_->reset();
		if (agents_)
			agents_->reset();
	}
	void disarmAutomation()
	{
		if (assistant_)
			assistant_->disarmAutomation();
	}
	void notifySceneChanged()
	{
		if (assistant_)
			assistant_->sceneChanged();
		if (agents_)
			agents_->sceneChanged(getScene_());
	}
	void collectionChanged()
	{
		invalidateActions();
		if (perception_)
			perception_->collectionChanged();
		if (generation_)
			generation_->reset();
		refreshPublicTargets();
	}
	void stopPerception()
	{
		if (evidence_)
			evidence_->reset();
		if (perception_)
			perception_->reset();
		if (generation_)
			generation_->reset();
	}

private:
	std::function<QString()> getScene_;
	QString empty_;
	QLabel *scene_ = nullptr;
	std::function<QString()> getInputs_;
	QPlainTextEdit *inputs_ = nullptr;
	SomaPerceptionWidget *perception_ = nullptr;
	SomaGenerationWidget *generation_ = nullptr;
	SomaAssistantWidget *assistant_ = nullptr;
	SomaCopilotWidget *copilot_ = nullptr;
	SomaCreativeWidget *creative_ = nullptr;
	SomaHighlightsWidget *highlights_ = nullptr;
	SomaOverlayKitWidget *overlay_ = nullptr;
	SomaAudioGraphWidget *graphs_ = nullptr;
	SomaInstrumentWidget *instrument_ = nullptr;
	SomaAgentsWidget *agents_ = nullptr;
	SomaEvidenceWidget *evidence_ = nullptr;
	SomaInspectionWidget *inspection_ = nullptr;
	SomaMcpWidget *mcp_ = nullptr;
};
