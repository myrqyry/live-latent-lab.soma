#include "inspection-widget.hpp"
#include "soma/synapse.hpp"
#include <QApplication>
#include <QDir>
#include <QJsonArray>
#include <QJsonObject>
#include <QLabel>
#include <QPushButton>
#include <QTemporaryDir>
#include <cstdio>
#include <obs.h>

int main(int argc, char **argv)
{
	QApplication app(argc, argv);
	QTemporaryDir dir;
	if (!dir.isValid())
		return 1;
	const auto obsConfig = dir.filePath(QStringLiteral("obs"));
	if (!QDir().mkpath(obsConfig) || !obs_startup("en-US", obsConfig.toUtf8().constData(), nullptr)) {
		std::fprintf(stderr, "OBS startup fixture failed\n");
		return 2;
	}
	int result = 0;
	{
		auto runtime = std::make_shared<soma::Synapse>(soma::Synapse::Read{},
							       dir.filePath(QStringLiteral("profiles.json")),
							       dir.filePath(QStringLiteral("agents.json")));
		SomaInspectionWidget widget(runtime, [] { return QJsonObject{{QStringLiteral("recording"), false}}; });
		auto *status = widget.findChild<QLabel *>("soma-inspect-ledger-status");
		auto *capture = widget.findChild<QPushButton *>("soma-inspect-ledger-capture");
		auto *drift = widget.findChild<QPushButton *>("soma-inspect-ledger-drift");
		if (!status || !capture || !drift) {
			std::fprintf(stderr, "FAIL ledger widgets missing\n");
			result = 3;
		} else if (capture->isEnabled() || drift->isEnabled()) {
			std::fprintf(stderr, "FAIL ledger buttons enabled without backend\n");
			result = 4;
		} else {
			QJsonObject lastRequest;
			int calls = 0;
			auto backend = [&](const QJsonObject &request) {
				++calls;
				lastRequest = request;
				const auto op = request.value(QStringLiteral("op")).toString();
				if (op == QLatin1String("status"))
					return QJsonObject{
						{QStringLiteral("ok"), true},
						{QStringLiteral("initialized"), true},
						{QStringLiteral("machineCount"), 1},
						{QStringLiteral("machines"),
						 QJsonArray{QJsonObject{
							 {QStringLiteral("machineKey"),
							  QStringLiteral("machine-0123456789ab")},
							 {QStringLiteral("latest"),
							  QJsonObject{{QStringLiteral("capturedAt"),
								       QStringLiteral("2026-12-24T01:00:00.000Z")},
								      {QStringLiteral("classification"),
								       QStringLiteral("observed")}}},
							 {QStringLiteral("lastKnownGood"),
							  QJsonObject{{QStringLiteral("capturedAt"),
								       QStringLiteral("2026-12-24T00:00:00.000Z")},
								      {QStringLiteral("classification"),
								       QStringLiteral("verified-good")}}}}}}};
				if (op == QLatin1String("capture"))
					return QJsonObject{{QStringLiteral("ok"), true},
							   {QStringLiteral("classification"),
							    QStringLiteral("observed")},
							   {QStringLiteral("capturedAt"),
							    QStringLiteral("2026-12-24T01:05:00.000Z")}};
				if (op == QLatin1String("diff"))
					return QJsonObject{
						{QStringLiteral("ok"), false},
						{QStringLiteral("classification"), QStringLiteral("DRIFT")},
						{QStringLiteral("differenceCount"), 2},
						{QStringLiteral("baselineCapturedAt"),
						 QStringLiteral("2026-12-24T00:00:00.000Z")},
						{QStringLiteral("differences"),
						 QJsonArray{QJsonObject{{QStringLiteral("path"),
									 QStringLiteral("obs.video.output_width")},
									{QStringLiteral("change"),
									 QStringLiteral("changed")}},
							    QJsonObject{{QStringLiteral("path"),
									 QStringLiteral("obs.audio.sample_rate_hz")},
									{QStringLiteral("change"),
									 QStringLiteral("changed")}}}}};
				return QJsonObject{{QStringLiteral("ok"), false},
						   {QStringLiteral("error"), QStringLiteral("unexpected op")}};
			};
			widget.setLedgerBackend(backend);
			if (calls != 1 ||
			    lastRequest.value(QStringLiteral("op")).toString() != QLatin1String("status")) {
				std::fprintf(stderr, "FAIL ledger status not requested on backend attach\n");
				result = 5;
			} else if (!status->text().contains(QStringLiteral("last proven good")) ||
				   !status->text().contains(QStringLiteral("latest"))) {
				std::fprintf(stderr, "FAIL ledger status label: %s\n", qPrintable(status->text()));
				result = 6;
			} else if (!capture->isEnabled() || !drift->isEnabled()) {
				std::fprintf(stderr, "FAIL ledger buttons disabled with backend\n");
				result = 7;
			} else {
				capture->click();
				if (!status->text().contains(QStringLiteral("captured observed"))) {
					std::fprintf(stderr, "FAIL ledger capture label: %s\n",
						     qPrintable(status->text()));
					result = 8;
				} else {
					drift->click();
					if (!status->text().contains(QStringLiteral("DRIFT, 2 change(s)")) ||
					    !status->text().contains(QStringLiteral("obs.video.output_width"))) {
						std::fprintf(stderr, "FAIL ledger drift label: %s\n",
							     qPrintable(status->text()));
						result = 9;
					}
				}
			}
			if (result == 0) {
				widget.setLedgerBackend([&](const QJsonObject &) {
					return QJsonObject{{QStringLiteral("ok"), false},
							   {QStringLiteral("initialized"), false},
							   {QStringLiteral("machineCount"), 0},
							   {QStringLiteral("machines"), QJsonArray{}}};
				});
				if (!status->text().contains(QStringLiteral("no baseline captured"))) {
					std::fprintf(stderr, "FAIL empty ledger label: %s\n",
						     qPrintable(status->text()));
					result = 10;
				}
			}
		}
	}
	obs_shutdown();
	if (result == 0)
		std::puts("soma ledger widget tests passed");
	return result;
}
