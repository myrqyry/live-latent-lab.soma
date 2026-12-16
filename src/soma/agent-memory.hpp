#pragma once
#include "agent-profiles.hpp"
#include "memory-client.hpp"
namespace soma {
inline QString agent_collection(const QString &id)
{
	if (QUuid(id).isNull() || QUuid(id).toString(QUuid::WithoutBraces) != id)
		return {};
	return "agent-" + id;
}
inline QString agent_note_source(const QString &id)
{
	if (agent_collection(id).isEmpty())
		return {};
	return "soma-agent://" + id + "/note/" + QUuid::createUuid().toString(QUuid::WithoutBraces);
}
// Routing guard, not a server-side authorization boundary. Reject the
// entire response on foreign provenance rather than showing mixed hits.
inline std::optional<QJsonArray> agent_recall(const QString &id, const QJsonObject &result)
{
	if (agent_collection(id).isEmpty() || !result.value("data").isArray())
		return {};
	const auto rows = result.value("data").toArray();
	if (rows.size() > 5)
		return {};
	const auto prefix = "soma-agent://" + id + "/note/";
	QJsonArray output;
	for (const auto &v : rows) {
		const auto r = v.toObject();
		const auto source = r.value("source_uri").toString();
		const auto text = r.value("text").toString();
		const auto suffix = source.mid(prefix.size());
		if (!source.startsWith(prefix) || QUuid(suffix).isNull() ||
		    QUuid(suffix).toString(QUuid::WithoutBraces) != suffix || text.trimmed().isEmpty() ||
		    text.contains(QChar(0)) || text.toUtf8().size() > 8192 || !r.value("document_id").isDouble() ||
		    !r.value("chunk_index").isDouble())
			return {};
		output.append(QJsonObject{{"source_uri", source},
					  {"text", text},
					  {"document_id", r.value("document_id")},
					  {"chunk_index", r.value("chunk_index")}});
	}
	return output;
}
class AgentMemory {
public:
	using Completion = MemoryClient::Completion;
	bool busy() const { return client_.busy(); }
	void cancel() { client_.cancel(); }
	bool create(quint16 port, const QString &key, const QString &id, Completion cb)
	{
		return client_.create(port, key, agent_collection(id), std::move(cb));
	}
	bool store(quint16 port, const QString &key, const QString &id, const QString &text, Completion cb)
	{
		return client_.ingest(port, key, agent_collection(id), text, agent_note_source(id), std::move(cb));
	}
	bool search(quint16 port, const QString &key, const QString &id, const QString &q, Completion cb)
	{
		if (!cb)
			return false;
		return client_.search(
			port, key, agent_collection(id), q, [id, cb = std::move(cb)](QJsonObject result, QString err) {
				if (!err.isEmpty()) {
					cb({}, err);
					return;
				}
				auto rows = agent_recall(id, result);
				if (!rows) {
					cb({}, "Agent memory provenance or response invalid; no hits admitted.");
					return;
				}
				cb(QJsonObject{{"data", *rows}}, {});
			});
	}

private:
	MemoryClient client_;
};
} // namespace soma
