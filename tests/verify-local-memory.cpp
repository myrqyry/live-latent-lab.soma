#include "soma/synapse.hpp"
#include "soma/prompt-context.hpp"
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QTimer>
#include <cstdio>
static bool waitFor(std::function<bool()> pred, int ms = 90000)
{
	QElapsedTimer age;
	age.start();
	while (!pred() && age.elapsed() < ms) {
		QEventLoop loop;
		QTimer::singleShot(25, &loop, &QEventLoop::quit);
		loop.exec();
	}
	return pred();
}
int main(int argc, char **argv)
{
	QCoreApplication app(argc, argv);
	if (argc != 5)
		return 1;
	const QString work = QString::fromUtf8(argv[4]);
	const soma::ManagedModel::Config cfg{argv[1], argv[2], 0, 2048, 4, false, true, argv[3]};
	QString identity, redId, blueId;
	for (int pass = 0; pass < 2; ++pass) {
		soma::Synapse runtime({}, work + "/profiles.json");
		if (!runtime.startManaged(cfg) || !waitFor([&] { return runtime.embeddingModel().ready(); }, 60000) ||
		    !runtime.localIndex().bind() || !waitFor([&] { return !runtime.localIndex().busy(); }, 60000) ||
		    !runtime.localIndex().usable()) {
			fprintf(stderr, "Bind: %s / %s\n", qPrintable(runtime.embeddingModel().status()),
				qPrintable(runtime.localIndex().status()));
			return 2;
		}
		if (pass == 0)
			identity = runtime.localIndex().identity();
		else if (runtime.localIndex().identity() != identity)
			return 3;
		if (pass == 0) {
			for (const auto &name : QStringList{"red.png", "blue.png", "low.wav", "high.wav", "text"}) {
				QByteArray bytes;
				QString mime = "text";
				if (name != "text") {
					QFile f(work + "/" + name);
					if (!f.open(QIODevice::ReadOnly))
						return 4;
					bytes = f.read(180001);
					mime = soma::local_media_mime(bytes);
				}
				bool done = false;
				QString error, id;
				if (!runtime.storeLocal(
					    mime, "synthetic/" + name,
					    name == "red.png"
						    ? QString("The codename assigned to the red square is HAZELQUARTZ.")
						    : "Fixture note: " + name,
					    bytes,
					    [&](QJsonObject r, QString e) {
						    id = r.value("id").toString();
						    error = e;
						    done = true;
					    }) ||
				    !waitFor([&] { return done; }) || !error.isEmpty() || id.isEmpty()) {
					fprintf(stderr, "Store %s: %s\n", qPrintable(name), qPrintable(error));
					return 5;
				}
				if (name == "red.png")
					redId = id;
				if (name == "blue.png")
					blueId = id;
			}
		}
		auto idx = runtime.localIndex().index();
		auto rows = idx->rows();
		if (!rows || rows->size() != 5)
			return 6;
		for (const auto &r : *rows)
			if (r.vector.size() != 768 || r.source.isEmpty() || r.created.isEmpty())
				return 7;
		bool done = false;
		QString error;
		QJsonArray hits;
		if (!runtime.searchLocal("a solid red square",
					 [&](QJsonObject r, QString e) {
						 hits = r.value("data").toArray();
						 error = e;
						 done = true;
					 }) ||
		    !waitFor([&] { return done; }) || !error.isEmpty() || hits.size() != 5)
			return 8;
		int ri = -1, bi = -1;
		double rs = 0, bs = 0;
		for (int i = 0; i < hits.size(); ++i) {
			auto h = hits[i].toObject();
			if (h.value("id") == redId) {
				ri = i;
				rs = h.value("score").toDouble();
			}
			if (h.value("id") == blueId) {
				bi = i;
				bs = h.value("score").toDouble();
			}
		}
		if (ri < 0 || bi < 0 || ri >= bi || rs <= bs)
			return 9;
		fprintf(stderr, "Pass %d: %lld persisted entries, red %.6f vs blue %.6f, space %s\n", pass + 1,
			static_cast<long long>(rows->size()), rs, bs, qPrintable(identity.left(16)));
		if (pass == 1 && !qEnvironmentVariableIsEmpty("SOMA_RECALL_MODEL")) {
			const auto model = qEnvironmentVariable("SOMA_RECALL_MODEL"),
				   projector = qEnvironmentVariable("SOMA_RECALL_PROJECTOR");
			if (!runtime.startManaged({argv[1], model, 0, 2048, 4, true, false, projector}) ||
			    !waitFor([&] { return runtime.managed().ready(); }, 60000))
				return 11;
			const QString question =
				"What codename was assigned to the red square? Reply with only the codename.";
			QJsonObject receipt;
			done = false;
			error.clear();
			if (!runtime.searchLocal(question,
						 [&](QJsonObject r, QString e) {
							 receipt = r;
							 error = e;
							 done = true;
						 }) ||
			    !waitFor([&] { return done; }) || !error.isEmpty())
				return 12;
			auto review = runtime.prepareLocalRecall(receipt);
			if (!review || !runtime.localRecallCurrent(*review))
				return 13;
			const auto prompt = soma::compose_prompt(question, {}, review->evidence());
			if (prompt.isEmpty() || !prompt.contains("HAZELQUARTZ") ||
			    !prompt.contains("raw_media_available"))
				return 14;
			QString answer;
			done = false;
			error.clear();
			if (!runtime.chatManaged(
				    prompt,
				    [&](QString t, QString e) {
					    answer = t;
					    error = e;
					    done = true;
				    },
				    64) ||
			    !waitFor([&] { return done; }) || !error.isEmpty() ||
			    !answer.contains("HAZELQUARTZ", Qt::CaseInsensitive)) {
				fprintf(stderr, "Actual Generate recall: %s / %s\n", qPrintable(answer),
					qPrintable(error));
				return 15;
			}
			fprintf(stderr, "Actual Generate recall: %s\n", qPrintable(answer));
			soma::AgentProfile assistant{"fixture", "Producer", "Answer concisely from reviewed evidence.",
						     ""};
			auto messages = soma::AgentConversation{}.messages(assistant, question, review->evidence());
			done = false;
			error.clear();
			answer.clear();
			if (messages.isEmpty() || !runtime.localRecallCurrent(*review) ||
			    !runtime.chatManagedMessages(
				    messages,
				    [&](QString t, QString e) {
					    answer = t;
					    error = e;
					    done = true;
				    },
				    64) ||
			    !waitFor([&] { return done; }) || !error.isEmpty() ||
			    !answer.contains("HAZELQUARTZ", Qt::CaseInsensitive)) {
				fprintf(stderr, "Actual Agent recall: %s / %s\n", qPrintable(answer),
					qPrintable(error));
				return 16;
			}
			fprintf(stderr, "Actual Agent recall: %s\n", qPrintable(answer));
			if (!idx->remove(redId) || runtime.localRecallCurrent(*review))
				return 17;
			runtime.stopManaged();
			if (!waitFor([&] { return !runtime.managed().running(); }, 5000))
				return 18;
			puts("Actual reviewed local recall and deletion invalidation PASS");
		}
		runtime.stopEmbedding();
		if (!waitFor([&] { return !runtime.embeddingModel().running(); }, 5000) ||
		    runtime.localIndex().usable())
			return 10;
	}
	puts("Actual managed local index: store text/image/audio, reload, cross-modal retrieval PASS");
	return 0;
}
