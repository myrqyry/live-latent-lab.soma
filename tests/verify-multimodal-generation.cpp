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
	bool gpuOk = true, contextOk = true;
	const auto gpu = qEnvironmentVariableIsSet("SOMA_PROBE_GPU_LAYERS")
				 ? qEnvironmentVariableIntValue("SOMA_PROBE_GPU_LAYERS", &gpuOk)
				 : 0;
	const auto context = qEnvironmentVariableIsSet("SOMA_PROBE_CONTEXT")
				     ? qEnvironmentVariableIntValue("SOMA_PROBE_CONTEXT", &contextOk)
				     : 2048;
	if (!gpuOk || !contextOk || gpu < 0 || gpu > 999 || context < 512 || context > 32768)
		return 1;
	soma::ManagedModel::Config cfg{argv[1], argv[2], gpu, context, 4, true, false, argv[3]};
	cfg.mtpDraftPath = qEnvironmentVariable("SOMA_PROBE_MTP");
	cfg.imageMaxTokens = qEnvironmentVariableIntValue("SOMA_PROBE_IMAGE_TOKENS");
	if (!runtime.startManaged(cfg) || !waitFor([&] { return runtime.managed().ready(); }, 60000)) {
		fprintf(stderr, "Startup: %s\n", qPrintable(runtime.managed().status()));
		return 2;
	}
	fprintf(stderr, "Managed runtime GPU layers requested: %d; context: %d; child pid: %lld\n", gpu, context,
		static_cast<long long>(runtime.managed().ownedProcessId()));
	auto ask = [&](const QString &file, const QString &question, const QString &expected,
		       std::optional<QString> transcription = {}) {
		QFile f(QString::fromUtf8(argv[4]) + "/" + file);
		if (!f.open(QIODevice::ReadOnly))
			return false;
		auto bytes = f.read(180001);
		bool done = false;
		QString answer, error;
		if (!runtime.chatManagedMediaBatch(
			    question, {{soma::local_media_mime(bytes), bytes}},
			    [&](QString t, QString e) {
				    answer = t;
				    error = e;
				    done = true;
			    },
			    128, transcription))
			return false;
		if (!waitFor([&] { return done; }, 90000)) {
			runtime.cancelChat();
			return false;
		}
		fprintf(stderr, "%s: %s / %s\n", qPrintable(file), qPrintable(answer), qPrintable(error));
		return error.isEmpty() && answer.contains(expected, Qt::CaseInsensitive);
	};
	if (QString::fromUtf8(argv[5]) == "voice") {
		auto transcript = [&](const QString &file, const QString &word, const QString &language) {
			return ask(file, "Perform ASR.", word, std::optional<QString>{language});
		};
		bool ok = transcript("mango.wav", "mango", "English");
		ok = transcript("orchid.wav", "orchid", "English") && ok;
		ok = transcript("mango.wav", "mango", {}) && ok;
		ok = transcript("orchid.wav", "orchid", {}) && ok;
		QByteArray wave;
		QString failure;
		bool done = false;
		QElapsedTimer age;
		age.start();
		const bool accepted =
			runtime.speechManaged("The violet robot drinks tea.", [&](QByteArray bytes, QString error) {
				wave = bytes;
				failure = error;
				done = true;
			});
		if (!accepted || !waitFor([&] { return done; }, 90000))
			runtime.cancelChat();
		fprintf(stderr, "Managed speech: %lld bytes in %lld ms, %s\n", static_cast<long long>(wave.size()),
			static_cast<long long>(age.elapsed()), qPrintable(failure));
		QFile file(QString::fromUtf8(argv[4]) + "/omni-generated.wav");
		const bool valid = accepted && done && failure.isEmpty() && soma::valid_speech_wav(wave) &&
				   file.open(QIODevice::WriteOnly | QIODevice::NewOnly) &&
				   file.write(wave) == wave.size();
		file.close();
		if (valid)
			ok = transcript("omni-generated.wav", "violet robot", "English") && ok;
		else
			ok = false;
		runtime.stopManaged();
		const bool stopped = waitFor([&] { return !runtime.managed().running(); }, 5000);
		fprintf(stderr, "Owned managed process stopped: %s\n", stopped ? "yes" : "no");
		return ok && stopped ? 0 : 3;
	}
	const QString prompt = "What is the dominant color in this image? Answer with a single color word.";
	bool ok = ask("red.png", prompt, "red");
	ok = ask("blue.png", prompt, "blue") && ok;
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
	const bool stopped = waitFor([&] { return !runtime.managed().running(); }, 5000);
	fprintf(stderr, "Owned managed process stopped: %s\n", stopped ? "yes" : "no");
	return ok && stopped ? 0 : 3;
}
