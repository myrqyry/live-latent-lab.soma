#pragma once
#include "foreground-provider-widget.hpp"
#include "../soma/overlay-kit.hpp"
#include "overlay-fields-widget.hpp"
#include "../soma/synapse.hpp"
#include <QComboBox>
#include <QDesktopServices>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPointer>
#include <QPushButton>
#include <QSignalBlocker>
#include <QTimer>
#include <QToolButton>
#include <QShowEvent>
#include <QVBoxLayout>
class SomaOverlayKitWidget final : public QWidget {
public:
	using Snapshot = std::function<soma::ActionSnapshot()>;
	SomaOverlayKitWidget(std::shared_ptr<soma::Synapse> runtime, Snapshot snapshot, QWidget *parent = nullptr)
		: QWidget(parent),
		  runtime_(std::move(runtime)),
		  snapshot_(std::move(snapshot))
	{
		auto *layout = new QVBoxLayout(this);
		layout->setContentsMargins(0, 0, 0, 0);
		auto *toggle = new QToolButton(this);
		toggle->setText("Overlay Kit composer");
		toggle->setObjectName("soma-overlay-toggle");
		toggle->setCheckable(true);
		toggle->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
		toggle->setArrowType(Qt::RightArrow);
		layout->addWidget(toggle);
		toggle->hide();
		auto *panel = new QWidget(this);
		auto *body = new QVBoxLayout(panel);
		body->setContentsMargins(0, 0, 0, 0);
		layout->addWidget(panel);
		panel->hide();
		connect(toggle, &QToolButton::toggled, this, [panel, toggle](bool on) {
			panel->setVisible(on);
			toggle->setArrowType(on ? Qt::DownArrow : Qt::RightArrow);
		});
		auto *note = new QLabel(
			"Draft an appearance using Overlay Kit's real options. Local service must be running; hosted use is explicit. Studio imports the draft into its own editor; use its sample controls for preview.",
			panel);
		note->setWordWrap(true);
		body->addWidget(note);
		existing_ = new QComboBox(panel);
		existing_->setObjectName("soma-overlay-existing");
		body->addWidget(existing_);
		auto *refreshExisting = new QPushButton("Refresh existing overlays", panel);
		refreshExisting->setObjectName("soma-overlay-existing-refresh");
		body->addWidget(refreshExisting);
		loadExisting_ = new QPushButton("Load selected overlay for editing", panel);
		loadExisting_->setObjectName("soma-overlay-existing-load");
		body->addWidget(loadExisting_);
		newDraft_ = new QPushButton("Start new overlay draft", panel);
		newDraft_->setObjectName("soma-overlay-new");
		body->addWidget(newDraft_);
		mode_ = new QLabel("New overlay draft", panel);
		mode_->setObjectName("soma-overlay-mode");
		mode_->setWordWrap(true);
		mode_->setTextFormat(Qt::PlainText);
		body->addWidget(mode_);
		view_ = new QComboBox(panel);
		view_->setObjectName("soma-overlay-view");
		view_->addItem("Chat", "chat");
		view_->addItem("Emote Wall", "wall");
		body->addWidget(view_);
		origin_ = new QComboBox(panel);
		origin_->addItem("Local Overlay Kit (127.0.0.1:5219)", false);
		origin_->addItem("Hosted Overlay Kit (external network)", true);
		body->addWidget(origin_);
		question_ = new QLineEdit(panel);
		question_->setObjectName("soma-overlay-question");
		question_->setPlaceholderText("Describe or refine the appearance");
		body->addWidget(question_);
		provider_ = new SomaForegroundProvider(runtime_, "soma-overlay", panel);
		body->addWidget(provider_);
		compose_ = new QPushButton("Compose with local model", panel);
		compose_->setObjectName("soma-overlay-compose");
		body->addWidget(compose_);
		editor_ = new QPlainTextEdit(panel);
		editor_->setObjectName("soma-overlay-settings");
		editor_->setPlaceholderText("Canonical settings JSON");
		editor_->setPlainText("{}");
		editor_->setMaximumHeight(120);
		fields_ = new SomaOverlayFields(editor_, panel);
		fields_->setView(view());
		body->addWidget(fields_);
		auto *advanced = new QToolButton(panel);
		advanced->setObjectName("soma-overlay-advanced");
		advanced->setText("Advanced JSON");
		advanced->setCheckable(true);
		advanced->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
		advanced->setArrowType(Qt::RightArrow);
		body->addWidget(advanced);
		body->addWidget(editor_);
		editor_->hide();
		connect(advanced, &QToolButton::toggled, editor_, [advanced, this](bool on) {
			editor_->setVisible(on);
			advanced->setArrowType(on ? Qt::DownArrow : Qt::RightArrow);
		});

		platform_ = new QComboBox(panel);
		platform_->addItem("Twitch", "twitch");
		platform_->addItem("Kick", "kick");
		body->addWidget(platform_);
		channel_ = new QLineEdit(panel);
		channel_->setObjectName("soma-overlay-channel");
		channel_->setPlaceholderText("Explicit public channel for OBS installation");
		body->addWidget(channel_);
		preview_ = new QPushButton("Open in Overlay Kit Studio…", panel);
		preview_->setObjectName("soma-overlay-preview");
		body->addWidget(preview_);
		url_ = new QLineEdit(panel);
		url_->setObjectName("soma-overlay-url");
		url_->setReadOnly(true);
		url_->setPlaceholderText("Validated live source URL");
		body->addWidget(url_);
		scenes_ = new QComboBox(panel);
		scenes_->setObjectName("soma-overlay-scene");
		body->addWidget(scenes_);
		auto *refresh = new QPushButton("Refresh destination scenes", panel);
		refresh->setObjectName("soma-overlay-refresh");
		body->addWidget(refresh);
		install_ = new QPushButton("Review and add Browser Source…", panel);
		install_->setObjectName("soma-overlay-install");
		body->addWidget(install_);
		update_ = new QPushButton("Review and update existing source…", panel);
		update_->setObjectName("soma-overlay-update");
		body->addWidget(update_);
		status_ = new QLabel("Draft only.", panel);
		status_->setObjectName("soma-overlay-status");
		status_->setTextFormat(Qt::PlainText);
		status_->setWordWrap(true);
		body->addWidget(status_);
		connect(refreshExisting, &QPushButton::clicked, this, [this] { refreshExistingSources(); });
		connect(existing_, &QComboBox::currentIndexChanged, this, [this] { sync(); });
		connect(loadExisting_, &QPushButton::clicked, this, [this] { loadExisting(); });
		connect(newDraft_, &QPushButton::clicked, this, [this] { startNew(); });
		connect(update_, &QPushButton::clicked, this, [this] { updateExisting(); });
		connect(view_, &QComboBox::currentIndexChanged, this, [this] {
			++epoch_;
			editor_->setPlainText("{}");
			fields_->setView(view());
			sync();
		});
		connect(editor_, &QPlainTextEdit::textChanged, this, [this] {
			++epoch_;
			sync();
		});
		connect(question_, &QLineEdit::textChanged, this, [this] {
			++epoch_;
			sync();
		});
		connect(origin_, &QComboBox::currentIndexChanged, this, [this] {
			++epoch_;
			sync();
		});
		connect(platform_, &QComboBox::currentIndexChanged, this, [this] {
			++epoch_;
			sync();
		});
		connect(channel_, &QLineEdit::textChanged, this, [this] {
			++epoch_;
			sync();
		});
		connect(scenes_, &QComboBox::currentIndexChanged, this, [this] {
			++epoch_;
			sync();
		});
		connect(refresh, &QPushButton::clicked, this, [this] { refreshScenes(); });
		connect(toggle, &QToolButton::toggled, this, [this](bool on) {
			if (on) {
				refreshScenes();
				refreshExistingSources();
			}
		});
		connect(compose_, &QPushButton::clicked, this, [this] { compose(); });
		connect(question_, &QLineEdit::returnPressed, this, [this] {
			if (compose_->isEnabled())
				compose_->click();
		});
		connect(preview_, &QPushButton::clicked, this, [this] {
			auto draft = current();
			if (!draft)
				return;
			const auto u = editing_ ? soma::overlay_edit_studio_url(editing_->url, *draft)
						: soma::overlay_studio_url(*draft, hosted());
			const auto request = epoch_;
			if (u.isEmpty())
				return;
			QMessageBox box(
				QMessageBox::Question, "Import draft into Overlay Kit Studio",
				QString("Open Overlay Kit Studio in your browser? This imports appearance settings into its existing editor and may replace that view's current settings. Studio may reconnect its saved channels or sync an attached profile. No channel is supplied by Soma. Use Studio's sample controls to preview.") +
					(editing_
						 ? " Only supported appearance fields are previewed; other existing source options are not transferred."
						 : ""),
				QMessageBox::Yes | QMessageBox::Cancel, this);
			box.setTextFormat(Qt::PlainText);
			box.setDefaultButton(QMessageBox::Cancel);
			if (box.exec() != QMessageBox::Yes || request != epoch_ || !runtime_->active())
				return;
			status_->setText(QDesktopServices::openUrl(QUrl(u))
						 ? "Studio handoff requested; preview not verified."
						 : "Could not open browser.");
		});
		connect(install_, &QPushButton::clicked, this, [this] { install(); });
		provider_->onChanged = [this] {
			++epoch_;
			sync();
		};
		QPointer<SomaOverlayKitWidget> guard(this);
		stateListener_ = runtime_->listeners().add([guard] {
			if (guard)
				guard->sync();
		});
		{
			const QSignalBlocker block(toggle);
			toggle->setChecked(true);
			panel->show();
			toggle->setArrowType(Qt::DownArrow);
		}
		sync();
	}
	~SomaOverlayKitWidget() override { runtime_->listeners().remove(stateListener_); }
	void setExternalTarget(SomaForegroundProvider::Target target)
	{
		provider_->setExternalTarget(std::move(target));
	}
	void reset()
	{
		++epoch_;
		if (editing_) {
			editing_.reset();
			editCollection_.clear();
			editor_->setPlainText("{}");
		}
		existing_->clear();
		sceneCollection_.clear();
		scenes_->clear();
		status_->setText("Destination retired. Draft retained.");
		sync();
	}

	void refreshDestinationCatalog() { refreshScenes(); }

protected:
	void showEvent(QShowEvent *event) override
	{
		QWidget::showEvent(event);
		refreshScenes();
		refreshExistingSources();
	}

private:
	QString view() const { return view_->currentData().toString(); }
	QString platform() const { return platform_->currentData().toString(); }
	bool hosted() const { return origin_->currentData().toBool(); }
	std::optional<soma::OverlayDraft> current() const
	{
		return soma::overlay_draft(view(), editor_->toPlainText());
	}
	void refreshExistingSources()
	{
		QSignalBlocker block(existing_);
		auto selected = existing_->currentData();
		existing_->clear();
		existing_->addItem("Choose an existing URL-based overlay", QString{});
		if (runtime_->active())
			for (const auto &t : soma::overlay_targets())
				existing_->addItem(soma::review_label(t.name) + " · " + t.draft.view, t.uuid);
		int index = existing_->findData(selected);
		existing_->setCurrentIndex(index < 0 ? 0 : index);
		sync();
	}
	void loadExisting()
	{
		if (!loadExisting_->isEnabled() || !snapshot_)
			return;
		auto now = snapshot_();
		if (now.collection.isEmpty())
			return;
		auto id = existing_->currentData().toString();
		for (const auto &t : soma::overlay_targets())
			if (t.uuid == id) {
				++epoch_;
				editing_ = t;
				editStale_ = false;
				editCollection_ = now.collection;
				view_->setCurrentIndex(view_->findData(t.draft.view));
				editor_->setPlainText(QString::fromUtf8(
					QJsonDocument(t.draft.settings).toJson(QJsonDocument::Indented)));
				status_->setText(
					"Existing appearance loaded. Unsupported options, connections and URL fragments are retained; omitted keys are unchanged. Nothing updated.");
				sync();
				return;
			}
		status_->setText("Source unavailable or profile-driven; refresh.");
	}
	void startNew()
	{
		++epoch_;
		editing_.reset();
		editStale_ = false;
		editCollection_.clear();
		editor_->setPlainText("{}");
		origin_->setCurrentIndex(0);
		channel_->clear();
		status_->setText("New draft. Nothing installed.");
		sync();
	}
	void updateExisting()
	{
		if (!update_->isEnabled() || !editing_ || !snapshot_)
			return;
		auto draft = current();
		if (!draft)
			return;
		const auto target = *editing_;
		const auto collection = editCollection_;
		const auto request = epoch_;
		auto next = soma::patch_overlay_url(target.url, *draft);
		if (next.isEmpty() || next == target.url)
			return;
		QString summary;
		for (auto i = draft->settings.begin(); i != draft->settings.end(); ++i) {
			if (target.draft.settings.value(i.key()) == i.value())
				continue;
			auto value =
				QString::fromUtf8(QJsonDocument(QJsonArray{i.value()}).toJson(QJsonDocument::Compact));
			summary += "\n" + i.key() + " = " + value.mid(1, value.size() - 2);
		}
		QMessageBox box(
			QMessageBox::Question, "Update Overlay Kit appearance",
			"Change the following appearance settings on " + soma::review_label(target.name) +
				"? All placements of this shared OBS source will use the new appearance. The page may reload. Other URL fields, connection details and source properties are preserved; Overlay Kit may derive other appearance behavior from these settings. No raw connection URL is shown.\n" +
				summary,
			QMessageBox::Yes | QMessageBox::Cancel, this);
		box.setTextFormat(Qt::PlainText);
		box.setDefaultButton(QMessageBox::Cancel);
		if (box.exec() != QMessageBox::Yes)
			return;
		if (request != epoch_ || !runtime_->active() || snapshot_().collection != collection) {
			status_->setText("Destination changed; reload.");
			if (editing_ && editing_->uuid == target.uuid) {
				editStale_ = true;
				sync();
			}
			return;
		}
		const auto result = soma::update_overlay(target, *draft);
		if (result == "verified") {
			auto updated = soma::read_overlay_url(next);
			if (updated) {
				editing_ = soma::OverlayTarget{target.uuid, target.name, next, *updated};
				editor_->setPlainText(QString::fromUtf8(
					QJsonDocument(updated->settings).toJson(QJsonDocument::Indented)));
			}
			status_->setText("Appearance updated; source URL readback verified. Rendering not verified.");
		} else {
			status_->setText(result);
			if (result != "No appearance changes.") {
				editStale_ = true;
				++epoch_;
			}
		}
		sync();
	}
	void refreshScenes()
	{
		const auto previous = scenes_->currentData();
		const auto previousCollection = sceneCollection_;
		QSignalBlocker block(scenes_);
		scenes_->clear();
		sceneCollection_.clear();
		if (snapshot_ && runtime_->active()) {
			auto now = snapshot_();
			sceneCollection_ = now.collection;
			for (const auto &s : now.scenes)
				scenes_->addItem(soma::review_label(s.name), QVariantList{s.uuid, s.name});
		}
		const int restore =
			previousCollection == sceneCollection_ && previous.isValid() ? scenes_->findData(previous) : -1;
		scenes_->setCurrentIndex(restore);
		if (previous != scenes_->currentData() || previousCollection != sceneCollection_)
			++epoch_;
		sync();
	}
	void sync()
	{
		provider_->sync();
		auto draft = current();
		auto u = draft ? soma::overlay_url(*draft, hosted(), platform(), channel_->text(), false) : QString{};
		const bool editing = editing_.has_value();
		mode_->setText(editing ? "Editing " + soma::review_label(editing_->name) +
						 (editStale_ ? " · stale; reload required" : " · appearance only")
				       : "New overlay draft");
		view_->setEnabled(!editing);
		origin_->setEnabled(!editing);
		platform_->setEnabled(!editing);
		channel_->setEnabled(!editing);
		scenes_->setEnabled(!editing);
		url_->setText(editing ? QString{} : u);
		url_->setPlaceholderText(editing ? "Existing connection URL retained privately"
						 : "Validated live source URL");
		loadExisting_->setEnabled(runtime_->active() && snapshot_ &&
					  !existing_->currentData().toString().isEmpty());
		newDraft_->setEnabled(editing);
		preview_->setEnabled(
			draft && runtime_->active() &&
			(editing ? !editStale_ && !soma::overlay_edit_studio_url(editing_->url, *draft).isEmpty()
				 : !draft->settings.isEmpty()));
		compose_->setEnabled((!editing || !editStale_) && draft && runtime_->active() && provider_->ready() &&
				     runtime_->canInteract() && !question_->text().trimmed().isEmpty());
		install_->setEnabled(!editing && draft && !u.isEmpty() && runtime_->active() && snapshot_ &&
				     !sceneCollection_.isEmpty() && scenes_->currentIndex() >= 0 &&
				     soma::overlay_browser_available());
		const auto next = editing && draft ? soma::patch_overlay_url(editing_->url, *draft) : QString{};
		update_->setEnabled(editing && !editStale_ && runtime_->active() && snapshot_ &&
				    !editCollection_.isEmpty() && !next.isEmpty() && next != editing_->url);
		compose_->setToolTip(!draft                     ? "Correct invalid overlay settings JSON first."
				     : editing && editStale_    ? "Reload the changed source first."
				     : !runtime_->active()      ? "Soma is shutting down."
				     : !provider_->ready()      ? provider_->unavailable()
				     : !runtime_->canInteract() ? "Wait for the current request."
				     : question_->text().trimmed().isEmpty()
					     ? "Describe an appearance change."
					     : "Draft appearance changes (Enter); no OBS source is changed.");
		update_->setVisible(editing);
		install_->setVisible(!editing);
	}
	void compose()
	{
		auto prior = current();
		if (!prior || !compose_->isEnabled())
			return;
		auto prompt = soma::overlay_prompt(view(), question_->text(), *prior);
		if (prompt.isEmpty())
			return;
		const auto request = ++epoch_;
		const auto revision = provider_->stamp();
		QPointer<SomaOverlayKitWidget> guard(this);
		bool ok = provider_->submit(
			prompt,
			[guard, request, revision, prior](QString answer, QString error) {
				if (!guard || guard->epoch_ != request || guard->provider_->stamp() != revision)
					return;
				auto patch = soma::overlay_draft(prior->view, answer);
				if (!error.isEmpty() || !patch) {
					guard->status_->setText(
						error.isEmpty()
							? "Model returned unsupported settings; draft unchanged."
							: error);
					guard->sync();
					return;
				}
				auto merged = prior->settings;
				for (auto i = patch->settings.begin(); i != patch->settings.end(); ++i)
					merged[i.key()] = i.value();
				auto json = QString::fromUtf8(QJsonDocument(merged).toJson(QJsonDocument::Indented));
				if (!soma::overlay_draft(prior->view, json)) {
					guard->status_->setText("Merged draft exceeds bounds.");
					return;
				}
				guard->editor_->setPlainText(json);
				guard->status_->setText("Validated draft. Nothing installed.");
			},
			512);
		status_->setText(ok ? "Composing locally…" : "Local model unavailable or busy.");
		sync();
	}
	void install()
	{
		if (!install_->isEnabled())
			return;
		auto draft = current();
		if (!draft)
			return;
		auto target = scenes_->currentData().toList();
		if (target.size() != 2)
			return;
		soma::SceneTarget scene{target[0].toString(), target[1].toString()};
		const auto collection = sceneCollection_;
		const auto request = epoch_;
		const auto room = channel_->text(), provider = platform();
		bool external = hosted();
		auto u = soma::overlay_url(*draft, external, provider, room, false);
		QMessageBox box(
			QMessageBox::Question, "Add Overlay Kit Browser Source",
			"Add a visible 1920 × 1080 Browser Source to " + soma::review_label(scene.name) + "? " +
				(external
					 ? "The hosted service will request the specified public room."
					 : "The local relay must already be configured in Overlay Kit. The URL does not connect or isolate a particular room on that relay; it may deliver its configured sources.") +
				"\n\n" + u,
			QMessageBox::Yes | QMessageBox::Cancel, this);
		box.setTextFormat(Qt::PlainText);
		box.setDefaultButton(QMessageBox::Cancel);
		if (box.exec() != QMessageBox::Yes)
			return;
		if (request != epoch_ || !runtime_->active() || !snapshot_)
			return;
		auto now = snapshot_();
		if (now.collection != collection ||
		    std::none_of(now.scenes.begin(), now.scenes.end(),
				 [&](const auto &s) { return s.uuid == scene.uuid && s.name == scene.name; })) {
			status_->setText("Destination changed; refresh.");
			return;
		}
		const auto result = soma::install_overlay(*draft, external, provider, room, scene);
		status_->setText(result == "verified"
					 ? "Source installed; settings and placement verified. Rendering not verified."
					 : result);
		sync();
	}
	std::shared_ptr<soma::Synapse> runtime_;
	Snapshot snapshot_;
	QComboBox *view_, *origin_, *platform_, *scenes_, *existing_;
	QLineEdit *question_, *channel_, *url_;
	QPlainTextEdit *editor_;
	SomaOverlayFields *fields_;
	QPushButton *compose_, *preview_, *install_, *loadExisting_, *newDraft_, *update_;
	QLabel *status_, *mode_;
	std::optional<soma::OverlayTarget> editing_;
	bool editStale_ = false;
	QString editCollection_;
	QString sceneCollection_;
	SomaForegroundProvider *provider_;
	uint64_t epoch_ = 0;
	quint64 stateListener_ = 0;
};
