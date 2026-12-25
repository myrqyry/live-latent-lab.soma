#pragma once
#include "memory-widget.hpp"
#include "output-panel.hpp"
#include "review-panel.hpp"
#include <QSplitter>
#include "perception-widget.hpp"
#include "../soma/llama-client.hpp"
#include "../soma/prompt-context.hpp"
#include <QCheckBox>
#include <QLabel>
#include <QElapsedTimer>
#include <QPointer>
#include <QTimer>
#include <QHideEvent>
#include <QComboBox>
#include <QSignalBlocker>

class SomaGenerationWidget final : public QWidget {
public:
	SomaGenerationWidget(SomaMemoryWidget *memory, std::shared_ptr<soma::Synapse> runtime,
			     QWidget *parent = nullptr)
		: QWidget(parent),
		  memory_(memory),
		  runtime_(std::move(runtime))
	{
		auto *layout = new QVBoxLayout(this);
		connections_ = new QWidget(parent ? parent : this);
		auto *settings = new QVBoxLayout(connections_);
		auto *note = new QLabel(
			"Local server and explicit plugin sharing. Choose the managed or external model in Stagehand.",
			connections_);
		note->setWordWrap(true);
		settings->addWidget(note);
		port_ = new QSpinBox(this);
		port_->setObjectName("soma-generation-port");
		port_->setRange(1, 65535);
		port_->setValue(8080);
		port_->setPrefix(QStringLiteral("Local port: "));
		auto *preset = new QComboBox(connections_);
		preset->setObjectName("soma-server-preset");
		preset->setAccessibleName("Local server type");
		preset->addItem("Custom loopback", 0);
		preset->addItem("llama-server (8080)", 8080);
		preset->addItem("Ollama (11434)", 11434);
		preset->setCurrentIndex(1);
		settings->addWidget(preset);
		settings->addWidget(port_);
		model_ = new QLineEdit(this);
		model_->setObjectName("soma-generation-model");
		model_->setPlaceholderText(QStringLiteral("Local server model ID"));
		settings->addWidget(model_);
		key_ = new QLineEdit(this);
		key_->setObjectName("soma-generation-key");
		key_->setEchoMode(QLineEdit::Password);
		key_->setPlaceholderText(QStringLiteral("Local server API key (optional)"));
		settings->addWidget(key_);
		managed_ = new QCheckBox(QStringLiteral("Use managed model (Setup → Models)"), this);
		managed_->setObjectName("soma-use-managed");
		managed_->setChecked(runtime_->managedPeer());
		layout->addWidget(managed_);
		auto *probe = new QPushButton("Discover local models", connections_);
		probe->setObjectName("soma-server-discover");
		probe->setToolTip(
			"Explicit GET /v1/models on 127.0.0.1 at the selected port, using the optional API key. No generation.");
		settings->addWidget(probe);
		auto *list = new QComboBox(connections_);
		list->setObjectName("soma-server-models");
		list->setAccessibleName("Discovered local model IDs");
		list->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
		list->setMinimumContentsLength(12);
		settings->addWidget(list);
		auto *use = new QPushButton("Use selected model", connections_);
		use->setObjectName("soma-server-use-model");
		settings->addWidget(use);
		auto *discoveryStatus = new QLabel(connections_);
		discoveryStatus->setObjectName("soma-server-status");
		discoveryStatus->setTextFormat(Qt::PlainText);
		discoveryStatus->setWordWrap(true);
		discoveryStatus->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
		settings->addWidget(discoveryStatus);
		auto *test = new QPushButton("Test model", connections_);
		test->setObjectName("soma-server-test-model");
		test->setToolTip(
			"Send one short test prompt to the selected local model. No OBS or chat data is sent.");
		settings->addWidget(test);
		auto *testStatus = new QLabel(connections_);
		modelTestStatus_ = testStatus;
		testStatus->setObjectName("soma-server-test-status");
		testStatus->setTextFormat(Qt::PlainText);
		testStatus->setWordWrap(true);
		testStatus->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
		settings->addWidget(testStatus);
		auto *testHint = new QLabel(connections_);
		testHint->setObjectName("soma-server-test-hint");
		testHint->setTextFormat(Qt::PlainText);
		testHint->setWordWrap(true);
		testHint->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
		testHint->setText(
			"Test model sends one short prompt to the selected model. No OBS or chat data is sent. "
			"The button enables when the selected model ID is valid.");
		settings->addWidget(testHint);
		auto *external = new QPushButton("Use external model in Stagehand", connections_);
		external->setObjectName("soma-server-external");
		settings->addWidget(external);
		connect(external, &QPushButton::clicked, this, [this] {
			managed_->setChecked(false);
			if (externalConfigured() && onUseExternalChat)
				onUseExternalChat();
		});
		auto syncCatalog = [=] {
			const bool enabled = runtime_->active() && !managed_->isChecked();
			probe->setEnabled(enabled && !catalog_.busy());
			list->setEnabled(enabled && !catalog_.busy() && list->count() > 0);
			use->setEnabled(list->isEnabled() && list->currentIndex() >= 0);
			preset->setEnabled(enabled);
			if (modelTestRevision_ && *modelTestRevision_ != runtime_->chatRevision()) {
				modelTestRevision_.reset();
				testStatus->setText("Model test cancelled.");
			}
			test->setEnabled(enabled &&
					 (modelTestRevision_ || (externalConfigured() && runtime_->canInteract())));
			test->setText(modelTestRevision_ ? "Cancel model test" : "Test model");
			external->setEnabled(runtime_->active() && (managed_->isChecked() || externalConfigured()));
			external->setText(externalConfigured()    ? "Use external model in Stagehand"
					  : managed_->isChecked() ? "Configure external server"
								  : "Use external model in Stagehand");
		};
		auto invalidateModelTest = [=] {
			cancelModelTest();
			testStatus->clear();
			syncCatalog();
		};
		auto invalidateCatalog = [=] {
			invalidateModelTest();
			catalog_.cancel();
			list->clear();
			discoveryStatus->clear();
			syncCatalog();
		};
		connect(port_, &QSpinBox::valueChanged, this, [=](int port) {
			const QSignalBlocker blocker(preset);
			preset->setCurrentIndex(port == 8080 ? 1 : port == 11434 ? 2 : 0);
			invalidateCatalog();
		});
		connect(key_, &QLineEdit::textChanged, this, invalidateCatalog);
		connect(model_, &QLineEdit::textChanged, this, invalidateModelTest);
		connect(managed_, &QCheckBox::toggled, this, invalidateCatalog);
		connect(preset, &QComboBox::currentIndexChanged, this, [=](int index) {
			const auto chosen = preset->itemData(index).toInt();
			if (chosen && chosen != port_->value()) {
				key_->clear(); // Do not transfer credentials to a different preset server.
				model_->clear();
				port_->setValue(chosen);
			}
		});
		connect(list, &QComboBox::currentIndexChanged, this, [=] { syncCatalog(); });
		connect(use, &QPushButton::clicked, this, [=] {
			if (use->isEnabled())
				model_->setText(list->currentData().toString());
		});
		connect(probe, &QPushButton::clicked, this, [=] {
			if (!probe->isEnabled())
				return;
			catalog_.cancel();
			list->clear();
			discoveryStatus->setText("Querying local model list…");
			if (!catalog_.getModels(
				    static_cast<quint16>(port_->value()), key_->text(),
				    [=](QJsonObject body, QString error) {
					    if (!error.isEmpty()) {
						    discoveryStatus->setText(error);
					    } else {
						    const auto ids = soma::model_ids(body);
						    for (const auto &id : ids)
							    list->addItem(id, id);
						    discoveryStatus->setText(
							    ids.isEmpty()
								    ? QString("No usable model IDs returned. Check loaded models or enter an ID manually.")
								    : QString("%1 model IDs available. Select one, then click Use selected model.")
									      .arg(ids.size()));
					    }
					    syncCatalog();
				    }))
				discoveryStatus->setText("Cannot query models. Check the local port and API key.");
			syncCatalog();
		});
		connect(test, &QPushButton::clicked, this, [=] {
			if (!test->isEnabled())
				return;
			if (modelTestRevision_) {
				cancelModelTest();
				testStatus->setText("Model test cancelled.");
				syncCatalog();
				return;
			}
			const auto target = externalTarget();
			const QPointer<SomaGenerationWidget> owner(this);
			const QPointer<QLabel> status(testStatus);
			if (runtime_->chat(
				    target.port, target.model, "Reply with OK.",
				    [owner, status, syncCatalog](QString, const QString &error) {
					    if (!owner || !status)
						    return;
					    owner->modelTestRevision_.reset();
					    status->setText(error.isEmpty()
								    ? "Test passed: model returned a text reply."
								    : "Test failed: " + error);
					    syncCatalog();
				    },
				    target.key, 48)) {
				modelTestRevision_ = runtime_->chatRevision();
				testStatus->setText("Testing the selected local model…");
			} else {
				testStatus->setText(
					"Could not start the test. Check the model ID or wait for active generation.");
			}
			syncCatalog();
		});
		syncCatalog();

		auto *share = new QCheckBox(QStringLiteral("Allow other OBS plugins to generate text"), this);
		share->setObjectName("soma-share-inference");
		share->setChecked(runtime_->peer().enabled());
		auto *apply = new QPushButton(QStringLiteral("Apply shared model settings"), this);
		apply->setObjectName("soma-apply-sharing");
		settings->addWidget(share);
		settings->addWidget(apply);
		connect(share, &QCheckBox::toggled, this, [this](bool enabled) {
			if (!enabled)
				runtime_->revokePeer();
		});
		auto *sharingStatus = new QLabel(connections_);
		sharingStatus->setWordWrap(true);
		sharingStatus->setTextFormat(Qt::PlainText);
		sharingStatus->setObjectName("soma-sharing-status");
		settings->addWidget(sharingStatus);
		settings->addStretch();
		connect(apply, &QPushButton::clicked, this, [this, share, sharingStatus] {
			if (!share->isChecked()) {
				runtime_->revokePeer();
				sharingStatus->setText(QStringLiteral("Shared inference disabled."));
				return;
			}
			if ((managed_->isChecked() ? runtime_->configureManagedPeer()
						   : runtime_->configurePeer(static_cast<quint16>(port_->value()),
									     model_->text(), key_->text())))
				sharingStatus->setText(QStringLiteral("Shared inference enabled for this session."));
			else {
				share->setChecked(false);
				sharingStatus->setText(QStringLiteral(
					"Shared inference requires a ready managed model or a model ID and local API key."));
			}
		});
		question_ = new QLineEdit(this);
		question_->setObjectName("soma-question");
		question_->setPlaceholderText(QStringLiteral("Ask local model"));
		layout->addWidget(question_);
		streaming_ = new QCheckBox(QStringLiteral("Stream response"), this);
		streaming_->setObjectName("soma-stream-response");
		streaming_->setToolTip(
			"Stream text deltas when the server supports it. Truncated or malformed streams are "
			"errors; there is no automatic fallback to non-streaming.");
		layout->addWidget(streaming_);
		maxTokens_ = new QSpinBox(this);
		maxTokens_->setObjectName("soma-generation-max-tokens");
		maxTokens_->setRange(1, 2048);
		maxTokens_->setValue(256);
		maxTokens_->setPrefix(QStringLiteral("Output tokens: "));
		maxTokens_->setToolTip("Output cap in tokens. Reasoning may consume it; the default is 256. External "
				       "proposals use larger caps for reasoning and reviewed actions.");
		layout->addWidget(maxTokens_);
		usePerception_ = new QCheckBox(QStringLiteral("Include recent perception"), this);
		usePerception_->setObjectName("soma-use-perception");
		useMemory_ = new QCheckBox(QStringLiteral("Retrieve from Memory collection"), this);
		useMemory_->setObjectName("soma-use-memory");
		layout->addWidget(usePerception_);
		layout->addWidget(useMemory_);
		useLocal_ = new QCheckBox("Retrieve shared Local memory (managed model)", this);
		useLocal_->setObjectName("soma-use-local-memory");
		layout->addWidget(useLocal_);
		prepare_ = new QPushButton(QStringLiteral("Prepare context"), this);
		prepare_->setObjectName("soma-prepare-context");
		layout->addWidget(prepare_);
		reviewCountdown_ = new QLabel(this);
		reviewCountdown_->setObjectName("soma-generation-review-countdown");
		reviewCountdown_->setWordWrap(true);
		layout->addWidget(reviewCountdown_);
		preview_ = new QPlainTextEdit(this);
		preview_->setObjectName("soma-prompt-preview");
		preview_->setReadOnly(true);
		preview_->setPlaceholderText(QStringLiteral("Exact model prompt (review before Generate)"));

		output_ = new QPlainTextEdit(this);
		output_->setObjectName("soma-generation-result");
		output_->setReadOnly(true);
		output_->setPlaceholderText(QStringLiteral("Local inference result"));

		send_ = new QPushButton(QStringLiteral("Generate"), this);
		send_->setObjectName("soma-generate");
		media_ = new QPushButton("Generate with local media…", this);
		media_->setObjectName("soma-generate-media");
		layout->addWidget(media_);
		connect(media_, &QPushButton::clicked, this, [this] { generateMedia(); });
		transcribe_ = new QPushButton("Transcribe local WAV…", this);
		transcribe_->setObjectName("soma-transcribe-media");
		transcribe_->setToolTip(
			"Transcription-specific local inference; detects the spoken language. No separate speech service.");
		layout->addWidget(transcribe_);
		connect(transcribe_, &QPushButton::clicked, this, [this] { generateMedia(true); });
		stop_ = new QPushButton(QStringLiteral("Cancel"), this);
		layout->addWidget(send_);
		layout->addWidget(stop_);
		auto *split = new QSplitter(Qt::Vertical, this);
		split->setObjectName("soma-generation-output-split");
		split->setChildrenCollapsible(false);
		contextSummary_ = new QPlainTextEdit(this);
		contextSummary_->setObjectName("soma-generation-context-summary");
		contextSummary_->setReadOnly(true);
		contextSummary_->setPlaceholderText("Prepare selected context to review the included evidence.");
		split->addWidget(soma_review_panel(preview_, contextSummary_, "soma-generation", "Prepared context",
						   "soma-generation-copy-prompt"));
		split->addWidget(soma_output_panel(output_, "Response", "soma-generation-copy"));
		split->setStretchFactor(0, 1);
		split->setStretchFactor(1, 2);
		layout->addWidget(split, 1);
		expiry_.setSingleShot(true);
		expiry_.setTimerType(Qt::PreciseTimer);
		connect(&expiry_, &QTimer::timeout, this, [this] {
			invalidate();
			output_->setPlainText("Prepared context expired; click Prepare again.");
		});
		for (auto *field : {model_, key_})
			connect(field, &QLineEdit::textChanged, this, [this, share] {
				++externalRevision_;
				share->setChecked(false);
				runtime_->revokePeer();
			});
		connect(port_, &QSpinBox::valueChanged, this, [this, share] {
			++externalRevision_;
			share->setChecked(false);
			runtime_->revokePeer();
		});
		for (auto *field : {model_, key_, question_})
			connect(field, &QLineEdit::textChanged, this, [this] { invalidate(); });
		connect(port_, &QSpinBox::valueChanged, this, [this] { invalidate(); });
		connect(managed_, &QCheckBox::toggled, this, [this, share] {
			share->setChecked(false);
			runtime_->revokePeer();
			invalidate();
		});
		auto *stateTimer = new QTimer(this);
		connect(stateTimer, &QTimer::timeout, this, [this, share, syncCatalog] {
			syncCatalog();
			if (share->isChecked() && !runtime_->peer().enabled() && managed_->isChecked() &&
			    !runtime_->managed().ready())
				share->setChecked(false);
			const auto revision = runtime_->managed().revision();
			if (revision != managedRevision_) {
				managedRevision_ = revision;
				if (managed_->isChecked())
					invalidate();
			}
			if (localReview_ && !runtime_->localRecallBinding(*localReview_))
				invalidate();
			if (localFetching_ && (localBinding_ != runtime_->localIndex().bindingRevision() ||
					       (!runtime_->localIndex().busy() &&
						(!runtime_->localIndex().usable() || !runtime_->embeddingBusy()))))
				invalidate();
			updateControls();
		});
		stateTimer->start(250);
		connect(streaming_, &QCheckBox::toggled, this, [this] { invalidate(); });
		connect(maxTokens_, &QSpinBox::valueChanged, this, [this] { invalidate(); });
		connect(useMemory_, &QCheckBox::toggled, this, [this](bool on) {
			if (on)
				useLocal_->setChecked(false);
			invalidate();
		});
		connect(useLocal_, &QCheckBox::toggled, this, [this](bool on) {
			if (on)
				useMemory_->setChecked(false);
			invalidate();
		});
		connect(usePerception_, &QCheckBox::toggled, this, [this] { invalidate(); });
		// Sibling widgets have independent QObject lifetimes.
		QPointer<SomaGenerationWidget> guard(this);
		memory_->onTargetChanged = [guard] {
			if (guard && guard->useMemory_->isChecked())
				guard->invalidate();
		};
		runtime_->onInvalidated = [guard] {
			if (guard && guard->usePerception_->isChecked())
				guard->invalidate();
		};
		connect(prepare_, &QPushButton::clicked, this, [this] { prepare(); });
		connect(send_, &QPushButton::clicked, this, [this] { generate(); });
		connect(question_, &QLineEdit::returnPressed, this, [this] {
			if (question_->text().trimmed().isEmpty())
				return;
			if (contextual()) {
				if (prepared_.isEmpty() && prepare_->isEnabled())
					prepare_->click();
			} else if (send_->isEnabled()) {
				send_->click();
			}
		});
		connect(stop_, &QPushButton::clicked, this, [this] {
			if (ownChat_ && ownChatRevision_ == runtime_->chatRevision())
				runtime_->cancelChat();
			ownChat_ = false;
			invalidate();
			output_->setPlainText(QStringLiteral("Cancelled locally"));
		});
		updateControls();
	}
	std::function<void()> onUseExternalChat;
	bool externalConfigured() const
	{
		const auto t = externalTarget();
		return soma::LlamaClient::validRequest(
			t.port, t.model, QJsonArray{QJsonObject{{"role", "user"}, {"content", "probe"}}}, t.key, 1);
	}
	QWidget *connectionSettings() const { return connections_; }
	soma::ExternalGenerationTarget externalTarget() const
	{
		return {static_cast<quint16>(port_->value()), model_->text(), key_->text(), externalRevision_};
	}

	~SomaGenerationWidget() override
	{
		cancelModelTest();
		if (ownChat_ && ownChatRevision_ == runtime_->chatRevision())
			runtime_->cancelChat();
		ownChat_ = false;
		++localEpoch_;
		runtime_->cancelRetrieval();
	}
	void reset()
	{
		cancelModelTest();
		if (modelTestStatus_)
			modelTestStatus_->clear();
		if (ownChat_ && ownChatRevision_ == runtime_->chatRevision())
			runtime_->cancelChat();
		ownChat_ = false;
		invalidate();
		output_->clear();
	}

protected:
	void hideEvent(QHideEvent *e) override
	{
		if (useLocal_->isChecked())
			invalidate();
		QWidget::hideEvent(e);
	}

private:
	bool contextual() const
	{
		return useMemory_->isChecked() || usePerception_->isChecked() || useLocal_->isChecked();
	}
	void updateControls()
	{
		if (ownChat_ && (!runtime_->chatBusy() || ownChatRevision_ != runtime_->chatRevision()))
			ownChat_ = false;
		const bool busy = !runtime_->canInteract() || runtime_->retrievalBusy() || localFetching_;
		const bool localReady =
			!useLocal_->isChecked() ||
			(managed_->isChecked() && runtime_->managed().ready() && runtime_->localIndex().usable());
		prepare_->setEnabled(contextual() && !busy && localReady &&
				     (!useLocal_->isChecked() || !runtime_->embeddingBusy()));
		const bool managedReady = !managed_->isChecked() || runtime_->managed().ready();
		for (auto *field : {model_, key_})
			field->setEnabled(!managed_->isChecked());
		port_->setEnabled(!managed_->isChecked());
		send_->setEnabled(!busy && managedReady && localReady && !runtime_->peer().busy() &&
				  (!contextual() || !prepared_.isEmpty()));
		prepare_->setToolTip(!contextual() ? "Select a context source first."
				     : busy        ? "Wait for the current local request."
				     : !localReady ? "Start a managed model and bind Local memory."
				     : useLocal_->isChecked() && runtime_->embeddingBusy()
					     ? "Wait for embedding."
					     : "Prepare exact context for review.");
		send_->setToolTip(busy || runtime_->peer().busy()       ? "Wait for the current local request."
				  : !managedReady                       ? "Start the managed generation model."
				  : !localReady                         ? "Bind a compatible Local memory index."
				  : contextual() && prepared_.isEmpty() ? "Prepare context before Generate."
				  : contextual() ? "Review the exact prompt, then click Generate."
						 : "Generate locally (Enter).");
		const auto remaining = preparedAge_.isValid() ? qMax<qint64>(0, 15000 - preparedAge_.elapsed()) : 0;
		reviewCountdown_->setText(remaining > 0 ? QString("Review expires in %1 s. Click Generate to submit.")
								  .arg((remaining + 999) / 1000)
							: QString{});
		reviewCountdown_->setVisible(remaining > 0);
		const auto target = runtime_->managed().target();
		media_->setEnabled(!busy && managed_->isChecked() && target && target->projectorConfigured &&
				   (!target->media.known || target->media.image || target->media.audio) &&
				   !contextual() && !streaming_->isChecked() && !question_->text().trimmed().isEmpty());
		transcribe_->setEnabled(!busy && managed_->isChecked() && target && target->projectorConfigured &&
					target->media.known && target->media.audio && !contextual() &&
					!streaming_->isChecked());
		stop_->setEnabled(ownChat_ || runtime_->retrievalBusy() || localFetching_);
	}
	void invalidate()
	{
		++localEpoch_;
		localFetching_ = false;
		localReview_.reset();
		runtime_->cancelRetrieval();
		expiry_.stop();
		preparedAge_.invalidate();
		prepared_.clear();
		preview_->clear();
		updateControls();
	}
	void finishPreparation(const QJsonArray &memories)
	{
		const auto observations = usePerception_->isChecked() ? runtime_->evidence() : QJsonArray{};
		if ((usePerception_->isChecked() && observations.isEmpty()) ||
		    ((useMemory_->isChecked() || useLocal_->isChecked()) && memories.isEmpty())) {
			output_->setPlainText(QStringLiteral(
				"Selected context is empty. Uncheck it or prepare again when available."));
			updateControls();
			return;
		}
		prepared_ = soma::compose_prompt(question_->text(), observations, memories);
		if (useLocal_->isChecked() && !prepared_.isEmpty()) {
			const auto payload =
				QJsonDocument::fromJson(prepared_.mid(prepared_.indexOf('\n') + 1).toUtf8()).object();
			if (payload.value("memories").toArray().isEmpty())
				prepared_.clear();
		}
		if (prepared_.isEmpty()) {
			output_->setPlainText(QStringLiteral("Question or context exceeds the prompt budget."));
		} else {
			preview_->setPlainText(prepared_);
			contextSummary_->setPlainText(soma::context_review(soma::review_payload(prepared_)));
			preparedAge_.start();
			managedRevision_ = runtime_->managed().revision();
			expiry_.start(15000);
			output_->setPlainText(QStringLiteral("Review the prompt, then Generate within 15 seconds."));
		}
		updateControls();
	}
	void prepare()
	{
		invalidate();
		if (!contextual() || question_->text().trimmed().isEmpty() || question_->text().toUtf8().size() > 8192)
			return;
		if (useLocal_->isChecked()) {
			if (!managed_->isChecked() || !runtime_->managed().ready() ||
			    !runtime_->localIndex().usable()) {
				output_->setPlainText("Start a managed generator and bind Local memory first.");
				return;
			}
			const auto epoch = localEpoch_;
			localBinding_ = runtime_->localIndex().bindingRevision();
			managedRevision_ = runtime_->managed().revision();
			QPointer<SomaGenerationWidget> guard(this);
			localFetching_ =
				runtime_->searchLocal(question_->text(), [guard, epoch](QJsonObject r, QString e) {
					if (!guard || guard->localEpoch_ != epoch)
						return;
					guard->localFetching_ = false;
					if (!e.isEmpty()) {
						guard->output_->setPlainText(e);
						guard->updateControls();
						return;
					}
					if (guard->managedRevision_ != guard->runtime_->managed().revision() ||
					    !guard->useLocal_->isChecked() || !guard->managed_->isChecked()) {
						guard->invalidate();
						return;
					}
					guard->localReview_ = guard->runtime_->prepareLocalRecall(r);
					if (!guard->localReview_) {
						guard->output_->setPlainText(
							"No valid shared Local memory recall; nothing prepared.");
						guard->updateControls();
						return;
					}
					guard->finishPreparation(guard->localReview_->evidence());
				});
			output_->setPlainText(localFetching_ ? "Retrieving shared local memory; no generation started."
							     : "Local memory unavailable or embedding lane busy.");
			updateControls();
			return;
		}
		if (!useMemory_->isChecked()) {
			finishPreparation({});
			return;
		}
		const auto target = memory_->target();
		if (!runtime_->retrieve(target.port, target.key, target.collection, question_->text(),
					[this, collection = target.collection](QJsonObject result, QString error) {
						if (!error.isEmpty()) {
							output_->setPlainText(error);
							updateControls();
							return;
						}
						QJsonArray memories;
						for (const auto value : result.value("data").toArray()) {
							const auto row = value.toObject();
							memories.append(
								QJsonObject{{"collection", collection},
									    {"source_uri", row.value("source_uri")},
									    {"document_id", row.value("document_id")},
									    {"chunk_index", row.value("chunk_index")},
									    {"text", row.value("text")}});
						}
						finishPreparation(memories);
					})) {
			output_->setPlainText(QStringLiteral(
				"Configure Context & Tools → Memory with the local port, key and collection."));
		} else {
			output_->setPlainText(QStringLiteral("Retrieving locally; no generation has started."));
		}
		updateControls();
	}
	void generateMedia(bool transcription = false)
	{
		auto *action = transcription ? transcribe_ : media_;
		if (!action->isEnabled())
			return;
		const auto rev = runtime_->managed().revision();
		const auto prompt = transcription ? QStringLiteral("Perform ASR.") : question_->text();
		const auto tokens = maxTokens_->value();
		const auto target = runtime_->managed().target();
		if (!target)
			return;
		QString filter = "Media (*.png *.jpg *.jpeg *.wav)";
		if (target->media.known) {
			if (!target->media.image)
				filter = "Audio (*.wav)";
			else if (!target->media.audio)
				filter = "Images (*.png *.jpg *.jpeg)";
		}
		const auto paths = transcription
					   ? QStringList{QFileDialog::getOpenFileName(this, "Transcribe local audio",
										      {}, "Audio (*.wav)")}
					   : QFileDialog::getOpenFileNames(
						     this, "Select up to four local images/audio files", {}, filter);
		if (paths.isEmpty() || paths.first().isEmpty())
			return;
		if (rev != runtime_->managed().revision() || (!transcription && prompt != question_->text()) ||
		    tokens != maxTokens_->value() || !action->isEnabled()) {
			output_->setPlainText("Model or prompt changed; select media again.");
			return;
		}
		if (paths.size() > 4) {
			output_->setPlainText("Select up to four media files.");
			return;
		}
		QList<soma::LocalMedia> inputs;
		qsizetype remaining = 180000;
		for (const auto &path : paths) {
			QFile f(path);
			if (!f.open(QIODevice::ReadOnly) || f.size() > remaining) {
				output_->setPlainText(
					"Selected media must be readable and total at most 180000 bytes.");
				return;
			}
			auto bytes = f.read(remaining + 1);
			auto mime = soma::local_media_mime(bytes);
			if (bytes.size() > remaining || mime.isEmpty()) {
				output_->setPlainText("Unsupported or oversized media; nothing submitted.");
				return;
			}
			remaining -= bytes.size();
			inputs.append({mime, bytes});
		}

		if (runtime_->chatManagedMediaBatch(
			    prompt, inputs,
			    [this](QString text, QString error) {
				    ownChat_ = false;
				    output_->setPlainText(error.isEmpty() ? text : error);
				    updateControls();
			    },
			    tokens, transcription ? std::optional<QString>{QString{}} : std::nullopt)) {
			ownChat_ = true;
			ownChatRevision_ = runtime_->chatRevision();
			invalidate();
			output_->setPlainText(transcription ? "Transcribing locally…"
							    : "Generating locally with the selected media…");
		} else
			output_->setPlainText("Media request unavailable or invalid; no text-only retry.");
		updateControls();
	}
	void generate()
	{
		if (useLocal_->isChecked() &&
		    (!managed_->isChecked() || !localReview_ || !runtime_->localRecallCurrent(*localReview_))) {
			invalidate();
			output_->setPlainText("Shared recall changed or expired; prepare again.");
			return;
		}
		if (contextual() && managed_->isChecked() && managedRevision_ != runtime_->managed().revision()) {
			invalidate();
			return;
		}
		if (contextual() && (prepared_.isEmpty() || !preparedAge_.isValid() || preparedAge_.elapsed() >= 15000))
			return;
		const auto prompt = contextual() ? prepared_ : question_->text();
		const auto complete = [this](QString text, QString error) {
			ownChat_ = false;
			output_->setPlainText(error.isEmpty() ? text : error);
			updateControls();
		};
		const auto progress = [this](QString text) {
			output_->setPlainText(text);
		};
		const int tokens = maxTokens_->value();
		const auto port = static_cast<quint16>(port_->value());
		const bool accepted =
			streaming_->isChecked()
				? (managed_->isChecked()
					   ? runtime_->chatManagedStream(prompt, progress, complete, tokens)
					   : runtime_->chatStream(port, model_->text(), prompt, progress, complete,
								  key_->text(), tokens))
				: (managed_->isChecked() ? runtime_->chatManaged(prompt, complete, tokens)
							 : runtime_->chat(port, model_->text(), prompt, complete,
									  key_->text(), tokens));
		if (accepted) {
			ownChat_ = true;
			ownChatRevision_ = runtime_->chatRevision();
			invalidate();
			output_->setPlainText(QStringLiteral("Generating locally…"));
		} else {
			output_->setPlainText(QStringLiteral(
				"Select a ready model and enter a prompt; another request may be active."));
		}
		updateControls();
	}
	void cancelModelTest()
	{
		if (modelTestRevision_ && *modelTestRevision_ == runtime_->chatRevision())
			runtime_->cancelChat();
		modelTestRevision_.reset();
	}
	std::optional<uint64_t> modelTestRevision_;
	QPointer<QLabel> modelTestStatus_;
	SomaMemoryWidget *memory_;
	std::shared_ptr<soma::Synapse> runtime_;
	QWidget *connections_;
	soma::LocalJsonClient catalog_;
	QSpinBox *port_, *maxTokens_;
	QLineEdit *model_, *key_, *question_;
	QCheckBox *useMemory_, *usePerception_, *managed_, *streaming_, *useLocal_;
	std::optional<soma::LocalRecall> localReview_;
	uint64_t localEpoch_ = 0, localBinding_ = 0;
	bool localFetching_ = false;
	QPushButton *prepare_, *send_, *stop_, *media_, *transcribe_;
	QPlainTextEdit *preview_, *output_, *contextSummary_;
	QLabel *reviewCountdown_;
	QString prepared_;
	bool ownChat_ = false;
	uint64_t ownChatRevision_ = 0;
	uint64_t managedRevision_ = 0, externalRevision_ = 0;
	QTimer expiry_;
	QElapsedTimer preparedAge_;
};
