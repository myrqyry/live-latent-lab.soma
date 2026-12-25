#include "soma/synapse.hpp"
#include "profile-gpu-memory.hpp"
#include <QCoreApplication>
#include <QEventLoop>
#include <QTemporaryFile>
#include <QTemporaryDir>
#include <cstdio>
template<class F> bool waitFor(F pred, int ms = 5000)
{
	QElapsedTimer age;
	age.start();
	while (!pred() && age.elapsed() < ms) {
		QEventLoop loop;
		QTimer::singleShot(10, &loop, &QEventLoop::quit);
		loop.exec();
	}
	return pred();
}
#define CHECK(x) do{if(!(x)){fprintf(stderr,"FAIL %s\n",#x);return 1;}}while(false)
// Explicit pre-stream probe; never launched by the plugin or ordinary CTest.
static int profileLocal(const QStringList &args)
{
	if (args.size() != 7) {
		fprintf(stderr, "Usage: soma-dispatch-test --profile-local SERVER GGUF GPU_LAYERS CONTEXT THREADS\n");
		return 2;
	}
	bool layersOk = false, contextOk = false, threadsOk = false;
	const int layers = args[4].toInt(&layersOk), context = args[5].toInt(&contextOk),
		  threads = args[6].toInt(&threadsOk);
	if (!layersOk || !contextOk || !threadsOk || layers < 0 || layers > 999 || context < 512 || context > 32768 ||
	    threads < 1 || threads > 64) {
		fprintf(stderr, "Invalid resource settings.\n");
		return 2;
	}
	const soma::ManagedModel::Config config{args[2], args[3], layers, context, threads, true};
	const auto binding = soma::costBinding(config, soma::readGpuCapacity());
	soma::Synapse runtime({});
	profile::GpuMemorySampler gpu([&] { return runtime.managed().ownedProcessId(); });
	QElapsedTimer startup;
	startup.start();
	if (!runtime.startManaged(config) ||
	    !waitFor([&] { return runtime.managed().ready() || !runtime.managed().running(); }, 65000) ||
	    !runtime.managed().ready()) {
		fprintf(stderr, "Profile startup failed: %s\n", qPrintable(runtime.managed().status()));
		return 3;
	}
	const auto startupMs = startup.elapsed();
	const QStringList prompts{
		"Say hello in one short sentence.",
		"Write three short sentences explaining why audio and video synchronization matters in live broadcasting.",
		"Write a concise three-step checklist for preparing a live broadcast. Use complete sentences."};
	QJsonArray samples;
	for (const auto &prompt : prompts) {
		bool done = false;
		QString response, error;
		if (!runtime.chatManaged(
			    prompt,
			    [&](QString t, QString e) {
				    response = t;
				    error = e;
				    done = true;
			    },
			    64) ||
		    !waitFor([&] { return done || !runtime.managed().running(); }, 95000) || !done ||
		    response.trimmed().isEmpty() || !error.isEmpty()) {
			fprintf(stderr, "Profile request failed: %s\n", qPrintable(error));
			return 4;
		}
		const auto cost = runtime.lastManagedCost();
		if (!cost) {
			fprintf(stderr, "Profile request produced no cost receipt.\n");
			return 5;
		}
		QJsonObject sample{{"elapsed_ms", double(cost->elapsedMs)}};
		if (cost->promptTokens)
			sample["input_tokens"] = *cost->promptTokens;
		if (cost->completionTokens)
			sample["output_tokens"] = *cost->completionTokens;
		if (cost->decodeTokensPerSecond)
			sample["server_decode_tokens_per_second"] = *cost->decodeTokensPerSecond;
		if (cost->draftTokens)
			sample["draft_tokens"] = *cost->draftTokens;
		if (cost->draftAcceptedTokens)
			sample["draft_accepted_tokens"] = *cost->draftAcceptedTokens;
		samples.append(sample);
	}
	gpu.stop();
	const auto gpuReceipt = gpu.receipt();
	runtime.shutdown();
	CHECK(!runtime.lastManagedCost());
	QJsonObject receipt{{"schema", 1},
			    {"model", QFileInfo(args[3]).fileName()},
			    {"runtime", QFileInfo(args[2]).fileName()},
			    {"requested_gpu_layers", layers},
			    {"context", context},
			    {"threads", threads},
			    {"max_output_tokens", 64},
			    {"startup_ms", double(startupMs)},
			    {"samples", samples},
			    {"gpu_compute_memory", gpuReceipt}};
	if (!binding.isEmpty() && binding == soma::costBinding(config, soma::readGpuCapacity()))
		receipt["admission_binding"] = binding;
	puts(QJsonDocument(receipt).toJson(QJsonDocument::Compact).constData());
	return 0;
}

int main(int argc, char **argv)
{
	QCoreApplication app(argc, argv);
	if (app.arguments().value(1) == "--profile-local")
		return profileLocal(app.arguments());
	CHECK(argc == 2);
	// Compare a calibrated model only with the exact configuration/device.
	{
		QTemporaryDir budgetDir;
#ifdef __linux__
		qputenv("LLL_GPU_INIT_LOCK_DIR", budgetDir.path().toUtf8());
#endif
		QTemporaryFile weights;
		CHECK(budgetDir.isValid() && weights.open() && weights.write("GGUF") == 4 && weights.flush());
		const soma::ManagedModel::Config config{
			QString::fromUtf8(argv[1]), weights.fileName(), 99, 1024, 2, true};
		const soma::GpuCapacity capacity{"GPU-fixture", "fixture-driver", 8192, 1000};
		auto binding = soma::costBinding(config, capacity);
		CHECK(!binding.isEmpty());
		QFile receipt(budgetDir.filePath("model-cost-profile.json"));
		CHECK(receipt.open(QIODevice::WriteOnly));
		CHECK(receipt.write(
			      QJsonDocument(QJsonObject{{"admission_binding", binding},
							{"gpu_compute_memory", QJsonObject{{"sampled_peak_mib", 1728},
											   {"observed_queries", 10}}}})
				      .toJson()) > 0);
		receipt.close();
		CHECK(soma::calibratedMemoryGate(receipt.fileName(), config, capacity).denied);
		auto more = capacity;
		more.freeMiB = 2300;
		CHECK(soma::calibratedMemoryGate(receipt.fileName(), config, more).denied);
		more.freeMiB = 2751;
		CHECK(soma::calibratedMemoryGate(receipt.fileName(), config, more).denied);
		more.freeMiB = 2752;
		CHECK(!soma::calibratedMemoryGate(receipt.fileName(), config, more).denied);
		CHECK(soma::calibratedMemoryGate(receipt.fileName(), config, more, 1025).denied);
		more.freeMiB = 1728;
		CHECK(!soma::calibratedMemoryGate(receipt.fileName(), config, more, 0).denied);
		CHECK(soma::calibratedMemoryGate(receipt.fileName(), config, more, -1).denied);
		CHECK(soma::calibratedMemoryGate(receipt.fileName(), config, more, 8193).denied);
		auto other = config;
		other.context = 2048;
		CHECK(!soma::calibratedMemoryGate(receipt.fileName(), other, capacity).matched);
		more.uuid = "GPU-other";
		CHECK(!soma::calibratedMemoryGate(receipt.fileName(), config, more).matched);
		CHECK(!soma::calibratedMemoryGate(receipt.fileName(), config, {}).matched);
		soma::Synapse gated({}, budgetDir.filePath("model-profiles.json"), {}, {},
				    [capacity] { return capacity; });
		CHECK(!gated.startManaged(config) && !gated.managed().running());
		CHECK(gated.modelAdmissionStatus().contains("1728"));
		CHECK(gated.hasCostProfile());
#ifdef __linux__
		{
			lll_gpu_init::Lease otherLoader;
			CHECK(otherLoader.try_acquire() == lll_gpu_init::Admission::acquired);
			CHECK(!gated.startManaged(config));
			CHECK(gated.modelAdmissionStatus().isEmpty());
			CHECK(gated.managed().status().contains("busy", Qt::CaseInsensitive));
		}
		CHECK(!gated.startManaged(config) && gated.modelAdmissionStatus().contains("1728"));
#endif
		CHECK(!gated.importCostProfile(receipt.fileName(), other).isEmpty());
		CHECK(gated.importCostProfile(receipt.fileName(), config).isEmpty());
		QFile second(budgetDir.filePath("second.json"));
		const auto writeReceipt = [&](QFile &file, const QJsonObject &binding, int peak) {
			if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate))
				return false;
			const bool ok = file.write(QJsonDocument(QJsonObject{{"admission_binding", binding},
									     {"gpu_compute_memory",
									      QJsonObject{{"sampled_peak_mib", peak},
											  {"observed_queries", 10}}}})
							   .toJson()) > 0;
			file.close();
			return ok;
		};
		CHECK(writeReceipt(second, soma::costBinding(other, capacity), 2100));
		CHECK(gated.importCostProfile(second.fileName(), other).isEmpty());
		CHECK(gated.costProfileCount() == 2);
		soma::Synapse reopened({}, budgetDir.filePath("model-profiles.json"), {}, {},
				       [capacity] { return capacity; });
		CHECK(reopened.costProfileCount() == 2);
		CHECK(!reopened.startManaged(config) && reopened.modelAdmissionStatus().contains("1728"));
		CHECK(!reopened.startManaged(other) && reopened.modelAdmissionStatus().contains("2100"));
		CHECK(writeReceipt(second, binding, 1600));
		CHECK(reopened.importCostProfile(second.fileName(), config).isEmpty());
		CHECK(!reopened.startManaged(config) && reopened.modelAdmissionStatus().contains("1728"));
		CHECK(writeReceipt(second, binding, 1850));
		CHECK(reopened.importCostProfile(second.fileName(), config).isEmpty());
		CHECK(!reopened.startManaged(config) && reopened.modelAdmissionStatus().contains("1850"));
		CHECK(reopened.costProfileCount() == 2);
		for (int i = 0; i < 30; ++i) {
			auto variant = config;
			variant.context = 3000 + i;
			CHECK(writeReceipt(second, soma::costBinding(variant, capacity), 1728));
			CHECK(reopened.importCostProfile(second.fileName(), variant).isEmpty());
		}
		CHECK(reopened.costProfileCount() == 32);
		auto excess = config;
		excess.context = 4000;
		CHECK(writeReceipt(second, soma::costBinding(excess, capacity), 1728));
		CHECK(!reopened.importCostProfile(second.fileName(), excess).isEmpty());
		CHECK(reopened.costProfileCount() == 32);
		{
			QLockFile held(receipt.fileName() + ".lock");
			CHECK(held.tryLock(0));
			CHECK(!reopened.clearCostProfile());
			CHECK(!reopened.importCostProfile(second.fileName(), excess).isEmpty());
		}
		CHECK(reopened.clearCostProfile() && !reopened.hasCostProfile());
		CHECK(!soma::calibratedMemoryGate(receipt.fileName(), config, capacity).matched);
		// Alternatives must be measured, fit now, and preserve model/runtime.
		auto live = capacity;
		live.freeMiB = 2400;
		soma::Synapse adaptive({}, budgetDir.filePath("model-profiles.json"), {}, {}, [&live] { return live; });
		const auto add = [&](soma::ManagedModel::Config c, int peak) {
			return writeReceipt(second, soma::costBinding(c, live), peak) &&
			       adaptive.importCostProfile(second.fileName(), c).isEmpty();
		};
		CHECK(add(config, 1850));
		auto reduced = config;
		reduced.context = 512;
		CHECK(add(reduced, 1000));
		auto partial = config;
		partial.gpuLayers = 8;
		CHECK(add(partial, 1200));
		auto cpu = config;
		cpu.gpuLayers = 0;
		CHECK(add(cpu, 186));
		auto larger = config;
		larger.context = 2048;
		CHECK(add(larger, 900));
		auto different = config;
		different.threads = 3;
		CHECK(add(different, 500));
		QTemporaryFile alternateWeights;
		CHECK(alternateWeights.open() && alternateWeights.write("GGUF") == 4 && alternateWeights.flush());
		auto unrelated = config;
		unrelated.modelPath = alternateWeights.fileName();
		CHECK(add(unrelated, 500));
		auto alternatives = adaptive.calibratedAlternatives(config);
		CHECK(alternatives.size() == 3);
		CHECK(alternatives[0].config.gpuLayers == 8 && alternatives[0].config.context == 1024);
		CHECK(alternatives[1].config.gpuLayers == 0 && alternatives[1].sampledPeakMiB == 186);
		CHECK(alternatives[2].config.context == 512 && alternatives[2].sampledPeakMiB == 1000);
		CHECK(!adaptive.startManaged(config) && !adaptive.managed().running());
		live.freeMiB = 1200;
		CHECK(adaptive.calibratedAlternatives(config).isEmpty());
		live.freeMiB = 4000;
		CHECK(adaptive.calibratedAlternatives(config).isEmpty());
		live.uuid = "GPU-other";
		CHECK(adaptive.calibratedAlternatives(config).isEmpty());
		CHECK(adaptive.clearCostProfile());
		// Malformed existing library is never silently replaced.
		CHECK(receipt.open(QIODevice::WriteOnly));
		CHECK(receipt.write("corrupt") == 7);
		receipt.close();
		CHECK(!reopened.importCostProfile(second.fileName(), config).isEmpty());
		CHECK(receipt.open(QIODevice::ReadOnly) && receipt.readAll() == "corrupt");
		receipt.close();
	}
	// Only the owned PID, one entry per device; unavailable is not zero.
	CHECK(profile::computeMemoryMiB("42, GPU-a, 120\n7, GPU-a, 900\n42, GPU-b, 80\n", 42) == 200);
	CHECK(!profile::computeMemoryMiB("7, GPU-a, 900\n", 42));
	CHECK(!profile::computeMemoryMiB("42, GPU-a, N/A\n42, GPU-b, 80\n", 42));
	CHECK(!profile::computeMemoryMiB("42, GPU-a, 120\n42, GPU-a, 130\n", 42));
	CHECK(!profile::computeMemoryMiB("42, GPU-a, -1\n", 42));
	CHECK(!profile::computeMemoryMiB("42, GPU-a, 100\n", 0));
	const auto unknown = soma::LlamaClient::measure({}, 42);
	CHECK(unknown.elapsedMs == 42 && !unknown.promptTokens && !unknown.completionTokens &&
	      !unknown.decodeTokensPerSecond);
	const auto invalid = soma::LlamaClient::measure(
		QJsonObject{{"usage", QJsonObject{{"prompt_tokens", -1}, {"completion_tokens", 3.5}}},
			    {"timings", QJsonObject{{"predicted_per_second", -1}}}},
		17);
	CHECK(!invalid.promptTokens && !invalid.completionTokens && !invalid.decodeTokensPerSecond &&
	      !invalid.draftTokens && !invalid.draftAcceptedTokens);
	const auto drafted = soma::LlamaClient::measure(
		QJsonObject{{"timings", QJsonObject{{"draft_n", 180}, {"draft_n_accepted", 41}}}}, 9);
	CHECK(drafted.draftTokens == 180 && drafted.draftAcceptedTokens == 41);
	for (const auto &bad : {QJsonObject{{"timings", QJsonObject{{"draft_n", 10}, {"draft_n_accepted", 11}}}},
				QJsonObject{{"timings", QJsonObject{{"draft_n", 10}, {"draft_n_accepted", -1}}}},
				QJsonObject{{"timings", QJsonObject{{"draft_n", 10.5}, {"draft_n_accepted", 2}}}},
				QJsonObject{{"timings", QJsonObject{{"draft_n", 10}}}},
				QJsonObject{{"timings", QJsonObject{{"draft_n_accepted", 2}}}},
				QJsonObject{{"timings", QJsonObject{{"draft_n", 0}, {"draft_n_accepted", 0}}}}}) {
		const auto rejected = soma::LlamaClient::measure(bad, 4);
		CHECK(!rejected.draftTokens && !rejected.draftAcceptedTokens);
	}
	CHECK(!soma::Synapse::renderBudgetPressed(0, 60, 1));
	CHECK(!soma::Synapse::renderBudgetPressed(16000000, 0, 1));
	CHECK(!soma::Synapse::renderBudgetPressed(16000000, 60, 0));
	CHECK(!soma::Synapse::renderBudgetPressed(14999999, 60, 1));
	CHECK(soma::Synapse::renderBudgetPressed(15000000, 60, 1));
	CHECK(!soma::Synapse::renderBudgetPressed(15000000, 30, 1));
	CHECK(soma::Synapse::renderBudgetPressed(30000000, 30, 1));
	CHECK(!soma::Synapse::renderBudgetPressed(15000000, 60000, 1001));
	QTemporaryDir dir;
	CHECK(dir.isValid());
	qputenv("LLL_GPU_INIT_LOCK_DIR", dir.path().toUtf8());
	QTemporaryFile model;
	CHECK(model.open() && model.write("GGUF") == 4 && model.flush());
	bool renderPressure = false;
	soma::Synapse runtime({}, {}, {}, [&] { return renderPressure; });
	CHECK(runtime.startManaged({QString::fromUtf8(argv[1]), model.fileName(), 0, 1024, 2, true}));
	CHECK(waitFor([&] { return runtime.managed().ready(); }));
	auto messages = [](QString text) {
		return QJsonArray{QJsonObject{{"role", "user"}, {"content", text}}};
	};
	int retired = 0, completed = 0;
	auto suggestion = [&](QString text, QString error) {
		if (text.isEmpty() && !error.isEmpty())
			++retired;
		else
			++completed;
	};
	CHECK(runtime.suggestManagedMessages(messages("Slow suggestion fixture"), suggestion));
	CHECK(runtime.suggestionBusy() && runtime.canInteract() && !runtime.canSuggest());
	CHECK(!runtime.chatManaged("", [](QString, QString) {}));
	CHECK(runtime.suggestionBusy());
	bool interactive = false;
	CHECK(runtime.chatManaged("Foreground", [&](QString t, QString e) {
		interactive = t == "Managed fixture response" && e.isEmpty();
	}));
	CHECK(!runtime.suggestionBusy() && !runtime.canInteract());
	CHECK(!runtime.suggestManagedMessages(messages("Another"), suggestion));
	CHECK(!runtime.chatManaged("Competing foreground", [](QString, QString) {}));
	runtime.cancelSuggestion();
	CHECK(waitFor([&] { return interactive && retired == 1; }));
	CHECK(completed == 0 && runtime.canInteract());
	CHECK(runtime.suggestManagedMessages(messages("Slow suggestion fixture"), suggestion));
	CHECK(runtime.configureManagedPeer());
	auto ticket = runtime.submitPeer("Foreground peer");
	CHECK(!ticket.isEmpty() && !runtime.suggestionBusy());
	CHECK(waitFor([&] { return runtime.peer().read(ticket).state == "succeeded" && retired == 2; }));
	CHECK(runtime.peer().release(ticket));
	CHECK(runtime.suggestManagedMessages(messages("Slow suggestion fixture"), suggestion));
	runtime.cancelSuggestion();
	CHECK(waitFor([&] { return retired == 3; }));
	CHECK(!runtime.chatBusy() && completed == 0);
	CHECK(runtime.suggestManagedMessages(messages("Fast suggestion fixture"), suggestion));
	CHECK(waitFor([&] { return completed == 1; }));
	CHECK(!runtime.chatBusy());
	const auto measured = runtime.lastManagedCost();
	CHECK(measured && measured->promptTokens == 24 && measured->completionTokens == 8 && measured->elapsedMs >= 0 &&
	      measured->decodeTokensPerSecond == 20.0 && measured->draftTokens == 180 &&
	      measured->draftAcceptedTokens == 41);
	CHECK(runtime.managedCostStatus().contains("20.0"));
	CHECK(runtime.managedCostStatus().contains("41/180"));
	CHECK(runtime.managedCostStatus().contains("22.8%"));
	// Render pressure defers only automatic work, even for CPU inference.
	renderPressure = true;
	CHECK(!runtime.canSuggest() && runtime.canInteract());
	CHECK(runtime.dispatchStatus().contains("render", Qt::CaseInsensitive));
	CHECK(!runtime.suggestManagedMessages(messages("Deferred"), suggestion));
	renderPressure = false;
	CHECK(runtime.suggestManagedMessages(messages("Slow suggestion fixture"), suggestion));
	renderPressure = true;
	CHECK(waitFor([&] { return retired == 4 && !runtime.suggestionBusy(); }));
	CHECK(!runtime.chatBusy() && completed == 1);
	bool foregroundUnderPressure = false;
	CHECK(runtime.chatManaged("Foreground under render pressure", [&](QString t, QString e) {
		foregroundUnderPressure = !t.isEmpty() && e.isEmpty();
	}));
	CHECK(waitFor([&] { return foregroundUnderPressure; }));
	const auto withoutUsage = runtime.lastManagedCost();
	CHECK(withoutUsage && !withoutUsage->promptTokens && !withoutUsage->completionTokens &&
	      !withoutUsage->decodeTokensPerSecond && !withoutUsage->draftTokens && !withoutUsage->draftAcceptedTokens);
	renderPressure = false;
	CHECK(runtime.canSuggest());
	runtime.stopManaged();
	CHECK(!runtime.lastManagedCost());
	CHECK(waitFor([&] { return !runtime.managed().running(); }));
#ifdef __linux__
	CHECK(runtime.startManaged({QString::fromUtf8(argv[1]), model.fileName(), 1, 1024, 2, true}));
	CHECK(waitFor([&] { return runtime.managed().ready(); }));
	lll_gpu_init::Lease pressure;
	CHECK(pressure.try_pressure() == lll_gpu_init::Admission::acquired);
	CHECK(!runtime.canSuggest() && runtime.canInteract());
	CHECK(!runtime.suggestManagedMessages(messages("Deferred"), suggestion));
	pressure.release();
	CHECK(runtime.suggestManagedMessages(messages("Slow suggestion fixture"), suggestion));
	CHECK(pressure.try_pressure() == lll_gpu_init::Admission::acquired);
	CHECK(waitFor([&] { return retired == 5 && !runtime.suggestionBusy(); }));
	pressure.release();
	// Another process loading a GPU model holds the existing shared inode.
	QProcess loader;
	loader.start("flock", {"-x", dir.filePath("lll-gpu-init-v1.lock"), "sh", "-c", "echo locked; read line"});
	CHECK(loader.waitForReadyRead(3000) && loader.readAllStandardOutput().contains("locked"));
	CHECK(!runtime.canSuggest() && runtime.canInteract());
	CHECK(runtime.dispatchStatus().contains("initialization", Qt::CaseInsensitive));
	CHECK(!runtime.suggestManagedMessages(messages("Deferred"), suggestion));
	loader.write("done\n");
	loader.closeWriteChannel();
	CHECK(loader.waitForFinished(3000));
	CHECK(runtime.canSuggest());
	CHECK(runtime.suggestManagedMessages(messages("Slow suggestion fixture"), suggestion));
	lll_gpu_init::Lease initializing;
	CHECK(initializing.try_acquire() == lll_gpu_init::Admission::acquired);
	CHECK(waitFor([&] { return retired == 6 && !runtime.suggestionBusy(); }));
	initializing.release();
	CHECK(runtime.canSuggest());
#endif
	// An alive but unhealthy managed server must withdraw its native peer
	// capability. Authenticated recovery must not regrant peer consent.
	runtime.stopManaged();
	CHECK(waitFor([&] { return !runtime.managed().running(); }));
	CHECK(runtime.startManaged({QString::fromUtf8(argv[1]), model.fileName(), 0, 1024, 5, true}));
	CHECK(waitFor([&] { return runtime.managed().ready(); }));
	CHECK(runtime.configureManagedPeer());
	CHECK(waitFor([&] { return !runtime.managed().ready() && runtime.managed().running(); }, 9000));
	CHECK(!runtime.peer().enabled() && !runtime.managedPeer() && !runtime.canSuggest() &&
	      runtime.submitPeer("blocked").isEmpty());
	CHECK(!runtime.chatManaged("blocked", [](QString, QString) {}));
	CHECK(waitFor([&] { return runtime.managed().ready(); }, 5000));
	CHECK(!runtime.peer().enabled() && runtime.canSuggest());
	CHECK(runtime.configureManagedPeer());
	auto recovered = runtime.submitPeer("recovered");
	CHECK(!recovered.isEmpty() && waitFor([&] { return runtime.peer().read(recovered).state == "succeeded"; }));
	CHECK(runtime.peer().release(recovered));
	runtime.stopManaged();
	CHECK(waitFor([&] { return !runtime.managed().running(); }));
	QTemporaryFile projector;
	CHECK(projector.open() && projector.write("GGUF") == 4 && projector.flush());
	soma::ManagedModel::Config speechConfig{QString::fromUtf8(argv[1]), model.fileName(), 0, 1024, 6, true, false,
						projector.fileName()};
	CHECK(runtime.startManaged(speechConfig));
	CHECK(waitFor([&] { return runtime.managed().ready(); }));
	CHECK(runtime.managed().target()->media.speech);
	int busyNotices = 0, idleNotices = 0;
	const auto listener = runtime.listeners().add([&] {
		if (runtime.chatBusy())
			++busyNotices;
		else
			++idleNotices;
	});
	bool speechFailed = false;
	CHECK(runtime.speechManaged("Voice state fixture", [&](QByteArray bytes, QString error) {
		speechFailed = bytes.isEmpty() && !error.isEmpty();
	}));
	CHECK(runtime.chatBusy() && !runtime.canInteract() && busyNotices > 0);
	CHECK(waitFor([&] { return speechFailed; }));
	CHECK(!runtime.chatBusy() && runtime.canInteract() && idleNotices > 0);
	runtime.listeners().remove(listener);
	runtime.shutdown();
	CHECK(!runtime.canInteract() && !runtime.canSuggest() && !runtime.chatBusy());
	puts("Priority dispatch: foreground and peer preempt only suggestions, invalid requests preserve them, cancellation, audio pressure and shutdown PASS");
}
