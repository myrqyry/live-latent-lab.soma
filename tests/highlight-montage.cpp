#include "soma/highlight-montage.hpp"
#include <QCoreApplication>
#include <QTemporaryDir>
#include <QEventLoop>
#include <QFile>
#include <QCryptographicHash>
#include <cstdio>
#include <cmath>
#define CHECK(x) do {if(!(x)){std::fprintf(stderr,"failed %d: %s\n",__LINE__,#x);return 1;}}while(0)
static QByteArray digest(const QString &path)
{
	QFile f(path);
	if (!f.open(QIODevice::ReadOnly))
		return {};
	return QCryptographicHash::hash(f.readAll(), QCryptographicHash::Sha256);
}
int main(int argc, char **argv)
{
	QCoreApplication app(argc, argv);
	CHECK(argc == 4);
	QTemporaryDir work;
	CHECK(work.isValid());
	auto a = work.filePath("first's replay.mkv"), b = work.filePath("second replay.mkv"),
	     c = work.filePath("mismatch.mkv");
	CHECK(QFile::copy(QString::fromLocal8Bit(argv[1]), a));
	CHECK(QFile::copy(QString::fromLocal8Bit(argv[2]), b));
	CHECK(QFile::copy(QString::fromLocal8Bit(argv[3]), c));
	const auto da = digest(a), db = digest(b);
	soma::HighlightMontage montage;
	bool done = false, success = false;
	QString message;
	auto run = [&](QStringList files, QString target) {
		QEventLoop loop;
		done = false;
		success = false;
		montage.onFinished = [&](bool ok, const QString &msg) {
			done = true;
			success = ok;
			message = msg;
			loop.quit();
		};
		if (!montage.start(files, target))
			return false;
		if (!done)
			loop.exec();
		std::printf("MONTAGE %d %s\n", success, qPrintable(message));
		return done && success;
	};
	auto target = work.filePath("joined.mkv");
	CHECK(run({a, b}, target));
	CHECK(QFileInfo(target).size() > 0 && digest(a) == da && digest(b) == db);
	QProcess verify;
	verify.start("ffmpeg",
		     {"-v", "error", "-xerror", "-i", target, "-map", "0:v:0", "-map", "0:a:0", "-f", "null", "-"});
	CHECK(verify.waitForFinished(15000) && verify.exitCode() == 0);
	CHECK(!run({a, c}, work.filePath("rejected.mkv")));
	CHECK(!QFileInfo::exists(work.filePath("rejected.mkv")));
	CHECK(!run({a, a}, work.filePath("duplicate.mkv")));
	CHECK(!run({a, b}, target));
	CHECK(!run({a, work.filePath("missing.mkv")}, work.filePath("missing-output.mkv")));
	CHECK(digest(a) == da && digest(b) == db);
	{
		QEventLoop loop;
		done = false;
		success = true;
		auto cancelled = work.filePath("cancelled.mkv");
		montage.onFinished = [&](bool ok, const QString &msg) {
			done = true;
			success = ok;
			message = msg;
			loop.quit();
		};
		CHECK(montage.start({a, b}, cancelled));
		CHECK(!montage.start({a, b}, work.filePath("parallel.mkv")));
		montage.cancel();
		if (!done)
			loop.exec();
		CHECK(!success && message.contains("cancelled") && !QFileInfo::exists(cancelled) && !montage.busy());
	}
	// Use real packet durations to detect a silent one-clip export.
	auto duration = [&](const QString &p) {
		QProcess probe;
		probe.start("ffprobe",
			    {"-v", "error", "-show_entries", "format=duration", "-of", "default=nk=1:nw=1", p});
		if (!probe.waitForFinished(5000) || probe.exitCode() != 0)
			return 0.;
		return probe.readAllStandardOutput().trimmed().toDouble();
	};
	double sum = duration(a) + duration(b), actual = duration(target);
	CHECK(sum > 0 && actual > 0 && std::abs(actual - sum) < .2);
	printf("MONTAGE_DURATION %.3f + %.3f -> %.3f PASS\n", duration(a), duration(b), actual);
}
