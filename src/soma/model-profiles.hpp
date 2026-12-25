#pragma once
#include "managed-model.hpp"
#include "atomic-json-store.hpp"
#include "state-listeners.hpp"
#include <QDir>
#include <QDirIterator>
#include <QSaveFile>
#include <QLockFile>
#include <QRegularExpression>
#include <QVector>
#include <algorithm>
#include <array>

namespace soma {
// Bounded, explicitly selected directory. No recursive traversal, downloads
// or model execution. A magic check is not a model compatibility check.
inline QStringList discover_models(const QString &directory)
{
	QStringList result;
	if (!QDir::isAbsolutePath(directory))
		return result;
	QDirIterator it(directory, QDir::Files | QDir::Readable | QDir::NoDotAndDotDot);
	for (int visited = 0; visited < 2048 && it.hasNext() && result.size() < 128; ++visited) {
		const QString path = it.next();
		if (!path.endsWith(".gguf", Qt::CaseInsensitive))
			continue;
		QFile file(path);
		if (file.open(QIODevice::ReadOnly) && file.read(4) == "GGUF")
			result.append(path);
	}
	result.sort(Qt::CaseInsensitive);
	return result;
}

enum class ModelCandidateKind { Weights, Projector, Draft };
struct ModelCandidate {
	QString path, name, family;
	qint64 bytes;
	ModelCandidateKind kind;
};

// Filename hints only: no tensor metadata or compatibility guarantee.
// Keep the exact existing bounded, nonrecursive header scan.
inline QVector<ModelCandidate> discover_model_candidates(const QString &directory)
{
	QVector<ModelCandidate> result;
	static const QRegularExpression shard(R"(-(\d{5})-of-\d{5}$)", QRegularExpression::CaseInsensitiveOption);
	static const QRegularExpression projector(R"((^|[-_.])(?:mmproj|projector)(?=$|[-_.]))",
						  QRegularExpression::CaseInsensitiveOption);
	static const QRegularExpression draft(R"((^|[-_.])(?:mtp|drafter|draft)(?=$|[-_.]))",
					      QRegularExpression::CaseInsensitiveOption);
	static const QRegularExpression quant(R"((?:[-_.](?:[ui]?q\d+(?:_[a-z0-9]+)*|[bf]f?16|f32|fp16|fp32))$)",
					      QRegularExpression::CaseInsensitiveOption);
	for (const auto &path : discover_models(directory)) {
		const QFileInfo file(path);
		auto stem = file.completeBaseName();
		const auto split = shard.match(stem);
		if (split.hasMatch()) {
			if (split.captured(1) != "00001")
				continue;
			stem.chop(split.capturedLength());
		}
		const auto kind = projector.match(stem).hasMatch() ? ModelCandidateKind::Projector
				  : draft.match(stem).hasMatch()   ? ModelCandidateKind::Draft
								   : ModelCandidateKind::Weights;
		stem.remove(quant);
		stem.replace(projector, "-");
		stem.replace(draft, "-");
		stem.replace(QRegularExpression("[-_.]+"), "-");
		stem.remove(QRegularExpression("^-|-$"));
		result.append({path, file.fileName(), stem.toCaseFolded(), file.size(), kind});
	}
	return result;
}

inline QString suggest_model_auxiliary(const ModelCandidate &model, const QVector<ModelCandidate> &candidates,
				       ModelCandidateKind kind)
{
	if (model.kind != ModelCandidateKind::Weights || model.family.isEmpty() || kind == ModelCandidateKind::Weights)
		return {};
	QString match;
	for (const auto &candidate : candidates) {
		if (candidate.kind != kind || candidate.family != model.family)
			continue;
		if (!match.isEmpty())
			return {}; // Ambiguous quantizations or companion variants: let the user choose.
		match = candidate.path;
	}
	return match;
}

class ModelProfiles final {
public:
	struct Row {
		QString name;
		ManagedModel::Config config;
	};
	explicit ModelProfiles(QString file = {}, bool preview = false) : file_(std::move(file)), preview_(preview) {}
	// Plugin-owned writable library; never use the current working directory.
	QString browseDirectory(bool runtime = false) const
	{
		if (file_.isEmpty() || !QDir::isAbsolutePath(file_))
			return {};
		const auto path = QFileInfo(file_).absolutePath() + (runtime ? "/runtimes" : "/models");
		return QDir().mkpath(path) ? path : QString{};
	}
	const QVector<Row> &rows() const { return rows_; }
	StateListenerSet &listeners() { return listeners_; }
	QString error() const { return error_; }
	bool available() const { return !file_.isEmpty() && loaded_; }
	QString lastUsed(bool embedding) const { return available() ? last_[embedding ? 1 : 0] : QString{}; }
	bool remember(const QString &name, bool embedding)
	{
		if (!available() || !hasRole(rows_, name, embedding))
			return fail("Saved profile is unavailable for this role.");
		if (last_[embedding ? 1 : 0] == name)
			return true;
		auto next = last_;
		next[embedding ? 1 : 0] = name;
		return write(rows_, next);
	}
	bool load()
	{
		StateListenerNotification notification(listeners_);
		loaded_ = false;
		if (file_.isEmpty())
			return fail("Profile storage unavailable.");
		auto stored = AtomicJsonStore::read(file_, 262144);
		if (stored.error == AtomicJsonError::Symlink)
			return fail("Profile storage symlink refused.");
		if (stored.error != AtomicJsonError::None)
			return fail(stored.error == AtomicJsonError::TooLarge
					    ? QStringLiteral("Profile file exceeds limit.")
					    : QStringLiteral("Cannot read bounded profile file."));
		existed_ = stored.existed;
		if (!existed_) {
			rows_.clear();
			last_ = {};
			snapshot_.clear();
			loaded_ = true;
			error_.clear();
			return true;
		}
		QJsonParseError parse;
		const auto bytes = stored.bytes;
		if (bytes.size() > 262144)
			return fail("Profile file exceeds limit.");
		auto doc = QJsonDocument::fromJson(bytes, &parse);
		auto obj = doc.object();
		if (parse.error != QJsonParseError::NoError || obj.value("version").toInt() != 1 ||
		    !obj.value("profiles").isArray() || obj.value("profiles").toArray().size() > 32)
			return fail("Invalid or unsupported profile file; preserved.");
		QVector<Row> next;
		for (const auto entry : obj.value("profiles").toArray()) {
			const auto row = entry.toObject();
			ManagedModel::Config cfg{row.value("executable").toString(),
						 row.value("model").toString(),
						 row.value("gpu_layers").toInt(-1),
						 row.value("context").toInt(-1),
						 row.value("threads").toInt(-1),
						 row.value("no_thinking").toBool(),
						 row.value("embedding").toBool(),
						 row.value("projector").toString(),
						 row.value("mtp_draft").toString(),
						 row.value("image_max_tokens").toInt(0),
						 row.value("mtp_draft_max").toInt(3),
						 row.value("self_spec").toBool(),
						 row.value("embedding_pooling").toString("mean")};
			const auto name = row.value("name").toString();
			if (!valid(name, cfg) || !row.value("no_thinking").isBool() ||
			    !row.value("embedding").isBool() ||
			    (row.contains("projector") && !row.value("projector").isString()) ||
			    (row.contains("mtp_draft") && !row.value("mtp_draft").isString()) ||
			    (row.contains("image_max_tokens") &&
			     (!row.value("image_max_tokens").isDouble() ||
			      row.value("image_max_tokens").toDouble() != cfg.imageMaxTokens)) ||
			    (row.contains("mtp_draft_max") &&
			     (!row.value("mtp_draft_max").isDouble() ||
			      row.value("mtp_draft_max").toDouble() != cfg.mtpDraftMax)) ||
			    (row.contains("self_spec") && !row.value("self_spec").isBool()) ||
			    (row.contains("embedding_pooling") && !row.value("embedding_pooling").isString()) ||
			    std::any_of(next.begin(), next.end(), [&](const Row &r) { return r.name == name; }))
				return fail("Invalid profile record; file preserved.");
			next.append({name, cfg});
		}
		std::array<QString, 2> last{obj.value("last_generation").toString(),
					    obj.value("last_embedding").toString()};
		for (int i = 0; i < 2; ++i)
			if (!hasRole(next, last[i], i == 1))
				last[i].clear();
		last_ = last;
		rows_ = std::move(next);
		snapshot_ = bytes;
		existed_ = true;
		loaded_ = true;
		error_.clear();
		return true;
	}
	bool save(const QString &name, const ManagedModel::Config &cfg)
	{
		if (!available() || !valid(name, cfg))
			return fail("Invalid profile or storage unavailable.");
		auto next = rows_;
		auto it = std::find_if(next.begin(), next.end(), [&](const Row &r) { return r.name == name; });
		if (it != next.end())
			it->config = cfg;
		else {
			if (next.size() >= 32)
				return fail("Maximum 32 profiles.");
			next.append({name, cfg});
		}
		return write(next, last_);
	}
	bool remove(const QString &name)
	{
		if (!available())
			return false;
		auto next = rows_;
		auto it = std::find_if(next.begin(), next.end(), [&](const Row &r) { return r.name == name; });
		if (it == next.end())
			return false;
		next.erase(it);
		return write(next, last_);
	}

private:
	static bool valid(const QString &name, const ManagedModel::Config &c)
	{
		return !name.trimmed().isEmpty() && name == name.trimmed() && name.size() <= 64 &&
		       !name.contains(QRegularExpression("[\\x00-\\x1f]")) && QDir::isAbsolutePath(c.executable) &&
		       QDir::isAbsolutePath(c.modelPath) && c.executable.size() <= 4096 && c.modelPath.size() <= 4096 &&
		       (c.projectorPath.isEmpty() ||
			(QDir::isAbsolutePath(c.projectorPath) && c.projectorPath.size() <= 4096)) &&
		       (c.mtpDraftPath.isEmpty() ||
			(!c.embedding && QDir::isAbsolutePath(c.mtpDraftPath) && c.mtpDraftPath.size() <= 4096)) &&
		       (c.imageMaxTokens == 0 ||
			(!c.projectorPath.isEmpty() && c.imageMaxTokens >= 70 && c.imageMaxTokens <= 1120)) &&
		       ManagedModel::validEmbeddingPooling(c.embedding, c.embeddingPooling) && c.mtpDraftMax >= 1 &&
		       c.mtpDraftMax <= 64 && (!c.selfSpec || (!c.embedding && c.mtpDraftPath.isEmpty())) &&
		       c.gpuLayers >= 0 && c.gpuLayers <= 999 && c.context >= 512 && c.context <= 32768 &&
		       c.threads >= 1 && c.threads <= 64;
	}
	bool fail(const QString &error)
	{
		error_ = error;
		return false;
	}
	static bool hasRole(const QVector<Row> &rows, const QString &name, bool embedding)
	{
		return !name.isEmpty() && std::any_of(rows.begin(), rows.end(), [&](const Row &r) {
			return r.name == name && r.config.embedding == embedding;
		});
	}
	bool write(const QVector<Row> &next, std::array<QString, 2> last)
	{
		StateListenerNotification notification(listeners_);
		for (int i = 0; i < 2; ++i)
			if (!hasRole(next, last[i], i == 1))
				last[i].clear();
		QJsonArray rows;
		for (const auto &r : next) {
			const auto &c = r.config;
			rows.append(QJsonObject{{"name", r.name},
						{"executable", c.executable},
						{"model", c.modelPath},
						{"gpu_layers", c.gpuLayers},
						{"context", c.context},
						{"threads", c.threads},
						{"no_thinking", c.noThinking},
						{"embedding", c.embedding},
						{"projector", c.projectorPath},
						{"mtp_draft", c.mtpDraftPath},
						{"mtp_draft_max", c.mtpDraftMax},
						{"self_spec", c.selfSpec},
						{"embedding_pooling", c.embeddingPooling},
						{"image_max_tokens", c.imageMaxTokens}});
		}
		const auto data = QJsonDocument(QJsonObject{{"version", 1},
							    {"profiles", rows},
							    {"last_generation", last[0]},
							    {"last_embedding", last[1]}})
					  .toJson();
		if (data.size() > 262144)
			return fail("Profile file limit reached.");
		if (preview_) {
			rows_ = next;
			last_ = last;
			error_.clear();
			return true;
		}
		const auto result = AtomicJsonStore::write(file_, data, snapshot_, existed_, 262144);
		if (result == AtomicJsonError::Busy)
			return fail("Profile file is busy.");
		if (result == AtomicJsonError::Changed) {
			loaded_ = false;
			return fail("Profiles changed on disk; reload before saving. File preserved.");
		}
		if (result == AtomicJsonError::CreateFailed)
			return fail("Cannot create bounded profile file.");
		if (result != AtomicJsonError::None)
			return fail("Cannot save profiles atomically.");
		rows_ = next;
		last_ = last;
		snapshot_ = data;
		existed_ = true;
		error_.clear();
		return true;
	}
	QString file_, error_;
	bool preview_ = false;
	QVector<Row> rows_;
	std::array<QString, 2> last_;
	QByteArray snapshot_;
	bool loaded_ = false, existed_ = false;
	StateListenerSet listeners_;
};
} // namespace soma
