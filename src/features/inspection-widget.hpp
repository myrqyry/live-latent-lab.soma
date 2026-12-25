#pragma once
#include "foreground-provider-widget.hpp"
#include "../soma/obs-inspection.hpp"
#include "output-panel.hpp"
#include "review-panel.hpp"
#include <QSplitter>
#include <QShowEvent>
#include <QSignalBlocker>
#include "../soma/synapse.hpp"
#include <QComboBox>
#include <QCheckBox>
#include <QHideEvent>
#include <QLabel>
#include <QLineEdit>
#include <QInputDialog>
#include <QFileDialog>
#include <QDir>
#include <QHBoxLayout>
#include <QPlainTextEdit>
#include <QPointer>
#include <QPushButton>
#include <QTimer>
#include <QVBoxLayout>

class SomaInspectionWidget final : public QWidget {
public:
	using Broadcast = std::function<QJsonObject()>;
	SomaInspectionWidget(std::shared_ptr<soma::Synapse> runtime, Broadcast broadcast, QWidget *parent = nullptr)
		: QWidget(parent),
		  runtime_(std::move(runtime)),
		  broadcast_(std::move(broadcast))
	{
		auto *l = new QVBoxLayout(this);
		auto *note = new QLabel(
			"Read-only source placements, scene groups, filter chain and OBS diagnostics. Declared visible property schemas only; no saved settings, passwords or file values. Public targets are discovered automatically; ask the selected local model only after reviewing the snapshot.",
			this);
		note->setWordWrap(true);
		l->addWidget(note);
		monitor_ = new QCheckBox("Live OBS diagnostics (visible tab only)", this);
		monitor_->setObjectName("soma-inspect-monitor");
		l->addWidget(monitor_);
		metrics_ = new QLabel("Diagnostics off", this);
		metrics_->setObjectName("soma-inspect-metrics");
		metrics_->setTextFormat(Qt::PlainText);
		metrics_->setWordWrap(true);
		l->addWidget(metrics_);
		preflight_ = new QPushButton("Capture production preflight", this);
		preflight_->setObjectName("soma-inspect-preflight");
		preflight_->setToolTip(
			"Read current broadcast state and public audio inputs without a model or output changes.");
		l->addWidget(preflight_);
		auto *ledgerRow = new QHBoxLayout;
		captureLedger_ = new QPushButton("Capture settings baseline", this);
		captureLedger_->setObjectName("soma-inspect-ledger-capture");
		captureLedger_->setToolTip(
			"Capture a redacted live OBS settings snapshot in the local ledger. No model request or output change.");
		driftLedger_ = new QPushButton("Check settings drift", this);
		driftLedger_->setObjectName("soma-inspect-ledger-drift");
		driftLedger_->setToolTip(
			"Compare current live settings with the last proven-good ledger snapshot. Read-only.");
		ledgerRow->addWidget(captureLedger_);
		ledgerRow->addWidget(driftLedger_);
		l->addLayout(ledgerRow);
		ledgerStatus_ = new QLabel("Settings ledger: not checked", this);
		ledgerStatus_->setObjectName("soma-inspect-ledger-status");
		ledgerStatus_->setTextFormat(Qt::PlainText);
		ledgerStatus_->setWordWrap(true);
		l->addWidget(ledgerStatus_);
		connect(captureLedger_, &QPushButton::clicked, this, [this] { captureLedgerBaseline(); });
		connect(driftLedger_, &QPushButton::clicked, this, [this] { checkLedgerDrift(); });
		auto *recordingRow = new QHBoxLayout;
		probeLast_ = new QPushButton("Probe last recording", this);
		probeLast_->setObjectName("soma-inspect-recording-last");
		probeFile_ = new QPushButton("Probe file…", this);
		probeFile_->setObjectName("soma-inspect-recording-file");
		clearProbe_ = new QPushButton("Clear probe", this);
		clearProbe_->setObjectName("soma-inspect-recording-clear");
		for (auto *button : {probeLast_, probeFile_, clearProbe_})
			recordingRow->addWidget(button);
		l->addLayout(recordingRow);
		probeLast_->setToolTip(
			"Read the last recording path reported by OBS; probe headers with local ffprobe.");
		probeFile_->setToolTip("Choose a completed recording to probe locally. No full decode or upload.");
		connect(probeLast_, &QPushButton::clicked, this, [this] {
			if (canProbe() && lastRecording_)
				startProbe(lastRecording_(), "obs_last_reported");
		});
		connect(probeFile_, &QPushButton::clicked, this, [this] { chooseRecording(); });
		connect(clearProbe_, &QPushButton::clicked, this, [this] {
			probeReport_ = {};
			clear();
			status_->setText("Recording probe cleared or cancelled.");
			sync();
		});
		mediaProbe_.onFinished = [this](const QJsonObject &result) {
			if (probeEpoch_ != epoch_ || !isVisible() || !runtime_->active() ||
			    (recordingActive_ && recordingActive_())) {
				sync();
				return;
			}
			probeReport_ = result;
			probeReport_["selection"] = probeSelection_;
			preview_->setPlainText(
				QString::fromUtf8(QJsonDocument(probeReport_).toJson(QJsonDocument::Indented)));
			summary_->setPlainText(soma::recording_probe_review(probeReport_));
			status_->setText("Recording media probe captured locally. No model request.");
			sync();
		};
		auto *logRow = new QHBoxLayout;
		pasteLog_ = new QPushButton("Paste OBS log…", this);
		pasteLog_->setObjectName("soma-inspect-log");
		pasteLog_->setToolTip(
			"Analyze pasted historical log lines locally. Only fixed findings and counts are retained.");
		clearLog_ = new QPushButton("Clear log", this);
		clearLog_->setObjectName("soma-inspect-log-clear");
		openLog_ = new QPushButton("Open log…", this);
		openLog_->setObjectName("soma-inspect-log-file");
		openLog_->setToolTip(
			"Select an OBS log file for bounded local analysis. No raw lines or paths retained.");
		logRow->addWidget(openLog_);
		logRow->addWidget(pasteLog_);
		logRow->addWidget(clearLog_);
		l->addLayout(logRow);
		auto *savedLogRow = new QHBoxLayout;
		latestLog_ = new QPushButton("Latest saved log", this);
		latestLog_->setObjectName("soma-inspect-log-latest");
		previousLog_ = new QPushButton("Previous saved log", this);
		previousLog_->setObjectName("soma-inspect-log-previous");
		for (auto *button : {latestLog_, previousLog_}) {
			button->setToolTip(
				"Select by OBS session filename, not verified running session. Read locally only.");
			savedLogRow->addWidget(button);
		}
		openCrash_ = new QPushButton("Open crash report…", this);
		openCrash_->setObjectName("soma-inspect-crash-file");
		openCrash_->setToolTip(
			"Analyze a saved OBS Windows crash report. Replaces the historical log selection; no raw stack retained.");
		savedLogRow->addWidget(openCrash_);
		connect(openCrash_, &QPushButton::clicked, this, [this] { openLogFileDialog(true); });
		l->addLayout(savedLogRow);
		connect(latestLog_, &QPushButton::clicked, this, [this] { readSavedLog(false); });
		connect(previousLog_, &QPushButton::clicked, this, [this] { readSavedLog(true); });

		connect(pasteLog_, &QPushButton::clicked, this, [this] { openLogDialog(); });
		connect(openLog_, &QPushButton::clicked, this, [this] { openLogFileDialog(); });
		connect(clearLog_, &QPushButton::clicked, this, [this] {
			logReport_ = {};
			clear();
			status_->setText("Historical report findings cleared.");
			sync();
		});
		connect(preflight_, &QPushButton::clicked, this, [this] {
			if (!runtime_->active() || !broadcast_ || pending_ || !obs_initialized())
				return;
			clear();
			const auto report = captureProduction();
			preview_->setPlainText(
				QString::fromUtf8(QJsonDocument(report).toJson(QJsonDocument::Indented)));
			summary_->setPlainText(soma::production_review(report));
			status_->setText("Production preflight captured locally. No model request or output changes.");
			sync();
		});
		monitorTimer_ = new QTimer(this);
		monitorTimer_->setInterval(1000);
		connect(monitorTimer_, &QTimer::timeout, this, [this] { sampleMetrics(); });
		connect(monitor_, &QCheckBox::toggled, this, [this](bool enabled) {
			if (enabled && isVisible() && runtime_->active()) {
				delta_.reset();
				metricClock_.start();
				sampleMetrics();
				monitorTimer_->start();
			} else {
				monitorTimer_->stop();
				delta_.reset();
				metrics_->setText("Diagnostics off");
				if (enabled)
					monitor_->setChecked(false);
			}
		});
		auto *refresh = new QPushButton("Discover public sources", this);
		refresh->setObjectName("soma-inspect-refresh");
		l->addWidget(refresh);
		targets_ = new QComboBox(this);
		targets_->setObjectName("soma-inspect-target");
		targets_->addItem("Whole production / choose a source or filter");
		l->addWidget(targets_);
		inspect_ = new QPushButton("Inspect selected", this);
		inspect_->setObjectName("soma-inspect-read");
		l->addWidget(inspect_);
		question_ = new QLineEdit(this);
		question_->setObjectName("soma-inspect-question");
		question_->setMaxLength(2048);
		question_->setPlaceholderText("Ask about production or selected source");
		l->addWidget(question_);
		provider_ = new SomaForegroundProvider(runtime_, "soma-inspect", this);
		l->addWidget(provider_);

		prepare_ = new QPushButton("Prepare question", this);
		prepare_->setObjectName("soma-inspect-prepare");
		l->addWidget(prepare_);
		preview_ = new QPlainTextEdit(this);
		preview_->setObjectName("soma-inspect-preview");
		preview_->setReadOnly(true);

		countdown_ = new QLabel(this);
		countdown_->setObjectName("soma-inspect-review-countdown");
		countdown_->setWordWrap(true);
		l->addWidget(countdown_);
		send_ = new QPushButton("Ask local model with reviewed snapshot", this);
		send_->setObjectName("soma-inspect-send");
		l->addWidget(send_);
		answer_ = new QPlainTextEdit(this);
		answer_->setObjectName("soma-inspect-answer");
		answer_->setReadOnly(true);
		auto *split = new QSplitter(Qt::Vertical, this);
		split->setObjectName("soma-inspect-output-split");
		split->setChildrenCollapsible(false);
		summary_ = new QPlainTextEdit(this);
		summary_->setObjectName("soma-inspect-summary");
		summary_->setReadOnly(true);
		summary_->setPlaceholderText("Capture production preflight or inspect a source.");
		split->addWidget(soma_review_panel(preview_, summary_, "soma-inspect", "Captured snapshot",
						   "soma-inspect-copy-snapshot"));
		split->addWidget(soma_output_panel(answer_, "Response", "soma-inspect-copy"));
		split->setStretchFactor(0, 1);
		split->setStretchFactor(1, 2);
		l->addWidget(split, 1);
		status_ = new QLabel(this);
		status_->setObjectName("soma-inspect-status");
		status_->setTextFormat(Qt::PlainText);
		status_->setWordWrap(true);
		l->addWidget(status_);
		connect(refresh, &QPushButton::clicked, this, [this] { refreshCatalog(); });
		connect(targets_, &QComboBox::currentIndexChanged, this, [this] {
			clear();
			if (monitor_->isChecked())
				sampleMetrics();
			sync();
		});
		connect(question_, &QLineEdit::textChanged, this, [this] {
			clear();
			sync();
		});
		connect(inspect_, &QPushButton::clicked, this, [this] { capture(false); });
		connect(prepare_, &QPushButton::clicked, this, [this] { capture(true); });
		connect(send_, &QPushButton::clicked, this, [this] { send(); });
		connect(question_, &QLineEdit::returnPressed, this, [this] {
			if (prepared_.isEmpty() && prepare_->isEnabled())
				prepare_->click();
		});
		auto *timer = new QTimer(this);
		connect(timer, &QTimer::timeout, this, [this] {
			if ((!prepared_.isEmpty() && !valid()) ||
			    (pending_ && (!runtime_->chatBusy() || revision_ != provider_->stamp()))) {
				const bool expired = !prepared_.isEmpty() && age_.isValid() && age_.elapsed() >= 30000;
				clear();
				if (expired)
					status_->setText("Snapshot review expired; prepare again.");
			}
			sync();
		});
		provider_->onChanged = [this] {
			if (!prepared_.isEmpty() || pending_ || !answer_->toPlainText().isEmpty())
				clear();
			sync();
		};
		timer->start(200);
		sync();
	}
	void setExternalTarget(SomaForegroundProvider::Target target)
	{
		provider_->setExternalTarget(std::move(target));
	}
	void reset()
	{
		monitor_->setChecked(false);
		logReport_ = {};
		probeReport_ = {};
		clear();
		rows_ = {};
		targets_->clear();
		targets_->addItem("Whole production / choose a source or filter");
		sync();
	}

	void refreshCatalog()
	{
		if (!runtime_->active())
			return;
		const auto prior = selected() ? std::optional<soma::InspectionTarget>(*selected()) : std::nullopt;
		rows_ = soma::inspection_catalog();
		const QSignalBlocker block(targets_);
		targets_->clear();
		targets_->addItem("Whole production / choose a source or filter");
		int restore = 0;
		for (qsizetype i = 0; i < rows_.rows.size(); ++i) {
			const auto &r = rows_.rows.at(i);
			targets_->addItem(
				soma::review_label(r.ownerName.isEmpty() ? r.name : r.ownerName + " / " + r.name) +
				" [" + r.type + "]");
			if (prior && r == *prior)
				restore = int(i + 1);
		}
		targets_->setCurrentIndex(restore);
		if (prior && !restore) {
			clear();
			status_->setText("Selected target changed or disappeared. Choose again.");
		} else if (!prior) {
			status_->setText(
				rows_.truncated
					? "Bounded catalog; some targets omitted."
					: "Whole production selected. Capture preflight or prepare a question.");
		}
		sync();
	}

	void setLogDirectory(const QString &directory)
	{
		logDirectory_ = directory;
		sync();
	}
	void setRecordingHealth(Broadcast read) { recordingHealth_ = std::move(read); }
	using LedgerBackend = std::function<QJsonObject(const QJsonObject &)>;
	void setLedgerBackend(LedgerBackend backend)
	{
		ledger_ = std::move(backend);
		refreshLedgerStatus();
		sync();
	}
	void setRecordingProbeBackend(std::function<QString()> last, std::function<bool()> active)
	{
		lastRecording_ = std::move(last);
		recordingActive_ = std::move(active);
		sync();
	}
	void recordingStarted()
	{
		if (mediaProbe_.busy() || !probeReport_.isEmpty()) {
			probeReport_ = {};
			clear();
			status_->setText("Recording probe retired when recording started.");
		}
		sync();
	}

protected:
	void showEvent(QShowEvent *e) override
	{
		QWidget::showEvent(e);
		refreshCatalog();
		refreshLedgerStatus();
	}
	void hideEvent(QHideEvent *e) override
	{
		monitor_->setChecked(false);
		logReport_ = {};
		probeReport_ = {};
		clear();
		sync();
		QWidget::hideEvent(e);
	}

private:
	void refreshLedgerStatus()
	{
		if (!ledger_ || !ledgerStatus_)
			return;
		if (!runtime_->active()) {
			ledgerStatus_->setText("Settings ledger: runtime unavailable.");
			return;
		}
		const auto data = ledger_(QJsonObject{{QStringLiteral("op"), QStringLiteral("status")}});
		if (data.contains(QStringLiteral("error"))) {
			ledgerStatus_->setText("Settings ledger unavailable: " +
					       data.value(QStringLiteral("error")).toString());
			return;
		}
		const auto machines = data.value(QStringLiteral("machines")).toArray();
		if (machines.isEmpty()) {
			ledgerStatus_->setText("Settings ledger: no baseline captured yet.");
			return;
		}
		const auto row = machines.at(0).toObject();
		const auto latest = row.value(QStringLiteral("latest")).toObject();
		const auto good = row.value(QStringLiteral("lastKnownGood"));
		QString text = "Settings ledger: ";
		if (good.isObject()) {
			const auto entry = good.toObject();
			text += "last proven good " + entry.value(QStringLiteral("capturedAt")).toString() + " (" +
				entry.value(QStringLiteral("classification")).toString() + "); ";
		} else {
			text += "no proven-good snapshot yet; ";
		}
		if (!latest.isEmpty())
			text += "latest " + latest.value(QStringLiteral("capturedAt")).toString() + " (" +
				latest.value(QStringLiteral("classification")).toString() + ")";
		else
			text += "no snapshots";
		ledgerStatus_->setText(text);
	}
	bool ledgerReady() const
	{
		return runtime_->active() && ledger_ && bool(broadcast_) && obs_initialized() && !pending_;
	}
	void captureLedgerBaseline()
	{
		if (!ledgerReady())
			return;
		const auto result =
			ledger_(QJsonObject{{QStringLiteral("op"), QStringLiteral("capture")},
					    {QStringLiteral("reason"), QStringLiteral("inspection-baseline")}});
		if (result.contains(QStringLiteral("error")) || !result.value(QStringLiteral("ok")).toBool()) {
			const auto error = result.value(QStringLiteral("error")).toString();
			ledgerStatus_->setText("Settings ledger capture failed: " +
					       (error.isEmpty() ? QStringLiteral("unknown error") : error));
			return;
		}
		ledgerStatus_->setText("Settings ledger: captured " +
				       result.value(QStringLiteral("classification")).toString() + " at " +
				       result.value(QStringLiteral("capturedAt")).toString());
		sync();
	}
	void checkLedgerDrift()
	{
		if (!ledgerReady())
			return;
		const auto result = ledger_(QJsonObject{{QStringLiteral("op"), QStringLiteral("diff")},
							{QStringLiteral("which"), QStringLiteral("good")}});
		if (result.contains(QStringLiteral("error"))) {
			ledgerStatus_->setText("Settings drift check failed: " +
					       result.value(QStringLiteral("error")).toString());
			return;
		}
		const auto classification = result.value(QStringLiteral("classification")).toString();
		if (classification == QLatin1String("MATCH")) {
			ledgerStatus_->setText("Settings drift: MATCH vs last proven good (" +
					       result.value(QStringLiteral("baselineCapturedAt")).toString() + ").");
			return;
		}
		const auto count = result.value(QStringLiteral("differenceCount")).toInt();
		QStringList paths;
		for (const QJsonValue entry : result.value(QStringLiteral("differences")).toArray()) {
			if (paths.size() >= 3)
				break;
			const auto row = entry.toObject();
			paths.append(row.value(QStringLiteral("path")).toString() + QLatin1Char(' ') +
				     row.value(QStringLiteral("change")).toString());
		}
		ledgerStatus_->setText(QStringLiteral("Settings drift: DRIFT, %1 change(s): %2%3")
					       .arg(count)
					       .arg(paths.join(QStringLiteral(", ")))
					       .arg(count > paths.size() ? QStringLiteral(", ...") : QString()));
	}
	QJsonObject captureProduction() const
	{
		return soma::production_snapshot(broadcast_(), soma::audio_targets(), logReport_,
						 recordingHealth_ ? recordingHealth_() : QJsonObject{}, probeReport_);
	}
	bool canProbe() const
	{
		return runtime_->active() && !pending_ && !mediaProbe_.busy() && isVisible() &&
		       (!recordingActive_ || !recordingActive_());
	}
	void startProbe(const QString &path, const QString &selection)
	{
		if (!canProbe())
			return;
		probeReport_ = {};
		clear();
		probeEpoch_ = epoch_;
		probeSelection_ = selection;
		status_->setText("Probing recording metadata locally…");
		mediaProbe_.start(path);
		sync();
	}
	void chooseRecording()
	{
		if (!canProbe())
			return;
		auto *dialog = new QFileDialog(this, "Select completed recording");
		dialog->setAttribute(Qt::WA_DeleteOnClose);
		dialog->setOption(QFileDialog::DontUseNativeDialog);
		dialog->setFileMode(QFileDialog::ExistingFile);
		dialog->setNameFilter("Recording files (*.mkv *.webm *.mp4 *.mov *.flv *.ts)");
		const auto epoch = epoch_;
		connect(dialog, &QFileDialog::accepted, this, [this, dialog, epoch] {
			if (epoch != epoch_ || !canProbe())
				return;
			const auto files = dialog->selectedFiles();
			if (files.size() == 1)
				startProbe(files.first(), "selected_file");
		});
		dialog->open();
	}
	void readSavedLog(bool previous)
	{
		if (!runtime_->active() || pending_ || !isVisible() || logDirectory_.isEmpty())
			return;
		showLogReport(soma::analyze_obs_saved_log(logDirectory_, previous));
	}
	void openLogDialog()
	{
		if (!runtime_->active() || pending_ || !isVisible())
			return;
		auto *dialog = new QInputDialog(this);
		dialog->setAttribute(Qt::WA_DeleteOnClose);
		dialog->setWindowTitle("Analyze historical OBS log");
		dialog->setLabelText(
			"Paste an OBS log excerpt (up to 262,144 characters).\n"
			"Only fixed diagnostic findings and counts are retained, not raw lines.\n"
			"Findings are included in reviewed whole-production questions.\nClear them or leave Inspect to discard.");
		dialog->setOption(QInputDialog::UsePlainTextEditForTextInput);
		dialog->resize(560, 360);
		const auto epoch = epoch_;
		connect(dialog, &QInputDialog::accepted, this, [this, dialog, epoch] {
			if (epoch != epoch_ || !runtime_->active() || pending_ || !isVisible())
				return;
			showLogReport(soma::analyze_obs_log(dialog->textValue()));
		});
		dialog->open();
	}
	void openLogFileDialog(bool crash = false)
	{
		if (!runtime_->active() || pending_ || !isVisible())
			return;
		auto *dialog =
			new QFileDialog(this, crash ? "Select OBS Windows crash report" : "Select historical OBS log");
		dialog->setAttribute(Qt::WA_DeleteOnClose);
		dialog->setOption(QFileDialog::DontUseNativeDialog);
		dialog->setFileMode(QFileDialog::ExistingFile);
		dialog->setNameFilters({"OBS log files (*.txt *.log)", "All files (*)"});
		if (!logDirectory_.isEmpty()) {
			const auto directory = crash ? QDir(logDirectory_).absoluteFilePath("../crashes")
						     : logDirectory_;
			if (QDir(directory).exists())
				dialog->setDirectory(directory);
		}
		const auto epoch = epoch_;
		connect(dialog, &QFileDialog::accepted, this, [this, dialog, epoch, crash] {
			if (epoch != epoch_ || !runtime_->active() || pending_ || !isVisible())
				return;
			const auto files = dialog->selectedFiles();
			if (files.size() == 1)
				showLogReport(crash ? soma::analyze_obs_crash_file(files.first())
						    : soma::analyze_obs_log_file(files.first()));
		});
		dialog->open();
	}
	void showLogReport(const QJsonObject &report)
	{
		logReport_ = report.value("status") == "analyzed" ? report : QJsonObject{};
		clear();
		preview_->setPlainText(QString::fromUtf8(QJsonDocument(report).toJson(QJsonDocument::Indented)));
		summary_->setPlainText(report.value("kind") == "obs_windows_crash" ? soma::obs_crash_review(report)
										   : soma::obs_log_review(report));
		status_->setText(
			logReport_.isEmpty()
				? "No historical findings attached. No model request."
				: "Historical findings attached to whole-production review. No model request.");
		sync();
	}
	void sampleMetrics()
	{
		if (!isVisible() || !runtime_->active()) {
			monitor_->setChecked(false);
			return;
		}
		const auto state = broadcast_ ? broadcast_()
					      : QJsonObject{{"performance", soma::inspection_performance()}};
		const auto p = state.value("performance").toObject();
		const auto interval = delta_.sample(p, metricClock_.elapsed());
		if (!p.value("video_available").toBool()) {
			metrics_->setText("OBS video diagnostics unavailable");
			return;
		}
		auto num = [&](const char *key, int decimals = 0) {
			auto v = p.value(key);
			return v.isDouble() ? QString::number(v.toDouble(), 'f', decimals) : QString("n/a");
		};
		QString text =
			QStringLiteral(
				"OBS: %1 / %2 fps · %3 ms render\nRender lag: %4 / %5 frames · Video skips: %6 / %7 frames")
				.arg(num("active_fps", 1), num("configured_fps", 1), num("average_render_ms", 2),
				     num("render_lagged_frames"), num("render_total_frames"),
				     num("video_skipped_frames"), num("video_total_frames"));
		for (const auto &key : {QString("stream_output"), QString("record_output")}) {
			auto o = state.value(key).toObject();
			if (o.value("active").toBool())
				text += "\n" + key + ": " +
					(o.value("reconnecting").toBool() ? QString("reconnecting · ") : QString{}) +
					(o.value("dropped_frames").isDouble()
						 ? QString::number(o.value("dropped_frames").toInt())
						 : QString("n/a")) +
					" output-reported drops";
		}
		if (!interval.isEmpty()) {
			auto count = [&](const char *key) {
				auto v = interval.value(key);
				return v.isDouble() ? QString::number(v.toDouble(), 'f', 0) : QString("n/a");
			};
			text += QStringLiteral("\nLast %1 s: %2 render lagged / %3 total; %4 video skipped / %5 total")
					.arg(interval.value("interval_ms").toDouble() / 1000., 0, 'f', 1)
					.arg(count("render_lagged_frames"), count("render_total_frames"),
					     count("video_skipped_frames"), count("video_total_frames"));
		} else
			text += "\nInterval baseline pending";
		if (const auto *r = selected()) {
			const auto health = soma::inspection_provider_health(*r);
			text += "\nSelected provider: ";
			if (health.value("target_missing").toBool())
				text += "target changed or removed";
			else if (!health.value("supported").toBool())
				text += "no compatible diagnostic contract";
			else {
				QStringList fields;
				for (auto *key :
				     {"phase",        "health",   "status",      "loaded",          "running",
				      "successes",    "failures", "hops",        "dropped_samples", "completed",
				      "failed",       "frames",   "last_ms",     "processing_ms",   "inference_ms",
				      "delay_ms",     "progress", "sampleAgeMs", "progressAgeMs",   "recoveryAttempts",
				      "overflowDrops"}) {
					auto v = health.value(key);
					if (v.isString())
						fields << QString(key) + "=" + v.toString();
					else if (v.isDouble())
						fields << QString(key) + "=" + QString::number(v.toDouble(), 'g', 6);
					else if (v.isBool())
						fields << QString(key) + "=" + (v.toBool() ? "yes" : "no");
				}
				if (health.value("contract") == "retro_get_telemetry") {
					const auto worker = health.value("worker").toObject();
					if (worker.isEmpty())
						fields << "no applicable worker sample";
					else {
						fields << worker.value("kind").toString() + " worker (sampled)";
						for (const auto *key :
						     {"submitted", "completed", "dropped", "errors", "pending",
						      "last_processing_ms", "encoded_bitrate_bps", "stale"}) {
							const auto value = worker.value(key);
							if (value.isDouble())
								fields << QString(key) + "=" +
										  QString::number(value.toDouble(), 'g',
												  6);
						}
					}
				}
				if (health.value("queuedUs").isDouble())
					fields << QStringLiteral("queued audio=%1 ms")
							  .arg(health.value("queuedUs").toDouble() / 1000., 0, 'f', 1);
				if (health.contains("buffering")) {
					const auto sample = health.value("buffering").toObject();
					if (sample.value("status") == "observed") {
						fields << QStringLiteral(
								  "observed decoder buffering: %1 episode(s), %2 s since load/seek")
								  .arg(sample.value("episodes").toDouble(), 0, 'f', 0)
								  .arg(sample.value("observedMs").toDouble() / 1000., 0,
								       'f', 1);
						if (sample.contains("currentMs"))
							fields << QStringLiteral("current observed buffering: %1 s")
									  .arg(sample.value("currentMs").toDouble() /
										       1000.,
									       0, 'f', 1);
					} else
						fields << "no fresh decoder buffering observation";
				}
				if (health.contains("playback_sample_fresh") &&
				    !health.value("playback_sample_fresh").toBool())
					fields << "no fresh playback sample";
				text += fields.join(" · ");
				if (!health.value("enabled").toBool())
					text += " · disabled";
				if (health.value("health") == "slow")
					text += " (provider reports long-running inference; not a proven stall)";
			}
		}
		metrics_->setText(text +
				  "\nCumulative host counters and observed intervals; not per-source attribution.");
	}
	const soma::InspectionTarget *selected() const
	{
		auto i = targets_->currentIndex() - 1;
		return i >= 0 && i < rows_.rows.size() ? &rows_.rows.at(i) : nullptr;
	}
	void clear()
	{
		++epoch_;
		mediaProbe_.cancel();
		pending_ = false;
		prepared_.clear();
		preparedProduction_ = false;
		preview_->clear();
		summary_->clear();
		answer_->clear();
		status_->setText("No prepared snapshot.");
	}
	bool valid() const
	{
		return (preparedProduction_ ? !selected() && bool(broadcast_) : selected() != nullptr) &&
		       !prepared_.isEmpty() && age_.isValid() && age_.elapsed() < 30000 && runtime_->active() &&
		       revision_ == provider_->stamp() && provider_->ready() && isVisible();
	}
	void sync()
	{
		provider_->sync();
		const bool active = runtime_->active() && selected();
		const bool production = runtime_->active() && !selected() && bool(broadcast_) && obs_initialized();
		preflight_->setEnabled(runtime_->active() && bool(broadcast_) && obs_initialized() && !pending_);
		captureLedger_->setEnabled(ledgerReady());
		driftLedger_->setEnabled(ledgerReady());
		probeLast_->setEnabled(canProbe() && bool(lastRecording_));
		probeFile_->setEnabled(canProbe());
		clearProbe_->setEnabled(!pending_ && (mediaProbe_.busy() || !probeReport_.isEmpty()));
		clearProbe_->setText(mediaProbe_.busy() ? "Cancel probe" : "Clear probe");
		pasteLog_->setEnabled(runtime_->active() && !pending_);
		openLog_->setEnabled(runtime_->active() && !pending_);
		openCrash_->setEnabled(openLog_->isEnabled());
		latestLog_->setEnabled(runtime_->active() && !pending_ && !logDirectory_.isEmpty());
		previousLog_->setEnabled(latestLog_->isEnabled());
		clearLog_->setEnabled(runtime_->active() && !pending_ && !logReport_.isEmpty());
		clearLog_->setText(
			logReport_.isEmpty() ? "Clear log"
			: logReport_.value("kind") == "obs_windows_crash"
				? "Clear crash"
				: QString("Clear log (%1)").arg(logReport_.value("findings").toArray().size()));
		inspect_->setEnabled(active && !pending_);
		prepare_->setEnabled((active || production) && !pending_ && !question_->text().trimmed().isEmpty() &&
				     provider_->ready());
		send_->setEnabled(valid() && !pending_ && runtime_->canInteract());
		const auto remaining = valid() ? qMax<qint64>(0, 30000 - age_.elapsed()) : 0;
		countdown_->setText(remaining > 0 ? QString("Review expires in %1 s.").arg((remaining + 999) / 1000)
						  : QString{});
		countdown_->setVisible(remaining > 0);
		prepare_->setToolTip(!(active || production)                 ? "Discover and select an OBS target."
				     : pending_                              ? "Wait for the current request."
				     : question_->text().trimmed().isEmpty() ? "Enter a question."
				     : !provider_->ready()                   ? provider_->unavailable()
							   : "Prepare a snapshot for review (Enter).");
		send_->setToolTip(!valid() ? "Prepare a current snapshot for review."
				  : pending_ || !runtime_->canInteract()
					  ? "Wait for the current request."
					  : "Click to submit the reviewed snapshot locally.");
	}
	void capture(bool ask)
	{
		clear();
		const auto *r = selected();
		if (!runtime_->active())
			return;
		if (!r) {
			if (!ask || !broadcast_ || !obs_initialized())
				return;
			const auto snapshot = captureProduction();
			prepared_ = soma::production_prompt(question_->text(), snapshot);
			if (prepared_.isEmpty()) {
				status_->setText("Production snapshot or question exceeds budget.");
				sync();
				return;
			}
			preparedProduction_ = true;
			revision_ = provider_->stamp();
			age_.start();
			preview_->setPlainText(prepared_);
			summary_->setPlainText(soma::production_review(snapshot));
			status_->setText("Review production snapshot. Send within 30 seconds; no live updates.");
			sync();
			return;
		}
		auto snapshot = soma::inspect_target(*r);
		if (!snapshot) {
			status_->setText("Target changed or disappeared. Discover again.");
			sync();
			return;
		}
		const auto broadcast = broadcast_ ? broadcast_() : QJsonObject{};
		if (!ask) {
			preview_->setPlainText(QString::fromUtf8(
				QJsonDocument(QJsonObject{{"snapshot", *snapshot}, {"broadcast", broadcast}})
					.toJson(QJsonDocument::Indented)));
			summary_->setPlainText(soma::inspection_review(
				QJsonObject{{"snapshot", *snapshot}, {"broadcast", broadcast}}));
			status_->setText("Captured now; not live-updating. No model request.");
			sync();
			return;
		}
		prepared_ = soma::inspection_prompt(question_->text(), *snapshot, broadcast);
		if (prepared_.isEmpty()) {
			status_->setText("Snapshot or question exceeds budget.");
			sync();
			return;
		}
		revision_ = provider_->stamp();
		age_.start();
		preview_->setPlainText(prepared_);
		summary_->setPlainText(soma::inspection_review(soma::review_payload(prepared_)));
		status_->setText("Review exact local request. Send within 30 seconds; snapshot is not live.");
		sync();
	}
	void send()
	{
		if (!valid() || (!preparedProduction_ && !soma::inspection_catalog().rows.contains(*selected()))) {
			clear();
			sync();
			return;
		}
		const auto prompt = std::exchange(prepared_, QString{});
		auto epoch = ++epoch_;
		QPointer<SomaInspectionWidget> guard(this);
		pending_ = provider_->submit(
			prompt,
			[guard, epoch](QString text, QString error) {
				if (!guard || guard->epoch_ != epoch || guard->revision_ != guard->provider_->stamp() ||
				    !guard->isVisible())
					return;
				guard->pending_ = false;
				guard->answer_->setPlainText(error.isEmpty() ? text.left(8192) : error);
				guard->status_->setText(
					error.isEmpty() ? "Read-only answer to captured snapshot. Nothing executed."
							: "Local model error.");
				guard->sync();
			},
			512);
		status_->setText(pending_ ? "Reading captured snapshot locally…"
					  : "Model unavailable or busy; prepare again.");
		sync();
	}
	std::shared_ptr<soma::Synapse> runtime_;
	Broadcast broadcast_;
	Broadcast recordingHealth_;
	std::function<QString()> lastRecording_;
	std::function<bool()> recordingActive_;
	soma::RecordingMediaProbe mediaProbe_;
	QJsonObject probeReport_;
	QString probeSelection_;
	uint64_t probeEpoch_ = 0;
	QPushButton *probeLast_, *probeFile_, *clearProbe_;
	soma::InspectionCatalog rows_;
	QComboBox *targets_;
	QLineEdit *question_;
	QLabel *countdown_;
	QPlainTextEdit *preview_, *answer_, *summary_;
	QPushButton *inspect_, *prepare_, *send_, *preflight_;
	QPushButton *captureLedger_, *driftLedger_;
	QLabel *ledgerStatus_;
	LedgerBackend ledger_;
	QPushButton *pasteLog_, *openLog_, *clearLog_, *latestLog_, *previousLog_, *openCrash_;
	QString logDirectory_;
	QJsonObject logReport_;
	QLabel *status_, *metrics_;
	QCheckBox *monitor_;
	QTimer *monitorTimer_;
	QString prepared_;
	QElapsedTimer age_, metricClock_;
	soma::PerformanceDelta delta_;
	uint64_t epoch_ = 0;
	SomaForegroundProvider *provider_;
	SomaForegroundProvider::Stamp revision_{};
	bool pending_ = false, preparedProduction_ = false;
};
