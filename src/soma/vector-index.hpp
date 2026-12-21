#pragma once
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLockFile>
#include <QSaveFile>
#include <QRegularExpression>
#include <QDateTime>
#include <QUuid>
#include <QVector>
#include <optional>
#include <cmath>
#include <algorithm>
namespace soma {
// A deliberately small exact-cosine index. One file per embedding space.
// All mutations read the current state under a nonblocking interprocess
// lock and use atomic replacement; invalid files are never overwritten.
class VectorIndex {
public:
	struct Row {
		QString id, mime, source, note, created;
		QJsonArray vector;
	};
	struct Hit {
		QString id, mime, source, note, created;
		double score;
	};
	VectorIndex(QString root, QString space) : root_(std::move(root)), space_(std::move(space)) {}
	QString error() const { return error_; }
	std::optional<QVector<Row>> rows() { return read(); }
	static QJsonArray vector(const QJsonObject &r)
	{
		const auto a = r.value("data").toArray();
		return a.size() == 1 ? a.first().toObject().value("embedding").toArray() : QJsonArray{};
	}
	QString put(QString mime, QString source, QString note, QJsonArray v)
	{
		Row row{QUuid::createUuid().toString(QUuid::WithoutBraces),
			std::move(mime),
			std::move(source),
			std::move(note),
			QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs),
			std::move(v)};
		if (!validRow(row)) {
			error_ = "Invalid note, provenance or embedding.";
			return {};
		}
		if (!validSpace() || !QDir().mkpath(root_)) {
			error_ = "Index storage unavailable.";
			return {};
		}
		QLockFile lock(path() + ".lock");
		if (!lock.tryLock(0)) {
			error_ = "Index busy.";
			return {};
		}
		auto next = read();
		if (!next)
			return {};
		if (next->size() >= 128) {
			error_ = "Index full (128 records); delete an entry first.";
			return {};
		}
		if (!next->isEmpty() && next->first().vector.size() != row.vector.size()) {
			error_ = "Embedding dimension mismatch; existing index preserved.";
			return {};
		}
		next->append(row);
		return write(*next) ? row.id : QString{};
	}
	bool remove(const QString &id)
	{
		if (!validSpace())
			return false;
		QLockFile lock(path() + ".lock");
		if (!lock.tryLock(0)) {
			error_ = "Index busy.";
			return false;
		}
		auto next = read();
		if (!next)
			return false;
		auto it = std::find_if(next->begin(), next->end(), [&](const Row &r) { return r.id == id; });
		if (it == next->end()) {
			error_ = "Record no longer exists.";
			return false;
		}
		next->erase(it);
		return write(*next);
	}
	std::optional<QVector<Hit>> search(const QJsonArray &q)
	{
		// Convert the query once: the same values are re-read for every
		// record today, and each row's norm is a second full pass. This
		// keeps the identical dot accumulation order and the identical
		// ascending norm order, so scores are bit-for-bit unchanged.
		QVector<double> qd;
		qd.reserve(q.size());
		double qn = 0;
		const bool q_ok = !q.isEmpty() && q.size() <= 2048;
		for (const auto &v : q) {
			if (!q_ok || !v.isDouble() || !std::isfinite(v.toDouble())) {
				error_ = "Invalid query vector.";
				return {};
			}
			const double x = v.toDouble();
			qd.append(x);
			qn += x * x;
		}
		qn = std::sqrt(qn);
		if (!(qn > 0)) {
			error_ = "Invalid query vector.";
			return {};
		}
		auto data = read();
		if (!data)
			return {};
		QVector<Hit> hits;
		for (const auto &r : *data) {
			if (r.vector.size() != q.size()) {
				error_ = "Embedding dimension mismatch.";
				return {};
			}
			double dot = 0, rn = 0;
			for (qsizetype i = 0; i < q.size(); ++i) {
				const double x = r.vector[i].toDouble();
				dot += qd[i] * x;
				rn += x * x;
			}
			hits.append({r.id, r.mime, r.source, r.note, r.created,
				     std::clamp(dot / (qn * std::sqrt(rn)), -1., 1.)});
		}
		std::stable_sort(hits.begin(), hits.end(),
				 [](const Hit &a, const Hit &b) { return a.score > b.score; });
		if (hits.size() > 5)
			hits.resize(5);
		return hits;
	}

private:
	static constexpr qint64 maxBytes = 8 * 1024 * 1024;
	static bool bounded(const QString &s, qsizetype n)
	{
		return !s.trimmed().isEmpty() && !s.contains(QChar(0)) && s.toUtf8().size() <= n;
	}
	static double norm(const QJsonArray &a)
	{
		if (a.isEmpty() || a.size() > 2048)
			return 0;
		double sum = 0;
		for (const auto &v : a) {
			if (!v.isDouble() || !std::isfinite(v.toDouble()))
				return 0;
			sum += v.toDouble() * v.toDouble();
		}
		return std::isfinite(sum) && sum > 0 ? std::sqrt(sum) : 0;
	}
	static bool validRow(const Row &r)
	{
		return !QUuid(r.id).isNull() && QUuid(r.id).toString(QUuid::WithoutBraces) == r.id &&
		       (r.mime == "text" || r.mime == "image/png" || r.mime == "image/jpeg" || r.mime == "audio/wav") &&
		       bounded(r.source, 1024) && bounded(r.note, 8192) && r.created.size() <= 40 &&
		       QDateTime::fromString(r.created, Qt::ISODateWithMs).isValid() && norm(r.vector) > 0;
	}
	bool validSpace() const
	{
		static const QRegularExpression re(QStringLiteral("\\A[0-9a-f]{64}\\z"));
		return QDir::isAbsolutePath(root_) && re.match(space_).hasMatch();
	}
	QString path() const { return QDir(root_).filePath(space_ + ".json"); }
	std::optional<QVector<Row>> read()
	{
		error_.clear();
		if (!validSpace()) {
			error_ = "Index space unavailable.";
			return {};
		}
		QFileInfo info(path());
		if (info.isSymLink()) {
			error_ = "Index symlink refused.";
			return {};
		}
		QFile f(path());
		if (!f.exists())
			return QVector<Row>{};
		if (!f.open(QIODevice::ReadOnly) || f.size() > maxBytes) {
			error_ = "Cannot read bounded index.";
			return {};
		}
		auto bytes = f.read(maxBytes + 1);
		QJsonParseError err;
		auto root = QJsonDocument::fromJson(bytes, &err).object();
		const auto rows = root.value("rows");
		if (bytes.size() > maxBytes || err.error != QJsonParseError::NoError || root.value("version") != 1 ||
		    root.value("space") != space_ || !rows.isArray() || rows.toArray().size() > 128) {
			error_ = "Invalid index; preserved.";
			return {};
		}
		QVector<Row> out;
		for (const auto &v : rows.toArray()) {
			auto o = v.toObject();
			Row r{o.value("id").toString(),   o.value("mime").toString(),    o.value("source").toString(),
			      o.value("note").toString(), o.value("created").toString(), o.value("vector").toArray()};
			if (!validRow(r) || (!out.isEmpty() && out.first().vector.size() != r.vector.size()) ||
			    std::any_of(out.begin(), out.end(), [&](const Row &n) { return n.id == r.id; })) {
				error_ = "Invalid index row; preserved.";
				return {};
			}
			out.append(std::move(r));
		}
		return out;
	}
	bool write(const QVector<Row> &rows)
	{
		QJsonArray a;
		for (const auto &r : rows)
			a.append(QJsonObject{{"id", r.id},
					     {"mime", r.mime},
					     {"source", r.source},
					     {"note", r.note},
					     {"created", r.created},
					     {"vector", r.vector}});
		auto bytes = QJsonDocument(QJsonObject{{"version", 1}, {"space", space_}, {"rows", a}})
				     .toJson(QJsonDocument::Compact);
		QSaveFile f(path());
		if (bytes.size() > maxBytes || !f.open(QIODevice::WriteOnly) ||
		    !f.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner) ||
		    f.write(bytes) != bytes.size() || !f.commit()) {
			error_ = "Atomic index write failed.";
			return false;
		}
		error_.clear();
		return true;
	}
	QString root_, space_, error_;
};
} // namespace soma
