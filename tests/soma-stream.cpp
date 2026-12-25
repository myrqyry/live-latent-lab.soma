#include "soma/stream-client.hpp"
#include <QCoreApplication>
#include <QEventLoop>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTimer>
#include <cstdio>

static bool waitFor(std::function<bool()> pred, int ms)
{
	QElapsedTimer elapsed;
	elapsed.start();
	while (!pred() && elapsed.elapsed() < ms) {
		QEventLoop loop;
		QTimer::singleShot(10, &loop, &QEventLoop::quit);
		loop.exec();
	}
	return pred();
}

int main(int argc, char **argv)
{
	QCoreApplication app(argc, argv);
	soma::StreamClient client;
	QString text, error, partial;
	bool finished = false;
	std::optional<soma::RequestCost> cost;
	auto progress = [&](QString value) {
		partial = value;
	};
	auto complete = [&](QString value, QString failure) {
		text = value;
		error = failure;
		finished = true;
	};
	if (argc == 3) {
		if (!client.chat(QString::fromUtf8(argv[1]).toUShort(), QString::fromUtf8(argv[2]), "Reply with Hello.",
				 progress, complete, qEnvironmentVariable("SOMA_TEST_GENERATION_KEY"), 256) ||
		    !waitFor([&] { return finished; }, 90000) || !error.isEmpty() ||
		    !text.contains("hello", Qt::CaseInsensitive) || partial != text) {
			fprintf(stderr, "Stream failure: %s / %s\n", qPrintable(text), qPrintable(error));
			return 11;
		}
		fprintf(stderr, "Real streaming response: %s\n", qPrintable(text));
		return 0;
	}
	QTcpServer server;
	if (!server.listen(QHostAddress::LocalHost))
		return 1;
	int mode = 0;
	QObject::connect(&server, &QTcpServer::newConnection, &server, [&] {
		auto *socket = server.nextPendingConnection();
		QObject::connect(socket, &QTcpSocket::readyRead, socket, [socket, &mode] {
			auto bytes = socket->property("request").toByteArray() + socket->readAll();
			socket->setProperty("request", bytes);
			if (!bytes.contains("hello") || !bytes.contains("Authorization: Bearer fixture"))
				return;
			if (!bytes.contains("\"stream\":true"))
				return;
			QByteArray body = "data: {\"choices\":[{\"delta\":{\"role\":\"assistant\"}}]}\r\n\r\n";
			body += "data: {\"choices\":[{\"delta\":{\"reasoning_content\":\"private thought\"}}]}\n\n";
			body += "data: {\"choices\":[{\"delta\":{\"content\":\"Hello \"}}]}\n\n";
			body += "data: {\"choices\":[{\"delta\":{\"content\":\"world\"},\"finish_reason\":\"stop\"}]}\n\n";
			if (!bytes.contains("\"stream_options\":{\"include_usage\":true}"))
				return;
			if (mode == 0) {
				body += "data: {\"choices\":[],\"usage\":{\"prompt_tokens\":5,\"completion_tokens\":2},"
					"\"timings\":{\"draft_n\":4,\"draft_n_accepted\":3}}\n\n";
				body += "data: [DONE]\n\n";
			} else if (mode == 3) {
				body += "data: {\"choices\":[],\"usage\":{\"prompt_tokens\":-1,\"completion_tokens\":1.5},"
					"\"timings\":{\"draft_n\":2,\"draft_n_accepted\":3}}\n\ndata: [DONE]\n\n";
			}
			if (mode == 2)
				body = "data: not-json\n\n";
			if (mode == 4)
				body = "data: {\"choices\":[],\"usage\":{\"prompt_tokens\":7,\"completion_tokens\":0},\"timings\":{\"predicted_per_second\":11.0}}\n\ndata: [DONE]\n\n";
			if (mode == 5)
				body = "data: {\"choices\":[],\"usage\":{\"prompt_tokens\":9}}\n\ndata: not-json\n\ndata: [DONE]\n\n";

			socket->write(
				"HTTP/1.1 200 OK\r\nContent-Type: text/event-stream\r\nConnection: close\r\nContent-Length: " +
				QByteArray::number(body.size()) + "\r\n\r\n" + body.left(35));
			QTimer::singleShot(30, socket, [socket, body] {
				socket->write(body.mid(35));
				socket->disconnectFromHost();
			});
		});
	});
	const auto port = server.serverPort();
	auto submit = [&] {
		cost.reset();
		return client.chat(port, "fixture", "hello", progress, complete, "fixture", 256,
				   [&](soma::RequestCost result) { cost = result; });
	};
	if (!submit() || submit() || !waitFor([&] { return finished; }, 3000) || !error.isEmpty() ||
	    text != "Hello world" || partial != text || client.busy() || !cost || cost->promptTokens != 5 ||
	    cost->completionTokens != 2 || cost->draftTokens != 4 || cost->draftAcceptedTokens != 3 ||
	    cost->elapsedMs < 0)
		return 2;
	mode = 1;
	finished = false;
	if (!submit() || !waitFor([&] { return finished; }, 3000) || error.isEmpty() || !text.isEmpty() || cost)
		return 3;
	mode = 2;
	finished = false;
	if (!submit() || !waitFor([&] { return finished; }, 3000) || error.isEmpty() || cost)
		return 4;
	mode = 3;
	finished = false;
	if (!submit() || !waitFor([&] { return finished; }, 3000) || !error.isEmpty() || !cost || cost->promptTokens ||
	    cost->completionTokens || cost->draftTokens || cost->draftAcceptedTokens)
		return 7;
	mode = 4;
	finished = false;
	if (!submit() || !waitFor([&] { return finished; }, 3000) || error.isEmpty() || !text.isEmpty() || !cost ||
	    cost->promptTokens != 7 || cost->completionTokens != 0 || cost->decodeTokensPerSecond != 11.0)
		return 10;
	mode = 5;
	finished = false;
	if (!submit() || !waitFor([&] { return finished; }, 3000) || error.isEmpty() || cost)
		return 12;
	// A cancellation or replacement from an external receipt must revoke
	// the remaining callbacks of the retired stream.
	mode = 0;
	finished = false;
	bool receiptCalled = false, replacementAccepted = false, oldCompleted = false;
	if (!client.chat(
		    port, "fixture", "hello", progress, [&](QString, QString) { oldCompleted = true; }, "fixture", 256,
		    [&](soma::RequestCost) {
			    receiptCalled = true;
			    client.cancel();
			    replacementAccepted = submit();
		    }) ||
	    !waitFor([&] { return receiptCalled; }, 3000) || !replacementAccepted ||
	    !waitFor([&] { return finished; }, 3000) || oldCompleted || !error.isEmpty() || text != "Hello world" ||
	    client.busy())
		return 9;
	finished = false;
	if (!submit())
		return 5;
	client.cancel();
	if (client.busy() || finished || cost)
		return 6;
	puts("Streaming: fragmented SSE, thought exclusion, terminal marker, bounded metrics and cancellation PASS");
}
