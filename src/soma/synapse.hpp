#pragma once
#include "context.hpp"
#include "llama-client.hpp"
#include "local-speech-client.hpp"
#include "memory-client.hpp"
#include "peer-inference.hpp"
#include "managed-model.hpp"
#include "cost-profile-library.hpp"
#include "local-index-binding.hpp"
#include "local-recall.hpp"
#include "state-listeners.hpp"
#include "model-profiles.hpp"
#include "agent-profiles.hpp"
#include "domain-skills.hpp"
#include "saved-workflows.hpp"
#include "stream-client.hpp"
#include <QJsonArray>
#include <QObject>
#include <QTimer>
#include "interop/render_pressure_v1.hpp"

namespace soma {
// Session-only snapshot of the existing Connections fields. Credentials
// are transport data, never model prompt or UI receipt data.
struct ExternalGenerationTarget {
	quint16 port;
	QString model, key;
	uint64_t revision;
};
// Owned by the plugin on the Qt control thread. No calls from render/audio
// callbacks. Independent lanes are bounded to one pending request each.
class Synapse final : public QObject {
public:
	Q_DISABLE_COPY_MOVE(Synapse);
	using Read = std::function<std::optional<Observation>(Family, const Endpoint &)>;
	using ReadRenderPressure = std::function<bool()>;
	static bool renderBudgetPressed(uint64_t averageNs, uint32_t fpsNum, uint32_t fpsDen)
	{
		const auto sample = synapse::RenderPressure::from(averageNs, fpsNum, fpsDen);
		return sample && sample->pressed();
	}
	explicit Synapse(Read read, QString profileFile = {}, QString agentFile = {},
			 ReadRenderPressure renderPressure = {}, std::function<GpuCapacity()> capacity = {})
		: read_(std::move(read)),
		  renderPressure_(std::move(renderPressure)),
		  profiles_(profileFile),
		  costProfile_(profileFile.isEmpty()
				       ? QString{}
				       : QFileInfo(profileFile).absolutePath() + "/model-cost-profile.json"),
		  gpuCapacity_(std::move(capacity)),
		  agents_(std::move(agentFile)),
		  skills_(profileFile.isEmpty() ? QString{}
						: QFileInfo(profileFile).absolutePath() + "/agent-skills.json"),
		  workflows_(profileFile.isEmpty() ? QString{}
						   : QFileInfo(profileFile).absolutePath() + "/workflows.json"),
		  localIndex_(embedding_, profileFile.isEmpty()
						  ? QString{}
						  : QFileInfo(profileFile).absolutePath() + "/managed-memory")
	{
		connect(&timer_, &QTimer::timeout, this, [this] { poll(); });
		pressureTimer_.setInterval(250);
		connect(&pressureTimer_, &QTimer::timeout, this, [this] {
			if (suggestionBusy()) {
				const auto reason = suggestionPressure();
				if (!reason.isEmpty())
					retireSuggestion("Suggestion retired: " + reason);
			}
		});
		managed_.healthIdle = [this] {
			return !chatBusy() && !peer_.busy();
		};
		embedding_.healthIdle = [this] {
			return !embeddingBusy();
		};
		profiles_.load();
		agents_.load();
		skills_.load();
		workflows_.load();
		managedListener_ = managed_.listeners().add([this] { listeners_.notify(); });
		embeddingListener_ = embedding_.listeners().add([this] { listeners_.notify(); });
		profileListener_ = profiles_.listeners().add([this] { listeners_.notify(); });
		embedding_.onLost = [this] {
			embedClient_.cancel();
			auto cb = std::move(embedCompletion_);
			embedCompletion_ = {};
			if (cb)
				cb({}, "Managed embedding model unavailable.");
		};
		managed_.onLost = [this] {
			if (speechCompletion_) {
				speech_.cancel();
				auto completion = std::exchange(speechCompletion_, {});
				completion({}, "Managed speech model unavailable.");
			}
			if (managedPeer_) {
				peer_.revoke();
				managedPeer_ = false;
			}
			if (managedCompletion_) {
				background_ = false;
				pressureTimer_.stop();
				llama_.cancel();
				stream_.cancel();
				auto completion = std::move(managedCompletion_);
				managedCompletion_ = {};
				completion({}, "Managed model unavailable.");
			}
		};
	}
	~Synapse() override { shutdown(); }
	bool active() const { return active_; }
	bool running() const { return timer_.isActive(); }
	uint64_t contextRevision() const { return revision_; }
	const std::optional<Endpoint> &sightSelection() const { return sight_; }
	const std::optional<Endpoint> &soundSelection() const { return sound_; }
	const QString &status() const { return status_; }
	std::function<void()> onChanged, onInvalidated;
	StateListenerSet &listeners() { return listeners_; }
	bool startPerception(std::optional<Endpoint> sight, std::optional<Endpoint> sound)
	{
		if (!active_ || running() || !read_ || (!sight && !sound))
			return false;
		const auto valid = [](const Endpoint &e) {
			return !e.channel.empty() && e.channel.size() <= 160 && e.enabled && !e.ambiguous;
		};
		if ((sight && (!valid(*sight) || !tracking_kind(sight->kind))) ||
		    (sound && (!valid(*sound) || (sound->kind != "transcript" && sound->kind != "classification"))))
			return false;
		window_.clear();
		sight_ = std::move(sight);
		sound_ = std::move(sound);
		timer_.start(1000);
		invalidate();
		poll();
		return true;
	}
	void stopPerception()
	{
		timer_.stop();
		window_.clear();
		sight_.reset();
		sound_.reset();
		status_.clear();
		invalidate();
		notifyChanged();
	}
	QJsonArray evidence()
	{
		QJsonArray result;
		const auto now = ContextWindow::Clock::now();
		const auto &entries = window_.recent(now);
		for (auto it = entries.rbegin(); it != entries.rend(); ++it) {
			const auto age =
				std::chrono::duration_cast<std::chrono::milliseconds>(now - it->observed_at).count();
			if (age >= 15000)
				continue;
			const auto &o = it->observation;
			result.append(QJsonObject{{"family", o.family == Family::Sight ? "Sight" : "Sound"},
						  {"channel", QString::fromStdString(o.channel)},
						  {"kind", QString::fromStdString(o.kind)},
						  {"sequence", QString::number(o.sequence)},
						  {"receipt_age_ms", static_cast<qint64>(age)},
						  {"text", QString::fromStdString(o.text)}});
		}
		return result;
	}
	// Read only existing producer procedures, on the control thread. An
	// independent Soma subscription is not required. No model or capture starts.
	void setVisualReader(std::function<QJsonObject()> reader) { visualRead_ = std::move(reader); }
	void visualSelectionChanged() { invalidate(); }
	QJsonObject readPerception(const QString &family, const std::function<Perception()> &discover)
	{
		if (family == "Visual")
			return active_ && visualRead_ ? visualRead_()
						      : QJsonObject{{"family", family},
								    {"status", "unavailable"},
								    {"observations", QJsonArray{}}};
		QJsonArray rows;
		bool truncated = false;
		const auto requested = [&](Family f) {
			return family == "Both" || family == (f == Family::Sight ? "Sight" : "Sound");
		};
		if (!active_ || !read_ || !discover)
			return {{"family", family}, {"status", "unavailable"}, {"observations", rows}};
		const auto inventory = discover();
		const auto sample = [&](Family f, const Inventory &available, const std::optional<Endpoint> &selected) {
			if (!requested(f) || !available.valid)
				return;
			int count = 0;
			for (const auto &endpoint : available.rows) {
				if (!endpoint.enabled || endpoint.ambiguous ||
				    (selected &&
				     (endpoint.channel != selected->channel || endpoint.kind != selected->kind)) ||
				    (f == Family::Sound && endpoint.kind != "transcript" &&
				     endpoint.kind != "classification"))
					continue;
				if (count++ >= 8) {
					truncated = true;
					break;
				}
				const auto o = read_(f, endpoint);
				if (!o || o->family != f || o->channel != endpoint.channel ||
				    o->kind != endpoint.kind || !o->sequence)
					continue;
				const auto text = QString::fromStdString(o->text);
				auto candidate = rows;
				candidate.append(QJsonObject{
					{"family", f == Family::Sight ? "Sight" : "Sound"},
					{"channel", QString::fromStdString(o->channel)},
					{"kind", QString::fromStdString(o->kind)},
					{"sequence", QString::number(o->sequence)},
					{"text", text},
					{"freshness", f == Family::Sight ? "producer accepted max_age_ms=750"
									 : "latest producer value; age unknown"}});
				if (QJsonDocument(candidate).toJson(QJsonDocument::Compact).size() > 6800) {
					truncated = true;
					continue;
				}
				rows = candidate;
			}
		};
		sample(Family::Sight, inventory.sight, sight_);
		sample(Family::Sound, inventory.sound, sound_);
		return {{"family", family},
			{"status", rows.isEmpty() ? "unavailable" : "received"},
			{"observations", rows},
			{"truncated", truncated}};
	}
	bool chatBusy() const { return llama_.busy() || stream_.busy() || speech_.busy(); }
	uint64_t chatRevision() const { return chatRevision_; }
	bool suggestionBusy() const { return background_ && llama_.busy(); }
	bool canInteract() const { return active_ && !peer_.busy() && (!chatBusy() || suggestionBusy()); }
	bool canSuggest() const
	{
		return active_ && managed_.ready() && !peer_.busy() && !chatBusy() && suggestionResourcesAvailable();
	}
	QString dispatchStatus() const
	{
		if (suggestionBusy())
			return "Automatic suggestion (interactive work takes priority)";
		if (peer_.busy())
			return "Peer inference";
		if (chatBusy())
			return "Interactive inference";
		const auto reason = suggestionPressure();
		if (!reason.isEmpty())
			return "Automatic suggestions deferred: " + reason;
		return "Inference idle";
	}
	void cancelSuggestion() { retireSuggestion("Suggestion retired."); }
	bool suggestManagedMessages(const QJsonArray &messages, LlamaClient::Completion completion, int maxTokens = 128)
	{
		if (!canSuggest() || !completion || maxTokens < 1 || maxTokens > 128)
			return false;
		return startManagedChat(messages, std::move(completion), maxTokens, true);
	}
	bool retrievalBusy() const { return retrieval_.busy(); }
	bool memoryBusy() const { return memory_.busy(); }
	bool chat(quint16 port, const QString &model, const QString &prompt, LlamaClient::Completion cb,
		  const QString &key, int maxTokens = 256, bool jsonObject = false)
	{
		return chatExternalMessages({port, model, key, 0},
					    QJsonArray{QJsonObject{{"role", "user"}, {"content", prompt}}},
					    std::move(cb), maxTokens, jsonObject);
	}
	bool chatExternalMessages(const ExternalGenerationTarget &target, const QJsonArray &messages,
				  LlamaClient::Completion cb, int maxTokens = 256, bool jsonObject = false)
	{
		const auto &[port, model, key, revision] = target;
		if (!canInteract() || !cb || !LlamaClient::validRequest(port, model, messages, key, maxTokens))
			return false;
		retireSuggestion("Suggestion yielded to interactive request.");
		const bool accepted = llama_.chatMessages(port, model, messages, withNotifications(std::move(cb)), key,
							  maxTokens, jsonObject);
		if (accepted) {
			++chatRevision_;
			notifyChanged();
		}
		return accepted;
	}
	bool retrieve(quint16 port, const QString &key, const QString &collection, const QString &query,
		      MemoryClient::Completion cb)
	{
		return active_ && retrieval_.search(port, key, collection, query, withNotifications(std::move(cb)));
	}
	bool create(quint16 port, const QString &key, const QString &collection, MemoryClient::Completion cb)
	{
		return active_ && memory_.create(port, key, collection, withNotifications(std::move(cb)));
	}
	bool ingest(quint16 port, const QString &key, const QString &collection, const QString &text,
		    const QString &source, MemoryClient::Completion cb)
	{
		return active_ && memory_.ingest(port, key, collection, text, source, withNotifications(std::move(cb)));
	}
	bool search(quint16 port, const QString &key, const QString &collection, const QString &query,
		    MemoryClient::Completion cb)
	{
		return active_ && memory_.search(port, key, collection, query, withNotifications(std::move(cb)));
	}
	ManagedModel &managed() { return managed_; }
	ModelProfiles &profiles() { return profiles_; }
	AgentProfiles &agents() { return agents_; }
	DomainSkills &skills() { return skills_; }
	SavedWorkflows &workflows() { return workflows_; }
	ManagedModel &embeddingModel() { return embedding_; }
	LocalIndexBinding &localIndex() { return localIndex_; }
	QString modelAdmissionStatus() const { return modelAdmissionStatus_; }
	bool hasCostProfile() const { return costProfile_.exists(); }
	int costProfileCount() const { return costProfile_.count(); }
	QString importCostProfile(const QString &path, const ManagedModel::Config &config)
	{
		return costProfile_.importReceipt(readCostReceipt(path), config,
						  gpuCapacity_ ? gpuCapacity_() : readGpuCapacity());
	}
	bool clearCostProfile() { return costProfile_.clear(); }
	QVector<CostProfileLibrary::Alternative> calibratedAlternatives(const ManagedModel::Config &config) const
	{
		if (!active_ || config.embedding || managed_.running() || !costProfile_.exists())
			return {};
		return costProfile_.alternatives(config, gpuCapacity_ ? gpuCapacity_() : readGpuCapacity(),
						 embedding_.gpuRequested());
	}
	bool startManaged(const ManagedModel::Config &config)
	{
		modelAdmissionStatus_.clear();
		if (!active_)
			return false;
		auto &selected = config.embedding ? embedding_ : managed_;
		auto &other = config.embedding ? managed_ : embedding_;
		if (config.gpuLayers > 0 && other.gpuRequested()) {
			modelAdmissionStatus_ =
				"Another managed GPU model is running. Stop it or explicitly choose CPU.";
			return false;
		}
		// Zero requested layers can still allocate GPU memory. Join the same
		// cold-start protocol if an exact local calibration establishes it.
		// Uncalibrated CPU starts retain their previous independent behavior.
		const auto capacity = [this] {
			return gpuCapacity_ ? gpuCapacity_() : readGpuCapacity();
		};
		const bool calibrated = costProfile_.exists() && !selected.running();
		const bool coordinateGpu = calibrated && config.gpuLayers == 0 &&
					   costProfile_.gate(config, capacity()).matched;
		return selected.start(
			config,
			[&, this]() -> QString {
				if (calibrated) {
					// Read fresh capacity while the shared lease is held on Linux,
					// so another cooperating cold loader cannot start in the gap.
					const auto gate = costProfile_.gate(config, capacity());
					if (gate.denied)
						modelAdmissionStatus_ = gate.reason;
				}
				return modelAdmissionStatus_;
			},
			coordinateGpu);
	}
	void stopEmbedding() { embedding_.stop(); }
	bool embeddingBusy() const { return embedClient_.busy(); }
	void cancelEmbedding()
	{
		embedClient_.cancel();
		embedCompletion_ = {};
		notifyChanged();
	}
	bool embedManaged(const QString &text, MemoryClient::Completion completion)
	{
		auto target = embedding_.target();
		if (!active_ || !target || !completion || embeddingBusy())
			return false;
		embedCompletion_ = withNotifications(std::move(completion));
		if (embedClient_.embed(target->port, target->key, target->model, text,
				       [this](QJsonObject result, QString error) {
					       auto cb = std::move(embedCompletion_);
					       embedCompletion_ = {};
					       if (cb)
						       cb(result, error);
				       }))
			return true;
		embedCompletion_ = {};
		return false;
	}
	bool embedManagedMedia(const QString &mime, const QByteArray &bytes, MemoryClient::Completion completion)
	{
		auto target = embedding_.target();
		if (!active_ || !target || !target->projectorConfigured || !target->media.permits(mime) ||
		    !completion || embeddingBusy())
			return false;
		embedCompletion_ = withNotifications(std::move(completion));
		if (embedClient_.embedMedia(target->port, target->key, target->model, mime, bytes,
					    [this](QJsonObject result, QString error) {
						    auto cb = std::move(embedCompletion_);
						    embedCompletion_ = {};
						    if (cb)
							    cb(result, error);
					    }))
			return true;
		embedCompletion_ = {};
		return false;
	}
	// Explicit persistent writes and queries share the managed embedding lane.
	// A late result cannot enter another model's index after a revision change.
	bool storeLocal(const QString &mime, const QString &source, const QString &note, const QByteArray &media,
			MemoryClient::Completion cb)
	{
		const auto space = localIndex_.identity();
		const auto rev = embedding_.revision();
		const auto binding = localIndex_.bindingRevision();
		if (space.isEmpty() || !cb || source.trimmed().isEmpty() || source.toUtf8().size() > 1024 ||
		    note.trimmed().isEmpty() || note.toUtf8().size() > 8192 || source.contains(QChar(0)) ||
		    note.contains(QChar(0)) ||
		    (mime == "text" ? !media.isEmpty() : local_media_part(mime, media).isEmpty()))
			return false;
		auto complete = [this, space, rev, binding, mime, source, note, cb = std::move(cb)](QJsonObject r,
												    QString error) {
			if (!error.isEmpty()) {
				cb({}, error);
				return;
			}
			struct Result {
				QString id, error;
			};
			auto result = std::make_shared<Result>();
			localIndex_.runIndex(
				[result, mime, source, note, vector = VectorIndex::vector(r)](VectorIndex &index) {
					result->id = index.put(mime, source, note, vector);
					result->error = index.error();
				},
				[this, space, rev, binding, cb = std::move(cb), result](bool current,
											QString error) mutable {
					if (!current || embedding_.revision() != rev ||
					    localIndex_.identity() != space ||
					    localIndex_.bindingRevision() != binding) {
						cb({},
						   error.isEmpty()
							   ? QStringLiteral("Embedding space changed; nothing stored.")
							   : error);
						return;
					}
					cb(result->id.isEmpty() ? QJsonObject{}
								: QJsonObject{{"id", result->id}, {"space", space}},
					   result->id.isEmpty() ? result->error : QString{});
				});
		};
		return mime == "text" ? embedManaged(note, std::move(complete))
				      : embedManagedMedia(mime, media, std::move(complete));
	}
	bool searchLocal(const QString &query, MemoryClient::Completion cb)
	{
		const auto space = localIndex_.identity();
		const auto rev = embedding_.revision();
		const auto binding = localIndex_.bindingRevision();
		if (space.isEmpty() || !cb || query.trimmed().isEmpty() || query.toUtf8().size() > 8192 ||
		    query.contains(QChar(0)))
			return false;
		return embedManaged(query, [this, space, rev, binding, query, cb = std::move(cb)](QJsonObject r,
												  QString error) {
			if (!error.isEmpty()) {
				cb({}, error);
				return;
			}
			struct Result {
				std::optional<QVector<VectorIndex::Hit>> hits;
				QString error;
			};
			auto result = std::make_shared<Result>();
			localIndex_.runIndex(
				[result, vector = VectorIndex::vector(r), query](VectorIndex &index) {
					result->hits = index.search(vector, query);
					result->error = index.error();
				},
				[this, space, rev, binding, cb = std::move(cb), result](bool current,
											QString error) mutable {
					if (!current || embedding_.revision() != rev ||
					    localIndex_.identity() != space ||
					    localIndex_.bindingRevision() != binding) {
						cb({},
						   error.isEmpty()
							   ? QStringLiteral("Embedding space changed; query discarded.")
							   : error);
						return;
					}
					if (!result->hits) {
						cb({}, result->error);
						return;
					}
					QJsonArray data;
					for (const auto &h : *result->hits)
						data.append(QJsonObject{{"id", h.id},
									{"mime", h.mime},
									{"source", h.source},
									{"note", h.note},
									{"created", h.created},
									{"score", h.score},
									{"cosine_score", h.cosineScore}});
					cb(QJsonObject{{"data", data},
						       {"space", space},
						       {"binding_revision", QString::number(binding)}},
					   {});
				});
		});
	}
	std::optional<LocalRecall> prepareLocalRecall(const QJsonObject &receipt)
	{
		auto index = localIndex_.index();
		return index ? LocalRecall::prepare(receipt, localIndex_.identity(), localIndex_.bindingRevision(),
						    *index)
			     : std::nullopt;
	}
	bool localRecallCurrent(const LocalRecall &review)
	{
		auto index = localIndex_.index();
		return index && review.current(localIndex_.identity(), localIndex_.bindingRevision(), *index);
	}
	bool localRecallBinding(const LocalRecall &review) const
	{
		return review.sameBinding(localIndex_.identity(), localIndex_.bindingRevision());
	}

	std::optional<LlamaClient::RequestCost> lastManagedCost() const
	{
		return managed_.ready() && managed_.revision() == costRevision_ ? lastCost_ : std::nullopt;
	}
	QString managedCostStatus() const
	{
		const auto cost = lastManagedCost();
		if (!cost)
			return {};
		QString line = QString("Last completed text request: %1 ms end-to-end").arg(cost->elapsedMs);
		if (cost->promptTokens)
			line += QString(" · %1 input tokens").arg(*cost->promptTokens);
		if (cost->completionTokens)
			line += QString(" · %1 output tokens").arg(*cost->completionTokens);
		if (cost->decodeTokensPerSecond)
			line += QString(" · %1 tok/s decode (server reported)")
					.arg(*cost->decodeTokensPerSecond, 0, 'f', 1);
		if (cost->draftTokens && cost->draftAcceptedTokens)
			line += QString(" · %1/%2 draft tokens accepted (%3%, server reported)")
					.arg(*cost->draftAcceptedTokens)
					.arg(*cost->draftTokens)
					.arg(100.0 * (*cost->draftAcceptedTokens) / (*cost->draftTokens), 0, 'f', 1);
		return line;
	}
	void stopManaged() { managed_.stop(); }
	bool chatManaged(const QString &prompt, LlamaClient::Completion completion, int maxTokens = 256,
			 bool jsonObject = false)
	{
		return chatManagedMessages(QJsonArray{QJsonObject{{"role", "user"}, {"content", prompt}}},
					   std::move(completion), maxTokens, jsonObject);
	}
	bool chatManagedMessages(const QJsonArray &messages, LlamaClient::Completion completion, int maxTokens = 256,
				 bool jsonObject = false)
	{
		const auto target = managed_.target();
		if (!target || !completion || !canInteract() ||
		    !LlamaClient::validRequest(target->port, target->model, messages, target->key, maxTokens))
			return false;
		retireSuggestion("Suggestion yielded to interactive request.");
		return startManagedChat(messages, std::move(completion), maxTokens, false, jsonObject);
	}

	bool chatExternalActionTools(const ExternalGenerationTarget &target, const QString &prompt,
				     const QJsonArray &tools, bool multi, LlamaClient::Completion completion,
				     int maxTokens = 256, bool conversational = false, const QJsonArray &history = {},
				     std::function<QJsonObject(QString)> readSense = {},
				     const QString &searchProgram = {})
	{
		if (!canInteract() || !completion ||
		    !LlamaClient::validActionTools(target.port, target.model, prompt, tools, target.key, maxTokens,
						   bool(readSense) && conversational, conversational))
			return false;
		retireSuggestion("Suggestion yielded to interactive action proposal.");
		const bool accepted = llama_.chatActionTools(target.port, target.model, prompt, tools, multi,
							     withNotifications(std::move(completion)), target.key,
							     maxTokens, conversational, history, std::move(readSense),
							     searchProgram);
		if (accepted) {
			++chatRevision_;
			notifyChanged();
		}
		return accepted;
	}

	bool chatManagedActionTools(const QString &prompt, const QJsonArray &tools, bool multi,
				    LlamaClient::Completion completion, int maxTokens = 256,
				    bool conversational = false, const QJsonArray &history = {},
				    std::function<QJsonObject(QString)> readSense = {},
				    const QString &searchProgram = {})
	{
		const auto target = managed_.target();
		if (!target || !completion || !canInteract() ||
		    !LlamaClient::validActionTools(target->port, target->model, prompt, tools, target->key, maxTokens,
						   bool(readSense) && conversational, conversational))
			return false;
		retireSuggestion("Suggestion yielded to interactive action proposal.");
		if (!active_ || managedCompletion_ || chatBusy() || peer_.busy())
			return false;
		managedCompletion_ = withNotifications(std::move(completion));
		if (llama_.chatActionTools(
			    target->port, target->model, prompt, tools, multi,
			    [this](QString t, QString e) {
				    auto cb = std::exchange(managedCompletion_, {});
				    if (cb)
					    cb(t, e);
			    },
			    target->key, maxTokens, conversational, history, std::move(readSense), searchProgram)) {
			++chatRevision_;
			notifyChanged();
			return true;
		}
		managedCompletion_ = {};
		return false;
	}

	// External vision uses standard inline image_url parts. Audio support
	// is not inferred from a model name or the text completion endpoint.
	bool chatExternalImages(const ExternalGenerationTarget &target, const QString &prompt,
				const QList<LocalMedia> &media, LlamaClient::Completion completion,
				int maxTokens = 1536)
	{
		for (const auto &m : media)
			if (m.mime != "image/jpeg" && m.mime != "image/png")
				return false;
		if (!completion || !canInteract() ||
		    !LlamaClient::validMediaBatch(target.port, target.model, prompt, media, target.key, maxTokens,
						  true))
			return false;
		retireSuggestion("Suggestion yielded to interactive image request.");
		const bool accepted = llama_.chatMediaBatch(target.port, target.model, prompt, media,
							    withNotifications(std::move(completion)), target.key,
							    maxTokens, true);
		if (accepted) {
			++chatRevision_;
			notifyChanged();
		}
		return accepted;
	}

	bool chatManagedMedia(const QString &prompt, const QString &mime, const QByteArray &bytes,
			      LlamaClient::Completion cb, int maxTokens = 256)
	{
		return chatManagedMediaBatch(prompt, {{mime, bytes}}, std::move(cb), maxTokens);
	}
	bool chatManagedMediaBatch(const QString &prompt, const QList<LocalMedia> &media,
				   LlamaClient::Completion completion, int maxTokens = 256,
				   std::optional<QString> transcription = {})
	{
		const auto target = managed_.target();
		if ((transcription && (media.size() != 1 || media.first().mime != "audio/wav")) || !target ||
		    !target->projectorConfigured || !completion || !canInteract() ||
		    !LlamaClient::validMediaBatch(target->port, target->model, prompt, media, target->key, maxTokens))
			return false;
		for (const auto &m : media)
			if (!target->media.permits(m.mime))
				return false;
		retireSuggestion("Suggestion yielded to interactive media request.");
		if (!active_ || managedCompletion_ || chatBusy() || peer_.busy())
			return false;
		managedCompletion_ = withNotifications(std::move(completion));
		const auto done = [this](QString text, QString error) {
			auto cb = std::exchange(managedCompletion_, {});
			if (cb)
				cb(text, error);
		};
		const bool accepted = transcription
					      ? llama_.transcribeAudio(target->port, target->model, media.first().bytes,
								       *transcription, done, target->key, maxTokens)
					      : llama_.chatMediaBatch(target->port, target->model, prompt, media, done,
								      target->key, maxTokens);
		if (accepted) {
			++chatRevision_;
			notifyChanged();
			return true;
		}
		managedCompletion_ = {};
		return false;
	}

	bool speechManaged(const QString &text, LocalSpeechClient::Completion completion)
	{
		const auto target = managed_.target();
		if (!target || !target->projectorConfigured || !target->media.speech || !completion || !canInteract() ||
		    text.trimmed().isEmpty() || text.toUtf8().size() > 1024 || text.contains(QChar(0)))
			return false;
		retireSuggestion("Suggestion yielded to local speech.");
		if (chatBusy() || managedCompletion_ || speechCompletion_ || peer_.busy())
			return false;
		speechCompletion_ = std::move(completion);
		if (speech_.synthesize(
			    target->port, target->model, text,
			    [this](QByteArray bytes, QString error) {
				    auto done = std::exchange(speechCompletion_, {});
				    const QPointer<Synapse> guard(this);
				    if (done)
					    done(bytes, error);
				    if (guard)
					    guard->notifyChanged();
			    },
			    target->key)) {
			++chatRevision_;
			notifyChanged();
			return true;
		}
		speechCompletion_ = {};
		return false;
	}

	bool chatStream(quint16 port, const QString &model, const QString &prompt, StreamClient::Progress progress,
			LlamaClient::Completion completion, const QString &key, int maxTokens = 256)
	{
		if (!canInteract() || !completion || !StreamClient::validRequest(port, model, prompt, key, maxTokens))
			return false;
		retireSuggestion("Suggestion yielded to interactive stream.");
		const bool accepted = stream_.chat(port, model, prompt, std::move(progress),
						   withNotifications(std::move(completion)), key, maxTokens);
		if (accepted) {
			++chatRevision_;
			notifyChanged();
		}
		return accepted;
	}
	bool chatManagedStream(const QString &prompt, StreamClient::Progress progress,
			       LlamaClient::Completion completion, int maxTokens = 256)
	{
		const auto target = managed_.target();
		if (!target || !completion || !canInteract() ||
		    !StreamClient::validRequest(target->port, target->model, prompt, target->key, maxTokens))
			return false;
		retireSuggestion("Suggestion yielded to interactive stream.");
		const auto revision = managed_.revision();
		managedCompletion_ = withNotifications(std::move(completion));
		if (stream_.chat(
			    target->port, target->model, prompt, std::move(progress),
			    [this](QString text, QString error) {
				    auto cb = std::move(managedCompletion_);
				    managedCompletion_ = {};
				    if (cb)
					    cb(text, error);
			    },
			    target->key, maxTokens,
			    [this, revision](RequestCost cost) {
				    if (managed_.ready() && managed_.revision() == revision) {
					    lastCost_ = cost;
					    costRevision_ = revision;
				    }
			    })) {
			lastCost_.reset();
			costRevision_ = revision;
			++chatRevision_;
			notifyChanged();
			return true;
		}
		managedCompletion_ = {};
		return false;
	}
	bool configurePeer(quint16 port, const QString &model, const QString &key)
	{
		managedPeer_ = false;
		return active_ && peer_.configure(port, model, key);
	}
	bool configureManagedPeer()
	{
		const auto target = managed_.target();
		if (!active_ || !target)
			return false;
		managedPeer_ = peer_.configure(target->port, target->model, target->key);
		return managedPeer_;
	}
	bool managedPeer() const { return managedPeer_ && peer_.enabled(); }
	void revokePeer()
	{
		managedPeer_ = false;
		peer_.revoke();
	}
	PeerInference &peer() { return peer_; }
	QString submitPeer(const QString &prompt)
	{
		if (!canInteract() || !peer_.canSubmit(prompt))
			return {};
		retireSuggestion("Suggestion yielded to peer inference.");
		return peer_.submit(prompt, chatBusy());
	}
	void cancelChat()
	{
		++chatRevision_;
		background_ = false;
		pressureTimer_.stop();
		llama_.cancel();
		stream_.cancel();
		speech_.cancel();
		speechCompletion_ = {};
		managedCompletion_ = {};
		notifyChanged();
	}
	void cancelRetrieval()
	{
		retrieval_.cancel();
		notifyChanged();
	}
	void cancelMemory()
	{
		memory_.cancel();
		notifyChanged();
	}
	void shutdown()
	{
		if (!active_)
			return;
		active_ = false;
		managed_.listeners().remove(managedListener_);
		embedding_.listeners().remove(embeddingListener_);
		profiles_.listeners().remove(profileListener_);
		peer_.revoke();
		onChanged = {};
		onInvalidated = {};
		stopPerception();
		cancelChat();
		cancelRetrieval();
		cancelMemory();
		cancelEmbedding();
		localIndex_.shutdown();
		embedding_.shutdown();
		managed_.shutdown();
		listeners_.notify();
		listeners_.clear();
	}

private:
	bool renderUnderPressure() const
	{
		if (renderPressure_)
			return renderPressure_();
		const auto sample = synapse::read_render_pressure();
		return sample && sample->pressed();
	}
	QString suggestionPressure() const
	{
		if (renderUnderPressure())
			return "OBS render budget pressure";
#ifdef __linux__
		if (managed_.gpuRequested()) {
			lll_gpu_init::Lease observer;
			if (observer.try_pressure(true) != lll_gpu_init::Admission::acquired)
				return "audio GPU pressure or lock unavailable";
			observer.release();
			const auto initialization = observer.try_observe_initialization();
			if (initialization == lll_gpu_init::Admission::busy)
				return "shared GPU initialization busy";
			if (initialization != lll_gpu_init::Admission::acquired)
				return "shared GPU initialization lock unavailable";
		}
#endif
		return {};
	}
	bool suggestionResourcesAvailable() const { return suggestionPressure().isEmpty(); }
	void retireSuggestion(QString reason)
	{
		if (!background_)
			return;
		background_ = false;
		pressureTimer_.stop();
		llama_.cancel();
		auto cb = std::exchange(managedCompletion_, {});
		// Deferred notification cannot re-enter the next admission.
		if (cb)
			QTimer::singleShot(0, this, [this, cb = std::move(cb), reason = std::move(reason)] {
				if (active_)
					cb({}, reason);
			});
		notifyChanged();
	}
	bool startManagedChat(const QJsonArray &messages, LlamaClient::Completion cb, int maxTokens, bool background,
			      bool jsonObject = false)
	{
		const auto target = managed_.target();
		if (!target || !active_ || !cb || managedCompletion_ || chatBusy() || peer_.busy())
			return false;
		managedCompletion_ = withNotifications(std::move(cb));
		background_ = background;
		if (llama_.chatMessages(
			    target->port, target->model, messages,
			    [this](QString text, QString error) {
				    background_ = false;
				    pressureTimer_.stop();
				    auto completion = std::exchange(managedCompletion_, {});
				    if (completion)
					    completion(text, error);
			    },
			    target->key, maxTokens, jsonObject,
			    [this, revision = managed_.revision()](LlamaClient::RequestCost cost) {
				    if (managed_.ready() && managed_.revision() == revision) {
					    lastCost_ = cost;
					    costRevision_ = revision;
				    }
			    })) {
			++chatRevision_;
			notifyChanged();
			if (background)
				pressureTimer_.start();
			return true;
		}
		managedCompletion_ = {};
		background_ = false;
		return false;
	}
	LlamaClient::Completion withNotifications(LlamaClient::Completion completion)
	{
		return [this, completion = std::move(completion)](QString text, QString error) mutable {
			if (completion)
				completion(std::move(text), std::move(error));
			notifyChanged();
		};
	}
	MemoryClient::Completion withNotifications(MemoryClient::Completion completion)
	{
		return [this, completion = std::move(completion)](QJsonObject result, QString error) mutable {
			if (completion)
				completion(std::move(result), std::move(error));
			notifyChanged();
		};
	}
	void notifyChanged()
	{
		if (onChanged)
			onChanged();
		listeners_.notify();
	}
	void invalidate()
	{
		++revision_;
		if (onInvalidated)
			onInvalidated();
		listeners_.notify();
	}
	void poll()
	{
		const auto now = ContextWindow::Clock::now();
		QString text;
		const auto sample = [&](Family family, const std::optional<Endpoint> &selected) {
			if (!selected)
				return;
			const auto &row = *selected;
			text += QString::fromStdString(row.channel) + QStringLiteral(": ");
			auto value = read_(family, row);
			if (!value || value->family != family || value->channel != row.channel ||
			    value->kind != row.kind) {
				window_.disconnected(family, row.channel);
				invalidate();
				text += QStringLiteral("unavailable\n");
				return;
			}
			const auto state = window_.accept(*value, now);
			if (state == Admission::Reset)
				invalidate();
			text += state == Admission::New ? QStringLiteral("new observation\n")
				: state == Admission::Baseline || state == Admission::Reset
					? QStringLiteral("baseline (not recorded)\n")
					: QStringLiteral("no new sequence\n");
		};
		sample(Family::Sight, sight_);
		sample(Family::Sound, sound_);
		text += QStringLiteral("\nRecent observations (local receipt time)\n");
		for (const auto &entry : window_.recent(now)) {
			const auto age =
				std::chrono::duration_cast<std::chrono::seconds>(now - entry.observed_at).count();
			text += QStringLiteral("[%1s ago] %2 / %3: %4\n")
					.arg(static_cast<qlonglong>(age))
					.arg(QString::fromStdString(entry.observation.channel),
					     QString::fromStdString(entry.observation.kind),
					     QString::fromStdString(entry.observation.text));
		}
		status_ = text;
		notifyChanged();
	}
	StateListenerSet listeners_;
	quint64 managedListener_ = 0, embeddingListener_ = 0, profileListener_ = 0;
	bool active_ = true;
	Read read_;
	std::function<QJsonObject()> visualRead_;
	ReadRenderPressure renderPressure_;
	QTimer timer_;
	ContextWindow window_;
	std::optional<Endpoint> sight_, sound_;
	QString status_;
	uint64_t revision_ = 0, chatRevision_ = 0;
	LlamaClient llama_;
	std::optional<LlamaClient::RequestCost> lastCost_;
	uint64_t costRevision_ = 0;
	StreamClient stream_;
	LocalSpeechClient speech_;
	LocalSpeechClient::Completion speechCompletion_;
	PeerInference peer_;
	ModelProfiles profiles_;
	CostProfileLibrary costProfile_;
	std::function<GpuCapacity()> gpuCapacity_;
	AgentProfiles agents_;
	DomainSkills skills_;
	SavedWorkflows workflows_;
	ManagedModel managed_, embedding_;
	LocalIndexBinding localIndex_;
	MemoryClient embedClient_;
	MemoryClient::Completion embedCompletion_;
	QString modelAdmissionStatus_;
	LlamaClient::Completion managedCompletion_;
	bool managedPeer_ = false, background_ = false;
	QTimer pressureTimer_;
	MemoryClient retrieval_, memory_;
};
} // namespace soma
