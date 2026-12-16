#pragma once
#include "local-json-client.hpp"
#include "local-media.hpp"
#include <QJsonArray>
#include <QRegularExpression>
#include <cmath>

namespace soma {
// Explicit, authenticated local operations only. No implicit ingestion.
class MemoryClient final {
public:
	using Completion = LocalJsonClient::Completion;
	bool busy() const { return transport_.busy(); }
	void cancel() { transport_.cancel(); }
	bool create(quint16 port, const QString &key, const QString &collection, Completion cb)
	{
		if (!valid_collection(collection))
			return false;
		return post(port, key, "/v1/vector_stores", {{"name", collection}}, std::move(cb),
			    [collection](const QJsonObject &r) { return r.value("id").toString() == collection; });
	}
	bool ingest(quint16 port, const QString &key, const QString &collection, const QString &text,
		    const QString &source, Completion cb)
	{
		if (!valid_collection(collection) || !valid_text(text, 32768) || !valid_text(source, 1024))
			return false;
		return post(port, key, "/v1/vector_stores/" + collection + "/files",
			    {{"text", text}, {"source_uri", source}}, std::move(cb),
			    [collection, source](const QJsonObject &r) {
				    return r.value("vector_store_id").toString() == collection &&
					   r.value("source_uri").toString() == source &&
					   r.value("chunks_inserted").isDouble() &&
					   r.value("chunks_inserted").toInt(-1) >= 0;
			    });
	}
	bool search(quint16 port, const QString &key, const QString &collection, const QString &query, Completion cb)
	{
		if (!valid_collection(collection) || !valid_text(query, 8192))
			return false;
		return post(port, key, "/v1/vector_stores/" + collection + "/search",
			    {{"query", query}, {"k", 5}, {"mode", "hybrid"}}, std::move(cb), [](const QJsonObject &r) {
				    if (!r.value("data").isArray() || r.value("data").toArray().size() > 5)
					    return false;
				    for (const auto &hit : r.value("data").toArray()) {
					    auto row = hit.toObject();
					    if (!row.value("source_uri").isString() || !row.value("text").isString() ||
						!row.value("document_id").isDouble() ||
						!row.value("chunk_index").isDouble())
						    return false;
				    }
				    return true;
			    });
	}
	bool embed(quint16 port, const QString &key, const QString &model, const QString &input, Completion cb)
	{
		if (!valid_text(model, 256) || !valid_text(input, 32768))
			return false;
		return embeddingRequest(port, key, model, input, std::move(cb));
	}
	// Explicit caller-owned local bytes; never pass file paths or URLs to
	// a server. Cap encoded media beneath the existing JSON request limit.
	bool embedMedia(quint16 port, const QString &key, const QString &model, const QString &mime,
			const QByteArray &bytes, Completion cb)
	{
		if (!valid_text(model, 256) || bytes.isEmpty() || bytes.size() > 180000)
			return false;
		const auto part = local_media_part(mime, bytes);
		if (part.isEmpty())
			return false;
		return embeddingRequest(port, key, model, QJsonArray{QJsonObject{{"content", QJsonArray{part}}}},
					std::move(cb));
	}

private:
	bool embeddingRequest(quint16 port, const QString &key, const QString &model, const QJsonValue &input,
			      Completion cb)
	{
		return post(port, key, "/v1/embeddings",
			    {{"model", model}, {"input", input}, {"encoding_format", "float"}}, std::move(cb),
			    [](const QJsonObject &r) {
				    const auto data = r.value("data").toArray();
				    if (data.size() != 1)
					    return false;
				    const auto vector = data.first().toObject().value("embedding").toArray();
				    if (vector.isEmpty() || vector.size() > 16384)
					    return false;
				    double norm = 0;
				    for (const auto &v : vector) {
					    if (!v.isDouble() || !std::isfinite(v.toDouble()))
						    return false;
					    norm += v.toDouble() * v.toDouble();
				    }
				    return std::isfinite(norm) && norm > 0;
			    });
	}

public:
	static bool valid_key(const QString &key)
	{
		return !key.trimmed().isEmpty() && key.size() <= 1024 && !key.contains(QChar(13)) &&
		       !key.contains(QChar(10));
	}
	static bool valid_collection(const QString &name)
	{
		static const QRegularExpression pattern(QStringLiteral("\\A[A-Za-z0-9_-]{1,64}\\z"));
		return pattern.match(name).hasMatch();
	}
	static bool valid_text(const QString &value, qsizetype limit)
	{
		return !value.trimmed().isEmpty() && value.toUtf8().size() <= limit;
	}

private:
	using Validator = std::function<bool(const QJsonObject &)>;
	bool post(quint16 port, const QString &key, const QString &path, const QJsonObject &body, Completion cb,
		  Validator validate)
	{
		if (!valid_key(key) || !cb)
			return false;
		return transport_.post(port, path, key, body,
				       [cb = std::move(cb), validate = std::move(validate)](QJsonObject result,
											    QString error) {
					       if (error.isEmpty() && !validate(result))
						       error = QStringLiteral("Unexpected memory provider response");
					       cb(error.isEmpty() ? result : QJsonObject{}, error);
				       });
	}
	LocalJsonClient transport_;
};
} // namespace soma
