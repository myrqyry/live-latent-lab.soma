#pragma once
// Deterministic HTTP boundary for the real Qt controls, not a vector model.
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTcpServer>
#include <QTcpSocket>
#include <QCheckBox>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QLabel>
#include <QSpinBox>
#include <QComboBox>
#include <functional>

inline bool verifyAgentRecallControls(QWidget *root, const std::function<bool(std::function<bool()>)> &wait)
{
	auto *list = root->findChild<QComboBox *>("soma-agent-list");
	auto *port = root->findChild<QSpinBox *>("soma-memory-port");
	auto *key = root->findChild<QLineEdit *>("soma-memory-key");
	auto *collection = root->findChild<QLineEdit *>("soma-memory-collection");
	auto *toggle = root->findChild<QPushButton *>("soma-agent-memory-toggle");
	auto *note = root->findChild<QPlainTextEdit *>("soma-agent-memory-note");
	auto *create = root->findChild<QPushButton *>("soma-agent-memory-create");
	auto *store = root->findChild<QPushButton *>("soma-agent-memory-store");
	auto *recall = root->findChild<QCheckBox *>("soma-agent-use-recall");
	auto *prepare = root->findChild<QPushButton *>("soma-agent-prepare-recall");
	auto *preview = root->findChild<QPlainTextEdit *>("soma-agent-recall-preview");
	auto *status = root->findChild<QLabel *>("soma-agent-memory-status");
	auto *question = root->findChild<QLineEdit *>("soma-agent-question");
	auto *send = root->findChild<QPushButton *>("soma-agent-send");
	auto *transcript = root->findChild<QPlainTextEdit *>("soma-agent-transcript");
	if (!list || !port || !key || !collection || !toggle || !note || !create || !store || !recall || !prepare ||
	    !preview || !status || !question || !send || !transcript || !preview->isReadOnly())
		return false;
	const QString id = list->currentData().toString();
	const auto name = "agent-" + id;
	QString source, stored;
	int writes = 0, searches = 0;
	bool foreign = false;
	QTcpServer server;
	if (id.isEmpty() || !server.listen(QHostAddress::LocalHost))
		return false;
	QObject::connect(&server, &QTcpServer::newConnection, &server, [&] {
		auto *socket = server.nextPendingConnection();
		QObject::connect(socket, &QTcpSocket::readyRead, socket, [&, socket] {
			auto bytes = socket->property("request").toByteArray() + socket->readAll();
			socket->setProperty("request", bytes);
			const auto split = bytes.indexOf("\r\n\r\n");
			if (split < 0)
				return;
			auto doc = QJsonDocument::fromJson(bytes.mid(split + 4));
			if (doc.isNull())
				return;
			const auto request = doc.object();
			QJsonObject reply;
			int code = 200;
			const auto path = QString::fromUtf8(bytes.left(bytes.indexOf("\r\n")));
			if (!bytes.contains("Authorization: Bearer agent-fixture"))
				code = 401;
			else if (path == "POST /v1/vector_stores HTTP/1.1" && request.value("name") == name) {
				reply = {{"id", name}};
				++writes;
			} else if (path == "POST /v1/vector_stores/" + name + "/files HTTP/1.1") {
				source = request.value("source_uri").toString();
				stored = request.value("text").toString();
				if (!source.startsWith("soma-agent://" + id + "/note/") ||
				    stored != "Recalled fixture note")
					code = 400;
				else {
					reply = {{"vector_store_id", name},
						 {"source_uri", source},
						 {"chunks_inserted", 1}};
					++writes;
				}
			} else if (path == "POST /v1/vector_stores/" + name + "/search HTTP/1.1" && !source.isEmpty()) {
				++searches;
				reply = {{"data",
					  QJsonArray{QJsonObject{{"source_uri", foreign ? QString("foreign") : source},
								 {"text", stored},
								 {"document_id", 1},
								 {"chunk_index", 0}}}}};
			} else
				code = 400;
			auto body = QJsonDocument(reply).toJson(QJsonDocument::Compact);
			socket->write("HTTP/1.1 " + QByteArray::number(code) + (code == 200 ? " OK" : " Error") +
				      "\r\nContent-Type: application/json\r\nConnection: close\r\nContent-Length: " +
				      QByteArray::number(body.size()) + "\r\n\r\n" + body);
			socket->disconnectFromHost();
		});
	});
	port->setValue(server.serverPort());
	key->setText("agent-fixture");
	collection->setText("must-not-use-general-collection");
	toggle->setChecked(true);
	if (!wait([&] { return create->isEnabled(); }))
		return false;
	create->click();
	if (!wait([&] { return writes == 1 && status->text() == "Collection created."; }))
		return false;
	note->setPlainText("Recalled fixture note");
	store->click();
	if (!wait([&] { return writes == 2 && note->toPlainText().isEmpty(); }))
		return false;
	question->setText("Find the indexed note");
	recall->setChecked(true);
	const auto before = transcript->toPlainText();
	if (send->isEnabled() || !prepare->isEnabled())
		return false;
	foreign = true;
	prepare->click();
	if (!wait([&] { return status->text().contains("provenance"); }) || send->isEnabled() ||
	    !preview->toPlainText().isEmpty())
		return false;
	foreign = false;
	prepare->click();
	if (!wait([&] { return send->isEnabled() && preview->toPlainText().contains(stored); }) ||
	    transcript->toPlainText() != before)
		return false;
	question->setText("New question");
	if (send->isEnabled() || !preview->toPlainText().isEmpty())
		return false;
	prepare->click();
	if (!wait([&] { return send->isEnabled(); }))
		return false;
	// Changing and restoring the endpoint still invalidates the reviewed request.
	key->setText("different-fixture");
	key->setText("agent-fixture");
	if (!wait([&] { return !send->isEnabled() && preview->toPlainText().isEmpty(); }))
		return false;
	prepare->click();
	if (!wait([&] { return send->isEnabled(); }))
		return false;
	send->click();
	if (!wait([&] { return transcript->toPlainText().contains("Agent recalled fixture"); }) ||
	    !preview->toPlainText().isEmpty() || searches != 4)
		return false;
	recall->setChecked(false);
	toggle->setChecked(false);
	key->clear();
	collection->clear();
	return true;
}
