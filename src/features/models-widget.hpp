#pragma once
#include "../soma/synapse.hpp"
#include <QCheckBox>
#include <QComboBox>
#include <QToolButton>
#include <QStandardPaths>
#include <QSignalBlocker>
#include <QMessageBox>
#include <QInputDialog>
#include <QFileDialog>
#include <QFormLayout>
#include <QLabel>
#include <QLocale>
#include <QLineEdit>
#include <QPushButton>
#include <QPointer>
#include <QSpinBox>
#include <QVBoxLayout>
#include <QWidget>
#include <memory>
#include <array>

class SomaModelsWidget final : public QWidget {
public:
	explicit SomaModelsWidget(std::shared_ptr<soma::Synapse> runtime, QWidget *parent = nullptr)
		: QWidget(parent),
		  runtime_(std::move(runtime))
	{
		auto *layout = new QVBoxLayout(this);
		auto *profileToggle = new QToolButton(this);
		profileToggle->setObjectName("soma-profiles-toggle");
		profileToggle->setText("Saved profiles");
		profileToggle->setCheckable(true);
		profileToggle->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
		auto *profilePanel = new QWidget(this);
		auto *profileLayout = new QVBoxLayout(profilePanel);
		profileLayout->setContentsMargins(0, 0, 0, 0);
		auto *profiles = new QComboBox(profilePanel);
		profiles->setObjectName("soma-profile-list");
		profileLayout->addWidget(profiles);
		auto *profileName = new QLineEdit(this);
		profileName->setObjectName("soma-profile-name");
		profileName->setPlaceholderText("Profile name");
		profileLayout->addWidget(profileName);
		auto *profileActions = new QHBoxLayout;
		auto *load = new QPushButton("Load", this);
		auto *save = new QPushButton("Save", this);
		auto *remove = new QPushButton("Delete", this);
		auto *reload = new QPushButton("Reload list", this);
		load->setObjectName("soma-profile-load");
		save->setObjectName("soma-profile-save");
		for (auto *button : {load, save, remove, reload})
			profileActions->addWidget(button);
		profileLayout->addLayout(profileActions);
		auto *lastProfile = new QPushButton("Load last-used profile for this role", this);
		lastProfile->setObjectName("soma-profile-last");
		profileLayout->addWidget(lastProfile);
		auto *profileStatus = new QLabel(this);
		profileStatus->setTextFormat(Qt::PlainText);
		profileStatus->setWordWrap(true);

		auto *intro = new QLabel(
			"For your first reply: choose a llama-server executable and a GGUF weights file. Leave the role on Generation, click Start local model, then open Chat when the model is ready.",
			this);
		intro->setTextFormat(Qt::PlainText);
		intro->setWordWrap(true);
		layout->addWidget(intro);
		auto *externalRoute = new QPushButton("Connect existing local server", this);
		externalRoute->setObjectName("soma-setup-external");
		layout->addWidget(externalRoute);
		auto *workflowRoute = new QPushButton("Open saved workflows (no model)", this);
		workflowRoute->setObjectName("soma-setup-workflows");
		layout->addWidget(workflowRoute);
		auto *form = new QFormLayout;
		form->setRowWrapPolicy(QFormLayout::WrapLongRows);
		layout->addLayout(form);
		QVector<QPushButton *> browseButtons;
		auto path = [&](const QString &label, const QString &filter, bool runtimeFile = false) {
			auto *row = new QHBoxLayout;
			auto *edit = new QLineEdit(this);
			auto *browse = new QPushButton(QStringLiteral("Browse"), this);
			browseButtons.append(browse);
			row->addWidget(edit, 1);
			row->addWidget(browse);
			form->addRow(label, row);
			connect(browse, &QPushButton::clicked, this, [this, edit, label, filter, runtimeFile] {
				const auto start = edit->text().isEmpty()
							   ? runtime_->profiles().browseDirectory(runtimeFile)
							   : edit->text();
				auto file = QFileDialog::getOpenFileName(this, label, start, filter);
				if (!file.isEmpty() && edit->isEnabled())
					edit->setText(file);
			});
			return edit;
		};
		auto *binary = path("llama-server executable", "All files (*)", true);
		binary->setObjectName("soma-model-executable");
		binary->setPlaceholderText("Path to llama-server binary");
		binary->setToolTip(
			"Absolute path to a trusted llama-server executable. OBS must be able to execute it.");
		auto *pathServer = new QPushButton("Use llama-server from PATH", this);
		pathServer->setObjectName("soma-model-path-server");
		const auto pathExecutable = QStandardPaths::findExecutable("llama-server");
		pathServer->setEnabled(!pathExecutable.isEmpty());
		pathServer->setToolTip(pathExecutable.isEmpty()
					       ? "llama-server was not found in OBS's PATH. Browse to a trusted binary."
					       : pathExecutable);
		form->addRow(pathServer);
		connect(pathServer, &QPushButton::clicked, this, [=] {
			if (binary->isEnabled() && !pathExecutable.isEmpty())
				binary->setText(pathExecutable);
		});
		auto *model = path("GGUF model", "GGUF model (*.gguf);;All files (*)");
		model->setObjectName("soma-model-path");
		model->setPlaceholderText("Path to local .gguf model file");
		model->setToolTip("Absolute path to a local .gguf weights file. Soma does not download models.");
		auto *advanced = new QToolButton(this);
		advanced->setObjectName("soma-model-advanced");
		advanced->setText("Advanced runtime settings");
		advanced->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
		advanced->setCheckable(true);
		advanced->setArrowType(Qt::RightArrow);
		layout->addWidget(advanced);
		auto *advancedPanel = new QWidget(this);
		auto *advancedForm = new QFormLayout(advancedPanel);
		advancedForm->setRowWrapPolicy(QFormLayout::WrapLongRows);
		advancedForm->setContentsMargins(0, 0, 0, 0);
		layout->addWidget(advancedPanel);
		auto *basicForm = form;
		form = advancedForm;
		auto *projector = path("Multimodal projector (optional)", "GGUF projector (*.gguf);;All files (*)");
		projector->setObjectName("soma-model-projector");
		auto *projectorBrowse = browseButtons.last();
		auto *draft = path("MTP drafter (optional)", "GGUF drafter (*.gguf);;All files (*)");
		draft->setObjectName("soma-model-mtp");
		auto *draftBrowse = browseButtons.last();
		auto spin = [&](const QString &label, int min, int max, int value) {
			auto *box = new QSpinBox(this);
			box->setRange(min, max);
			box->setValue(value);
			form->addRow(label, box);
			return box;
		};
		form = basicForm;
		auto *role = new QComboBox(this);
		role->setObjectName("soma-model-role");
		role->addItems({"Generation", "Embeddings"});
		form->addRow("Model role", role);
		auto *discoveryForm = new QFormLayout;
		discoveryForm->setRowWrapPolicy(QFormLayout::WrapLongRows);
		auto *folder = new QLineEdit(this);
		folder->setObjectName("soma-model-discovery-folder");
		folder->setPlaceholderText("Local model folder");
		auto *discover = new QPushButton("Browse folder", this);
		auto *scan = new QPushButton("Scan", this);
		scan->setObjectName("soma-model-discovery-scan");
		auto *folderRow = new QHBoxLayout;
		folderRow->addWidget(folder, 1);
		folderRow->addWidget(discover);
		folderRow->addWidget(scan);
		discoveryForm->addRow("Find GGUF", folderRow);
		auto *candidates = new QComboBox(this);
		candidates->setObjectName("soma-model-candidates");
		candidates->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
		candidates->setMinimumContentsLength(12);
		discoveryForm->addRow(candidates);
		auto *use = new QPushButton("Use selected weights", this);
		use->setObjectName("soma-model-use-candidate");
		discoveryForm->addRow(use);
		auto *pair = new QPushButton("Use suggested projector", this);
		pair->setObjectName("soma-model-use-projector");
		auto *pairDraft = new QPushButton("Use suggested MTP drafter", this);
		pairDraft->setObjectName("soma-model-use-draft");
		discoveryForm->addRow(pair);
		discoveryForm->addRow(pairDraft);
		auto *discoveryStatus = new QLabel(this);
		discoveryStatus->setWordWrap(true);
		discoveryStatus->setTextFormat(Qt::PlainText);
		discoveryForm->addRow(discoveryStatus);
		auto *companions = new QLabel(this);
		companions->setObjectName("soma-model-companions");
		companions->setWordWrap(true);
		companions->setTextFormat(Qt::PlainText);
		companions->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
		discoveryForm->addRow(companions);
		auto found = std::make_shared<QVector<soma::ModelCandidate>>();
		auto suggestion = [=](soma::ModelCandidateKind kind) -> QString {
			for (const auto &entry : *found)
				if (entry.path == model->text())
					return soma::suggest_model_auxiliary(entry, *found, kind);
			return {};
		};
		auto refreshSuggestions = [=] {
			const auto p = suggestion(soma::ModelCandidateKind::Projector);
			const auto d = suggestion(soma::ModelCandidateKind::Draft);
			pair->setEnabled(model->isEnabled() && projector->isEnabled() && projector->text().isEmpty() &&
					 !p.isEmpty());
			pairDraft->setEnabled(model->isEnabled() && draft->isEnabled() && role->currentIndex() == 0 &&
					      draft->text().isEmpty() && !d.isEmpty());
			pair->setToolTip(p.isEmpty() ? "No unique filename match."
						     : p + "\nFilename match only; compatibility is not verified.");
			pairDraft->setToolTip(d.isEmpty()
						      ? "No unique filename match."
						      : d + "\nFilename match only; compatibility is not verified.");
			use->setEnabled(model->isEnabled() && candidates->currentIndex() >= 0);
			QStringList notes;
			if (!projector->text().isEmpty())
				notes.append("Projector: " + QFileInfo(projector->text()).fileName());
			else if (!p.isEmpty())
				notes.append("Suggested projector: " + QFileInfo(p).fileName());
			if (role->currentIndex() == 0) {
				if (!draft->text().isEmpty())
					notes.append("Drafter: " + QFileInfo(draft->text()).fileName());
				else if (!d.isEmpty())
					notes.append("Suggested drafter: " + QFileInfo(d).fileName());
			}
			if (!notes.isEmpty())
				notes.append("Check compatibility in Advanced runtime settings.");
			const auto text = notes.join('\n');
			if (companions->text() != text)
				companions->setText(text);
			companions->setVisible(!text.isEmpty());
		};
		auto runScan = [=] {
			if (!model->isEnabled())
				return;
			*found = soma::discover_model_candidates(folder->text().trimmed());
			candidates->clear();
			int primary = 0, auxiliaries = 0;
			for (const auto &entry : *found) {
				if (entry.kind != soma::ModelCandidateKind::Weights) {
					++auxiliaries;
					continue;
				}
				++primary;
				candidates->addItem(entry.name + " · " + QLocale().formattedDataSize(entry.bytes),
						    entry.path);
				candidates->setItemData(candidates->count() - 1, entry.path, Qt::ToolTipRole);
			}
			discoveryStatus->setText(
				QString("%1 weight candidates, %2 auxiliary files. Nonrecursive, bounded header scan; filename matches are suggestions, not compatibility checks.")
					.arg(primary)
					.arg(auxiliaries));
			refreshSuggestions();
		};
		connect(discover, &QPushButton::clicked, this, [=] {
			const auto selected = QFileDialog::getExistingDirectory(
				this, "Choose a local model directory",
				folder->text().isEmpty()
					? (model->text().isEmpty() ? runtime_->profiles().browseDirectory()
								   : QFileInfo(model->text()).absolutePath())
					: folder->text());
			if (!selected.isEmpty() && model->isEnabled()) {
				folder->setText(selected);
				runScan();
			}
		});
		connect(scan, &QPushButton::clicked, this, runScan);
		connect(folder, &QLineEdit::textChanged, this, [=] {
			found->clear();
			candidates->clear();
			discoveryStatus->clear();
			refreshSuggestions();
		});
		connect(candidates, &QComboBox::currentIndexChanged, this, [=] { refreshSuggestions(); });
		connect(use, &QPushButton::clicked, this, [=] {
			if (model->isEnabled() && candidates->currentIndex() >= 0)
				model->setText(candidates->currentData().toString());
		});
		connect(pair, &QPushButton::clicked, this, [=] {
			if (pair->isEnabled())
				projector->setText(suggestion(soma::ModelCandidateKind::Projector));
		});
		connect(pairDraft, &QPushButton::clicked, this, [=] {
			if (pairDraft->isEnabled())
				draft->setText(suggestion(soma::ModelCandidateKind::Draft));
		});
		for (auto *field : {model, projector, draft})
			connect(field, &QLineEdit::textChanged, this, [=] { refreshSuggestions(); });
		auto *device = new QComboBox(this);
		device->setObjectName("soma-model-device");
		device->addItems({"CPU only", "GPU offload (all layers)", "Custom layers"});
		device->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
		device->setMinimumContentsLength(12);
		device->setToolTip(
			"GPU offload requests 999 layers; actual backend and memory support depend on the selected llama-server. No automatic CPU fallback.");
		basicForm->addRow("Device", device);
		layout->insertWidget(4, profileToggle);
		layout->insertWidget(5, profilePanel);
		connect(profileToggle, &QToolButton::toggled, this, [=](bool shown) {
			profilePanel->setVisible(shown);
			profileToggle->setArrowType(shown ? Qt::DownArrow : Qt::RightArrow);
		});
		const bool hasProfiles = !runtime_->profiles().rows().empty();
		profileToggle->setChecked(hasProfiles);
		profileToggle->setArrowType(hasProfiles ? Qt::DownArrow : Qt::RightArrow);
		profilePanel->setVisible(hasProfiles);
		form = advancedForm;
		auto *layers = spin("GPU layers (0 = CPU)", 0, 999, 0);
		layers->setObjectName("soma-model-gpu-layers");
		connect(device, &QComboBox::currentIndexChanged, this, [=](int index) {
			if (index == 0)
				layers->setValue(0);
			else if (index == 1)
				layers->setValue(999);
			else {
				advanced->setChecked(true);
				layers->setFocus();
			}
		});
		connect(layers, &QSpinBox::valueChanged, this, [=](int value) {
			const QSignalBlocker block(device);
			device->setCurrentIndex(value == 0 ? 0 : value == 999 ? 1 : 2);
		});
		auto *context = spin("Context tokens", 512, 32768, 2048);
		auto *threads = spin("CPU threads", 1, 64, 4);
		auto *pooling = new QComboBox(this);
		pooling->setObjectName("soma-model-embedding-pooling");
		pooling->addItem("Mean", "mean");
		pooling->addItem("Last token (BitNet, etc.)", "last");
		pooling->addItem("CLS token", "cls");
		pooling->setToolTip(
			"Use the embedding model's documented pooling. Changing it creates a different local memory space.");
		advancedForm->addRow("Embedding pooling", pooling);
		auto *imageBudget = spin("Image token cap (0 = default)", 0, 1120, 0);
		imageBudget->setObjectName("soma-model-image-tokens");
		imageBudget->setSpecialValueText("Model default");
		imageBudget->setToolTip(
			"Optional dynamic-resolution cap (70–1120). Requires a compatible projector and runtime.");
		auto *draftMax = spin("MTP draft tokens", 1, 64, 3);
		draftMax->setObjectName("soma-model-mtp-max");
		draftMax->setToolTip(
			"Tokens requested per verification when an MTP drafter is configured (1–64, default 3). Requires a compatible runtime; no automatic fallback.");
		auto *noThinking = new QCheckBox("Disable reasoning (compatible servers)", this);
		noThinking->setObjectName("soma-model-no-thinking");
		noThinking->setToolTip(
			"Requires a compatible llama-server build. Reasoning is on by default; disable it for "
			"small reasoning models whose output budget is too low.");
		advancedForm->addRow(noThinking);
		auto *reasoningHint = new QLabel(
			"Reasoning can consume the output budget; for small reasoning models, enable Disable "
			"reasoning or raise the cap. Soma never changes reasoning mode automatically and never "
			"switches models or providers.",
			this);
		reasoningHint->setObjectName("soma-reasoning-hint");
		reasoningHint->setTextFormat(Qt::PlainText);
		reasoningHint->setWordWrap(true);
		advancedForm->addRow(reasoningHint);
		auto *selfSpec = new QCheckBox("Self-speculate with n-gram history (no drafter)", this);
		selfSpec->setObjectName("soma-model-self-spec");
		selfSpec->setToolTip(
			"Use the runtime's built-in ngram-simple self-speculation instead of a separate MTP drafter; the draft token budget sets the maximum draft m-gram length. Requires a compatible runtime and cannot be combined with an MTP drafter.");
		advancedForm->addRow(selfSpec);
		auto *importCost = new QPushButton("Import measured GPU profile", this);
		importCost->setObjectName("soma-import-cost-profile");
		importCost->setToolTip(
			"Import a local profiling receipt for the exact selected model. Matching starts preserve an additional 1024 MiB of GPU memory. Up to 32 exact configurations; repeat imports retain the highest observed allocation.");
		auto *clearCost = new QPushButton("Clear all GPU calibrations", this);
		clearCost->setObjectName("soma-clear-cost-profile");
		advancedForm->addRow(importCost);
		advancedForm->addRow(clearCost);
		advancedPanel->hide();
		connect(advanced, &QToolButton::toggled, this, [=](bool shown) {
			advancedPanel->setVisible(shown);
			advanced->setArrowType(shown ? Qt::DownArrow : Qt::RightArrow);
		});
		auto *start = new QPushButton("Start local model", this);
		auto *stop = new QPushButton("Stop owned server", this);
		start->setObjectName("soma-model-start");
		stop->setObjectName("soma-model-stop");
		// Keep Start and its status ahead of optional tuning and saved profiles.
		layout->insertWidget(layout->indexOf(profileToggle), start);
		layout->addWidget(profileStatus);
		auto *alternative = new QPushButton("Find measured alternatives", this);
		alternative->setObjectName("soma-model-alternatives");
		alternative->setToolTip(
			"If the selected calibrated model exceeds the current GPU budget, offer measured lower-context or lower-offload configurations of the same model. Load settings only; Start remains explicit.");
		layout->addWidget(alternative);
		layout->addWidget(stop);
		auto *status = new QLabel(this);
		status->setObjectName("soma-model-status");
		status->setTextFormat(Qt::PlainText);
		status->setWordWrap(true);
		layout->insertWidget(layout->indexOf(start) + 1, status);
		auto *startHint = new QLabel(this);
		startHint->setObjectName("soma-model-start-hint");
		startHint->setTextFormat(Qt::PlainText);
		startHint->setWordWrap(true);
		layout->insertWidget(layout->indexOf(status) + 1, startHint);
		layout->insertLayout(layout->indexOf(startHint) + 1, discoveryForm);
		auto *embeddingStatus = new QLabel(this);
		embeddingStatus->setTextFormat(Qt::PlainText);
		embeddingStatus->setWordWrap(true);
		layout->addWidget(embeddingStatus);
		auto *note = new QLabel(
			"Use trusted binaries. Start is explicit; no downloads or fallback. One GPU-requesting managed server at a time. CPU models may coexist. In Chat, choose the managed provider for your first reply. Test embedding models in Memory.",
			this);
		note->setWordWrap(true);
		layout->addWidget(note);
		layout->addStretch();
		const auto config = [=] {
			return soma::ManagedModel::Config{binary->text(),
							  model->text(),
							  layers->value(),
							  context->value(),
							  threads->value(),
							  noThinking->isChecked(),
							  role->currentIndex() == 1,
							  projector->text(),
							  draft->text(),
							  imageBudget->value(),
							  draftMax->value(),
							  selfSpec->isChecked(),
							  pooling->currentData().toString()};
		};
		// Each role has independent unsaved settings. Never silently reuse
		// generation weights or GPU layers when switching to embeddings.
		struct RoleDrafts {
			std::array<soma::ManagedModel::Config, 2> rows;
			std::array<QString, 2> names;
			int shown = 0;
		};
		auto drafts = std::make_shared<RoleDrafts>();
		drafts->rows[1].embedding = true;
		auto applyFields = [=](const soma::ManagedModel::Config &c) {
			binary->setText(c.executable);
			model->setText(c.modelPath);
			projector->setText(c.projectorPath);
			draft->setText(c.mtpDraftPath);
			imageBudget->setValue(c.imageMaxTokens);
			draftMax->setValue(c.mtpDraftMax);
			selfSpec->setChecked(c.selfSpec);
			layers->setValue(c.gpuLayers);
			context->setValue(c.context);
			threads->setValue(c.threads);
			noThinking->setChecked(c.noThinking);
			pooling->setCurrentIndex(pooling->findData(c.embeddingPooling));
		};
		connect(alternative, &QPushButton::clicked, this, [=] {
			const auto options = runtime_->calibratedAlternatives(config());
			if (options.isEmpty()) {
				profileStatus->setText(
					"No measured reduction available for a currently over-budget matching configuration. No settings changed.");
				return;
			}
			QStringList labels;
			for (const auto &option : options)
				labels.append(
					QString("%1 context tokens · %2 requested GPU layers · %3 MiB observed (+1024 MiB reserve)")
						.arg(option.config.context)
						.arg(option.config.gpuLayers)
						.arg(option.sampledPeakMiB));
			bool ok = false;
			const auto chosen = QInputDialog::getItem(
				this, "Measured alternatives",
				"Load settings for the same model and runtime. Memory budget only; performance is not guaranteed.",
				labels, 0, false, &ok);
			const int index = labels.indexOf(chosen);
			if (ok && index >= 0 && !runtime_->managed().running()) {
				applyFields(options[index].config);
				profileStatus->setText(
					"Measured alternative loaded. Start rechecks the current budget.");
			}
		});
		connect(role, &QComboBox::currentIndexChanged, this, [=](int next) {
			if (next < 0 || next > 1 || next == drafts->shown)
				return;
			auto prior = config();
			prior.embedding = drafts->shown == 1;
			drafts->rows[drafts->shown] = prior;
			drafts->names[drafts->shown] = profileName->text();
			drafts->shown = next;
			applyFields(drafts->rows[next]);
			profileName->setText(drafts->names[next]);
		});
		auto refreshProfiles = [=](const QString &selection) {
			profiles->clear();
			profiles->addItem("Select saved profile");
			for (const auto &row : runtime_->profiles().rows())
				profiles->addItem(row.name);
			const auto index = profiles->findText(selection);
			profiles->setCurrentIndex(index > 0 ? index : 0);
			const bool available = runtime_->profiles().available();
			profiles->setEnabled(available);
			save->setEnabled(available);
			load->setEnabled(available);
			remove->setEnabled(available);
			profileStatus->setText(runtime_->profiles().error());
		};
		refreshProfiles(runtime_->profiles().lastUsed(false));
		connect(reload, &QPushButton::clicked, this, [=] {
			runtime_->profiles().load();
			refreshProfiles({});
		});
		auto loadNamed = [=](const QString &name) {
			if (!runtime_->profiles().available() || name.isEmpty())
				return;
			for (const auto &row : runtime_->profiles().rows()) {
				if (row.name != name)
					continue;
				const auto &c = row.config;
				if ((c.embedding ? runtime_->embeddingModel() : runtime_->managed()).running()) {
					profileStatus->setText("Stop the selected role before loading its profile.");
					return;
				}
				role->setCurrentIndex(c.embedding ? 1 : 0);
				profileName->setText(row.name);
				applyFields(c);
				const bool remembered = runtime_->profiles().remember(name, c.embedding);
				lastProfile->setEnabled(remembered);
				profileStatus->setText(
					remembered ? "Profile loaded. Start is still explicit."
						   : "Profile loaded, but last-used preference could not be saved: " +
							     runtime_->profiles().error());
				break;
			}
		};
		connect(load, &QPushButton::clicked, this, [=] {
			if (profiles->currentIndex() > 0)
				loadNamed(profiles->currentText());
		});
		connect(lastProfile, &QPushButton::clicked, this, [=] {
			const auto name = runtime_->profiles().lastUsed(role->currentIndex() == 1);
			if (!name.isEmpty()) {
				profiles->setCurrentIndex(profiles->findText(name));
				loadNamed(name);
			}
		});
		connect(save, &QPushButton::clicked, this, [=] {
			const auto name = profileName->text().trimmed();
			const bool exists = std::any_of(runtime_->profiles().rows().begin(),
							runtime_->profiles().rows().end(),
							[&](const auto &r) { return r.name == name; });
			if (exists && QMessageBox::question(this, "Replace profile?",
							    "Replace the selected saved settings?") != QMessageBox::Yes)
				return;
			const bool ok = runtime_->profiles().save(name, config());
			refreshProfiles(name);
			if (ok)
				profileStatus->setText("Profile saved (no credentials or auto-start).");
		});
		connect(remove, &QPushButton::clicked, this, [=] {
			if (profiles->currentIndex() <= 0 ||
			    QMessageBox::question(this, "Delete profile?",
						  "Remove saved settings only? Model files are not deleted.") !=
				    QMessageBox::Yes)
				return;
			runtime_->profiles().remove(profiles->currentText());
			refreshProfiles({});
		});
		auto sync = [=] {
			const bool embedding = role->currentIndex() == 1;
			auto &selected = embedding ? runtime_->embeddingModel() : runtime_->managed();
			const bool running = selected.running();
			for (auto *field : {binary, model})
				field->setEnabled(!running);
			for (auto *field : {layers, context, threads})
				field->setEnabled(!running);
			discover->setEnabled(!running);
			scan->setEnabled(!running);
			folder->setEnabled(!running);
			candidates->setEnabled(!running);
			device->setEnabled(!running);
			pathServer->setEnabled(!running && !pathExecutable.isEmpty());
			for (auto *button : browseButtons)
				button->setEnabled(!running);
			noThinking->setEnabled(!running && !embedding);
			pooling->setEnabled(!running && embedding);
			selfSpec->setEnabled(!running && !embedding);
			projector->setEnabled(!running);
			projectorBrowse->setEnabled(!running);
			draft->setEnabled(!running && !embedding);
			draftBrowse->setEnabled(!running && !embedding);
			draftMax->setEnabled(!running && !embedding);
			imageBudget->setEnabled(!running);
			importCost->setEnabled(!running && !embedding);
			clearCost->setEnabled(runtime_->hasCostProfile());
			refreshSuggestions();
			const auto recent = runtime_->profiles().lastUsed(embedding);
			lastProfile->setEnabled(!running && !recent.isEmpty());
			lastProfile->setToolTip(recent.isEmpty() ? "No last-used profile for this role."
								 : "Load " + recent + " without starting.");
			const bool executableSet = !binary->text().trimmed().isEmpty();
			const bool modelSet = !model->text().trimmed().isEmpty();
			const bool pathsSet = executableSet && modelSet;
			start->setEnabled(runtime_->active() && !running && pathsSet);
			start->setToolTip(
				!runtime_->active() ? "Soma storage is unavailable or shutting down."
				: pathsSet          ? QString()
					   : "Select both a llama-server executable and a local GGUF model first.");
			QString hint;
			if (!runtime_->active() && !running)
				hint = "Soma is still starting or unavailable; Start will become available when it is ready.";
			else if (!pathsSet) {
				if (!executableSet && !modelSet)
					hint = "Choose a llama-server executable and a local GGUF weights file to enable Start local model.";
				else if (!executableSet)
					hint = "Choose the llama-server executable to enable Start local model.";
				else
					hint = "Choose a local GGUF weights file to enable Start local model.";
			}
			if (startHint->text() != hint)
				startHint->setText(hint);
			startHint->setVisible(!hint.isEmpty());
			alternative->setEnabled(runtime_->active() && !running && !embedding &&
						runtime_->hasCostProfile());
			stop->setEnabled(running);
			const auto diagnostic = runtime_->managed().lastErrorSummary();
			status->setText("Generation: " + runtime_->managed().status() + "\n" +
					runtime_->managed().mediaStatus() + "\n" + runtime_->managedCostStatus() +
					(diagnostic.isEmpty() ? QString{} : "\nStartup diagnostic: " + diagnostic));
			embeddingStatus->setText("Embeddings: " + runtime_->embeddingModel().status() + "\n" +
						 runtime_->embeddingModel().mediaStatus());
		};
		connect(importCost, &QPushButton::clicked, this, [=] {
			const auto path = QFileDialog::getOpenFileName(this, "Import measured model receipt", {},
								       "JSON (*.json)");
			if (path.isEmpty())
				return;
			const auto error = runtime_->importCostProfile(path, config());
			profileStatus->setText(
				error.isEmpty()
					? QString("%1 GPU calibration(s) retained.").arg(runtime_->costProfileCount()) +
						  " Matching starts check measured memory plus 1024 MiB broadcast headroom."
					: error);
			sync();
		});
		connect(clearCost, &QPushButton::clicked, this, [=] {
			if (QMessageBox::question(this, "Clear all GPU calibrations?",
						  "Remove every saved measured GPU receipt?") == QMessageBox::Yes) {
				profileStatus->setText(runtime_->clearCostProfile()
							       ? "GPU calibration library cleared."
							       : "Could not clear GPU calibration library.");
				sync();
			}
		});
		connect(role, &QComboBox::currentIndexChanged, this, [=] { sync(); });
		connect(binary, &QLineEdit::textChanged, this, [=] { sync(); });
		connect(model, &QLineEdit::textChanged, this, [=] { sync(); });
		connect(start, &QPushButton::clicked, this, [=] {
			const bool accepted = runtime_->startManaged(config());
			if (!accepted && !runtime_->modelAdmissionStatus().isEmpty())
				profileStatus->setText(runtime_->modelAdmissionStatus());
			else if (accepted)
				profileStatus->clear();
			sync();
		});
		connect(stop, &QPushButton::clicked, this, [=] {
			if (role->currentIndex() == 1)
				runtime_->stopEmbedding();
			else
				runtime_->stopManaged();
			sync();
		});
		QPointer<SomaModelsWidget> guard(this);
		managedListener_ = runtime_->managed().listeners().add([guard, sync] {
			if (guard)
				sync();
		});
		embeddingListener_ = runtime_->embeddingModel().listeners().add([guard, sync] {
			if (guard)
				sync();
		});
		profileListener_ = runtime_->profiles().listeners().add([guard, sync] {
			if (guard)
				sync();
		});
		sync();
	}

	~SomaModelsWidget() override
	{
		runtime_->managed().listeners().remove(managedListener_);
		runtime_->embeddingModel().listeners().remove(embeddingListener_);
		runtime_->profiles().listeners().remove(profileListener_);
	}

private:
	std::shared_ptr<soma::Synapse> runtime_;
	quint64 managedListener_ = 0, embeddingListener_ = 0, profileListener_ = 0;
};
