#pragma once
#include "transcript-context.hpp"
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
#include <QCryptographicHash>
#include <QUuid>
#include <QVector>
#include <optional>
#include <cmath>
#include <algorithm>
#include <cstring>
#include <limits>
namespace soma {
// Exact-cosine index with a backward-compatible v1 reader and a generation-
// checked binary float32 v2 sidecar. All mutations use an interprocess lock.
class VectorIndex {
public:
	struct Row {
		QString id, mime, source, note, created;
		QJsonArray vector;
		QVector<float> packed;
	};
	struct Hit {
		QString id, mime, source, note, created;
		double score;
		double cosineScore = 0;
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
			std::move(v),
			{}};
		if (!validRow(row) || !pack(row.vector, row.packed)) {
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
		if (next->size() >= maxRecords) {
			error_ = "Index full (4096 records); delete an entry first.";
			return {};
		}
		if ((!next->isEmpty() && next->first().vector.size() != row.vector.size()) ||
		    (next->isEmpty() && dimension_ > 0 && dimension_ != row.vector.size())) {
			error_ = "Embedding dimension mismatch; existing index preserved.";
			return {};
		}
		next->append(std::move(row));
		return write(*next) ? next->last().id : QString{};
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
		const auto dimension = next->first().vector.size();
		next->erase(it);
		return write(*next, dimension);
	}
	std::optional<QVector<Hit>> search(const QJsonArray &q) { return searchInternal(q, {}, false); }
	std::optional<QVector<Hit>> search(const QJsonArray &q, const QString &queryText)
	{
		return searchInternal(q, queryText, !queryText.isEmpty());
	}

private:
	static constexpr int maxRecords = 4096, maxDimensions = 2048;
	static constexpr qint64 maxBytes = 16 * 1024 * 1024;
	static constexpr qint64 maxVectorBytes = 64 * 1024 * 1024;
	static constexpr qint64 headerBytes = 60;
	static bool bounded(const QString &s, qsizetype n)
	{
		return !s.trimmed().isEmpty() && !s.contains(QChar(0)) && s.toUtf8().size() <= n;
	}
	static double norm(const QJsonArray &a)
	{
		if (a.isEmpty() || a.size() > maxDimensions)
			return 0;
		double sum = 0;
		for (const auto v : a) {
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
		       QDateTime::fromString(r.created, Qt::ISODateWithMs).isValid() && norm(r.vector) > 0 &&
		       (r.packed.isEmpty() || r.packed.size() == r.vector.size());
	}
	static bool pack(const QJsonArray &input, QVector<float> &output)
	{
		output.clear();
		if (input.isEmpty() || input.size() > maxDimensions)
			return false;
		output.reserve(input.size());
		for (const auto v : input) {
			if (!v.isDouble() || !std::isfinite(v.toDouble()))
				return false;
			const float value = static_cast<float>(v.toDouble());
			if (!std::isfinite(value))
				return false;
			output.append(value);
		}
		double packedNorm = 0;
		for (const float value : output)
			packedNorm += double(value) * double(value);
		return std::isfinite(packedNorm) && packedNorm > 0;
	}
	static QJsonArray unpack(const QVector<float> &packed)
	{
		QJsonArray result;
		for (const float value : packed) {
			if (!std::isfinite(value))
				return {};
			result.append(static_cast<double>(value));
		}
		return result;
	}
	static void append32(QByteArray &out, quint32 value)
	{
		for (int i = 0; i < 4; ++i)
			out.append(static_cast<char>((value >> (i * 8)) & 0xff));
	}
	static void append64(QByteArray &out, quint64 value)
	{
		for (int i = 0; i < 8; ++i)
			out.append(static_cast<char>((value >> (i * 8)) & 0xff));
	}
	static bool read32(const QByteArray &in, qsizetype &offset, quint32 &value)
	{
		if (offset < 0 || offset + 4 > in.size())
			return false;
		value = 0;
		for (int i = 0; i < 4; ++i)
			value |= quint32(static_cast<quint8>(in.at(offset + i))) << (i * 8);
		offset += 4;
		return true;
	}
	static bool read64(const QByteArray &in, qsizetype &offset, quint64 &value)
	{
		if (offset < 0 || offset + 8 > in.size())
			return false;
		value = 0;
		for (int i = 0; i < 8; ++i)
			value |= quint64(static_cast<quint8>(in.at(offset + i))) << (i * 8);
		offset += 8;
		return true;
	}
	static QByteArray payload(const QVector<Row> &rows, qsizetype dimension)
	{
		QByteArray out;
		out.reserve(rows.size() * dimension * sizeof(float));
		for (const auto &row : rows) {
			for (const float value : row.packed) {
				quint32 bits = 0;
				static_assert(sizeof(bits) == sizeof(value), "float32 required");
				std::memcpy(&bits, &value, sizeof(bits));
				append32(out, bits);
			}
		}
		return out;
	}
	static bool unpackPayload(const QByteArray &bytes, qsizetype dimension, QVector<Row> &rows)
	{
		if (rows.isEmpty())
			return bytes.isEmpty();
		if (dimension <= 0 || dimension > maxDimensions)
			return false;
		const qsizetype stride = dimension * qsizetype(sizeof(float));
		if (bytes.size() % stride != 0)
			return false;
		const qsizetype count = bytes.size() / stride;
		if (count != rows.size())
			return false;
		qsizetype cursor = 0;
		for (auto &row : rows) {
			row.packed.clear();
			row.packed.reserve(dimension);
			for (qsizetype i = 0; i < dimension; ++i) {
				quint32 bits = 0;
				for (int b = 0; b < 4; ++b)
					bits |= quint32(static_cast<quint8>(bytes.at(cursor++))) << (b * 8);
				float value = 0;
				std::memcpy(&value, &bits, sizeof(value));
				if (!std::isfinite(value))
					return false;
				row.packed.append(value);
			}
			row.vector = unpack(row.packed);
			if (!validRow(row))
				return false;
		}
		return true;
	}
	bool validSpace() const
	{
		static const QRegularExpression re(QStringLiteral("\\A[0-9a-f]{64}\\z"));
		return QDir::isAbsolutePath(root_) && re.match(space_).hasMatch();
	}
	QString path() const { return QDir(root_).filePath(space_ + ".json"); }
	QString vectorPath() const { return QDir(root_).filePath(space_ + ".vec"); }
	QString generationVectorPath(const QString &generation) const
	{
		return QDir(root_).filePath(space_ + "." + generation + ".vec");
	}
	std::optional<QVector<Row>> readV1(const QJsonObject &root, const QByteArray &bytes)
	{
		if (bytes.size() > 8 * 1024 * 1024 || root.value("version") != 1 || root.value("space") != space_ ||
		    !root.value("rows").isArray() || root.value("rows").toArray().size() > 128)
			return failRead("Invalid index; preserved.");
		QVector<Row> out;
		for (const auto v : root.value("rows").toArray()) {
			auto o = v.toObject();
			Row r{o.value("id").toString(),
			      o.value("mime").toString(),
			      o.value("source").toString(),
			      o.value("note").toString(),
			      o.value("created").toString(),
			      o.value("vector").toArray(),
			      {}};
			if (!validRow(r) || (!out.isEmpty() && out.first().vector.size() != r.vector.size()) ||
			    std::any_of(out.begin(), out.end(), [&](const Row &n) { return n.id == r.id; }))
				return failRead("Invalid index row; preserved.");
			out.append(std::move(r));
		}
		dimension_ = out.isEmpty() ? 0 : out.first().vector.size();
		activeVectorPath_.clear();
		return out;
	}
	std::optional<QVector<Row>> readV2(const QJsonObject &root)
	{
		const auto generation = root.value("generation").toString();
		const auto dimension = root.value("dimension").toInt(-1);
		const auto checksum = root.value("vector_sha256").toString();
		const auto rowsValue = root.value("rows");
		const auto vectorFileValue = root.value("vector_file");
		const auto vectorFileName = vectorFileValue.toString();
		const auto expectedVectorFile = space_ + "." + generation + ".vec";
		if (root.value("version") != 2 || root.value("space") != space_ || QUuid(generation).isNull() ||
		    QUuid(generation).toString(QUuid::WithoutBraces) != generation || dimension < 0 ||
		    dimension > maxDimensions || !rowsValue.isArray() || rowsValue.toArray().size() > maxRecords ||
		    (dimension == 0 && !rowsValue.toArray().isEmpty()) || checksum.size() != 64 ||
		    (!vectorFileValue.isUndefined() &&
		     (!vectorFileValue.isString() || vectorFileName != expectedVectorFile)))
			return failRead("Invalid index; preserved.");
		const auto vectorFilePath = vectorFileValue.isUndefined() ? vectorPath()
									  : QDir(root_).filePath(vectorFileName);
		QFileInfo vectorInfo(vectorFilePath);
		if (vectorInfo.isSymLink())
			return failRead("Index symlink refused.");
		QFile vectorFile(vectorFilePath);
		if (!vectorFile.open(QIODevice::ReadOnly) || vectorFile.size() > headerBytes + maxVectorBytes)
			return failRead("Cannot read bounded index.");
		const auto bytes = vectorFile.read(headerBytes + maxVectorBytes + 1);
		if (bytes.size() > headerBytes + maxVectorBytes || bytes.left(8) != "SOMAVC02" ||
		    bytes.mid(8, 36) != generation.toUtf8())
			return failRead("Invalid index; preserved.");
		qsizetype cursor = 44;
		quint32 count = 0, storedDimension = 0;
		quint64 payloadBytes = 0;
		if (!read32(bytes, cursor, count) || !read32(bytes, cursor, storedDimension) ||
		    !read64(bytes, cursor, payloadBytes) || cursor != headerBytes ||
		    count != quint32(rowsValue.toArray().size()) || storedDimension != quint32(dimension) ||
		    payloadBytes > quint64(maxVectorBytes) || bytes.size() != headerBytes + qsizetype(payloadBytes))
			return failRead("Invalid index; preserved.");
		const auto payload = bytes.mid(headerBytes);
		if (QCryptographicHash::hash(payload, QCryptographicHash::Sha256).toHex() != checksum.toUtf8())
			return failRead("Invalid index; preserved.");
		QVector<Row> out;
		qsizetype expectedOffset = 0;
		for (const auto v : rowsValue.toArray()) {
			const auto o = v.toObject();
			Row r{o.value("id").toString(),
			      o.value("mime").toString(),
			      o.value("source").toString(),
			      o.value("note").toString(),
			      o.value("created").toString(),
			      {},
			      {}};
			const double offset = o.value("offset").toDouble(-1);
			const int dim = o.value("dim").toInt(-1);
			if (o.size() != 7 || !validRowMetadata(r) || dim != dimension || offset != expectedOffset ||
			    std::any_of(out.begin(), out.end(), [&](const Row &n) { return n.id == r.id; }))
				return failRead("Invalid index row; preserved.");
			expectedOffset += dimension * sizeof(float);
			out.append(std::move(r));
		}
		if (!unpackPayload(payload, dimension, out))
			return failRead("Invalid index row; preserved.");
		dimension_ = dimension;
		activeVectorPath_ = vectorFilePath;
		return out;
	}
	static bool validRowMetadata(const Row &r)
	{
		return !QUuid(r.id).isNull() && QUuid(r.id).toString(QUuid::WithoutBraces) == r.id &&
		       (r.mime == "text" || r.mime == "image/png" || r.mime == "image/jpeg" || r.mime == "audio/wav") &&
		       bounded(r.source, 1024) && bounded(r.note, 8192) && r.created.size() <= 40 &&
		       QDateTime::fromString(r.created, Qt::ISODateWithMs).isValid();
	}
	std::optional<QVector<Row>> failRead(const QString &message)
	{
		error_ = message;
		return {};
	}
	std::optional<QVector<Row>> read()
	{
		error_.clear();
		activeVectorPath_.clear();
		if (!validSpace())
			return failRead("Index space unavailable.");
		if (QFileInfo(path()).isSymLink())
			return failRead("Index symlink refused.");
		QFile file(path());
		if (!file.exists()) {
			dimension_ = 0;
			return QVector<Row>{};
		}
		if (!file.open(QIODevice::ReadOnly) || file.size() > maxBytes)
			return failRead("Cannot read bounded index.");
		const auto bytes = file.read(maxBytes + 1);
		if (bytes.size() > maxBytes)
			return failRead("Cannot read bounded index.");
		QJsonParseError error;
		const auto document = QJsonDocument::fromJson(bytes, &error);
		if (error.error != QJsonParseError::NoError || !document.isObject())
			return failRead("Invalid index; preserved.");
		const auto root = document.object();
		if (root.value("version") == 1)
			return readV1(root, bytes);
		if (root.value("version") == 2)
			return readV2(root);
		return failRead("Invalid index; preserved.");
	}
	bool write(const QVector<Row> &rows, qsizetype emptyDimension = 0)
	{
		const qsizetype dimension = rows.isEmpty() ? emptyDimension : rows.first().vector.size();
		QVector<Row> packedRows = rows;
		for (auto &row : packedRows)
			if (row.packed.isEmpty() && !pack(row.vector, row.packed))
				return failWrite("Invalid index row; preserved.");
		if (rows.size() > maxRecords || dimension > maxDimensions || (!rows.isEmpty() && dimension <= 0) ||
		    std::any_of(packedRows.begin(), packedRows.end(), [&](const Row &r) {
			    return !validRow(r) || r.vector.size() != dimension || r.packed.size() != dimension;
		    }))
			return failWrite("Invalid index row; preserved.");
		const auto data = payload(packedRows, dimension);
		if (data.size() > maxVectorBytes)
			return failWrite("Atomic index write failed.");
		const auto generation = QUuid::createUuid().toString(QUuid::WithoutBraces);
		QByteArray binary = "SOMAVC02";
		binary += generation.toUtf8();
		append32(binary, quint32(rows.size()));
		append32(binary, quint32(dimension));
		append64(binary, quint64(data.size()));
		binary += data;
		if (binary.size() != headerBytes + data.size())
			return failWrite("Atomic index write failed.");
		const auto vectorFilePath = generationVectorPath(generation);
		QJsonArray metadataRows;
		qsizetype offset = 0;
		for (const auto &row : packedRows) {
			metadataRows.append(QJsonObject{{"id", row.id},
							{"mime", row.mime},
							{"source", row.source},
							{"note", row.note},
							{"created", row.created},
							{"offset", double(offset)},
							{"dim", dimension}});
			offset += dimension * sizeof(float);
		}
		const auto metadata =
			QJsonDocument(
				QJsonObject{
					{"version", 2},
					{"space", space_},
					{"generation", generation},
					{"vector_file", QFileInfo(vectorFilePath).fileName()},
					{"dimension", dimension},
					{"vector_sha256",
					 QString::fromUtf8(
						 QCryptographicHash::hash(data, QCryptographicHash::Sha256).toHex())},
					{"rows", metadataRows}})
				.toJson(QJsonDocument::Compact);
		if (metadata.size() > maxBytes)
			return failWrite("Atomic index write failed.");
		QSaveFile vectorFile(vectorFilePath);
		if (!vectorFile.open(QIODevice::WriteOnly) ||
		    !vectorFile.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner) ||
		    vectorFile.write(binary) != binary.size() || !vectorFile.commit())
			return failWrite("Atomic index write failed.");
		QSaveFile metadataFile(path());
		if (!metadataFile.open(QIODevice::WriteOnly) ||
		    !metadataFile.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner) ||
		    metadataFile.write(metadata) != metadata.size() || !metadataFile.commit())
			return failWrite("Atomic index write failed.");
		if (!activeVectorPath_.isEmpty() && activeVectorPath_ != vectorFilePath)
			QFile::remove(activeVectorPath_);
		if (vectorPath() != vectorFilePath)
			QFile::remove(vectorPath());
		activeVectorPath_ = vectorFilePath;
		error_.clear();
		return true;
	}
	bool failWrite(const QString &message)
	{
		error_ = message;
		return false;
	}
	static double lexicalScore(const QHash<QString, int> &query, const Row &row)
	{
		if (query.isEmpty())
			return 0;
		const auto terms = transcript_terms(row.note + " " + row.source);
		double matched = 0, total = 0;
		for (auto i = query.begin(); i != query.end(); ++i) {
			total += i.value();
			if (terms.contains(i.key()))
				matched += i.value();
		}
		return total > 0 ? matched / total : 0;
	}
	std::optional<QVector<Hit>> searchInternal(const QJsonArray &q, const QString &queryText, bool hybrid)
	{
		QVector<double> qd;
		qd.reserve(q.size());
		double qn = 0;
		const bool q_ok = !q.isEmpty() && q.size() <= maxDimensions;
		for (const auto v : q) {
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
		if ((!data->isEmpty() && data->first().vector.size() != q.size()) ||
		    (data->isEmpty() && dimension_ > 0 && dimension_ != q.size())) {
			error_ = "Embedding dimension mismatch.";
			return {};
		}
		const auto queryTerms = hybrid ? transcript_terms(queryText) : QHash<QString, int>{};
		QVector<Hit> hits;
		for (const auto &r : *data) {
			if (r.vector.size() != q.size()) {
				error_ = "Embedding dimension mismatch.";
				return {};
			}
			double dot = 0, rn = 0;
			for (qsizetype i = 0; i < q.size(); ++i) {
				const double x = r.packed.isEmpty() ? r.vector[i].toDouble() : double(r.packed[i]);
				dot += qd[i] * x;
				rn += x * x;
			}
			const double cosine = std::clamp(dot / (qn * std::sqrt(rn)), -1., 1.);
			const double score = hybrid ? 0.75 * ((cosine + 1) / 2) + 0.25 * lexicalScore(queryTerms, r)
						    : cosine;
			hits.append({r.id, r.mime, r.source, r.note, r.created, score, cosine});
		}
		std::stable_sort(hits.begin(), hits.end(),
				 [](const Hit &a, const Hit &b) { return a.score > b.score; });
		if (hits.size() > 5)
			hits.resize(5);
		return hits;
	}
	QString root_, space_, error_, activeVectorPath_;
	qsizetype dimension_ = 0;
};
} // namespace soma
