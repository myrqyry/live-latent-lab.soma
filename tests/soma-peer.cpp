#include "soma/peer-inference.hpp"
#include <QCoreApplication>
#include <QEventLoop>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTimer>
#include <cstdio>

int main(int argc, char **argv)
{
	QCoreApplication app(argc, argv);
	soma::PeerInference peer;
	if (argc == 3) {
		if (!peer.configure(QString::fromUtf8(argv[1]).toUShort(), QString::fromUtf8(argv[2]),
				    qEnvironmentVariable("SOMA_TEST_GENERATION_KEY")))
			return 9;
		auto ticket = peer.submit("Reply with the word Hello.", false);
		if (ticket.isEmpty())
			return 10;
		QEventLoop loop;
		QTimer poll;
		QObject::connect(&poll, &QTimer::timeout, &loop, [&] {
			if (!peer.busy())
				loop.quit();
		});
		poll.start(50);
		QTimer::singleShot(90000, &loop, &QEventLoop::quit);
		loop.exec();
		auto result = peer.read(ticket);
		fprintf(stderr, "Actual shared model answer: %s\n", qPrintable(result.text));
		return result.state == "succeeded" && result.text.contains("Hello", Qt::CaseInsensitive) ? 0 : 11;
	}
	QTcpServer server;
	if (!server.listen(QHostAddress::LocalHost))
		return 1;
	const auto port = server.serverPort();
	QObject::connect(&server, &QTcpServer::newConnection, &server, [&] {
		auto *socket = server.nextPendingConnection();
		QObject::connect(socket, &QTcpSocket::readyRead, socket, [socket] {
			auto bytes = socket->property("request").toByteArray() + socket->readAll();
			socket->setProperty("request", bytes);
			if (!bytes.contains("hello") || !bytes.contains("Authorization: Bearer fixture"))
				return;
			const QByteArray body = R"({"choices":[{"message":{"content":"hello shader"}}]})";
			socket->write(
				"HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nConnection: close\r\nContent-Length: " +
				QByteArray::number(body.size()) + "\r\n\r\n" + body);
			socket->disconnectFromHost();
		});
	});
	if (peer.enabled() || !peer.submit("hello", false).isEmpty())
		return 2;
	if (!peer.configure(port, "test", "fixture") || !peer.enabled())
		return 3;
	if (!peer.submit("hello", true).isEmpty())
		return 4;
	auto ticket = peer.submit("hello", false);
	if (ticket.isEmpty() || !peer.busy() || !peer.submit("hello", false).isEmpty() ||
	    peer.read("wrong").state != "unknown" || peer.cancel("wrong"))
		return 5;
	QEventLoop loop;
	QTimer poll;
	QObject::connect(&poll, &QTimer::timeout, &loop, [&] {
		if (!peer.busy())
			loop.quit();
	});
	poll.start(10);
	QTimer::singleShot(3000, &loop, &QEventLoop::quit);
	loop.exec();
	auto result = peer.read(ticket);
	if (result.state != "succeeded" || result.text != "hello shader" || !peer.release(ticket) ||
	    peer.read(ticket).state != "unknown")
		return 6;
	auto other = peer.submit("hello", false);
	if (other.isEmpty() || other == ticket || !peer.cancel(other) || peer.read(other).state != "cancelled")
		return 7;
	peer.revoke();
	if (peer.enabled() || peer.busy() || peer.read(other).state != "unknown")
		return 8;
	puts("Peer admission, ownership, result and revoke PASS");
	return 0;
}
