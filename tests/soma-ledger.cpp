#include "soma/redaction.hpp"
#include "soma/settings-ledger.hpp"
#include "soma/settings-ledger-live.hpp"
#include "soma/recording-canary.hpp"
#include "soma/output-guard.hpp"
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <cstdio>

namespace {
int failures = 0;
void check(bool condition, const char *message)
{
	if (!condition) {
		std::fprintf(stderr, "FAIL %s\n", message);
		++failures;
	}
}

QJsonObject test_inventory(const QString &profile, int width)
{
	return QJsonObject{
		{QStringLiteral("machine"),
		 QJsonObject{{QStringLiteral("host"), QStringLiteral("TEST-WORKSTATION")},
			     {QStringLiteral("architecture"), QStringLiteral("x64")},
			     {QStringLiteral("cpu"), QStringLiteral("fixture-cpu")},
			     {QStringLiteral("logicalProcessors"), 8},
			     {QStringLiteral("ramGiB"), 16.0},
			     {QStringLiteral("gpus"),
			      QJsonArray{QJsonObject{{QStringLiteral("name"), QStringLiteral("Fixture GPU")},
						     {QStringLiteral("memoryMiB"), 8192},
						     {QStringLiteral("driverVersion"), QStringLiteral("600")},
						     {QStringLiteral("encoderSessionCount"), 0}}}}}},
		{QStringLiteral("obs"),
		 QJsonObject{{QStringLiteral("profile"), profile},
			     {QStringLiteral("version"), QStringLiteral("32.2.0")},
			     {QStringLiteral("video"), QJsonObject{{QStringLiteral("baseWidth"), width},
								   {QStringLiteral("outputWidth"), width},
								   {QStringLiteral("baseHeight"), 1080},
								   {QStringLiteral("outputHeight"), 1080}}}}},
		{QStringLiteral("capabilities"),
		 QJsonObject{{QStringLiteral("encoders"), QJsonArray{QStringLiteral("av1"), QStringLiteral("h264")}}}},
		{QStringLiteral("audio_inputs"),
		 QJsonArray{QJsonObject{{QStringLiteral("name"), QStringLiteral("Mic/Aux")},
					{QStringLiteral("muted"), false},
					{QStringLiteral("linear_gain"), 1.0}}}}};
}

QJsonObject valid_probe()
{
	return QJsonObject{{QStringLiteral("format"),
			    QJsonObject{{QStringLiteral("format_name"), QStringLiteral("mov,mp4,m4a,3gp,3g2,mj2")},
					{QStringLiteral("duration"), QStringLiteral("8.0")}}},
			   {QStringLiteral("streams"),
			    QJsonArray{QJsonObject{{QStringLiteral("codec_type"), QStringLiteral("video")},
						   {QStringLiteral("codec_name"), QStringLiteral("av1")},
						   {QStringLiteral("width"), 1920},
						   {QStringLiteral("height"), 1080},
						   {QStringLiteral("avg_frame_rate"), QStringLiteral("60/1")},
						   {QStringLiteral("r_frame_rate"), QStringLiteral("60/1")},
						   {QStringLiteral("bits_per_raw_sample"), QStringLiteral("10")},
						   {QStringLiteral("pix_fmt"), QStringLiteral("yuv420p10le")},
						   {QStringLiteral("color_range"), QStringLiteral("tv")},
						   {QStringLiteral("color_space"), QStringLiteral("bt709")},
						   {QStringLiteral("color_transfer"), QStringLiteral("bt709")},
						   {QStringLiteral("color_primaries"), QStringLiteral("bt709")}},
				       QJsonObject{{QStringLiteral("codec_type"), QStringLiteral("audio")},
						   {QStringLiteral("codec_name"), QStringLiteral("aac")}}}}};
}

QJsonObject expected_probe()
{
	return QJsonObject{{QStringLiteral("codec"), QStringLiteral("av1")},
			   {QStringLiteral("width"), 1920},
			   {QStringLiteral("height"), 1080},
			   {QStringLiteral("fps"), 60.0},
			   {QStringLiteral("bitDepth"), 10},
			   {QStringLiteral("colorRange"), QStringLiteral("tv")},
			   {QStringLiteral("colorSpace"), QStringLiteral("bt709")},
			   {QStringLiteral("colorTransfer"), QStringLiteral("bt709")},
			   {QStringLiteral("colorPrimaries"), QStringLiteral("bt709")}};
}

void test_redaction()
{
	const QString url = QStringLiteral("https://user:pass@example.test/path?token=abc123&keep=1");
	const auto redactedUrl = soma::redact_text(url);
	check(!redactedUrl.contains(QStringLiteral("abc123")), "url query secret redacted");
	check(!redactedUrl.contains(QStringLiteral("pass")), "url password redacted");
	check(redactedUrl.contains(QStringLiteral("keep=1")), "url non-secret query preserved");
	check(soma::contains_secret(url), "url secret detected");
	check(!soma::contains_secret(redactedUrl), "redacted url clean");
	check(!soma::contains_secret(soma::redact_text(redactedUrl)), "url redaction idempotent");

	const QString bearer = QStringLiteral("Authorization: Bearer abcdefghijklmnopqrstuvwxyz0123456789");
	check(!soma::redact_text(bearer).contains(QStringLiteral("abcdefghijklmnopqrstuvwxyz")),
	      "bearer token redacted");
	check(soma::redact_text(bearer).contains(QStringLiteral("[REDACTED]")), "bearer marker present");
	check(!soma::redact_text(QStringLiteral("https://discord.com/api/webhooks/123456/tokenvalue"))
		       .contains(QStringLiteral("tokenvalue")),
	      "discord webhook secret redacted");
	check(soma::redact_text(QStringLiteral("/home/alice/models/x.gguf")) ==
		      QStringLiteral("%USERPROFILE%/models/x.gguf"),
	      "home directory redacted");

	const QJsonObject raw{{QStringLiteral("api_key"), QStringLiteral("raw-secret")},
			      {QStringLiteral("nested"),
			       QJsonObject{{QStringLiteral("note"),
					    QStringLiteral("Authorization: Bearer abcdefghijklmnopqrstuvwxyz")}}}};
	const auto redacted = soma::redact_json(raw);
	check(redacted.toObject().value(QStringLiteral("api_key")).toString() == QStringLiteral("[REDACTED]"),
	      "secret key redacted");
	check(!soma::contains_secret(redacted), "redacted json clean");
	check(soma::contains_secret(raw), "raw json secret detected");
}

void test_canonical_and_diff()
{
	const QJsonObject left{{QStringLiteral("b"), 2}, {QStringLiteral("a"), 1}};
	const QJsonObject right{{QStringLiteral("a"), 1}, {QStringLiteral("b"), 2}};
	check(soma::canonical_settings_json(left) == soma::canonical_settings_json(right),
	      "canonical json ignores key order");
	check(soma::hash_settings_json(left) == soma::hash_settings_json(right), "hash ignores key order");
	check(soma::hash_settings_json(left) !=
		      soma::hash_settings_json(QJsonObject{{QStringLiteral("a"), 1}, {QStringLiteral("b"), 3}}),
	      "hash changes with value");

	const auto differences = soma::settings_diff(
		QJsonObject{{QStringLiteral("profile"), QJsonObject{{QStringLiteral("color"), QStringLiteral("P010")},
								    {QStringLiteral("range"), QStringLiteral("Full")},
								    {QStringLiteral("old"), true}}}},
		QJsonObject{{QStringLiteral("profile"), QJsonObject{{QStringLiteral("color"), QStringLiteral("P216")},
								    {QStringLiteral("range"), QStringLiteral("Full")},
								    {QStringLiteral("peak"), 1000}}}});
	check(differences.size() == 3, "object diff count");
	auto change_for = [&](const QString &path) {
		for (const auto &entry : differences)
			if (entry.toObject().value(QStringLiteral("path")).toString() == path)
				return entry.toObject().value(QStringLiteral("change")).toString();
		return QString();
	};
	check(change_for(QStringLiteral("profile.color")) == QStringLiteral("changed"), "diff changed path");
	check(change_for(QStringLiteral("profile.old")) == QStringLiteral("removed"), "diff removed path");
	check(change_for(QStringLiteral("profile.peak")) == QStringLiteral("added"), "diff added path");

	const auto primitive = soma::settings_diff(
		QJsonObject{{QStringLiteral("kinds"), QJsonArray{QStringLiteral("a"), QStringLiteral("c")}}},
		QJsonObject{{QStringLiteral("kinds"),
			     QJsonArray{QStringLiteral("a"), QStringLiteral("b"), QStringLiteral("c")}}});
	check(primitive.size() == 1 &&
		      primitive.at(0).toObject().value(QStringLiteral("path")).toString() ==
			      QStringLiteral("kinds[value=\"b\"]") &&
		      primitive.at(0).toObject().value(QStringLiteral("change")).toString() == QStringLiteral("added"),
	      "primitive set diff");

	const auto named = soma::settings_diff(
		QJsonObject{{QStringLiteral("inputs"),
			     QJsonArray{QJsonObject{{QStringLiteral("inputName"), QStringLiteral("camera")},
						    {QStringLiteral("enabled"), true}},
					QJsonObject{{QStringLiteral("inputName"), QStringLiteral("mic")},
						    {QStringLiteral("enabled"), true}}}}},
		QJsonObject{{QStringLiteral("inputs"),
			     QJsonArray{QJsonObject{{QStringLiteral("inputName"), QStringLiteral("camera")},
						    {QStringLiteral("enabled"), false}},
					QJsonObject{{QStringLiteral("inputName"), QStringLiteral("browser")},
						    {QStringLiteral("enabled"), true}},
					QJsonObject{{QStringLiteral("inputName"), QStringLiteral("mic")},
						    {QStringLiteral("enabled"), true}}}}});
	check(named.size() == 2, "named array diff count");
	bool sawBrowser = false, sawCamera = false;
	for (const auto &entry : named) {
		const auto object = entry.toObject();
		const auto path = object.value(QStringLiteral("path")).toString();
		const auto change = object.value(QStringLiteral("change")).toString();
		if (path == QStringLiteral("inputs[inputName=browser]") && change == QStringLiteral("added"))
			sawBrowser = true;
		if (path == QStringLiteral("inputs[inputName=camera].enabled") && change == QStringLiteral("changed"))
			sawCamera = true;
	}
	check(sawBrowser && sawCamera, "named array identity diff");
}

void test_decision_surface_and_machine_key()
{
	auto inventory = test_inventory(QStringLiteral("ProfileA"), 1920);
	inventory[QStringLiteral("stats")] = QJsonObject{{QStringLiteral("frames"), 10}};
	inventory[QStringLiteral("outputs")] = QJsonArray{QJsonObject{
		{QStringLiteral("outputName"), QStringLiteral("record")},
		{QStringLiteral("settings"), QJsonObject{{QStringLiteral("path"), QStringLiteral("/tmp/x.mkv")},
							 {QStringLiteral("format"), QStringLiteral("mkv")}}}}};
	inventory[QStringLiteral("broadcast")] = QJsonObject{
		{QStringLiteral("streaming"), true},
		{QStringLiteral("recording"), false},
		{QStringLiteral("performance"), QJsonObject{{QStringLiteral("average_render_ms"), 3.0}}},
		{QStringLiteral("record_output"), QJsonObject{{QStringLiteral("available"), true},
							      {QStringLiteral("active"), false},
							      {QStringLiteral("total_bytes"), QStringLiteral("123")},
							      {QStringLiteral("dropped_frames"), 2}}}};
	inventory[QStringLiteral("service")] = QJsonObject{{QStringLiteral("api_key"), QStringLiteral("raw-secret")}};
	const auto surface = soma::build_decision_surface(inventory);
	check(!surface.contains(QStringLiteral("stats")), "volatile stats excluded");
	check(!surface.contains(QStringLiteral("service")), "secret object excluded");
	check(!surface.contains(QStringLiteral("broadcast")) ||
		      !surface.value(QStringLiteral("broadcast")).toObject().contains(QStringLiteral("streaming")),
	      "broadcast activity excluded");
	const auto outputs = surface.value(QStringLiteral("outputs")).toArray();
	check(outputs.size() == 1, "outputs retained");
	const auto settings = outputs.at(0).toObject().value(QStringLiteral("settings")).toObject();
	check(!settings.contains(QStringLiteral("path")), "ephemeral output path excluded");
	check(settings.value(QStringLiteral("format")).toString() == QStringLiteral("mkv"),
	      "stable output setting retained");
	check(surface.value(QStringLiteral("obs")).toObject().value(QStringLiteral("profile")).toString() ==
		      QStringLiteral("ProfileA"),
	      "profile retained");
	check(!soma::contains_secret(surface), "decision surface redacted");

	const auto machine =
		test_inventory(QStringLiteral("ProfileA"), 1920).value(QStringLiteral("machine")).toObject();
	auto changed = machine;
	auto gpus = changed.value(QStringLiteral("gpus")).toArray();
	auto gpu = gpus.at(0).toObject();
	gpu[QStringLiteral("driverVersion")] = QStringLiteral("610");
	gpu[QStringLiteral("encoderSessionCount")] = 2;
	gpus.replace(0, gpu);
	changed[QStringLiteral("gpus")] = gpus;
	const auto key = soma::build_machine_key(machine);
	check(key == soma::build_machine_key(changed), "machine key stable across driver/session changes");
	check(key.startsWith(QStringLiteral("machine-")) && key.size() == 20, "machine key format");
	auto other = machine;
	auto otherGpus = other.value(QStringLiteral("gpus")).toArray();
	auto otherGpu = otherGpus.at(0).toObject();
	otherGpu[QStringLiteral("name")] = QStringLiteral("Other GPU");
	otherGpus.replace(0, otherGpu);
	other[QStringLiteral("gpus")] = otherGpus;
	check(key != soma::build_machine_key(other), "machine key changes with hardware");
}

void test_live_inventory()
{
	soma::LiveLedgerMachine machine;
	machine.host = QStringLiteral("host-0123456789abcdef");
	machine.architecture = QStringLiteral("x64");
	machine.cpu = QStringLiteral("Fixture CPU");
	machine.logicalProcessors = 8;
	machine.ramGiB = 16.0;
	soma::LiveLedgerObs obs;
	obs.version = QStringLiteral("32.2.0");
	obs.profile = QStringLiteral("ProfileA");
	obs.sceneCollection = QStringLiteral("Collection");
	obs.video = QJsonObject{{QStringLiteral("output_width"), 1920}, {QStringLiteral("output_height"), 1080}};
	obs.audio = QJsonObject{{QStringLiteral("sample_rate_hz"), 48000}};
	obs.scenes = QJsonArray{QJsonObject{{QStringLiteral("name"), QStringLiteral("Scene A")}}};
	QJsonObject production{{QStringLiteral("broadcast"),
				QJsonObject{{QStringLiteral("recording"), true},
					    {QStringLiteral("program_scene"), QStringLiteral("Scene A")}}},
			       {QStringLiteral("audio_inputs"),
				QJsonArray{QJsonObject{{QStringLiteral("name"), QStringLiteral("Mic/Aux")},
						       {QStringLiteral("muted"), false},
						       {QStringLiteral("linear_gain"), 1.0}}}},
			       {QStringLiteral("historical_log"),
				QJsonObject{{QStringLiteral("status"), QStringLiteral("analyzed")}}},
			       {QStringLiteral("recording_health"),
				QJsonObject{{QStringLiteral("destination"),
					     QJsonObject{{QStringLiteral("state"), QStringLiteral("directory")}}}}},
			       {QStringLiteral("recording_media_probe"),
				QJsonObject{{QStringLiteral("status"), QStringLiteral("probed")}}}};
	const auto inventory = soma::build_live_ledger_inventory(production, machine, obs);
	check(inventory.contains(QStringLiteral("machine")) && inventory.contains(QStringLiteral("obs")) &&
		      inventory.contains(QStringLiteral("audio_inputs")),
	      "live inventory sections");
	check(!inventory.contains(QStringLiteral("broadcast")) &&
		      !inventory.contains(QStringLiteral("historical_log")) &&
		      !inventory.contains(QStringLiteral("recording_health")) &&
		      !inventory.contains(QStringLiteral("recording_media_probe")),
	      "live inventory excludes diagnostics and live activity");
	const auto surface = soma::build_decision_surface(inventory);
	check(surface.value(QStringLiteral("obs")).toObject().value(QStringLiteral("profile")).toString() ==
		      QStringLiteral("ProfileA"),
	      "live obs profile in surface");
	check(surface.value(QStringLiteral("obs"))
			      .toObject()
			      .value(QStringLiteral("video"))
			      .toObject()
			      .value(QStringLiteral("output_width"))
			      .toInt() == 1920,
	      "live video in surface");
	check(surface.value(QStringLiteral("audio_inputs")).toArray().size() == 1, "live audio inputs in surface");
	const auto filtered = soma::build_decision_surface(production);
	check(!filtered.contains(QStringLiteral("historical_log")) &&
		      !filtered.contains(QStringLiteral("recording_health")) &&
		      !filtered.contains(QStringLiteral("recording_media_probe")),
	      "diagnostic keys excluded from decision surface");
	const auto collected = soma::collect_live_ledger_machine();
	check(collected.host.startsWith(QStringLiteral("host-")) && collected.logicalProcessors >= 1 &&
		      !collected.architecture.isEmpty(),
	      "live machine facts");
}

void test_output_guard()
{
	QJsonObject active{{QStringLiteral("recording"), true},
			   {QStringLiteral("streaming"), false},
			   {QStringLiteral("replay_buffer"), false},
			   {QStringLiteral("virtual_camera"), false}};
	QString reason;
	check(!soma::outputs_idle(active, &reason), "active recording blocks mutation");
	check(reason.contains(QStringLiteral("recording")), "reason names active output");
	const auto list = soma::active_outputs(soma::output_activity(active));
	check(list.size() == 1 && list.first() == QStringLiteral("recording"), "active output list");

	QJsonObject unavailable{{QStringLiteral("recording"), false},
				{QStringLiteral("streaming"), true},
				{QStringLiteral("stream_output"), QJsonObject{{QStringLiteral("available"), false}}},
				{QStringLiteral("replay_buffer"), false},
				{QStringLiteral("virtual_camera"), false}};
	check(soma::outputs_idle(unavailable), "unavailable output treated idle");

	QJsonObject outputActive{{QStringLiteral("recording"), false},
				 {QStringLiteral("streaming"), false},
				 {QStringLiteral("stream_output"),
				  QJsonObject{{QStringLiteral("available"), true}, {QStringLiteral("active"), true}}},
				 {QStringLiteral("replay_buffer"), false},
				 {QStringLiteral("virtual_camera"), false}};
	check(!soma::outputs_idle(outputActive, &reason) && reason.contains(QStringLiteral("streaming")),
	      "active output object blocks mutation");
}

void test_canary()
{
	const auto inventory = test_inventory(QStringLiteral("ProfileA"), 1920);
	const auto machineKey = soma::build_machine_key(soma::machine_identity(inventory));
	const auto settingsHash = soma::hash_settings_json(soma::build_decision_surface(inventory));
	const auto passing = soma::evaluate_recording_canary(valid_probe(), expected_probe(),
							     QStringLiteral("12:00:00 OBS started\n"), 0, 0, true, true,
							     8, QStringLiteral("2026-12-24T00:00:00.000Z"), machineKey,
							     settingsHash);
	check(passing.value(QStringLiteral("ok")).toBool(), "canary passes");
	check(passing.value(QStringLiteral("classification")).toString() == QStringLiteral("WORKS"),
	      "canary classification WORKS");
	check(passing.value(QStringLiteral("checks")).toObject().value(QStringLiteral("colorTransfer")).toBool(),
	      "canary color check");
	check(passing.value(QStringLiteral("machineKey")).toString() == machineKey, "canary binds machine key");
	check(passing.value(QStringLiteral("settingsHash")).toString() == settingsHash, "canary binds settings hash");
	check(soma::valid_canary_receipt(passing), "canary receipt qualifies");
	const auto unbound =
		soma::evaluate_recording_canary(valid_probe(), expected_probe(), QString{}, 0, 0, false, true);
	check(!soma::valid_canary_receipt(unbound), "unbound canary receipt is rejected");

	auto wrongColor = valid_probe();
	auto streams = wrongColor.value(QStringLiteral("streams")).toArray();
	auto video = streams.at(0).toObject();
	video[QStringLiteral("color_space")] = QStringLiteral("bt2020nc");
	streams.replace(0, video);
	wrongColor[QStringLiteral("streams")] = streams;
	const auto blockedColor = soma::evaluate_recording_canary(wrongColor, expected_probe(), QString{}, 0, 0, false,
								  true, 0, QString{}, machineKey, settingsHash);
	check(!blockedColor.value(QStringLiteral("ok")).toBool(), "wrong color blocks canary");
	check(!blockedColor.value(QStringLiteral("checks")).toObject().value(QStringLiteral("colorSpace")).toBool(),
	      "color check fails");

	const auto blockedLog = soma::evaluate_recording_canary(valid_probe(), expected_probe(),
								QStringLiteral("12:00:01 NVENC Error: init failed\n"),
								0, 0, false, true, 0, QString{}, machineKey,
								settingsHash);
	check(!blockedLog.value(QStringLiteral("ok")).toBool(), "encoder error blocks canary");
	check(blockedLog.value(QStringLiteral("encoderErrorCount")).toInt() == 1, "encoder error counted");

	const auto skipped = soma::evaluate_recording_canary(valid_probe(), expected_probe(), QString{}, 2, 1, false,
							     true, 0, QString{}, machineKey, settingsHash);
	check(!skipped.value(QStringLiteral("checks")).toObject().value(QStringLiteral("outputSkippedFrames")).toBool(),
	      "output drop blocks canary");
	check(skipped.value(QStringLiteral("checks")).toObject().value(QStringLiteral("renderSkippedFrames")).toBool(),
	      "bounded render drops allowed");

	const auto micRequired = soma::evaluate_recording_canary(valid_probe(), expected_probe(), QString{}, 0, 0, true,
								 false, 0, QString{}, machineKey, settingsHash);
	check(!micRequired.value(QStringLiteral("ok")).toBool(), "required microphone blocks canary");
	const auto micOptional = soma::evaluate_recording_canary(valid_probe(), expected_probe(), QString{}, 0, 0,
								 false, false, 0, QString{}, machineKey, settingsHash);
	check(micOptional.value(QStringLiteral("ok")).toBool(), "optional microphone does not block");

	QJsonObject invalidProbe{{QStringLiteral("streams"), QJsonArray{}}};
	const auto invalid = soma::evaluate_recording_canary(invalidProbe, expected_probe(), QString{}, 0, 0, false,
							     true, 0, QString{}, machineKey, settingsHash);
	check(!invalid.value(QStringLiteral("ok")).toBool() &&
		      invalid.value(QStringLiteral("error")).toString() == QStringLiteral("invalid_metadata"),
	      "invalid probe metadata rejected");
}

void test_ledger()
{
	QTemporaryDir directory;
	check(directory.isValid(), "temporary ledger directory");
	const auto stateDir = directory.filePath(QStringLiteral("ledger"));
	soma::SettingsLedger ledger(stateDir);
	QJsonObject result;
	auto inventory = test_inventory(QStringLiteral("ProfileA"), 1920);
	check(ledger.capture(QStringLiteral("first-baseline"), inventory, {}, &result), "observed capture succeeds");
	check(result.value(QStringLiteral("classification")).toString() == QStringLiteral("observed"),
	      "observed classification");
	check(result.value(QStringLiteral("lastKnownGoodPointerPath")).isNull(),
	      "observed capture does not set last-known-good");
	check(QFileInfo::exists(QDir(stateDir).filePath(result.value(QStringLiteral("latestPointerPath")).toString())),
	      "latest pointer exists");

	auto status = ledger.status();
	check(status.value(QStringLiteral("machineCount")).toInt() == 1, "status lists one machine");
	auto machines = status.value(QStringLiteral("machines")).toArray();
	check(machines.size() == 1 && machines.at(0).toObject().value(QStringLiteral("lastKnownGood")).isNull(),
	      "status has no last-known-good yet");

	QJsonObject shown;
	check(ledger.show(QStringLiteral("latest"), {}, &shown) &&
		      shown.value(QStringLiteral("classification")).toString() == QStringLiteral("observed"),
	      "show latest");
	check(!ledger.show(QStringLiteral("good"), {}, &shown), "good pointer missing initially");
	check(ledger.error().startsWith(QStringLiteral("No ")), "missing good pointer error");

	const auto machineKey = soma::build_machine_key(soma::machine_identity(inventory));
	const auto settingsHash = soma::hash_settings_json(soma::build_decision_surface(inventory));
	const auto blocked = soma::evaluate_recording_canary(valid_probe(), expected_probe(),
							     QStringLiteral("NVENC Error: x\n"), 0, 0, false, true, 0,
							     QString{}, machineKey, settingsHash);
	QString blockedReceipt;
	check(ledger.write_receipt(QStringLiteral("record:canary"), blocked, &blockedReceipt), "write blocked receipt");
	check(!ledger.capture(QStringLiteral("bad-canary"), inventory, blockedReceipt, &result),
	      "blocked canary cannot qualify last-known-good");
	check(ledger.error().contains(QStringLiteral("passing")), "blocked canary refusal message");

	const auto passing = soma::evaluate_recording_canary(valid_probe(), expected_probe(),
							     QStringLiteral("12:00 OBS started\n"), 0, 0, true, true, 8,
							     QStringLiteral("2026-12-24T00:00:00.000Z"), machineKey,
							     settingsHash);
	QString goodReceipt;
	check(ledger.write_receipt(QStringLiteral("record:canary"), passing, &goodReceipt), "write passing receipt");
	check(ledger.capture(QStringLiteral("after-canary"), inventory, goodReceipt, &result),
	      "verified-good capture succeeds");
	check(result.value(QStringLiteral("classification")).toString() == QStringLiteral("verified-good"),
	      "verified-good classification");
	check(result.value(QStringLiteral("lastKnownGoodPointerPath")).isString(),
	      "verified-good sets last-known-good pointer");
	check(ledger.show(QStringLiteral("good"), {}, &shown) &&
		      shown.value(QStringLiteral("classification")).toString() == QStringLiteral("verified-good"),
	      "show good");

	auto differentInventory = test_inventory(QStringLiteral("ProfileB"), 1280);
	check(!ledger.capture(QStringLiteral("mismatch-canary"), differentInventory, goodReceipt, &result),
	      "canary receipt cannot qualify a different settings snapshot");
	check(ledger.error().contains(QStringLiteral("different"), Qt::CaseInsensitive),
	      "canary binding mismatch error");

	auto secretInventory = inventory;
	secretInventory[QStringLiteral("service")] =
		QJsonObject{{QStringLiteral("api_key"), QStringLiteral("sk-abcdefghijklmnopqrstuvwxyz123456")}};
	secretInventory[QStringLiteral("url")] = QStringLiteral("https://user:pass@example.test/x?token=secretvalue");
	check(ledger.capture(QStringLiteral("secret-check"), secretInventory, {}, &result),
	      "capture with secret-like input succeeds after redaction");
	const auto auditFile = QDir(stateDir).filePath(result.value(QStringLiteral("auditPath")).toString());
	QFile audit(auditFile);
	check(audit.open(QIODevice::ReadOnly), "read redacted audit");
	const auto auditText = audit.readAll();
	audit.close();
	check(!auditText.contains("sk-abcdefghijklmnopqrstuvwxyz123456"), "secret key not persisted");
	check(!auditText.contains("secretvalue"), "url secret not persisted");
	check(!auditText.contains("pass@"), "url password not persisted");
	check(auditText.contains("REDACTED"), "redaction marker persisted");

	QJsonObject changed = test_inventory(QStringLiteral("ProfileA"), 1280);
	QJsonObject diffResult;
	check(ledger.diff(QStringLiteral("good"), changed, {}, &diffResult), "diff against good");
	check(diffResult.value(QStringLiteral("classification")).toString() == QStringLiteral("DRIFT"),
	      "drift classification");
	check(diffResult.value(QStringLiteral("ok")).toBool() == false, "drift ok false");
	bool foundWidth = false;
	for (const QJsonValue entry : diffResult.value(QStringLiteral("differences")).toArray()) {
		const auto object = entry.toObject();
		if (object.value(QStringLiteral("path")).toString() == QStringLiteral("obs.video.outputWidth") &&
		    object.value(QStringLiteral("change")).toString() == QStringLiteral("changed"))
			foundWidth = true;
	}
	check(foundWidth, "drift reports width path");
	QJsonObject same = test_inventory(QStringLiteral("ProfileA"), 1920);
	check(ledger.diff(QStringLiteral("good"), same, {}, &diffResult) &&
		      diffResult.value(QStringLiteral("classification")).toString() == QStringLiteral("MATCH"),
	      "matching inventory has no drift");

	const auto verified = ledger.verify();
	check(verified.value(QStringLiteral("ok")).toBool(), "ledger verify passes");

	// Tamper with the most recent immutable snapshot and confirm integrity checking catches it.
	QFile tamper(auditFile);
	if (tamper.open(QIODevice::ReadOnly)) {
		auto document = QJsonDocument::fromJson(tamper.readAll()).object();
		tamper.close();
		auto surface = document.value(QStringLiteral("decisionSurface")).toObject();
		auto obs = surface.value(QStringLiteral("obs")).toObject();
		obs[QStringLiteral("profile")] = QStringLiteral("Tampered");
		surface[QStringLiteral("obs")] = obs;
		document[QStringLiteral("decisionSurface")] = surface;
		if (tamper.open(QIODevice::WriteOnly | QIODevice::Truncate))
			tamper.write(QJsonDocument(document).toJson(QJsonDocument::Indented));
	}
	check(!ledger.verify().value(QStringLiteral("ok")).toBool(), "tampered snapshot fails verify");

	QTemporaryDir previewDirectory;
	const auto previewState = previewDirectory.filePath(QStringLiteral("ledger"));
	soma::SettingsLedger preview(previewState);
	QJsonObject previewResult;
	check(preview.capture(QStringLiteral("preview"), inventory, {}, &previewResult, true),
	      "preview capture succeeds");
	check(previewResult.value(QStringLiteral("preview")).toBool(), "preview flag set");
	check(!QFileInfo::exists(previewState), "preview capture creates no state");

	QTemporaryDir escapeDirectory;
	const auto escapeState = escapeDirectory.filePath(QStringLiteral("ledger"));
	const auto escapeMachineDir = QDir(escapeState).filePath(QStringLiteral("audits/machine-0123456789ab"));
	check(QDir().mkpath(escapeMachineDir), "escape fixture directory");
	QJsonObject outside{{QStringLiteral("kind"), QStringLiteral("soma-settings-audit")},
			    {QStringLiteral("version"), 1},
			    {QStringLiteral("machineKey"), QStringLiteral("machine-0123456789ab")}};
	QFile outsideFile(escapeDirectory.filePath(QStringLiteral("outside.json")));
	if (outsideFile.open(QIODevice::WriteOnly))
		outsideFile.write(QJsonDocument(outside).toJson(QJsonDocument::Compact));
	outsideFile.close();
	QJsonObject pointer{{QStringLiteral("kind"), QStringLiteral("soma-audit-pointer")},
			    {QStringLiteral("version"), 1},
			    {QStringLiteral("machineKey"), QStringLiteral("machine-0123456789ab")},
			    {QStringLiteral("updatedAt"), QStringLiteral("2026-12-24T00:00:00.000Z")},
			    {QStringLiteral("classification"), QStringLiteral("observed")},
			    {QStringLiteral("target"), QStringLiteral("../../outside.json")},
			    {QStringLiteral("settingsHash"), QStringLiteral("x")},
			    {QStringLiteral("capabilitiesHash"), QStringLiteral("x")},
			    {QStringLiteral("hardwareHash"), QStringLiteral("x")}};
	QFile pointerFile(QDir(escapeMachineDir).filePath(QStringLiteral("latest.json")));
	if (pointerFile.open(QIODevice::WriteOnly))
		pointerFile.write(QJsonDocument(pointer).toJson(QJsonDocument::Compact));
	pointerFile.close();
	soma::SettingsLedger escapeLedger(escapeState);
	QJsonObject escaped;
	check(!escapeLedger.show(QStringLiteral("latest"), {}, &escaped), "pointer escape refused");
	check(escapeLedger.error().contains(QStringLiteral("escapes"), Qt::CaseInsensitive), "pointer escape error");
}
} // namespace

int main(int argc, char **argv)
{
	QCoreApplication app(argc, argv);
	test_redaction();
	test_canonical_and_diff();
	test_decision_surface_and_machine_key();
	test_live_inventory();
	test_output_guard();
	test_canary();
	test_ledger();
	if (failures == 0)
		std::puts("soma settings ledger tests passed");
	return failures == 0 ? 0 : 1;
}
