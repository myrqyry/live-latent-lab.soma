#pragma once
#include <QTcpServer>
#include <QTcpSocket>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>

// Exercise the external OpenAI-compatible wire independently of managed
// process startup. The caller owns the OBS target and confirmation test.
struct ExternalComposerFixture {
	QTcpServer server;
	QString response, expectedPrompt;
	int requests = 0;
	uint64_t revision = 1;
	bool wire = true;
	ExternalComposerFixture()
	{
		QObject::connect(&server, &QTcpServer::newConnection, &server, [this] {
			auto *socket = server.nextPendingConnection();
			QObject::connect(socket, &QTcpSocket::readyRead, socket, [this, socket] {
				auto bytes = socket->property("request").toByteArray() + socket->readAll();
				socket->setProperty("request", bytes);
				auto split = bytes.indexOf("\r\n\r\n");
				if (split < 0)
					return;
				auto doc = QJsonDocument::fromJson(bytes.mid(split + 4));
				if (!doc.isObject())
					return;
				++requests;
				auto o = doc.object();
				wire = wire && bytes.startsWith("POST /v1/chat/completions ") &&
				       !bytes.toLower().contains("authorization:") &&
				       o.value("model") == "composer-fixture" && o.value("max_tokens") == 1536 &&
				       o.value("response_format").toObject().value("type") == "json_object" &&
				       o.value("messages")
					       .toArray()
					       .last()
					       .toObject()
					       .value("content")
					       .toString()
					       .contains(expectedPrompt);
				auto body = QJsonDocument(QJsonObject{{"choices",
								       QJsonArray{QJsonObject{
									       {"message",
										QJsonObject{{"content", response}}}}}}})
						    .toJson(QJsonDocument::Compact);
				socket->write(
					"HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nConnection: close\r\nContent-Length: " +
					QByteArray::number(body.size()) + "\r\n\r\n" + body);
				socket->disconnectFromHost();
			});
		});
	}
};
