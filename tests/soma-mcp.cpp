#include "soma/mcp-client.hpp"
#include <QCoreApplication>
#include <QEventLoop>
#include <QTcpServer>
#include <QTcpSocket>
#include <QElapsedTimer>
#include <cstdio>
static bool waitFor(std::function<bool()> pred, int ms = 5000)
{
	QElapsedTimer t;
	t.start();
	while (!pred() && t.elapsed() < ms) {
		QEventLoop loop;
		QTimer::singleShot(10, &loop, &QEventLoop::quit);
		loop.exec();
	}
	return pred();
}
int main(int argc, char **argv)
{
	QCoreApplication app(argc, argv);
	soma::McpClient client;
	const QJsonObject mixed{{"content",
				 QJsonArray{QJsonObject{{"type", "text"}, {"text", "<b>literal</b>"}},
					    QJsonObject{{"type", "resource"},
							{"resource", QJsonObject{{"uri", "https://example.com"}}}}}},
				{"structuredContent", QJsonObject{{"count", 2}}}};
	const auto readable = soma::mcp_readable_result(mixed);
	if (!readable.startsWith("<b>literal</b>") || !readable.contains("Non-text content") ||
	    !readable.contains("\"count\": 2") || readable.contains("https://example.com"))
		return 9;
	const QJsonArray catalog{
		QJsonObject{{"name", "status"}, {"inputSchema", QJsonObject{{"type", "object"}}}},
		QJsonObject{{"name", "echo"},
			    {"description", "Echo a message"},
			    {"inputSchema",
			     QJsonObject{{"type", "object"},
					 {"properties", QJsonObject{{"text", QJsonObject{{"type", "string"}}}}}}}}};
	const auto prompt = soma::mcp_selection_prompt("Echo hello", catalog);
	if (prompt.isEmpty() || !prompt.contains("untrusted data") || !prompt.contains("status") ||
	    !prompt.contains("Echo hello") || !prompt.contains("inputSchema"))
		return 70;
	const auto selection = soma::mcp_selection_result(R"({"tool":"echo","arguments":{"text":"hello"}})", catalog);
	if (!selection || selection->tool != catalog[1].toObject() || selection->arguments.value("text") != "hello")
		return 71;
	const auto none = soma::mcp_selection_result(R"({"tool":null,"arguments":{}})", catalog);
	if (!none || !none->tool.isEmpty())
		return 72;
	for (auto bad : {R"({"tool":"invented","arguments":{}})", R"({"tool":"echo","arguments":[]})",
			 R"({"tool":null,"arguments":{"text":"hello"}})",
			 R"({"tool":"echo","arguments":{},"execute":true})", R"({"tool":"echo"})", "not JSON"})
		if (soma::mcp_selection_result(QString::fromUtf8(bad), catalog))
			return 73;
	if (!soma::mcp_selection_prompt(
		     "question", QJsonArray{QJsonObject{{"name", "large"}, {"description", QString(14000, 'x')}}})
		     .isEmpty() ||
	    !soma::mcp_selection_prompt(" ", catalog).isEmpty() ||
	    !soma::mcp_selection_prompt("question", {}).isEmpty())
		return 74;
	if (!soma::mcp_revision_carry(R"({"text":"same"})", R"({"text": "same"})").isEmpty() ||
	    !soma::mcp_revision_carry("not JSON", R"({"text":"x"})").isEmpty() ||
	    !soma::mcp_revision_carry(R"({"text":"x"})", "[]").isEmpty() ||
	    !soma::mcp_revision_carry(QString(8200, 'x'), R"({"text":"x"})").isEmpty() ||
	    !soma::mcp_revision_carry(
		     R"({"text":"x"})",
		     QJsonDocument(QJsonObject{{"text", QString(8200, 'y')}}).toJson(QJsonDocument::Compact))
		     .isEmpty())
		return 75;
	const auto carry = soma::mcp_revision_carry(R"({"text":"rejected"})", R"({"text":"reviewed","count":2})");
	if (carry.isEmpty() || carry.value("previous_draft").toObject().value("text") != "rejected" ||
	    carry.value("reviewed_arguments").toObject().value("text") != "reviewed" ||
	    carry.value("reviewed_arguments").toObject().value("count") != 2)
		return 76;
	const auto schema = QString::fromUtf8(QJsonDocument(catalog[1].toObject()).toJson(QJsonDocument::Compact));
	const auto basePrompt = soma::mcp_argument_prompt(schema, "Echo hello");
	if (basePrompt.isEmpty() || basePrompt.contains("Revision context") || !basePrompt.contains("untrusted") ||
	    !basePrompt.contains("Echo hello") || !soma::mcp_argument_prompt("", "Echo hello").isEmpty() ||
	    !soma::mcp_argument_prompt(schema, " ").isEmpty() ||
	    !soma::mcp_argument_prompt(schema, QString(3000, 'q')).isEmpty() ||
	    !soma::mcp_argument_prompt(QString(9000, 's'), "Echo hello").isEmpty())
		return 77;
	auto withCarry = carry;
	withCarry["tool"] = "echo";
	const auto carriedPrompt = soma::mcp_argument_prompt(schema, "Echo hello", withCarry);
	if (carriedPrompt.isEmpty() || !carriedPrompt.contains("Revision context") ||
	    !carriedPrompt.contains("reviewed_arguments") || !carriedPrompt.contains("untrusted") ||
	    !carriedPrompt.contains("\"tool\":\"echo\""))
		return 78;
	if (!soma::mcp_argument_prompt(schema, "Echo hello", QJsonObject{{"too_large", QString(13000, 'x')}}).isEmpty())
		return 79;
	if (argc == 2) {
		if (!client.connectTo(QString::fromUtf8(argv[1])) || !waitFor([&] { return !client.busy(); }) ||
		    !client.ready() || client.tools().size() != 2)
			return 60;
		auto tool = client.tools().first().toObject();
		for (const auto t : client.tools())
			if (t.toObject().value("name") == "echo")
				tool = t.toObject();
		if (!client.call(tool, QJsonObject{{"text", "actual SDK echo"}}) ||
		    !waitFor([&] { return !client.busy(); }) || !client.result().contains("actual SDK echo") ||
		    !client.ready())
			return 61;
		puts("Actual SDK tools/list + tools/call PASS");
		client.disconnect();
		return 0;
	}
	if (soma::mcp_endpoint("https://example.com/mcp").isEmpty() == false ||
	    soma::mcp_endpoint("http://127.0.0.1:1234/mcp?token=x").isEmpty() == false ||
	    soma::mcp_endpoint("http://user@127.0.0.1:1234/mcp").isEmpty() == false)
		return 1;
	QTcpServer server;
	if (!server.listen(QHostAddress::LocalHost))
		return 2;
	int calls = 0, lists = 0, mode = 0;
	bool headers = true;
	QObject::connect(&server, &QTcpServer::newConnection, &server, [&] {
		auto *s = server.nextPendingConnection();
		QObject::connect(s, &QTcpSocket::readyRead, s, [&, s] {
			auto bytes = s->property("request").toByteArray() + s->readAll();
			s->setProperty("request", bytes);
			auto split = bytes.indexOf("\r\n\r\n");
			if (split < 0)
				return;
			auto doc = QJsonDocument::fromJson(bytes.mid(split + 4));
			if (!doc.isObject())
				return;
			auto request = doc.object(), params = request.value("params").toObject();
			auto method = request.value("method").toString();
			auto id = request.value("id");
			QJsonObject result;
			QByteArray type = "application/json", status = "200 OK", extra, body;
			if (method == "initialize") {
				result = {{"protocolVersion", "2025-11-25"},
					  {"capabilities", QJsonObject{{"tools", QJsonObject{}}}},
					  {"serverInfo", QJsonObject{{"name", "fixture"}, {"version", "1"}}}};
				extra = "Mcp-Session-Id: fixture-session\r\n";
			} else {
				headers = headers && bytes.toLower().contains("mcp-session-id: fixture-session") &&
					  bytes.toLower().contains("mcp-protocol-version: 2025-11-25");
				if (method == "notifications/initialized") {
					status = "202 Accepted";
				} else if (method == "tools/list") {
					++lists;
					QJsonObject tool{{"name", "echo"},
							 {"description", mode == 1 ? "changed" : "echo text"},
							 {"inputSchema", QJsonObject{{"type", "object"}}}};
					if (params.value("cursor") == "next")
						result = {{"tools",
							   QJsonArray{QJsonObject{{"name", "other"},
										  {"inputSchema",
										   QJsonObject{{"type", "object"}}}}}}};
					else
						result = {{"tools", QJsonArray{tool}}, {"nextCursor", "next"}};
				} else if (method == "tools/call") {
					++calls;
					result = {{"content",
						   QJsonArray{QJsonObject{
							   {"type", "text"},
							   {"text",
							    params.value("arguments").toObject().value("text")}}}},
						  {"isError", mode == 2}};
					type = "text/event-stream";
				} else
					return;
			}
			if (!id.isUndefined()) {
				body = QJsonDocument(QJsonObject{{"jsonrpc", "2.0"}, {"id", id}, {"result", result}})
					       .toJson(QJsonDocument::Compact);
				if (type == "text/event-stream")
					body = ": heartbeat\r\n\r\nevent: message\r\ndata: " + body + "\r\n\r\n";
			}
			s->write("HTTP/1.1 " + status + "\r\nContent-Type: " + type + "\r\n" + extra +
				 "Connection: close\r\nContent-Length: " + QByteArray::number(body.size()) +
				 "\r\n\r\n" + body);
			s->disconnectFromHost();
		});
	});
	auto endpoint = QString("http://127.0.0.1:%1/mcp").arg(server.serverPort());
	if (!client.connectTo(endpoint) || !waitFor([&] { return !client.busy(); }) || !client.ready() ||
	    client.tools().size() != 2 || lists != 2 || calls || !headers)
		return 3;
	auto tool = client.tools().first().toObject();
	mode = 1;
	if (!client.call(tool, QJsonObject{{"text", "hello"}}) || !waitFor([&] { return !client.busy(); }) || calls ||
	    !client.status().contains("changed"))
		return 4;
	mode = 0;
	if (!client.refresh() || !waitFor([&] { return !client.busy(); }))
		return 5;
	tool = client.tools().first().toObject();
	bool callNotification = false;
	const auto callListener = client.listeners().add([&] {
		if (!client.busy() && client.result().contains("notification-echo"))
			callNotification = true;
	});
	const bool callStarted =
		client.call(tool, QJsonObject{{"text", "notification-echo"}}) && !client.call(tool, {});
	const bool callFinished = waitFor([&] { return !client.busy() && callNotification; });
	client.listeners().remove(callListener);
	if (!callStarted || !callFinished || calls != 1 ||
	    !client.result().contains("notification-echo") || !client.ready() ||
	    client.readableResult() != "notification-echo")
		return 6;
	mode = 2;
	if (!client.call(tool, QJsonObject{{"text", "error result"}}) || !waitFor([&] { return !client.busy(); }) ||
	    calls != 2 || !client.status().contains("tool error"))
		return 7;
	client.disconnect();
	if (client.ready() || client.call(tool, {}))
		return 8;
	puts("MCP lifecycle, session headers, pagination, stale schema refusal, SSE tool result and disconnect PASS");
}
