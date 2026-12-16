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

int main(int argc, char **argv)
{
	QCoreApplication app(argc, argv);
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
