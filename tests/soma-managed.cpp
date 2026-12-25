#include "soma/managed-model.hpp"
#include "soma/llama-client.hpp"
#include "soma/memory-client.hpp"
#include "soma/agent-profiles.hpp"
#include <QTemporaryDir>
#include <QCoreApplication>
#include <QEventLoop>
#include <QTemporaryFile>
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
		QTimer::singleShot(20, &loop, &QEventLoop::quit);
		loop.exec();
	}
	return pred();
}
int main(int argc, char **argv)
{
	QCoreApplication app(argc, argv);
	// Runtime claims are tri-state; missing/malformed claims are not false.
	auto caps = soma::MediaCapabilities::fromModel(QJsonObject{
		{"architecture", QJsonObject{{"input_modalities", QJsonArray{"text", "image", "future-modality"}}}}});
	if (!caps.known || caps.speech || !caps.permits("image/png") || caps.permits("audio/wav") ||
	    soma::MediaCapabilities::fromModel({}).known ||
	    soma::MediaCapabilities::fromModel(
		    QJsonObject{{"architecture", QJsonObject{{"input_modalities", QJsonArray{42}}}}})
		    .known)
		return 50;
	auto omni = soma::MediaCapabilities::fromModel(
		QJsonObject{{"architecture", QJsonObject{{"input_modalities", QJsonArray{"text", "image", "audio"}},
							 {"output_modalities", QJsonArray{"text", "audio"}}}}});
	if (!omni.known || !omni.audio || !omni.speech || !omni.permits("audio/wav"))
		return 51;
	const auto args = app.arguments();
	if (args.contains("--host")) {
		// Real child process fixture; deliberately serves only the authenticated model.
		const auto value = [&](QString flag) {
			return args.value(args.indexOf(flag) + 1);
		};
		if (value("--host") != "127.0.0.1" || value("--parallel") != "1")
			return 20;
		if (args.contains("--spec-type")) {
			const auto type = value("--spec-type");
			const auto expectedType = qEnvironmentVariable("SOMA_FIXTURE_SPEC_TYPE");
			const auto expectedMax = qEnvironmentVariable("SOMA_FIXTURE_DRAFT_MAX");
			bool parsed = false;
			int draftMax = 0;
			if (type == "draft-mtp") {
				draftMax = value("--spec-draft-n-max").toInt(&parsed);
				if (!args.contains("--spec-draft-model") || value("--spec-draft-ngl") != value("-ngl"))
					return 28;
			} else if (type == "ngram-simple") {
				draftMax = value("--spec-ngram-simple-size-m").toInt(&parsed);
				if (args.contains("--spec-draft-model") || args.contains("--spec-draft-ngl"))
					return 28;
			} else {
				return 28;
			}
			if (!parsed || draftMax < 1 || draftMax > 64 ||
			    (!expectedType.isEmpty() && type != expectedType) ||
			    (!expectedMax.isEmpty() && QString::number(draftMax) != expectedMax))
				return 28;
		}
		QFile key(value("--api-key-file"));
		if (!key.open(QIODevice::ReadOnly))
			return 21;
		const auto token = key.readAll().trimmed();
		const auto alias = value("--alias");
		const bool embedding = args.contains("--embedding");
		if (embedding && (alias != "soma-embedding" ||
				  value("--pooling") != qEnvironmentVariable("SOMA_TEST_EMBEDDING_POOLING", "mean")))
			return 25;
		if (token.size() < 32)
			return 22;
		int modelProbes = 0;
		const bool healthFixture = value("--threads") == "5";
		const bool speechStateFixture = value("--threads") == "6" && args.contains("--mmproj");
		QTcpServer server;
		if (!server.listen(QHostAddress::LocalHost, value("--port").toUShort()))
			return 23;
		QObject::connect(&server, &QTcpServer::newConnection, &server, [&] {
			auto *socket = server.nextPendingConnection();
			QObject::connect(socket, &QTcpSocket::readyRead, socket, [socket, token, alias, embedding, healthFixture, speechStateFixture, &modelProbes] {
				auto bytes = socket->property("request").toByteArray() + socket->readAll();
				socket->setProperty("request", bytes);
				if (!bytes.contains("\r\n\r\n"))
					return;
				const bool auth = bytes.contains("Authorization: Bearer " + token);
				const auto split = bytes.indexOf("\r\n\r\n");
				const bool chat = bytes.startsWith("POST /v1/chat/completions ");
				const bool embed = bytes.startsWith("POST /v1/embeddings ");
				if ((chat || embed) && QJsonDocument::fromJson(bytes.mid(split + 4)).isNull())
					return;
				QByteArray body =
					!auth ? "{}"
					: chat && !embedding
						? QByteArray(
							  bytes.contains("read-only OBS snapshot") &&
									  bytes.contains("Soma fixture color") &&
									  bytes.contains("property_values_included")
								  ? R"({"choices":[{"message":{"content":"Read-only inspection fixture"}}]})"
							  : bytes.contains("An authored musical structure cue") &&
									  bytes.contains("chorus power") &&
									  bytes.contains("position_ms")
								  ? R"({"choices":[{"message":{"content":"Music structure fixture response"}}]})"
							  : bytes.contains("public audience event") &&
									  bytes.contains("Hello scoped audience")
								  ? R"({"choices":[{"message":{"content":"Audience fixture response"}}]})"
							  : bytes.contains("retrieved_notes") &&
									  bytes.contains("Recalled fixture note")
								  ? R"({"choices":[{"message":{"content":"Agent recalled fixture"}}]})"
							  : bytes.contains("Propose a workflow")
								  ? R"({"choices":[{"message":{"content":"[{\"op\":\"set_current_program_scene\",\"target\":\"s2\",\"value\":true},{\"op\":\"set_scene_item_enabled\",\"target\":\"i1\",\"value\":false}]"}}]})"
							  : bytes.contains("Propose exactly one OBS action") &&
									  bytes.contains(
										  "\\\"request\\\":\\\"Second carried proposal fixture\\\"")
								  ? (bytes.contains("revision_context") &&
										     bytes.contains(
											     "First rejected action fixture") &&
										     bytes.contains(
											     "rejected_actions") &&
										     bytes.contains(
											     "set_current_program_scene")
									     ? R"({"choices":[{"message":{"content":"{\"op\":\"set_current_program_scene\",\"target\":\"s2\",\"value\":true}"}}]})"
									     : R"({"choices":[{"message":{"content":"not-json"}}]})")
							  : bytes.contains("Propose exactly one OBS action")
								  ? R"({"choices":[{"message":{"content":"{\"op\":\"set_current_program_scene\",\"target\":\"s2\",\"value\":true}"}}]})"
								  : R"({"choices":[{"message":{"content":"Managed fixture response"}}]})")
					: embed && embedding
						? R"({"data":[{"embedding":[0.1,0.2,0.3]}]})"
						: QJsonDocument(
							  QJsonObject{{"data", QJsonArray{QJsonObject{{"id", alias}}}}})
							  .toJson(QJsonDocument::Compact);
				if (auth && chat &&
				    bytes.contains("Design a Framerot MPEG-4 datamosh instrument patch") &&
				    bytes.contains("mv_x")) {
					QString patch =
						bytes.contains("Invalid instrument fixture")
							? QStringLiteral(R"({"wet_mix":0})")
							: QStringLiteral(
								  R"({"mv_x":-140,"frequency_high":150,"layer_compressed":true})");
					body = QJsonDocument(QJsonObject{{"choices",
									  QJsonArray{QJsonObject{
										  {"message",
										   QJsonObject{{"content", patch}}}}}}})
						       .toJson(QJsonDocument::Compact);
				}

				if (auth && chat && bytes.contains("Create a HyperDSP audio effect graph") &&
				    bytes.contains("gain_db")) {
					QString graph =
						bytes.contains("Invalid graph fixture")
							? QStringLiteral(
								  R"({"schema":1,"nodes":[{"effect":"ladspa:/untrusted","inputs":[{"source":-1,"weight":1}]}],"output":0})")
							: QStringLiteral(
								  R"({"schema":1,"nodes":[{"effect":"gain","params":{"gain_db":-6},"inputs":[{"source":-1,"weight":1}]}],"output":0})");
					body = QJsonDocument(QJsonObject{{"choices",
									  QJsonArray{QJsonObject{
										  {"message",
										   QJsonObject{{"content", graph}}}}}}})
						       .toJson(QJsonDocument::Compact);
				}

				if (auth && chat && bytes.contains("Select and draft ONE MCP tool invocation")) {
					const auto request = QJsonDocument::fromJson(bytes.mid(split + 4)).object();
					const auto prompt = request.value("messages")
								    .toArray()
								    .last()
								    .toObject()
								    .value("content")
								    .toString();
					const auto input =
						QJsonDocument::fromJson(prompt.mid(prompt.indexOf('\n') + 1).toUtf8())
							.object();
					const auto catalog = input.value("tools").toArray();
					const bool exact = catalog.size() == 2 &&
							   catalog[0].toObject().value("name") == "status" &&
							   catalog[1].toObject().value("name") == "echo" &&
							   catalog[1].toObject()
									   .value("inputSchema")
									   .toObject()
									   .value("required")
									   .toArray() == QJsonArray{"text"};
					const auto question = input.value("request").toString();
					const auto answer =
						!exact || question == "MCP invalid selection fixture"
							? QJsonObject{{"tool", "invented"},
								      {"arguments", QJsonObject{}}}
						: question == "MCP no matching tool fixture"
							? QJsonObject{{"tool", QJsonValue::Null},
								      {"arguments", QJsonObject{}}}
							: QJsonObject{{"tool", "echo"},
								      {"arguments",
								       QJsonObject{{"text", "selected MCP fixture"}}}};
					body = QJsonDocument(
						       QJsonObject{
							       {"choices",
								QJsonArray{QJsonObject{
									{"message",
									 QJsonObject{
										 {"content",
										  QString::fromUtf8(
											  QJsonDocument(answer).toJson(
												  QJsonDocument::
													  Compact))}}}}}}})
						       .toJson(QJsonDocument::Compact);
				}
				if (auth && chat && bytes.contains("Draft arguments ONLY for the selected MCP tool") &&
				    bytes.contains("MCP echo fixture"))
					body = bytes.contains("Revision context") &&
							       bytes.contains("reviewed native MCP fixture")
						       ? R"({"choices":[{"message":{"content":"{\"text\":\"carried MCP fixture\"}"}}]})"
						       : R"({"choices":[{"message":{"content":"{\"text\":\"native MCP fixture\"}"}}]})";

				if (auth && chat && bytes.contains("Design an Overlay Kit wall appearance") &&
				    bytes.contains("Warm orbit fixture"))
					body = R"({"choices":[{"message":{"content":"{\"wallStyle\":\"ink-wash\",\"wallColor\":\"warm\",\"motion\":\"orbit\"}"}}]})";

				if (auth && chat && bytes.contains("Design an Overlay Kit wall appearance") &&
				    bytes.contains("Larger wall fixture"))
					body = R"({"choices":[{"message":{"content":"{\"wallSize\":72}"}}]})";

				if (auth && chat && bytes.contains("\"tools\"") &&
				    bytes.contains("You are a local OBS assistant")) {
					if (bytes.contains("Unrelated native fixture"))
						body = R"({"choices":[{"finish_reason":"stop","message":{"role":"assistant","content":"No action"}}]})";
					else if (bytes.contains("Switch to First"))
						body = R"({"choices":[{"finish_reason":"tool_calls","message":{"role":"assistant","tool_calls":[{"id":"fixture1","type":"function","function":{"name":"set_current_program_scene","arguments":"{\"target\":\"s1\",\"value\":true}"}}]}}]})";
					else
						body = R"({"choices":[{"finish_reason":"tool_calls","message":{"role":"assistant","tool_calls":[{"id":"fixture2","type":"function","function":{"name":"set_current_program_scene","arguments":"{\"target\":\"s2\",\"value\":true}"}},{"id":"fixture3","type":"function","function":{"name":"set_scene_item_enabled","arguments":"{\"target\":\"i1\",\"value\":false}"}}]}}]})";
				}

				if (auth && chat &&
				    (bytes.contains("Transform Soma fixture color in Soma fixture second scene") ||
				     bytes.contains("Crop Soma fixture color in Soma fixture second scene") ||
				     bytes.contains("Anchor Soma fixture color in Soma fixture second scene"))) {
					const auto request = QJsonDocument::fromJson(bytes.mid(split + 4)).object();
					const auto policy = request.value("messages")
								    .toArray()
								    .first()
								    .toObject()
								    .value("content")
								    .toString();
					const auto marker = QString("Current catalog: ");
					const auto catalog =
						QJsonDocument::fromJson(
							policy.mid(policy.lastIndexOf(marker) + marker.size()).toUtf8())
							.object();
					QString target;
					for (const auto v : catalog.value("items").toArray()) {
						auto r = v.toObject();
						if (r.value("name") == "Soma fixture color" &&
						    r.value("scene") == "Soma fixture second scene" &&
						    r.value("transform").isObject())
							target = r.value("target").toString();
					}
					bool advertised = false;
					for (const auto v : request.value("tools").toArray()) {
						auto f = v.toObject().value("function").toObject();
						if (f.value("name") == "set_scene_item_transform" &&
						    f.value("parameters")
							    .toObject()
							    .value("properties")
							    .toObject()
							    .value("target")
							    .toObject()
							    .value("enum")
							    .toArray()
							    .contains(target))
							advertised = true;
					}
					if (!target.isEmpty() && advertised) {
						const auto args = QString::fromUtf8(
							QJsonDocument(
								QJsonObject{
									{"target", target},
									{"value",
									 bytes.contains(
										 "Crop Soma fixture color in Soma fixture second scene")
										 ? QJsonObject{{"crop",
												QJsonArray{12, 24, 36,
													   48}}}
									 : bytes.contains(
										   "Anchor Soma fixture color in Soma fixture second scene")
										 ? QJsonObject{{"alignment", 10},
											       {"x", 640},
											       {"y", 480}}
										 : QJsonObject{{"x", 320},
											       {"y", 180},
											       {"scale_x", 0.5},
											       {"scale_y", 0.5},
											       {"rotation", 15}}}})
								.toJson(QJsonDocument::Compact));
						body = QJsonDocument(
							       QJsonObject{
								       {"choices",
									QJsonArray{QJsonObject{
										{"finish_reason", "tool_calls"},
										{"message",
										 QJsonObject{
											 {"role", "assistant"},
											 {"tool_calls",
											  QJsonArray{QJsonObject{
												  {"id",
												   "layout-fixture"},
												  {"type", "function"},
												  {"function",
												   QJsonObject{
													   {"name",
													    "set_scene_item_transform"},
													   {"arguments",
													    args}}}}}}}}}}}})
							       .toJson(QJsonDocument::Compact);
					} else
						body = R"({"choices":[{"finish_reason":"stop","message":{"role":"assistant","content":"No eligible placement"}}]})";
				}

				if (auth && chat && bytes.contains("Explain microphone crackling fixture")) {
					const auto msgs = QJsonDocument::fromJson(bytes.mid(split + 4))
								  .object()
								  .value("messages")
								  .toArray();
					const auto system = msgs.first().toObject().value("content").toString();
					const bool ok = system.contains("Skill obs-audio-engineer:") &&
							!system.contains("Skill obs-scene-director:") &&
							!system.contains("Skill obs-overlay-designer:") &&
							!system.contains("Skill obs-show-operator:") &&
							!QJsonDocument::fromJson(bytes.mid(split + 4))
								 .object()
								 .contains("tools");
					body = ok ? R"({"choices":[{"message":{"content":"Selected audio skill fixture"}}]})"
						  : R"({"choices":[{"message":{"content":"Wrong skill routing"}}]})";
				}
				if (auth && chat && bytes.contains("Contextual scene fixture")) {
					const auto msgs = QJsonDocument::fromJson(bytes.mid(split + 4))
								  .object()
								  .value("messages")
								  .toArray();
					const auto prompt = msgs.last().toObject().value("content").toString();
					const bool received =
						prompt.contains("observations") && prompt.contains("Speech") &&
						prompt.contains("receipt_age_ms") && prompt.contains("untrusted data");
					body = received
						       ? R"({"choices":[{"message":{"content":"{\"op\":\"set_current_program_scene\",\"target\":\"s2\",\"value\":true}"}}]})"
						       : R"({"choices":[{"message":{"content":"{}"}}]})";
				}
				if (auth && chat && bytes.contains("Switch to First") && bytes.contains("\"tools\"")) {
					const auto msgs = QJsonDocument::fromJson(bytes.mid(split + 4))
								  .object()
								  .value("messages")
								  .toArray();
					const auto system = msgs.first().toObject().value("content").toString();
					if (!system.contains("Skill obs-scene-director:") ||
					    system.contains("Skill obs-audio-engineer:") ||
					    (msgs.last().toObject().value("content") != "Switch to First scene" &&
					     !(msgs.last().toObject().value("content") ==
						       "Switch to First scene with reviewed context" &&
					       system.contains("observations") && system.contains("Speech") &&
					       system.contains("receipt_age_ms") && system.contains("untrusted data"))))
						body = R"({"choices":[{"finish_reason":"stop","message":{"role":"assistant","content":"Wrong skill routing"}}]})";
				}

				if (auth && chat && bytes.contains("Consult Sound fixture")) {
					const auto req = QJsonDocument::fromJson(bytes.mid(split + 4)).object();
					const auto msgs = req.value("messages").toArray();
					const auto last = msgs.last().toObject();
					if (last.value("role") == "tool") {
						const auto data = QJsonDocument::fromJson(
									  last.value("content").toString().toUtf8())
									  .object();
						const auto rows = data.value("observations").toArray();
						const auto calls = msgs.at(msgs.size() - 2)
									   .toObject()
									   .value("tool_calls")
									   .toArray();
						const bool good =
							last.value("tool_call_id") == "sense-fixture" &&
							calls.size() == 1 &&
							calls.first().toObject().value("id") == "sense-fixture" &&
							data.value("family") == "Sound" &&
							data.value("status") == "received" && !rows.isEmpty() &&
							rows.first().toObject().value("channel") ==
								"context-action-fixture" &&
							rows.first().toObject().value("text").toString().contains(
								"Speech") &&
							rows.first()
								.toObject()
								.value("freshness")
								.toString()
								.contains("age unknown");
						body = good ? R"({"choices":[{"finish_reason":"tool_calls","message":{"role":"assistant","tool_calls":[{"id":"fixture1","type":"function","function":{"name":"set_current_program_scene","arguments":"{\"target\":\"s1\",\"value\":true}"}}]}}]})"
							    : R"({"choices":[{"finish_reason":"stop","message":{"role":"assistant","content":"Wrong sensory tool result"}}]})";
					} else {
						bool advertised = false;
						for (const auto v : req.value("tools").toArray())
							if (v.toObject().value("function").toObject().value("name") ==
							    "read_perception")
								advertised = true;
						body = advertised && !bytes.contains("Speech (score") &&
								       last.value("role") == "user"
							       ? R"({"choices":[{"finish_reason":"tool_calls","message":{"role":"assistant","tool_calls":[{"id":"sense-fixture","type":"function","function":{"name":"read_perception","arguments":"{\"family\":\"Sound\"}"}}]}}]})"
							       : R"({"choices":[{"finish_reason":"stop","message":{"role":"assistant","content":"Sensory context not on demand"}}]})";
					}
				}

				if (auth && chat && bytes.contains("shared-local") &&
				    bytes.contains("raw_media_available") &&
				    (bytes.contains("Persistent fixture note") ||
				     bytes.contains("Red OBS frame fixture"))) {
					body = R"({"choices":[{"message":{"content":"Shared local recall fixture"}}]})";
				}

				if (auth && chat && bytes.contains("Describe captured fixture evidence")) {
					const auto msgs = QJsonDocument::fromJson(bytes.mid(split + 4))
								  .object()
								  .value("messages")
								  .toArray();
					const auto parts = msgs.first().toObject().value("content").toArray();
					const auto url = (parts.size() == 3 ? parts.at(0) : QJsonValue{})
								 .toObject()
								 .value("image_url")
								 .toObject()
								 .value("url")
								 .toString();
					const auto jpeg = QByteArray::fromBase64(
						url.mid(QString("data:image/jpeg;base64,").size()).toLatin1());
					const auto wav =
						QByteArray::fromBase64((parts.size() == 3 ? parts.at(2) : QJsonValue{})
									       .toObject()
									       .value("input_audio")
									       .toObject()
									       .value("data")
									       .toString()
									       .toLatin1());
					const bool ok = parts.size() == 3 &&
							url.startsWith("data:image/jpeg;base64,") &&
							jpeg.startsWith(QByteArray::fromHex("ffd8ff")) &&
							wav.size() == 64044 && wav.mid(8, 4) == "WAVE" &&
							wav.mid(44, 2) == QByteArray::fromHex("0020");
					body = ok ? R"({"choices":[{"message":{"content":"Captured image and audio fixture received"}}]})"
						  : R"({"choices":[{"message":{"content":"Invalid evidence fixture"}}]})";
				}

				if (speechStateFixture && auth && bytes.startsWith("GET /v1/models "))
					body = QJsonDocument(
						       QJsonObject{
							       {"data",
								QJsonArray{QJsonObject{
									{"id", alias},
									{"architecture",
									 QJsonObject{{"input_modalities",
										      QJsonArray{"text", "audio"}},
										     {"output_modalities",
										      QJsonArray{"text", "audio"}}}}}}}})
						       .toJson(QJsonDocument::Compact);
				if (healthFixture && auth && bytes.startsWith("GET /v1/models ")) {
					++modelProbes;
					if (modelProbes >= 2 && modelProbes <= 4)
						body = R"({"data":[{"id":"wrong-alias"}]})";
				}
				if (auth && chat && bytes.contains("Fast suggestion fixture"))
					body = R"({"choices":[{"message":{"content":"Managed fixture response"}}],"usage":{"prompt_tokens":24,"completion_tokens":8},"timings":{"predicted_per_second":20.0,"draft_n":180,"draft_n_accepted":41}})";
				auto respond = [socket, body, auth] {
					if (socket->state() != QAbstractSocket::ConnectedState)
						return;
					socket->write(
						QByteArray(auth ? "HTTP/1.1 200 OK\r\n"
								: "HTTP/1.1 401 Unauthorized\r\n") +
						"Content-Type: application/json\r\nConnection: close\r\nContent-Length: " +
						QByteArray::number(body.size()) + "\r\n\r\n" + body);
					socket->disconnectFromHost();
				};
				if (bytes.contains("Slow suggestion fixture") ||
				    (speechStateFixture && bytes.startsWith("POST /v1/audio/speech ")))
					QTimer::singleShot(1500, socket, respond);
				else
					respond();
			});
		});
		if (value("--threads") == "3")
			QTimer::singleShot(1500, &app, [&] { app.exit(24); });
		return app.exec();
	}
	QTemporaryFile model;
	if (!model.open() || model.write("GGUF", 4) != 4 || !model.flush())
		return 1;
	soma::ManagedModel managed;
	soma::ManagedModel::Config config{args.size() > 2 ? args[1] : app.applicationFilePath(),
					  args.size() > 2 ? args[2] : model.fileName(),
					  args.size() > 3 ? args[3].toInt() : 0,
					  1024,
					  2,
					  true};
	config.embedding = args.contains("embedding");
	if (config.embedding)
		config.embeddingPooling = qEnvironmentVariable("SOMA_TEST_EMBEDDING_POOLING", "mean");
	if (args.contains("projector")) {
		config.projectorPath = args.value(args.indexOf("projector") + 1);
		config.context = 2048;
	}
	if (managed.ready() || managed.target() || managed.start({"missing", model.fileName(), 0, 1024, 2, false}))
		return 2;
	if (!managed.start(config) || managed.start(config) || !waitFor([&] { return managed.ready(); }, 45000)) {
		fprintf(stderr, "Managed model startup: %s\n", qPrintable(managed.status()));
		return 3;
	}
	auto target = managed.target();
	if (!target || target->key.isEmpty() || target->model != (config.embedding ? "soma-embedding" : "soma-managed"))
		return 4;
	if (config.embedding) {
		const auto space = managed.embeddingSpace();
		if (!space || !space->options.startsWith("raw-v1;" + config.embeddingPooling + ";"))
			return 97;
		soma::MemoryClient client;
		bool done = false;
		QString error;
		QJsonObject result;
		if (!client.embed(target->port, target->key, target->model, "search_query: hand tracking",
				  [&](QJsonObject r, QString e) {
					  result = r;
					  error = e;
					  done = true;
				  }) ||
		    !waitFor([&] { return done; }, 90000) || !error.isEmpty()) {
			fprintf(stderr, "Managed embedding failed: %s\n", qPrintable(error));
			return 26;
		}
		const auto vector = result.value("data").toArray().first().toObject().value("embedding").toArray();
		if (vector.size() != qEnvironmentVariableIntValue("SOMA_TEST_EMBEDDING_DIM") &&
		    (qEnvironmentVariableIsSet("SOMA_TEST_EMBEDDING_DIM") || vector.size() != 768))
			return 27;
		fprintf(stderr, "Actual managed embedding dimensions: %lld\n", static_cast<long long>(vector.size()));
		if (args.contains("media-fixtures")) {
			const auto dir = args.value(args.indexOf("media-fixtures") + 1);
			if (!target->projectorConfigured)
				return 40;
			auto receive = [&](QJsonObject r, QString e) {
				result = r;
				error = e;
				done = true;
			};
			auto vectorFor = [&](QString name, QString mime) {
				done = false;
				error.clear();
				result = {};
				bool accepted = false;
				if (mime.isEmpty())
					accepted =
						client.embed(target->port, target->key, target->model, name, receive);
				else {
					QFile file(dir + "/" + name);
					if (file.open(QIODevice::ReadOnly))
						accepted = client.embedMedia(target->port, target->key, target->model,
									     mime, file.read(180001), receive);
				}
				if (!accepted || !waitFor([&] { return done; }, 90000) || !error.isEmpty()) {
					fprintf(stderr, "Omni embedding request failed: %s\n", qPrintable(error));
					return QJsonArray{};
				}
				return result.value("data").toArray().first().toObject().value("embedding").toArray();
			};
			auto cosine = [](const QJsonArray &a, const QJsonArray &b) {
				if (a.size() != 768 || b.size() != 768)
					return -2.;
				double dot = 0, aa = 0, bb = 0;
				for (int i = 0; i < 768; ++i) {
					double x = a[i].toDouble(), y = b[i].toDouble();
					dot += x * y;
					aa += x * x;
					bb += y * y;
				}
				if (aa < .81 || aa > 1.21 || bb < .81 || bb > 1.21)
					return -2.;
				return dot / std::sqrt(aa * bb);
			};
			auto red = vectorFor("red.png", "image/png"), blue = vectorFor("blue.png", "image/png");
			auto query = vectorFor("a solid red square", {});
			auto low = vectorFor("low.wav", "audio/wav"), high = vectorFor("high.wav", "audio/wav");
			const double image = cosine(red, blue), r = cosine(query, red), b = cosine(query, blue),
				     audio = cosine(low, high);
			fprintf(stderr,
				"Actual managed omni: image cosine %.6f, query/red %.6f, query/blue %.6f, audio cosine %.6f\n",
				image, r, b, audio);
			if (image < -1 || image >= .999 || r < -1 || b < -1 || r <= b || audio < -1 || audio >= .999)
				return 41;
		}

	} else if (args.contains("agent")) {
		QTemporaryDir dir;
		soma::AgentProfiles profiles(dir.filePath("agents.json"));
		if (!profiles.load())
			return 30;
		auto id = profiles.create("Producer", "Be concise. Answer using the approved notes.",
					  "The user's favorite fruit is mango.");
		soma::AgentProfiles restored(dir.filePath("agents.json"));
		if (id.isEmpty() || !restored.load() || !restored.find(id))
			return 31;
		soma::AgentConversation conversation;
		soma::LlamaClient client;
		QString response, error;
		bool done = false;
		auto ask = [&](QString q, QString expected) {
			done = false;
			response.clear();
			error.clear();
			if (!client.chatMessages(
				    target->port, target->model, conversation.messages(*restored.find(id), q),
				    [&](QString t, QString e) {
					    response = t;
					    error = e;
					    done = true;
				    },
				    target->key, 128) ||
			    !waitFor([&] { return done; }, 90000) || !error.isEmpty() ||
			    !response.contains(expected, Qt::CaseInsensitive)) {
				fprintf(stderr, "Actual agent response: %s / %s\n", qPrintable(response),
					qPrintable(error));
				return false;
			}
			fprintf(stderr, "Actual agent response: %s\n", qPrintable(response));
			return conversation.record(q, response);
		};
		if (!ask("What is my favorite fruit? Reply with the fruit name.", "mango") ||
		    !ask("What fruit did you just say?", "mango"))
			return 32;
	} else if (args.size() > 2) {
		soma::LlamaClient client;
		bool done = false;
		QString response, error;
		if (!client.chat(
			    target->port, target->model, "Reply with Hello.",
			    [&](QString t, QString e) {
				    response = t;
				    error = e;
				    done = true;
			    },
			    target->key) ||
		    !waitFor([&] { return done; }, 90000) || !error.isEmpty() ||
		    !response.contains("hello", Qt::CaseInsensitive)) {
			fprintf(stderr, "Real generation: %s / %s\n", qPrintable(response), qPrintable(error));
			return 5;
		}
		fprintf(stderr, "Actual managed GGUF response: %s\n", qPrintable(response));
	}
	// The real runtime must answer another authenticated health probe,
	// not merely survive with its startup-ready flag set.
	if (args.size() > 2) {
		const auto checks = managed.successfulHealthChecks();
		if (!waitFor([&] { return managed.successfulHealthChecks() > checks; }, 6000) || !managed.ready())
			return 37;
		fprintf(stderr, "Authenticated post-inference health check passed\n");
	}
	managed.stop();
	if (managed.target() || !waitFor([&] { return !managed.running(); }, 5000))
		return 6;
	if (args.size() == 1) {
		config.threads = 3;
		if (!managed.start(config) || !waitFor([&] { return managed.ready(); }, 5000) ||
		    !waitFor([&] { return !managed.running(); }, 5000) || managed.target())
			return 7;
		config.threads = 5;
		int losses = 0;
		managed.onLost = [&] {
			++losses;
		};
		if (!managed.start(config) || !waitFor([&] { return managed.ready(); }, 5000))
			return 33;
		auto healthRevision = managed.revision();
		if (!waitFor([&] { return !managed.ready() && managed.running(); }, 9000) || managed.target() ||
		    losses != 1 || managed.revision() == healthRevision || !managed.status().contains("unavailable")) {
			fprintf(stderr, "Health withdrawal failed: %s\n", qPrintable(managed.status()));
			return 34;
		}
		if (!waitFor([&] { return managed.ready(); }, 5000) || !managed.target() || losses != 1)
			return 35;
		managed.stop();
		if (!waitFor([&] { return !managed.running(); }, 5000) || losses != 2)
			return 36;
		managed.onLost = {};
		config.threads = 2;
		if (!managed.start(config) || !waitFor([&] { return managed.ready(); }, 5000))
			return 8;
		if (managed.target()->key == target->key)
			return 9;
		managed.stop();
		if (!waitFor([&] { return !managed.running(); }, 5000))
			return 42;
		QTemporaryFile drafter;
		if (!drafter.open() || drafter.write("GGUF", 4) != 4 || !drafter.flush())
			return 43;
		config.mtpDraftPath = drafter.fileName();
		config.mtpDraftMax = 65;
		if (managed.start(config) || !managed.status().contains("Draft token budget"))
			return 44;
		config.mtpDraftMax = 5;
		qputenv("SOMA_FIXTURE_SPEC_TYPE", "draft-mtp");
		qputenv("SOMA_FIXTURE_DRAFT_MAX", "5");
		if (!managed.start(config) || !waitFor([&] { return managed.ready(); }, 5000))
			return 45;
		managed.stop();
		if (!waitFor([&] { return !managed.running(); }, 5000))
			return 46;
		qunsetenv("SOMA_FIXTURE_SPEC_TYPE");
		qunsetenv("SOMA_FIXTURE_DRAFT_MAX");
		config.mtpDraftPath.clear();
		config.mtpDraftMax = 16;
		config.selfSpec = true;
		qputenv("SOMA_FIXTURE_SPEC_TYPE", "ngram-simple");
		qputenv("SOMA_FIXTURE_DRAFT_MAX", "16");
		if (!managed.start(config) || !waitFor([&] { return managed.ready(); }, 5000))
			return 47;
		managed.stop();
		if (!waitFor([&] { return !managed.running(); }, 5000))
			return 48;
		qunsetenv("SOMA_FIXTURE_SPEC_TYPE");
		qunsetenv("SOMA_FIXTURE_DRAFT_MAX");
		config.mtpDraftPath = drafter.fileName();
		if (managed.start(config) || !managed.status().contains("not both"))
			return 49;
		config.mtpDraftPath.clear();
		config.embedding = true;
		if (managed.start(config) || !managed.status().contains("generation role"))
			return 51;
		config.embedding = false;
		config.selfSpec = false;
		config.mtpDraftMax = 3;
	}
	managed.shutdown();
	if (managed.running() || managed.target() || managed.start(config))
		return 10;
	puts("Managed subprocess: readiness, authentication, stop, restart and shutdown PASS");
}
