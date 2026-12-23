#include "soma/vector-index.hpp"
#include "soma/local-recall.hpp"
#include "soma/embedding-space.hpp"
#include "soma/memory-client.hpp"
#include "soma/agent-memory.hpp"
#include "soma/managed-model.hpp"
#include <QTemporaryDir>
#include "soma/prompt-context.hpp"
#include "soma/llama-client.hpp"
#include <QCoreApplication>
#include <QEventLoop>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTimer>
#include <cstdio>
#include <cmath>
#include <algorithm>
#include <random>

// Regression guardrail: the query fast path must remain bit-for-bit identical
// to the original per-row dot/norm algorithm on shapes, ties and invalid inputs.
namespace {
double ref_norm(const QJsonArray &a)
{
	if (a.isEmpty() || a.size() > 2048)
		return 0;
	double sum = 0;
	for (const auto v : a) {
		if (!v.isDouble() || !std::isfinite(v.toDouble()))
			return 0;
		sum += v.toDouble() * v.toDouble();
	}
	return std::isfinite(sum) && sum > 0 ? std::sqrt(sum) : 0;
}
std::optional<QVector<soma::VectorIndex::Hit>> ref_search(soma::VectorIndex &idx, const QJsonArray &q)
{
	const double qn = ref_norm(q);
	if (!(qn > 0))
		return std::nullopt;
	auto data = idx.rows();
	if (!data)
		return std::nullopt;
	QVector<soma::VectorIndex::Hit> hits;
	for (const auto &r : *data) {
		if (r.vector.size() != q.size())
			return std::nullopt;
		double dot = 0;
		for (qsizetype i = 0; i < q.size(); ++i)
			dot += q[i].toDouble() * r.vector[i].toDouble();
		hits.append({r.id, r.mime, r.source, r.note, r.created,
			     std::clamp(dot / (qn * ref_norm(r.vector)), -1., 1.)});
	}
	std::stable_sort(hits.begin(), hits.end(), [](const auto &a, const auto &b) { return a.score > b.score; });
	if (hits.size() > 5)
		hits.resize(5);
	return hits;
}
bool same_hits(const std::optional<QVector<soma::VectorIndex::Hit>> &a,
	       const std::optional<QVector<soma::VectorIndex::Hit>> &b)
{
	if (!a || !b)
		return !a && !b;
	if (a->size() != b->size())
		return false;
	for (qsizetype i = 0; i < a->size(); ++i)
		if ((*a)[i].id != (*b)[i].id || (*a)[i].score != (*b)[i].score)
			return false;
	return true;
}
QString vector_path(const QTemporaryDir &storage, const QString &space)
{
	QFile metadata(storage.filePath(space + ".json"));
	if (!metadata.open(QIODevice::ReadOnly))
		return {};
	const auto root = QJsonDocument::fromJson(metadata.readAll()).object();
	const auto name = root.value("vector_file").toString();
	return storage.filePath(name.isEmpty() ? space + ".vec" : name);
}
} // namespace

static int search_equivalence_checks()
{
	QTemporaryDir storage;
	const QString space(64, 'a');
	soma::VectorIndex index(storage.path(), space);
	std::mt19937 rng(12345);
	std::vector<QJsonArray> rows;
	for (int i = 0; i < 128; ++i) {
		QJsonArray v;
		double s = 0;
		for (int d = 0; d < 64; ++d) {
			const double x = ((i * 31 + d * 17) % 1000) / 500.0 - 1.0;
			v.append(x);
			s += x * x;
		}
		const double inv = 1.0 / std::sqrt(s);
		for (qsizetype d2 = 0; d2 < v.size(); ++d2)
			v[d2] = v[d2].toDouble() * inv;
		rows.push_back(v);
		if (index.put("text", "s" + QString::number(i), "n" + QString::number(i), v).isEmpty())
			return 70;
	}
	for (int t = 0; t < 400; ++t) {
		QJsonArray q;
		switch (t % 6) {
		case 0:
			q = rows[rng() % 128];
			break;
		case 1:
			for (const auto v : rows[rng() % 128])
				q.append(v.toDouble() * ((rng() % 1000) / 1000.0));
			break;
		case 2:
			for (int d = 0; d < 64; ++d)
				q.append((rng() % 2000) / 1000.0 - 1.0);
			break;
		case 3:
			q = QJsonArray{}; // empty -> invalid query
			break;
		case 4:
			q = QJsonArray{1, 2, 3}; // dimension mismatch
			break;
		default:
			q = QJsonArray{0.};
			for (int d = 0; d < 64; ++d)
				q.append(0.); // zero vector
			break;
		}
		if (!same_hits(index.search(q), ref_search(index, q)))
			return 71;
	}
	// Non-numeric and non-finite query elements must also be rejected the same way.
	const QJsonArray bad_type{1., QStringLiteral("x"), 3.};
	const QJsonArray bad_inf{1., HUGE_VAL, 3.};
	if (!same_hits(index.search(bad_type), ref_search(index, bad_type)))
		return 72;
	if (!same_hits(index.search(bad_inf), ref_search(index, bad_inf)))
		return 73;
	// Tie-breaking is stable: identical queries must yield identical order.
	auto a = index.search(rows.front());
	auto b = index.search(rows.front());
	if (!a || !b || !same_hits(a, b))
		return 74;
	return 0;
}

static int vector_v2_checks()
{
	{
		QTemporaryDir storage;
		const QString space(64, 'c');
		const QString id = QUuid::createUuid().toString(QUuid::WithoutBraces);
		QJsonObject row{{"id", id},
				{"mime", "text"},
				{"source", "legacy"},
				{"note", "legacy note"},
				{"created", QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs)},
				{"vector", QJsonArray{1., 0., 0.}}};
		QFile legacy(storage.filePath(space + ".json"));
		if (!legacy.open(QIODevice::WriteOnly) ||
		    legacy.write(QJsonDocument(QJsonObject{{"version", 1}, {"space", space}, {"rows", QJsonArray{row}}})
				     .toJson(QJsonDocument::Compact)) <= 0)
			return 80;
		legacy.close();
		soma::VectorIndex index(storage.path(), space);
		if (!index.rows() || index.rows()->size() != 1)
			return 81;
		const auto added = index.put("text", "new", "new note", QJsonArray{0., 1., 0.});
		const auto vectorFile = vector_path(storage, space);
		if (added.isEmpty() || vectorFile.isEmpty() || !QFileInfo::exists(vectorFile))
			return 82;
		soma::VectorIndex reopened(storage.path(), space);
		auto rows = reopened.rows();
		if (!rows || rows->size() != 2)
			return 83;
		QFile metadata(storage.filePath(space + ".json"));
		if (!metadata.open(QIODevice::ReadOnly))
			return 84;
		const auto root = QJsonDocument::fromJson(metadata.readAll()).object();
		if (root.value("version").toInt() != 2 || root.value("rows").toArray().first().toObject().contains("vector"))
			return 85;
		auto hits = reopened.search(QJsonArray{1., 0., 0.});
		if (!hits || hits->size() != 2 || hits->first().id != id)
			return 86;
	}
	{
		QTemporaryDir storage;
		const QString space(64, 'd');
		soma::VectorIndex index(storage.path(), space);
		const auto id = index.put("text", "source", "note", QJsonArray{1., 0.});
		if (id.isEmpty())
			return 87;
		QFile vectors(vector_path(storage, space));
		if (!vectors.open(QIODevice::ReadWrite) || vectors.seek(60) == false || vectors.write("X", 1) != 1)
			return 88;
		vectors.close();
		if (index.rows() || !index.put("text", "other", "other", QJsonArray{0., 1.}).isEmpty())
			return 89;
	}
	{
		QTemporaryDir storage;
		const QString space(64, '9');
		soma::VectorIndex index(storage.path(), space);
		const auto first = index.put("text", "first", "first note", QJsonArray{1., 0.});
		if (first.isEmpty())
			return 97;
		const auto metadataPath = storage.filePath(space + ".json");
		QFile metadata(metadataPath);
		if (!metadata.open(QIODevice::ReadOnly))
			return 98;
		const auto oldMetadata = metadata.readAll();
		metadata.close();
		const auto oldVectorPath = vector_path(storage, space);
		QFile oldVector(oldVectorPath);
		if (oldVectorPath.isEmpty() || !oldVector.open(QIODevice::ReadOnly))
			return 99;
		const auto oldBytes = oldVector.readAll();
		oldVector.close();
		if (index.put("text", "second", "second note", QJsonArray{0., 1.}).isEmpty())
			return 100;
		const auto newVectorPath = vector_path(storage, space);
		if (newVectorPath.isEmpty() || newVectorPath == oldVectorPath)
			return 101;
		QFile restoreMetadata(metadataPath);
		if (!restoreMetadata.open(QIODevice::WriteOnly | QIODevice::Truncate) ||
		    restoreMetadata.write(oldMetadata) != oldMetadata.size())
			return 102;
		restoreMetadata.close();
		QFile restoreVector(oldVectorPath);
		if (!restoreVector.open(QIODevice::WriteOnly | QIODevice::Truncate) ||
		    restoreVector.write(oldBytes) != oldBytes.size())
			return 103;
		restoreVector.close();
		soma::VectorIndex recovered(storage.path(), space);
		auto rows = recovered.rows();
		if (!rows || rows->size() != 1 || rows->first().id != first ||
		    !QFileInfo::exists(newVectorPath))
			return 104;
	}
	{
		QTemporaryDir storage;
		const QString space(64, 'e');
		soma::VectorIndex index(storage.path(), space);
		const auto id = index.put("text", "source", "note", QJsonArray{1.});
		if (id.isEmpty() || !index.remove(id))
			return 90;
		soma::VectorIndex reopened(storage.path(), space);
		auto rows = reopened.rows();
		if (!rows || !rows->isEmpty() || !reopened.search(QJsonArray{1.}) ||
		    reopened.search(QJsonArray{1., 0.}) ||
		    !reopened.put("text", "wrong dimension", "new", QJsonArray{1., 0.}).isEmpty() ||
		    reopened.put("text", "new", "new", QJsonArray{1.}).isEmpty())
			return 91;
	}
	{
		QTemporaryDir storage;
		const QString space(64, 'f');
		soma::VectorIndex index(storage.path(), space);
		const int capacity = qEnvironmentVariableIsSet("SOMA_TEST_FULL_CAPACITY") ? 4096 : 130;
		for (int i = 0; i < capacity; ++i)
			if (index.put("text", "source", "note", QJsonArray{double(i + 1)}).isEmpty())
				return 92;
		auto rows = index.rows();
		if (!rows || rows->size() != capacity)
			return 93;
		if (capacity == 4096 && !index.put("text", "overflow", "note", QJsonArray{1.}).isEmpty())
			return 96;
	}
	{
		QTemporaryDir storage;
		const QString space(64, '0');
		soma::VectorIndex index(storage.path(), space);
		if (index.put("text", "one", "generic", QJsonArray{1., 0.}).isEmpty() ||
		    index.put("text", "two", "HAZELQUARTZ codename", QJsonArray{0.8, 0.6}).isEmpty())
			return 94;
		const QJsonArray query{1., 0.};
		auto cosine = index.search(query);
		auto hybrid = index.search(query, "HAZELQUARTZ");
		if (!cosine || !hybrid || cosine->first().note != "generic" || hybrid->first().note != "HAZELQUARTZ codename" ||
		    hybrid->first().cosineScore <= 0)
			return 95;
	}
	return 0;
}

int main(int argc, char **argv)
{
	QCoreApplication app(argc, argv);
	if (const int rc = search_equivalence_checks())
		return rc;
	if (const int rc = vector_v2_checks())
		return rc;
	{
		QTemporaryDir storage;
		const QString space(64, 'a'), other(64, 'b');
		soma::VectorIndex index(storage.path(), space);
		auto red = index.put("image/png", "red source", "red note", QJsonArray{1., 0., 0.});
		auto blue = index.put("image/png", "blue source", "blue note", QJsonArray{0., 1., 0.});
		if (red.isEmpty() || blue.isEmpty() ||
		    !index.put("audio/wav", "audio", "invalid", QJsonArray{0., 0., 0.}).isEmpty())
			return 60;
		if (!index.put("text", "bad dimensions", "note", QJsonArray{1., 0.}).isEmpty())
			return 61;
		soma::VectorIndex reopened(storage.path(), space);
		auto hits = reopened.search(QJsonArray{.8, .2, 0.});
		if (!hits || hits->size() != 2 || hits->first().id != red || hits->first().score < .9)
			return 62;
		soma::VectorIndex isolated(storage.path(), other);
		auto empty = isolated.search(QJsonArray{.8, .2, 0.});
		if (!empty || !empty->isEmpty() || reopened.search(QJsonArray{1., 0.}))
			return 63;
		QJsonObject receipt{{"space", space},
				    {"binding_revision", "7"},
				    {"data", QJsonArray{QJsonObject{{"id", red},
								    {"mime", "image/png"},
								    {"source", "red source"},
								    {"note", "red note"},
								    {"created", hits->first().created},
								    {"score", hits->first().score}}}}};
		auto review = soma::LocalRecall::prepare(receipt, space, 7, reopened);
		if (!review || review->evidence().first().toObject().value("text") != "red note" ||
		    review->evidence().first().toObject().value("scope") != "shared-local" ||
		    review->evidence().first().toObject().value("raw_media_available") != false ||
		    !review->current(space, 7, reopened) || review->current(other, 7, reopened) ||
		    review->current(space, 8, reopened))
			return 72;
		auto forged = receipt;
		auto altered = forged.value("data").toArray();
		auto row = altered.first().toObject();
		row["note"] = "forged note";
		altered[0] = row;
		forged["data"] = altered;
		if (soma::LocalRecall::prepare(forged, space, 7, reopened))
			return 73;
		if (!reopened.remove(red) || reopened.search(QJsonArray{1., 0., 0.})->size() != 1 ||
		    review->current(space, 7, reopened))
			return 64;
		QFile corrupt(storage.filePath(space + ".json"));
		if (!corrupt.open(QIODevice::WriteOnly | QIODevice::Truncate) || corrupt.write("corrupt") != 7)
			return 65;
		corrupt.close();
		if (!reopened.put("text", "note", "note", QJsonArray{1., 0., 0.}).isEmpty() || reopened.rows() ||
		    !corrupt.open(QIODevice::ReadOnly) || corrupt.readAll() != "corrupt")
			return 66;
	}
	{
		QTemporaryDir dir;
		auto file = dir.filePath("weights.gguf");
		QFile f(file);
		if (!f.open(QIODevice::WriteOnly) || f.write("GGUFfixture") != 11)
			return 67;
		f.close();
		auto stamp = soma::ArtifactStamp::read(file);
		soma::EmbeddingSpace spec{{stamp}, QString("raw-v1;mean;ctx=2048")};
		auto hash = spec.fingerprint();
		if (hash.size() != 64 || !spec.current() || spec.fingerprint() != hash)
			return 68;
		auto other = spec;
		other.options += ";image=280";
		if (other.fingerprint() == hash)
			return 69;
		if (!f.open(QIODevice::Append) || f.write("changed") != 7)
			return 70;
		f.close();
		if (spec.current() || !spec.fingerprint().isEmpty())
			return 71;
	}
	soma::MemoryClient client;
	QEventLoop loop;
	QJsonObject value;
	QString error;
	auto receive = [&](QJsonObject response, QString failure) {
		value = response;
		error = failure;
		loop.quit();
	};
	auto wait = [&] {
		QTimer timer;
		timer.setSingleShot(true);
		QObject::connect(&timer, &QTimer::timeout, &loop, &QEventLoop::quit);
		timer.start(10000);
		loop.exec();
		return timer.isActive() && error.isEmpty();
	};
	if (argc == 2) {
		const auto port = QString::fromUtf8(argv[1]).toUShort();
		const auto key = qEnvironmentVariable("SOMA_TEST_KEY");
		if (!client.create(port, key, "soma_native", receive) || !wait())
			return 1;
		if (!client.ingest(port, key, "soma_native", "OBS tracks facial landmarks and hand motion.", "sight",
				   receive) ||
		    !wait())
			return 2;
		if (!client.ingest(port, key, "soma_native", "Sound synthesizes voices and music.", "sound", receive) ||
		    !wait())
			return 3;
		if (!client.search(port, key, "soma_native", "hand tracking", receive) || !wait() ||
		    value.value("data").toArray().first().toObject().value("source_uri").toString() != "sight")
			return 4;
		if (!client.embed(port, key, "soma-embed", "visual tracking", receive) || !wait() ||
		    value.value("data").toArray().first().toObject().value("embedding").toArray().size() != 768)
			return 5;
		fprintf(stderr, "Native Soma memory adapter: real create, ingest, retrieval, embeddings PASS\n");
		// Same query, independent persisted agent IDs and source provenance.
		QTemporaryDir dir;
		soma::AgentProfiles profiles(dir.filePath("agents.json"));
		if (!profiles.load())
			return 20;
		const auto producer = profiles.create("Producer", "Answer concisely from evidence.", "");
		const auto narrator = profiles.create("Narrator", "Answer concisely from evidence.", "");
		soma::AgentProfiles restored(dir.filePath("agents.json"));
		if (producer.isEmpty() || narrator.isEmpty() || !restored.load())
			return 21;
		soma::AgentMemory memory;
		const QString question = "What is the project codename? Reply only with the codename.";
		for (const auto &pair :
		     {qMakePair(producer, QString("JUNIPER")), qMakePair(narrator, QString("ORCHID"))}) {
			if (!memory.create(port, key, pair.first, receive) || !wait() ||
			    !memory.store(port, key, pair.first, "The project codename is " + pair.second + ".",
					  receive) ||
			    !wait())
				return 22;
		}
		QVector<QJsonArray> prepared;
		for (const auto &pair :
		     {qMakePair(producer, QString("JUNIPER")), qMakePair(narrator, QString("ORCHID"))}) {
			if (!memory.search(port, key, pair.first, question, receive) || !wait())
				return 23;
			auto hits = value.value("data").toArray();
			auto messages = soma::AgentConversation{}.messages(*restored.find(pair.first), question, hits);
			const auto body = QString::fromUtf8(QJsonDocument(messages).toJson(QJsonDocument::Compact));
			if (messages.isEmpty() || !body.contains(pair.second) ||
			    body.contains(pair.first == producer ? "ORCHID" : "JUNIPER"))
				return 24;
			prepared.append(messages);
		}
		fprintf(stderr,
			"Actual Chimera agent collections: independent retrieval and exact reviewed messages PASS\n");
		const auto runtime = qEnvironmentVariable("SOMA_TEST_AGENT_RUNTIME");
		const auto model = qEnvironmentVariable("SOMA_TEST_AGENT_MODEL");
		if (!runtime.isEmpty() && !model.isEmpty()) {
			soma::ManagedModel managed;
			if (!managed.start({runtime, model, 0, 1024, 2, true}))
				return 25;
			QElapsedTimer elapsed;
			elapsed.start();
			while (!managed.ready() && elapsed.elapsed() < 45000) {
				QTimer::singleShot(100, &loop, &QEventLoop::quit);
				loop.exec();
			}
			auto target = managed.target();
			if (!target)
				return 26;
			soma::LlamaClient llama;
			for (int i = 0; i < prepared.size(); ++i) {
				QString answer, failure;
				bool done = false;
				if (!llama.chatMessages(
					    target->port, target->model, prepared.at(i),
					    [&](QString text, QString err) {
						    answer = text;
						    failure = err;
						    done = true;
						    loop.quit();
					    },
					    target->key, 128))
					return 27;
				QTimer timer;
				timer.setSingleShot(true);
				QObject::connect(&timer, &QTimer::timeout, &loop, &QEventLoop::quit);
				timer.start(90000);
				loop.exec();
				fprintf(stderr, "Actual agent %d recall answer: %s; error: %s\n", i + 1,
					qPrintable(answer), qPrintable(failure));
				if (!done || !failure.isEmpty() ||
				    !answer.contains(i == 0 ? "JUNIPER" : "ORCHID", Qt::CaseInsensitive) ||
				    answer.contains(i == 0 ? "ORCHID" : "JUNIPER", Qt::CaseInsensitive))
					return 28;
			}
			managed.shutdown();
		}
		const auto generationPort = qEnvironmentVariable("SOMA_TEST_GENERATION_PORT").toUShort();
		if (generationPort) {
			if (!client.ingest(port, key, "soma_native", "The secret project codename is JUNIPER.",
					   "project-note", receive) ||
			    !wait())
				return 13;
			const QString question = "What is the project codename? Reply with the codename only.";
			if (!client.search(port, key, "soma_native", question, receive) || !wait())
				return 14;
			const auto hits = value.value("data").toArray();
			if (hits.isEmpty() || hits.first().toObject().value("source_uri") != "project-note")
				return 15;
			const auto prompt = soma::compose_prompt(question, {}, hits);
			soma::LlamaClient llama;
			QString answer, failure;
			if (!llama.chat(generationPort, "soma-smoke", prompt, [&](QString text, QString err) {
				    answer = text;
				    failure = err;
				    loop.quit();
			    }))
				return 16;
			QTimer timer;
			timer.setSingleShot(true);
			QObject::connect(&timer, &QTimer::timeout, &loop, &QEventLoop::quit);
			timer.start(90000);
			loop.exec();
			fprintf(stderr, "Native RAG answer: %s; error: %s\n", qPrintable(answer), qPrintable(failure));
			if (!timer.isActive() || !failure.isEmpty() || !answer.contains("JUNIPER", Qt::CaseInsensitive))
				return 17;
		}
		return 0;
	}
	QTcpServer server;
	if (!server.listen(QHostAddress::LocalHost))
		return 6;
	QObject::connect(&server, &QTcpServer::newConnection, &server, [&] {
		auto *socket = server.nextPendingConnection();
		QObject::connect(socket, &QTcpSocket::readyRead, socket, [socket] {
			auto bytes = socket->property("request").toByteArray() + socket->readAll();
			socket->setProperty("request", bytes);
			if (!bytes.contains("hand tracking") || !bytes.contains("Authorization: Bearer fixture"))
				return;
			QByteArray body =
				R"({"object":"list","data":[{"source_uri":"sight","text":"<b>literal</b>","document_id":1,"chunk_index":0,"distance":0.2}]})";
			if (!bytes.startsWith("POST /v1/vector_stores/notes/search ") || bytes.contains("malformed"))
				body = "{}";
			socket->write(
				"HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nConnection: close\r\nContent-Length: " +
				QByteArray::number(body.size()) + "\r\n\r\n" + body);
			socket->disconnectFromHost();
		});
	});
	const auto port = server.serverPort();
	if (client.search(port, "", "notes", "hand tracking", receive) ||
	    client.search(port, "fixture", "../notes", "hand tracking", receive) ||
	    client.search(port, "fixture", "notes", "", receive))
		return 7;
	if (!client.search(port, "fixture", "notes", "hand tracking", receive) ||
	    client.search(port, "fixture", "notes", "hand tracking", receive) || !wait())
		return 8;
	if (value.value("data").toArray().first().toObject().value("text").toString() != "<b>literal</b>")
		return 9;
	if (!client.search(port, "fixture", "notes", "hand tracking malformed", receive) || wait() ||
	    error != "Unexpected memory provider response" || !value.isEmpty())
		return 12;
	if (!client.search(port, "fixture", "notes", "hand tracking", receive))
		return 10;
	client.cancel();
	if (client.busy())
		return 11;
	// Explicit local bytes only: no file or URL inputs, no unbounded payload.
	if (client.embedMedia(port, "fixture", "soma-embedding", "image/png", QByteArray("bad"), receive) ||
	    client.embedMedia(port, "fixture", "soma-embedding", "audio/wav", QByteArray(190000, 'x'), receive) ||
	    client.embedMedia(port, "fixture", "soma-embedding", "video/mp4", QByteArray("bad"), receive))
		return 40;
	return 0;
}
