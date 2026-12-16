#include "soma/synapse.hpp"
#include <QCoreApplication>
#include <QEventLoop>
#include <QFile>
#include <QTimer>
#include <cstdio>
static bool waitFor(std::function<bool()> ready, int ms)
{
	QElapsedTimer age;
	age.start();
	while (!ready() && age.elapsed() < ms) {
		QEventLoop loop;
		QTimer::singleShot(20, &loop, &QEventLoop::quit);
		loop.exec();
	}
	return ready();
}
int main(int argc, char **argv)
{
	QCoreApplication app(argc, argv);
	if (argc != 6)
		return 1;
	soma::Synapse runtime({});
	soma::ManagedModel::Config cfg{argv[1], argv[2], 0, 2048, 4, true, false, argv[3]};
	cfg.mtpDraftPath = qEnvironmentVariable("SOMA_PROBE_MTP");
	cfg.imageMaxTokens = qEnvironmentVariableIntValue("SOMA_PROBE_IMAGE_TOKENS");
	if (!runtime.startManaged(cfg) || !waitFor([&] { return runtime.managed().ready(); }, 60000)) {
		fprintf(stderr, "Startup: %s\n", qPrintable(runtime.managed().status()));
		return 2;
	}
	auto ask = [&](const QString &file, const QString &question, const QString &expected) {
		QFile f(QString::fromUtf8(argv[4]) + "/" + file);
		if (!f.open(QIODevice::ReadOnly))
			return false;
		auto bytes = f.read(180001);
		bool done = false;
		QString answer, error;
		if (!runtime.chatManagedMedia(
			    question, soma::local_media_mime(bytes), bytes,
			    [&](QString t, QString e) {
				    answer = t;
				    error = e;
				    done = true;
			    },
			    128))
			return false;
		if (!waitFor([&] { return done; }, 90000)) {
			runtime.cancelChat();
			return false;
		}
		fprintf(stderr, "%s: %s / %s\n", qPrintable(file), qPrintable(answer), qPrintable(error));
		return error.isEmpty() && answer.contains(expected, Qt::CaseInsensitive);
	};
	const QString prompt = "What is the dominant color in this image? Answer with a single color word.";
	bool ok = ask("red.png", prompt, "red") && ask("blue.png", prompt, "blue");
	if (QString::fromUtf8(argv[5]) == "audio") {
		ok = ask("mango.wav", "Transcribe the spoken phrase. What is the password?", "mango") && ok;
		ok = ask("orchid.wav", "Transcribe the spoken phrase. What is the password?", "orchid") && ok;
	}
	if (QString::fromUtf8(argv[5]) == "audio") {
		auto joint = [&](QString image, QString audio, QString color, QString word) {
			QList<soma::LocalMedia> items;
			for (const auto &name : {audio, image}) {
				QFile f(QString::fromUtf8(argv[4]) + "/" + name);
				if (!f.open(QIODevice::ReadOnly))
					return false;
				auto bytes = f.read(180001);
				items.append({soma::local_media_mime(bytes), bytes});
			}
			bool done = false;
			QString answer, error;
			if (!runtime.chatManagedMediaBatch(
				    "Name the image color and the password spoken in the audio. Answer with both words.",
				    items,
				    [&](QString t, QString e) {
					    answer = t;
					    error = e;
					    done = true;
				    },
				    128))
				return false;
			if (!waitFor([&] { return done; }, 90000)) {
				runtime.cancelChat();
				return false;
			}
			fprintf(stderr, "Joint %s + %s: %s / %s\n", qPrintable(image), qPrintable(audio),
				qPrintable(answer), qPrintable(error));
			return error.isEmpty() && answer.contains(color, Qt::CaseInsensitive) &&
			       answer.contains(word, Qt::CaseInsensitive);
		};
		ok = joint("red.png", "orchid.wav", "red", "orchid") && ok;
		ok = joint("blue.png", "mango.wav", "blue", "mango") && ok;
	}
	fprintf(stderr, "Runtime capability metadata: %s\n", qPrintable(runtime.managed().mediaStatus()));

	runtime.stopManaged();
	return ok && waitFor([&] { return !runtime.managed().running(); }, 5000) ? 0 : 3;
}
