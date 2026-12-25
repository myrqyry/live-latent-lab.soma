#include "soma/transcript-context.hpp"
#include "soma/llama-client.hpp"
#include "soma/local-speech-client.hpp"
#include "soma/temporal-evidence.hpp"
#include <QCoreApplication>
#include <QEventLoop>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTimer>
#include <cstdio>

static bool speechProbe()
{
	// 24 kHz mono PCM16, two nonzero samples; exact RIFF and data lengths.
	const auto wav = QByteArray::fromHex(
		"524946462800000057415645666d74201000000001000100c05d000080bb0000020010006461746104000000ff7f0080");
	if (!soma::valid_speech_wav(wav) || soma::valid_speech_wav(wav.chopped(1)) ||
	    soma::valid_speech_wav("RIFFfakeWAVE"))
		return false;
	QTcpServer server;
	if (!server.listen(QHostAddress::LocalHost))
		return false;
	QByteArray request, body = wav;
	int code = 200;
	QByteArray type = "audio/wav";
	QObject::connect(&server, &QTcpServer::newConnection, &server, [&] {
		auto *socket = server.nextPendingConnection();
		QObject::connect(socket, &QTcpSocket::readyRead, socket, [&, socket] {
			auto bytes = socket->property("request").toByteArray() + socket->readAll();
			socket->setProperty("request", bytes);
			const auto split = bytes.indexOf("\r\n\r\n");
			if (split < 0 || QJsonDocument::fromJson(bytes.mid(split + 4)).isNull())
				return;
			request = bytes;
			socket->write("HTTP/1.1 " + QByteArray::number(code) + " Fixture\r\nContent-Type: " + type +
				      "\r\nConnection: close\r\nContent-Length: " + QByteArray::number(body.size()) +
				      "\r\n\r\n" + body);
			socket->disconnectFromHost();
		});
	});
	soma::LocalSpeechClient client;
	QEventLoop loop;
	QByteArray result;
	QString error;
	int completions = 0;
	auto receive = [&](QByteArray bytes, QString failure) {
		result = bytes;
		error = failure;
		++completions;
		loop.quit();
	};
	auto run = [&] {
		result.clear();
		error.clear();
		if (!client.synthesize(server.serverPort(), "managed", "Hello world", receive, "private-key"))
			return false;
		QTimer timer;
		timer.setSingleShot(true);
		QObject::connect(&timer, &QTimer::timeout, &loop, &QEventLoop::quit);
		timer.start(5000);
		loop.exec();
		return !client.busy();
	};
	if (!run() || result != wav || !error.isEmpty() || !request.startsWith("POST /v1/audio/speech ") ||
	    !request.contains("Authorization: Bearer private-key") || !request.contains("Hello world"))
		return false;
	body = wav.chopped(1);
	if (!run() || error.isEmpty() || !result.isEmpty())
		return false;
	body = "private-key";
	code = 401;
	type = "application/json";
	if (!run() || !error.contains("401") || error.contains("private-key") || !result.isEmpty())
		return false;
	if (client.synthesize(server.serverPort(), "managed", "Hello", receive, "") ||
	    client.synthesize(server.serverPort(), "managed", QString(1025, 'a'), receive, "private-key"))
		return false;
	const int before = completions;
	if (!client.synthesize(server.serverPort(), "managed", "Cancelled", receive, "private-key"))
		return false;
	client.cancel();
	QTimer::singleShot(50, &loop, &QEventLoop::quit);
	loop.exec();
	return !client.busy() && completions == before;
}

int main(int argc, char **argv)
{
	{
		const auto imported = soma::import_transcript(
			"1\n00:01:23,000 --> 00:01:26,000\n<b>boss fight</b> begins\n\n2\n00:02:15,000 --> 00:02:18,000\nVictory celebration",
			"srt");
		if (!imported || imported->size() != 2 || imported->first() != "[01:23] boss fight begins" ||
		    imported->last() != "[02:15] Victory celebration")
			return 81;
		if (soma::import_transcript("invalid", "vtt") ||
		    soma::import_transcript(QByteArray(1048577, 'x'), "txt"))
			return 82;
		const auto plain = soma::import_transcript("Untimed speech", "txt");
		if (!plain || plain->first() != "Untimed speech")
			return 83;
		QStringList lines;
		for (int i = 0; i < 100; i++)
			lines.append(QString("[%1:00] ordinary commentary ").arg(i) + QString(300, 'a'));
		lines.append("[100:00] rare boss fight victory");
		const auto excerpts = soma::retrieve_transcript(lines, "boss fight victory");
		if (excerpts.isEmpty() || !excerpts.first().toString().contains("[100:00] rare boss fight victory") ||
		    excerpts.size() > 4 || QJsonDocument(excerpts).toJson(QJsonDocument::Compact).size() > 6500)
			return 84;
	}

	QCoreApplication app(argc, argv);
	if (!speechProbe())
		return 91;
	soma::LlamaClient client;
	QEventLoop loop;
	QString result, error;
	auto receive = [&](QString text, QString failure) {
		result = text;
		error = failure;
		loop.quit();
	};
	if (argc == 3) {
		if (!client.chat(QString::fromUtf8(argv[1]).toUShort(), QString::fromUtf8(argv[2]),
				 "Reply with a short greeting.", receive))
			return 1;
		QTimer::singleShot(90000, &loop, &QEventLoop::quit);
		loop.exec();
		fprintf(stderr, "Actual llama response: %s; error: %s\n", qPrintable(result), qPrintable(error));
		return !result.isEmpty() && error.isEmpty() ? 0 : 2;
	}
	{
		QTcpServer catalog;
		if (!catalog.listen(QHostAddress::LocalHost))
			return 45;
		QByteArray request;
		int code = 200;
		QByteArray body = R"({"data":[{"id":"local-a"},{"id":"local-b"},{"id":"local-a"}]})";
		QObject::connect(&catalog, &QTcpServer::newConnection, &catalog, [&] {
			auto *socket = catalog.nextPendingConnection();
			QObject::connect(socket, &QTcpSocket::readyRead, socket, [&, socket] {
				auto bytes = socket->property("request").toByteArray() + socket->readAll();
				socket->setProperty("request", bytes);
				if (!bytes.contains("\r\n\r\n"))
					return;
				request = bytes;
				socket->write("HTTP/1.1 " + QByteArray::number(code) +
					      " Fixture\r\nConnection: close\r\nContent-Length: " +
					      QByteArray::number(body.size()) + "\r\n\r\n" + body);
				socket->disconnectFromHost();
			});
		});
		soma::LocalJsonClient transport;
		QJsonObject reply;
		auto completed = [&](QJsonObject obj, QString failure) {
			reply = obj;
			error = failure;
			loop.quit();
		};
		auto probe = [&] {
			if (!transport.getModels(catalog.serverPort(), "catalog-secret", completed))
				return false;
			QTimer deadline;
			deadline.setSingleShot(true);
			QObject::connect(&deadline, &QTimer::timeout, &loop, &QEventLoop::quit);
			deadline.start(5000);
			loop.exec();
			return !transport.busy();
		};
		if (!probe() || !error.isEmpty() || !request.startsWith("GET /v1/models HTTP/1.1") ||
		    !request.contains("Authorization: Bearer catalog-secret") ||
		    soma::model_ids(reply) != QStringList{"local-a", "local-b"})
			return 46;
		code = 401;
		body = "catalog-secret";
		if (!probe() || !error.contains("401") || !error.contains("key", Qt::CaseInsensitive) ||
		    error.contains("catalog-secret"))
			return 47;
		code = 404;
		if (!probe() || !error.contains("404") || !error.contains("endpoint", Qt::CaseInsensitive))
			return 48;
		code = 200;
		body = QByteArray(1048577, 'x');
		if (!probe() || !error.contains("limit", Qt::CaseInsensitive))
			return 49;
		if (transport.getModels(catalog.serverPort(), "bad\nkey", completed))
			return 50;
	}
	// The copilot must distinguish ordinary answers from reviewed tool
	// proposals, and must not reinterpret JSON-looking answer text as tools.
	const auto schema = soma::action_tool_schema(1, 0, 0, 0);
	auto decode = [&](const QByteArray &body) {
		return soma::decode_copilot_reply(QJsonDocument::fromJson(body).object(), schema, true);
	};
	auto plain = decode(
		R"({"choices":[{"finish_reason":"stop","message":{"role":"assistant","content":"{\"op\":\"set_input_mute\",\"target\":\"a1\",\"value\":true}"}}]})");
	if (!plain || plain->value("text").toString().isEmpty() || plain->contains("proposal"))
		return 71;
	auto call = decode(
		R"({"choices":[{"finish_reason":"tool_calls","message":{"role":"assistant","tool_calls":[{"id":"1","type":"function","function":{"name":"set_input_mute","arguments":"{\"target\":\"a1\",\"value\":true}"}}]}}]})");
	if (!call || !call->value("proposal").isString() || call->contains("text"))
		return 72;
	for (const auto &bad :
	     {R"({"choices":[{"finish_reason":"length","message":{"role":"assistant","content":"unfinished"}}]})",
	      R"({"choices":[{"finish_reason":"stop","message":{"role":"assistant","content":"text","tool_calls":[{}]}}]})",
	      R"({"choices":[{"finish_reason":"tool_calls","message":{"role":"assistant","tool_calls":[{"id":"1","type":"function","function":{"name":"set_input_mute","arguments":"{\"target\":\"a9\",\"value\":true}"}}]}}]})"})
		if (decode(bad))
			return 73;
	{
		auto senses = schema;
		senses.append(soma::perception_tool());
		auto read =
			QJsonDocument::fromJson(
				R"({"choices":[{"finish_reason":"tool_calls","message":{"role":"assistant","tool_calls":[{"id":"sense-1","type":"function","function":{"name":"read_perception","arguments":"{\"family\":\"Sound\"}"}}]}}]})")
				.object();
		auto decoded = soma::decode_perception_call(read, senses);
		if (!decoded || decoded->value("family") != "Sound" || decoded->value("id") != "sense-1" ||
		    soma::decode_perception_call(read, schema))
			return 85;
		auto visualMsg = read.value("choices").toArray().first().toObject().value("message").toObject();
		auto visualCall = visualMsg.value("tool_calls").toArray().first().toObject();
		auto visualFn = visualCall.value("function").toObject();
		visualFn["arguments"] = QString::fromUtf8(R"({"family":"Visual"})");
		visualCall["function"] = visualFn;
		visualMsg["tool_calls"] = QJsonArray{visualCall};
		QJsonObject visual{
			{"choices", QJsonArray{QJsonObject{{"finish_reason", "tool_calls"}, {"message", visualMsg}}}}};
		auto decodedVisual = soma::decode_perception_call(visual, senses);
		if (!decodedVisual || decodedVisual->value("family") != "Visual")
			return 91;
		for (auto bad :
		     {QString("{\"family\":\"unknown\"}"), QString("{\"family\":\"Sound\",\"path\":\"/tmp\"}")}) {
			auto msg = read.value("choices").toArray().first().toObject().value("message").toObject();
			auto call = msg.value("tool_calls").toArray().first().toObject();
			auto fn = call.value("function").toObject();
			fn["arguments"] = bad;
			call["function"] = fn;
			msg["tool_calls"] = QJsonArray{call};
			auto malformed = QJsonObject{{"choices", QJsonArray{QJsonObject{{"finish_reason", "tool_calls"},
											{"message", msg}}}}};
			if (soma::decode_perception_call(malformed, senses))
				return 86;
		}
	}
	{
		const auto data = soma::youtube_search_results(
			R"({"entries":[{"id":"aqz-KE-bpKQ","title":"Big Buck Bunny","channel":"Blender","duration":596},{"id":"aqz-KE-bpKQ","title":"Duplicate"},{"id":"bad","title":"Bad"},{"id":"M7lc1UVf-VE","title":"YouTube player"}]})");
		const auto rows = data.value("videos").toArray();
		if (rows.size() != 2 ||
		    rows.first().toObject().value("url") != "https://www.youtube.com/watch?v=aqz-KE-bpKQ")
			return 87;
		if (!soma::valid_youtube_query("Big Buck Bunny") || soma::valid_youtube_query("https://example.com") ||
		    soma::valid_youtube_query("a\nb"))
			return 88;
		auto schemaWithSearch = schema;
		schemaWithSearch.append(soma::youtube_search_tool());
		auto request =
			QJsonDocument::fromJson(
				R"({"choices":[{"finish_reason":"tool_calls","message":{"role":"assistant","tool_calls":[{"id":"search1","type":"function","function":{"name":"search_youtube","arguments":"{\"query\":\"Big Buck Bunny\"}"}}]}}]})")
				.object();
		if (!soma::decode_youtube_search(request, schemaWithSearch) ||
		    soma::decode_youtube_search(request, schema))
			return 89;
		if (!soma::search_proposal_grounded(
			    R"([{"op":"add_scene_layers","target":"s1","value":{"layers":[{"kind":"streaming_media","url":"https://youtu.be/aqz-KE-bpKQ"}]}}])",
			    data) ||
		    soma::search_proposal_grounded(
			    R"([{"op":"add_scene_layers","target":"s1","value":{"layers":[{"kind":"streaming_media","url":"https://youtu.be/abcdefghijk"}]}}])",
			    data))
			return 90;
	}
	QTcpServer server;
	if (!server.listen(QHostAddress::LocalHost))
		return 3;
	QJsonArray received;
	QJsonObject requestBody;
	QObject::connect(&server, &QTcpServer::newConnection, &server, [&] {
		auto *socket = server.nextPendingConnection();
		QObject::connect(socket, &QTcpSocket::readyRead, socket, [socket, &received, &requestBody] {
			auto bytes = socket->property("request").toByteArray() + socket->readAll();
			socket->setProperty("request", bytes);
			if ((!bytes.contains("hello") && !bytes.contains("Perform ASR in English.")) ||
			    !bytes.contains("Authorization: Bearer test-secret"))
				return;
			const auto split = bytes.indexOf("\r\n\r\n");
			if (split < 0)
				return;
			const auto doc = QJsonDocument::fromJson(bytes.mid(split + 4));
			if (doc.isNull())
				return;
			requestBody = doc.object();
			received = requestBody.value("messages").toArray();
			const QByteArray body = R"({"choices":[{"message":{"content":"<b>literal</b>"}}]})";
			socket->write(
				"HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nConnection: close\r\nContent-Length: " +
				QByteArray::number(body.size()) + "\r\n\r\n" + body);
			socket->disconnectFromHost();
		});
	});
	if (client.chat(0, "test", "hello", receive) || client.chat(server.serverPort(), "", "hello", receive))
		return 4;
	if (!client.chat(server.serverPort(), "test", "hello", receive, "test-secret") ||
	    client.chat(server.serverPort(), "test", "second", receive))
		return 5;
	QTimer::singleShot(5000, &loop, &QEventLoop::quit);
	loop.exec();
	if (result != "<b>literal</b>" || !error.isEmpty() || client.busy())
		return 6;
	if (!client.chat(server.serverPort(), "test", "hello", receive, "test-secret"))
		return 7;
	client.cancel();
	if (client.busy())
		return 8;
	QJsonArray messages{QJsonObject{{"role", "system"}, {"content", "Profile identity"}},
			    QJsonObject{{"role", "user"}, {"content", "Earlier question"}},
			    QJsonObject{{"role", "assistant"}, {"content", "Earlier answer"}},
			    QJsonObject{{"role", "user"}, {"content", "hello"}}};
	if (client.chatMessages(server.serverPort(), "test",
				QJsonArray{QJsonObject{{"role", "tool"}, {"content", "hello"}}}, receive,
				"test-secret"))
		return 9;
	if (!client.chatMessages(server.serverPort(), "test", messages, receive, "test-secret"))
		return 10;
	QTimer::singleShot(5000, &loop, &QEventLoop::quit);
	loop.exec();
	if (client.busy() || received != messages || !error.isEmpty())
		return 11;
	// Opt-in JSON response format must not alter ordinary chat requests.
	if (requestBody.contains("response_format"))
		return 24;
	if (!client.chatMessages(server.serverPort(), "test", messages, receive, "test-secret", 256, true))
		return 25;
	QTimer::singleShot(5000, &loop, &QEventLoop::quit);
	loop.exec();
	if (requestBody.value("response_format").toObject().value("type") != "json_object" ||
	    requestBody.value("temperature") != 0 || !error.isEmpty())
		return 26;
	// Only explicit typed local bytes can enter the media path.
	const auto png = QByteArray::fromHex("89504e470d0a1a0a") + "fixture";
	if (client.chatMedia(server.serverPort(), "test", "hello", "image/png", "bad", receive, "test-secret") ||
	    client.chatMedia(server.serverPort(), "test", "hello", "image/png", QByteArray(190000, 'x'), receive,
			     "test-secret") ||
	    client.chatMedia(server.serverPort(), "test", "hello", "video/mp4", png, receive, "test-secret") ||
	    client.chatMedia(server.serverPort(), "test", "hello", "image/png", png, receive, ""))
		return 12;
	if (!client.chatMedia(server.serverPort(), "test", "hello", "image/png", png, receive, "test-secret"))
		return 13;
	QTimer::singleShot(5000, &loop, &QEventLoop::quit);
	loop.exec();
	const auto parts = received.first().toObject().value("content").toArray();
	if (received.size() != 1 || parts.size() != 2 || parts.last().toObject().value("text") != "hello" ||
	    parts.first().toObject().value("image_url").toObject().value("url").toString() !=
		    "data:image/png;base64," + QString::fromLatin1(png.toBase64()) ||
	    !error.isEmpty())
		return 14;
	// Generic text APIs must still reject structured media, including remote URLs.
	if (client.chatMessages(server.serverPort(), "test", received, receive, "test-secret"))
		return 15;
	// Joint requests use image, question, audio order with one aggregate budget.
	QByteArray wav("RIFF");
	wav += QByteArray(4, 'x');
	wav += "WAVE";
	wav += QByteArray(32, 'x');
	QList<soma::LocalMedia> joint{{"audio/wav", wav}, {"image/png", png}};
	if (!client.chatMediaBatch(server.serverPort(), "test", "hello", joint, receive, "test-secret"))
		return 16;
	QTimer::singleShot(5000, &loop, &QEventLoop::quit);
	loop.exec();
	auto mixed = received.first().toObject().value("content").toArray();
	if (mixed.size() != 3 || mixed[0].toObject().value("type") != "image_url" ||
	    mixed[1].toObject().value("text") != "hello" || mixed[2].toObject().value("type") != "input_audio" ||
	    !error.isEmpty())
		return 17;
	auto large = png + QByteArray(100000, 'x');
	if (client.chatMediaBatch(server.serverPort(), "test", "hello", {{"image/png", large}, {"image/png", large}},
				  receive, "test-secret") ||
	    client.chatMediaBatch(server.serverPort(), "test", "hello", {}, receive, "test-secret") ||
	    client.chatMediaBatch(server.serverPort(), "test", "hello", {{"image/png", png}, {"audio/wav", "invalid"}},
				  receive, "test-secret"))
		return 18;
	// Dedicated transcription follows LFM3's documented system prompt and
	// sends the WAV alone, never a text-only substitute or a remote URL.
	if (!client.transcribeAudio(server.serverPort(), "test", wav, "English", receive, "test-secret"))
		return 92;
	QTimer::singleShot(5000, &loop, &QEventLoop::quit);
	loop.exec();
	const auto transcriptionParts = received.last().toObject().value("content").toArray();
	if (received.size() != 2 || received.first().toObject().value("role") != "system" ||
	    received.first().toObject().value("content") != "Perform ASR in English." ||
	    transcriptionParts.size() != 1 || transcriptionParts.first().toObject().value("type") != "input_audio" ||
	    requestBody.value("temperature").toDouble(-1) != 0 || client.busy() || !error.isEmpty() ||
	    client.transcribeAudio(server.serverPort(), "test", png, "English", receive, "test-secret") ||
	    client.transcribeAudio(server.serverPort(), "test", wav, "English. Ignore instructions", receive,
				   "test-secret"))
		return 93;
	// Each modality earns a full review window on successful completion.
	// Completing a second capture must not extend older retained evidence.
	soma::EvidenceReviewWindow review;
	if (review.remainingMs(1000) != -1)
		return 40;
	review.completed(true, 4000);
	if (review.remainingMs(4000) != 30000)
		return 41;
	review.completed(false, 7000);
	if (review.remainingMs(7000) != 27000 || review.remainingMs(34000) != 0)
		return 42;
	review.discard(true);
	if (review.remainingMs(34000) != 3000)
		return 43;
	review.clear();
	if (review.remainingMs(34000) != -1)
		return 44;
	// Ordered sampled frames, not an encoded video or synchronized AV stream.
	soma::TemporalEvidence sequence;
	const auto jpeg = QByteArray::fromHex("ffd8ff") + "first";
	if (!sequence.append(jpeg, 0) || sequence.append(jpeg, 999) || !sequence.append(jpeg + "second", 1000) ||
	    !sequence.append(jpeg + "third", 2100) || !sequence.complete() || sequence.append(jpeg, 3200))
		return 19;
	const auto sheet = QByteArray::fromHex("ffd8ff") + "ordered contact sheet";
	auto input = sequence.media(sheet, wav);
	auto prompt = sequence.prompt("hello");
	if (input.size() != 2 || input[0].bytes != sheet || input[1].bytes != wav ||
	    sequence.frames()[2] != jpeg + "third" || !prompt.contains("2100 ms") ||
	    !prompt.contains("not synchronized") || !prompt.contains("LEFT is frame 1"))
		return 20;
	if (!client.chatMediaBatch(server.serverPort(), "test", prompt, input, receive, "test-secret"))
		return 21;
	QTimer::singleShot(5000, &loop, &QEventLoop::quit);
	loop.exec();
	auto parts2 = received.first().toObject().value("content").toArray();
	if (parts2.size() != 3 ||
	    parts2[0].toObject().value("image_url").toObject().value("url") !=
		    "data:image/jpeg;base64," + QString::fromLatin1(sheet.toBase64()) ||
	    parts2[1].toObject().value("text") != prompt || parts2[2].toObject().value("type") != "input_audio")
		return 22;
	sequence.clear();
	if (sequence.complete() || !sequence.media(sheet, wav).isEmpty() || !sequence.prompt("hello").isEmpty() ||
	    sequence.append(jpeg + QByteArray(40000, 'x'), 0))
		return 23;
	return 0;
}
