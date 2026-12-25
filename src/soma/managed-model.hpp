#pragma once
#include "local-media.hpp"
#include "embedding-space.hpp"
#include "security.hpp"
#include "state-listeners.hpp"
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkProxy>
#include <QNetworkReply>
#include <QPointer>
#include <QProcess>
#include <QRandomGenerator>
#include <QTcpServer>
#include <QTemporaryDir>
#include <QTimer>
#include <functional>
#include <memory>
#include <optional>
#ifdef __linux__
#include "interop/gpu-init-admission.hpp"
#endif

namespace soma {
// Control-thread owner of one explicitly launched, authenticated local server.
// No downloads, shells, process enumeration, or signals to unowned processes.
class ManagedModel final : public QObject {
public:
	Q_DISABLE_COPY_MOVE(ManagedModel);
	struct Config {
		QString executable, modelPath;
		int gpuLayers = 0, context = 2048, threads = 4;
		bool noThinking = false;
		bool embedding = false;
		QString projectorPath;
		QString mtpDraftPath;
		int imageMaxTokens = 0;
		int mtpDraftMax = 3;
		bool selfSpec = false;
		QString embeddingPooling = "mean";
	};
	static bool validEmbeddingPooling(bool embedding, const QString &pooling)
	{
		return pooling == "mean" || (embedding && (pooling == "last" || pooling == "cls"));
	}
	struct Target {
		quint16 port;
		QString model, key;
		bool projectorConfigured = false;
		MediaCapabilities media;
	};
	ManagedModel()
	{
		network_.setProxy(QNetworkProxy::NoProxy);
		poll_.setInterval(250);
		kill_.setSingleShot(true);
		connect(&poll_, &QTimer::timeout, this, [this] { probe(); });
		connect(&kill_, &QTimer::timeout, this, [this] {
			if (process_.state() != QProcess::NotRunning)
				process_.kill();
		});
		connect(&process_, &QProcess::readyReadStandardOutput, this,
			[this] { process_.readAllStandardOutput(); });
		connect(&process_, &QProcess::readyReadStandardError, this, [this] {
			auto chunk = QString::fromUtf8(process_.readAllStandardError());
			chunk = redact_path(redact_secrets(chunk), secret_ ? secret_->path() : QString{});
			if (!key_.isEmpty())
				chunk.replace(key_, QStringLiteral("[redacted]"));
			stderrTail_ += chunk.toUtf8();
			if (stderrTail_.size() > 2048)
				stderrTail_.remove(0, stderrTail_.size() - 2048);
		});
		connect(&process_, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
			if (error == QProcess::FailedToStart)
				finish("Could not start the selected executable.");
		});
		connect(&process_, qOverload<int, QProcess::ExitStatus>(&QProcess::finished), this,
			[this](int code, QProcess::ExitStatus exit) {
				finish(stopping_ ? (terminalReason_.isEmpty() ? QStringLiteral("Stopped")
									      : terminalReason_)
						 : QStringLiteral("Server exited (%1, %2)")
							   .arg(code)
							   .arg(exit == QProcess::CrashExit ? "crash" : "exit"));
			});
	}
	~ManagedModel() override { shutdown(); }
	bool running() const { return process_.state() != QProcess::NotRunning; }
	qint64 ownedProcessId() const { return process_.processId(); }
	bool ready() const { return ready_ && running() && !stopping_; }
	QString status() const { return status_; }
	QString lastErrorSummary() const
	{
		return ready() || running() ? QString{} : QString::fromUtf8(stderrTail_).trimmed();
	}
	QString mediaStatus() const { return projectorConfigured_ && ready() ? media_.label() : QString{}; }
	bool gpuRequested() const { return running() && gpuLayers_ > 0; }
	uint64_t revision() const { return revision_; }
	uint64_t successfulHealthChecks() const { return healthChecks_; }
	std::optional<Target> target() const
	{
		if (!ready())
			return {};
		return Target{port_, alias_, key_, projectorConfigured_, media_};
	}
	std::optional<EmbeddingSpace> embeddingSpace() const
	{
		if (!ready() || alias_ != "soma-embedding" || !space_.current())
			return {};
		return space_;
	}
	std::function<void()> onLost;
	StateListenerSet &listeners() { return listeners_; }
	// Caller-owned idle predicate: do not infer endpoint failure from a busy
	// single-slot model. The health probe itself never starts inference.
	std::function<bool()> healthIdle;
	// Optional synchronous admission check after the shared cold-start lease.
	bool start(const Config &config, const std::function<QString()> &checkCapacity = {},
		   [[maybe_unused]] bool coordinateGpu = false)
	{
		if (closed_ || running() || secret_)
			return false;
		StateListenerNotification notification(listeners_);
		stderrTail_.clear();
		if (!validEmbeddingPooling(config.embedding, config.embeddingPooling)) {
			status_ = "Choose mean, last-token or CLS pooling for an embedding model.";
			return false;
		}
		if (config.mtpDraftMax < 1 || config.mtpDraftMax > 64) {
			status_ = "Draft token budget must be from 1 to 64.";
			return false;
		}
		if (config.selfSpec && config.embedding) {
			status_ = "Self-speculative drafting requires a generation role.";
			return false;
		}
		if (config.selfSpec && !config.mtpDraftPath.isEmpty()) {
			status_ = "Choose either an MTP drafter or self-speculative drafting, not both.";
			return false;
		}
		const QFileInfo executable(config.executable), model(config.modelPath);
		QFile weights(model.absoluteFilePath());
		if (!executable.isAbsolute() || !executable.isFile() || !executable.isExecutable() ||
		    !model.isAbsolute() || !model.isFile() || !weights.open(QIODevice::ReadOnly) ||
		    weights.read(4) != "GGUF" || config.gpuLayers < 0 || config.gpuLayers > 999 ||
		    config.context < 512 || config.context > 32768 || config.threads < 1 || config.threads > 64) {
			status_ = "Select an executable and readable GGUF; check resource limits.";
			return false;
		}
		weights.close();
		if (!config.projectorPath.isEmpty()) {
			const QFileInfo projector(config.projectorPath);
			QFile file(projector.absoluteFilePath());
			if (!projector.isAbsolute() || !projector.isFile() ||
			    projector.canonicalFilePath() == model.canonicalFilePath() ||
			    !file.open(QIODevice::ReadOnly) || file.read(4) != "GGUF") {
				status_ = "Select a separate readable GGUF projector for the selected model.";
				return false;
			}
		}
		if (config.imageMaxTokens != 0 &&
		    (config.projectorPath.isEmpty() || config.imageMaxTokens < 70 || config.imageMaxTokens > 1120)) {
			status_ =
				"Image token budget requires a projector and a value from 70 to 1120, or zero for model default.";
			return false;
		}
		if (!config.mtpDraftPath.isEmpty()) {
			const QFileInfo draft(config.mtpDraftPath);
			QFile file(draft.absoluteFilePath());
			if (config.embedding || !draft.isAbsolute() || !draft.isFile() ||
			    draft.canonicalFilePath() == model.canonicalFilePath() ||
			    (!config.projectorPath.isEmpty() &&
			     draft.canonicalFilePath() == QFileInfo(config.projectorPath).canonicalFilePath()) ||
			    !file.open(QIODevice::ReadOnly) || file.read(4) != "GGUF") {
				status_ = "MTP requires a separate readable matching GGUF drafter for generation.";
				return false;
			}
		}
		QTcpServer reservation;
		if (!reservation.listen(QHostAddress::LocalHost)) {
			status_ = "No loopback port available.";
			return false;
		}
		port_ = reservation.serverPort();
		auto dir = std::make_unique<QTemporaryDir>();
		if (!dir->isValid()) {
			status_ = "Cannot create private runtime directory.";
			return false;
		}
		QFile token(dir->filePath("key"));
		QByteArray key;
		for (int i = 0; i < 8; ++i)
			key += QByteArray::number(QRandomGenerator::system()->generate(), 16).rightJustified(8, '0');
		if (!token.open(QIODevice::WriteOnly | QIODevice::NewOnly) ||
		    !token.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner) ||
		    token.write(key + '\n') != key.size() + 1 || !token.flush()) {
			status_ = "Cannot create session authentication file.";
			return false;
		}
		token.close();
#ifdef __linux__
		// Same private per-user inode as Sight and Sound. This only gates
		// cold startup, never steady inference or an audio/render callback.
		if (config.gpuLayers > 0 || coordinateGpu) {
			const auto pressure = audioObserver_.try_pressure(true);
			if (pressure != lll_gpu_init::Admission::acquired) {
				status_ = pressure == lll_gpu_init::Admission::busy
						  ? "Audio GPU pressure active; retry GPU startup later."
						  : "Shared audio-pressure lock unavailable.";
				return false;
			}
			const auto admission = coldLease_.try_acquire();
			if (admission != lll_gpu_init::Admission::acquired) {
				audioObserver_.release();
				status_ = QString::fromUtf8(lll_gpu_init::error(admission));
				return false;
			}
			// Do not block future audio pressure publication throughout loading.
			audioObserver_.release();
		}
#endif
		if (checkCapacity) {
			const auto reason = checkCapacity();
			if (!reason.isEmpty()) {
#ifdef __linux__
				coldLease_.release();
#endif
				status_ = reason;
				return false;
			}
		}
		space_ = {};
		if (config.embedding) {
			space_.files = {ArtifactStamp::read(executable.absoluteFilePath()),
					ArtifactStamp::read(model.absoluteFilePath())};
			if (!config.projectorPath.isEmpty())
				space_.files.append(
					ArtifactStamp::read(QFileInfo(config.projectorPath).absoluteFilePath()));
			space_.options = QString("raw-v1;%1;ctx=%2;gpu=%3;threads=%4;image=%5;projector=%6")
						 .arg(config.embeddingPooling)
						 .arg(config.context)
						 .arg(config.gpuLayers)
						 .arg(config.threads)
						 .arg(config.imageMaxTokens)
						 .arg(!config.projectorPath.isEmpty());
		}
		key_ = QString::fromLatin1(key);
		alias_ = config.embedding ? "soma-embedding" : "soma-managed";
		gpuLayers_ = config.gpuLayers;
		projectorConfigured_ = !config.projectorPath.isEmpty();
		media_ = {};
		secret_ = std::move(dir);
		QStringList arguments{"--host",
				      "127.0.0.1",
				      "--port",
				      QString::number(port_),
				      "--api-key-file",
				      token.fileName(),
				      "-m",
				      model.absoluteFilePath(),
				      "--alias",
				      alias_,
				      "--parallel",
				      "1",
				      "-ngl",
				      QString::number(config.gpuLayers),
				      "-c",
				      QString::number(config.context),
				      "--threads",
				      QString::number(config.threads)};
		if (config.embedding)
			arguments << "--embedding" << "--pooling" << config.embeddingPooling;
		else if (config.noThinking)
			arguments << "--reasoning" << "off" << "--reasoning-budget" << "0";
		if (!config.projectorPath.isEmpty()) {
			arguments << "--mmproj" << QFileInfo(config.projectorPath).absoluteFilePath();
			if (!config.gpuLayers)
				arguments << "--no-mmproj-offload";
		}
		if (config.imageMaxTokens > 0)
			arguments << "--image-max-tokens" << QString::number(config.imageMaxTokens);
		if (config.selfSpec) {
			arguments << "--spec-type" << "ngram-simple" << "--spec-ngram-simple-size-m"
				  << QString::number(config.mtpDraftMax);
		} else if (!config.mtpDraftPath.isEmpty()) {
			arguments << "--spec-type" << "draft-mtp" << "--spec-draft-model"
				  << QFileInfo(config.mtpDraftPath).absoluteFilePath() << "--spec-draft-n-max"
				  << QString::number(config.mtpDraftMax) << "--spec-draft-ngl"
				  << QString::number(config.gpuLayers);
		}

		// Explicit resource and endpoint settings must not be overridden by
		// inherited llama-server flags. Preserve CUDA device selection and loader paths.
		auto env = QProcessEnvironment::systemEnvironment();
		for (const auto &name : env.keys())
			if (name.startsWith("LLAMA_ARG_") || name == "LLAMA_API_KEY" || name == "LLAMA_CACHE")
				env.remove(name);
		process_.setProcessEnvironment(env);
		process_.setProgram(executable.absoluteFilePath());
		process_.setArguments(arguments);
		process_.setWorkingDirectory(executable.absolutePath());
		stopping_ = false;
		everReady_ = false;
		healthFailures_ = 0;
		healthChecks_ = 0;
		terminalReason_.clear();
		poll_.setInterval(250);
		status_ = "Starting local model (waiting for authenticated readiness)…";
		age_.start();
		reservation.close(); // Best-effort reservation; verify the authenticated model alias.
		process_.start();
		if (secret_)
			poll_.start();
		return true;
	}
	void stop()
	{
		if (!running())
			return;
		StateListenerNotification notification(listeners_);
		stopping_ = true;
		stderrTail_.clear();
		invalidate();
		status_ = "Stopping owned server…";
		process_.terminate();
		kill_.start(2000);
	}
	void shutdown()
	{
		if (closed_)
			return;
		StateListenerNotification notification(listeners_);
		closed_ = true;
		onLost = {};
		stop();
		if (running()) {
			process_.kill();
			process_.waitForFinished(3000); // teardown only, not an OBS callback hot path
		}
		if (!running())
			finish("Stopped");
		else
			status_ = "Stopping owned server; admission retained until exit.";
	}

private:
	void invalidate()
	{
		const bool wasReady = ready_;
		ready_ = false;
		if (wasReady)
			++revision_;
		poll_.stop();
		if (auto *reply = probe_.data()) {
			probe_.clear();
			reply->disconnect(this);
			reply->abort();
			reply->deleteLater();
		}
		if (wasReady && onLost)
			onLost();
	}
	void finish(const QString &status)
	{
		StateListenerNotification notification(listeners_);
		invalidate();
		kill_.stop();
		zeroize(key_);
		port_ = 0;
		secret_.reset();
#ifdef __linux__
		coldLease_.release();
#endif
		if (stopping_)
			stderrTail_.clear();
		stopping_ = false;
		status_ = status;
	}
	void probe()
	{
		if (stopping_ || !running())
			return;
		if (!everReady_ && age_.elapsed() >= 60000) {
			terminalReason_ = "Model startup timed out.";
			stop();
			status_ = terminalReason_;
			return;
		}
		if (probe_ || (everReady_ && healthIdle && !healthIdle()))
			return;
		QNetworkRequest request(QUrl(QStringLiteral("http://127.0.0.1:%1/v1/models").arg(port_)));
		request.setRawHeader("Authorization", "Bearer " + key_.toUtf8());
		request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
		request.setTransferTimeout(1500);
		auto *reply = network_.get(request);
		probe_ = reply;
		reply->setReadBufferSize(65537);
		connect(reply, &QNetworkReply::readyRead, this, [reply] {
			if (reply->bytesAvailable() > 65536)
				reply->abort();
		});
		connect(reply, &QNetworkReply::finished, this, [this, reply] {
			if (probe_ != reply)
				return;
			const auto previousStatus = status_;
			const bool previousReady = ready_;
			probe_.clear();
			const bool ok = reply->error() == QNetworkReply::NoError &&
					reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt() == 200 &&
					reply->bytesAvailable() <= 65536;
			const auto body = ok ? QJsonDocument::fromJson(reply->readAll()).object() : QJsonObject{};
			reply->deleteLater();
			if (!running() || stopping_)
				return;
			bool healthy = false;
			MediaCapabilities declared;
			for (const auto entry : body.value("data").toArray())
				if (entry.toObject().value("id").toString() == alias_) {
					healthy = true;
					declared = MediaCapabilities::fromModel(entry.toObject());
					break;
				}
			// An interactive request may have started after we sent the probe.
			// Discard this sample rather than count a busy server as unhealthy.
			if (everReady_ && healthIdle && !healthIdle()) {
				healthFailures_ = 0;
				return;
			}
			if (healthy) {
				++healthChecks_;
				media_ = declared;
				healthFailures_ = 0;
				if (!ready_) {
#ifdef __linux__
					coldLease_.release();
#endif
					ready_ = true;
					everReady_ = true;
					++revision_;
					poll_.setInterval(2000);
					status_ = "Local model ready";
				}
			} else if (everReady_ && ready_) {
				if (++healthFailures_ >= 3) {
					ready_ = false;
					++revision_;
					status_ =
						"Local model unavailable (authenticated health check failed); waiting for recovery or Stop.";
					if (onLost)
						onLost();
				} else {
					status_ = QStringLiteral("Local model ready; health check failed (%1/3)")
							  .arg(healthFailures_);
				}
			} else if (everReady_) {
				status_ =
					"Local model unavailable (authenticated health check failed); waiting for recovery or Stop.";
			}
			if (healthy && ready_)
				status_ = "Local model ready";
			if (status_ != previousStatus || ready_ != previousReady)
				listeners_.notify();
		});
	}
#ifdef __linux__
	lll_gpu_init::Lease coldLease_, audioObserver_;
#endif
	QProcess process_;
	QNetworkAccessManager network_;
	QPointer<QNetworkReply> probe_;
	QTimer poll_, kill_;
	QElapsedTimer age_;
	std::unique_ptr<QTemporaryDir> secret_;
	int gpuLayers_ = 0;
	QString alias_, key_, terminalReason_, status_ = "Stopped";
	QByteArray stderrTail_;
	StateListenerSet listeners_;
	int healthFailures_ = 0;
	bool everReady_ = false, projectorConfigured_ = false;
	MediaCapabilities media_;
	EmbeddingSpace space_;
	quint16 port_ = 0;
	uint64_t revision_ = 0, healthChecks_ = 0;
	bool ready_ = false, stopping_ = false, closed_ = false;
};
} // namespace soma
