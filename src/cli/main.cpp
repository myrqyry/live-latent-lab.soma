#include "cli-core.hpp"
#include "soma/model-profiles.hpp"
#include "soma/agent-profiles.hpp"
#include "soma/domain-skills.hpp"
#include "soma/saved-workflows.hpp"
#include "soma/overlay-contract.hpp"
#include "soma/obs-log-diagnostics.hpp"
#include "soma/obs-crash-diagnostics.hpp"
#include "soma/recording-health.hpp"
#include "soma/settings-ledger.hpp"
#include "soma/recording-canary.hpp"
#include "soma/llama-client.hpp"
#include "soma/stream-client.hpp"
#include "soma/mcp-client.hpp"
#include <QEventLoop>
#include <QTimer>
#include <csignal>

namespace {
using namespace soma;
using namespace soma::cli;
volatile std::sig_atomic_t interrupted = 0;
void signalHandler(int)
{
	interrupted = 1;
}
void logHandler(QtMsgType type, const QMessageLogContext &, const QString &s)
{
	if (type == QtDebugMsg || type == QtInfoMsg)
		return;
	std::fprintf(stderr, "%s\n", qPrintable(s));
}
QJsonObject row(const ModelProfiles::Row &r)
{
	const auto &c = r.config;
	return {{"name", r.name},
		{"embedding", c.embedding},
		{"executable", c.executable},
		{"model", c.modelPath},
		{"gpu_layers", c.gpuLayers},
		{"context", c.context},
		{"threads", c.threads},
		{"no_thinking", c.noThinking},
		{"projector", c.projectorPath},
		{"mtp_draft", c.mtpDraftPath},
		{"mtp_draft_max", c.mtpDraftMax},
		{"self_spec", c.selfSpec},
		{"embedding_pooling", c.embeddingPooling},
		{"image_max_tokens", c.imageMaxTokens}};
}
QJsonObject row(const AgentProfile &r)
{
	return {{"id", r.id}, {"name", r.name}, {"persona", r.persona}, {"memory", r.memory}};
}
QJsonObject row(const DomainSkill &r)
{
	return {{"name", r.name}, {"description", r.description}, {"enabled", r.enabled}, {"builtin", r.builtin}};
}
QJsonObject row(const SavedWorkflow &r)
{
	return {{"id", r.id}, {"name", r.name}, {"collection", r.collection}, {"steps", r.steps}};
}
int models(const Args &a, const Command &c)
{
	if (c.sub == "scan") {
		auto p = a.need("--dir");
		if (!QDir::isAbsolutePath(p))
			fail("INVALID_ARGUMENT", "Use an absolute model directory.");
		if (!QFileInfo(p).isDir())
			fail("FILE_NOT_FOUND", "Model directory not found.", 3);
		QJsonArray rows;
		for (const auto &v : discover_model_candidates(p)) {
			QString kind = v.kind == ModelCandidateKind::Weights     ? "weights"
				       : v.kind == ModelCandidateKind::Projector ? "projector"
										 : "draft";
			rows.append(QJsonObject{{"name", v.name},
						{"path", v.path},
						{"family", v.family},
						{"bytes", v.bytes},
						{"kind", kind}});
		}
		return list(a, c, rows);
	}
	ModelProfiles store(storePath(a, "model-profiles.json"), a.dry());
	load(store);
	auto find = [&](const QString &name) -> QJsonValue {
		for (const auto &r : store.rows())
			if (r.name == name)
				return row(r);
		return QJsonValue::Null;
	};
	if (c.sub == "list") {
		QJsonArray rows;
		for (const auto &r : store.rows())
			rows.append(row(r));
		return list(a, c, rows);
	}
	if (c.sub == "remove") {
		auto name = a.pos[2];
		auto before = find(name);
		if (before.isNull())
			missing();
		if (!store.remove(name))
			storeError(store.error());
		return mutation(a, "remove", {{"removed", name}}, before);
	}
	auto o = object(a, {"name", "executable", "model", "gpu_layers", "context", "threads", "no_thinking",
			    "embedding", "projector", "mtp_draft", "image_max_tokens", "mtp_draft_max", "self_spec",
			    "embedding_pooling"});
	auto name = string(o, "name");
	ManagedModel::Config cfg{string(o, "executable"),
				 string(o, "model"),
				 number(o, "gpu_layers", 0),
				 number(o, "context", 2048),
				 number(o, "threads", 4),
				 boolean(o, "no_thinking"),
				 boolean(o, "embedding"),
				 string(o, "projector"),
				 string(o, "mtp_draft"),
				 number(o, "image_max_tokens", 0),
				 number(o, "mtp_draft_max", 3),
				 boolean(o, "self_spec"),
				 string(o, "embedding_pooling", "mean")};
	auto before = find(name);
	if (!store.save(name, cfg))
		storeError(store.error());
	return mutation(a, "save", {{"saved", name}}, before, find(name));
}
int agents(const Args &a, const Command &c)
{
	AgentProfiles store(storePath(a, "agent-profiles.json"), a.dry());
	load(store);
	if (c.sub == "list") {
		QJsonArray rows;
		for (const auto &r : store.rows()) {
			auto o = row(r);
			o.remove("memory");
			rows.append(o);
		}
		return list(a, c, rows);
	}
	if (c.sub == "get" || c.sub == "remove") {
		auto id = a.pos[2];
		auto r = store.find(id);
		if (!r)
			missing();
		if (c.sub == "get")
			return success(a, project(row(*r), a.fields));
		if (!store.remove(id))
			storeError(store.error());
		return mutation(a, "remove", {{"removed", id}}, row(*r));
	}
	auto o = object(a, {"id", "name", "persona", "memory"});
	auto id = string(o, "id"), name = string(o, "name"), persona = string(o, "persona"),
	     memory = string(o, "memory");
	auto old = store.find(id);
	if (!id.isEmpty() && !old)
		missing();
	for (const auto &r : store.rows())
		if (r.id != id && r.name == name)
			fail("DUPLICATE_RESOURCE", "Agent name already exists.", 4);
	if (id.isEmpty()) {
		id = store.create(name, persona, memory);
		if (id.isEmpty())
			storeError(store.error());
	} else if (!store.update(id, name, persona, memory))
		storeError(store.error());
	return mutation(a, old ? "update" : "create", {{"id", id}, {"name", name}},
			old ? QJsonValue(row(*old)) : QJsonValue::Null, row(*store.find(id)));
}
int skills(const Args &a, const Command &c)
{
	DomainSkills store(storePath(a, "agent-skills.json"), a.dry());
	load(store);
	auto find = [&](const QString &name) -> std::optional<DomainSkill> {
		for (const auto &r : store.rows())
			if (r.name == name)
				return r;
		return {};
	};
	if (c.sub == "list") {
		QJsonArray rows;
		for (const auto &r : store.rows())
			rows.append(row(r));
		return list(a, c, rows);
	}
	if (c.sub == "import") {
		auto text = QString::fromUtf8(input(a, 128000));
		auto parsed = DomainSkills::parse(text);
		if (!parsed)
			fail("VALIDATION_FAILED", "Invalid skill frontmatter or body.");
		if (find(parsed->name))
			fail("DUPLICATE_RESOURCE", "Skill already exists.", 4);
		if (!store.importMarkdown(text))
			storeError(store.error());
		return mutation(a, "import", {{"imported", parsed->name}, {"enabled", false}}, QJsonValue::Null,
				row(*find(parsed->name)));
	}
	auto name = a.pos[2];
	auto before = find(name);
	if (!before)
		missing();
	if (c.sub == "remove") {
		if (!store.remove(name))
			storeError(store.error());
		return mutation(a, "remove", {{"removed", name}}, row(*before));
	}
	const bool enabled = c.sub == "enable";
	if (!store.setEnabled(name, enabled))
		storeError(store.error());
	return mutation(a, c.sub, {{"name", name}, {"enabled", enabled}}, row(*before), row(*find(name)));
}
int workflows(const Args &a, const Command &c)
{
	SavedWorkflows store(storePath(a, "workflows.json"), a.dry());
	load(store);
	if (c.sub == "list") {
		QJsonArray rows;
		for (const auto &r : store.rows()) {
			auto o = row(r);
			o.remove("steps");
			o["step_count"] = r.steps.size();
			rows.append(o);
		}
		return list(a, c, rows);
	}
	auto id = a.pos[2];
	auto r = store.find(id);
	if (!r)
		missing();
	if (c.sub == "get")
		return success(a, project(row(*r), a.fields));
	if (!store.remove(id))
		storeError(store.error());
	return mutation(a, "remove", {{"removed", id}}, row(*r));
}
int diagnose(const Args &a, const Command &c)
{
	QJsonObject report;
	if (c.sub == "log") {
		const int selectors = int(a.has("--file")) + int(a.has("--latest")) + int(a.has("--previous"));
		if (selectors != 1)
			fail("INVALID_ARGUMENT", "Specify exactly one of --file, --latest, --previous.");
		if (a.has("--file"))
			report = analyze_obs_log_file(a.need("--file"));
		else
			report = analyze_obs_saved_log(
				obs_log_directory(QDir(config(a)).filePath("model-profiles.json")),
				a.has("--previous"));
	} else if (c.sub == "crash")
		report = analyze_obs_crash_file(a.need("--file"));
	else {
		auto p = QFileInfo(a.need("--file"));
		if (!p.isFile() || p.isSymLink())
			fail("FILE_NOT_FOUND", "Recording file not found or not regular.", 3);
		report = recording_health(p.absolutePath(), p.absoluteFilePath(), false);
		return success(a, project(report, a.fields));
	}
	auto status = report.value("status").toString();
	if (status != "analyzed") {
		if (status == "unreadable" || status == "unavailable")
			fail("FILE_NOT_FOUND", "Diagnostic file unavailable.", 3);
		fail("VALIDATION_FAILED", "Diagnostic analysis: " + status);
	}
	return success(a, project(report, a.fields));
}
QJsonObject ledgerInput(const Args &a)
{
	QJsonParseError error;
	const auto document = QJsonDocument::fromJson(input(a, 524288), &error);
	if (error.error != QJsonParseError::NoError || !document.isObject())
		fail("VALIDATION_FAILED", "Expected JSON object.");
	return document.object();
}
[[noreturn]] void ledgerError(const QString &message)
{
	if (message.contains("busy", Qt::CaseInsensitive))
		fail("LOCK_BUSY", message, 4, true);
	if (message.startsWith("No ") || message.contains("not found", Qt::CaseInsensitive))
		fail("RESOURCE_NOT_FOUND", message, 3);
	if (message.startsWith("Cannot ", Qt::CaseInsensitive))
		fail("IO_ERROR", message, 1);
	fail("VALIDATION_FAILED", message, 2);
}
int ledger(const Args &a, const Command &c)
{
	const auto root = QDir(config(a)).filePath("ledger");
	SettingsLedger store(root);
	if (c.sub == "status")
		return success(a, store.status());
	if (c.sub == "verify")
		return success(a, store.verify());
	if (c.sub == "show") {
		QJsonObject result;
		if (!store.show(a.val("--which", "latest"), a.val("--machine"), &result))
			ledgerError(store.error());
		return success(a, result);
	}
	if (c.sub == "capture") {
		const auto inventory = ledgerInput(a);
		const auto reason = a.val("--reason", "manual");
		const auto canary = a.val("--canary");
		QJsonObject result;
		if (a.dry()) {
			if (!store.capture(reason, inventory, canary, &result, true))
				ledgerError(store.error());
			return mutation(a, "capture", result, QJsonValue::Null, result);
		}
		if (!store.capture(reason, inventory, canary, &result))
			ledgerError(store.error());
		return success(a, result);
	}
	if (c.sub == "diff") {
		const auto inventory = ledgerInput(a);
		QJsonObject result;
		if (!store.diff(a.val("--which", "latest"), inventory, a.val("--machine"), &result))
			ledgerError(store.error());
		return success(a, result);
	}
	if (c.sub == "canary") {
		const auto o = ledgerInput(a);
		if (!o.value("probe").isObject() || !o.value("expected").isObject() || !o.value("inventory").isObject())
			fail("VALIDATION_FAILED",
			     "Canary input requires probe, expected and inventory objects to bind machine and settings.");
		const auto redactedInventory = redact_json(o.value("inventory"));
		if (!redactedInventory.isObject() || contains_secret(redactedInventory))
			fail("VALIDATION_FAILED", "Canary inventory contains an unresolvable secret-like value.");
		const auto inventoryObject = redactedInventory.toObject();
		const auto machineKey = build_machine_key(machine_identity(inventoryObject));
		const auto settingsHash = hash_settings_json(build_decision_surface(inventoryObject));
		const auto logSegment = o.value("log_segment").toString();
		int renderSkipped = 0, outputSkipped = 0;
		const auto deltas = o.value("frame_deltas").toObject();
		const auto boundedDelta = [&](const QString &name, int fallback) {
			if (!deltas.contains(name))
				return fallback;
			const auto value = deltas.value(name);
			if (!value.isDouble() || value.toDouble() != std::floor(value.toDouble()) ||
			    value.toDouble() < -1000000 || value.toDouble() > 1000000)
				fail("VALIDATION_FAILED", name + " must be a bounded integer.");
			return int(value.toDouble());
		};
		renderSkipped = boundedDelta("renderSkipped", 0);
		outputSkipped = boundedDelta("outputSkipped", 0);
		if (o.contains("require_microphone") && !o.value("require_microphone").isBool())
			fail("VALIDATION_FAILED", "require_microphone must be boolean.");
		if (o.contains("microphone_healthy") && !o.value("microphone_healthy").isBool())
			fail("VALIDATION_FAILED", "microphone_healthy must be boolean.");
		const bool requireMicrophone = o.value("require_microphone").toBool(false);
		const bool microphoneHealthy = o.value("microphone_healthy").toBool(true);
		int duration = 0;
		if (o.contains("duration_seconds")) {
			const auto value = o.value("duration_seconds");
			if (!value.isDouble() || value.toDouble() != std::floor(value.toDouble()) ||
			    value.toDouble() < 3 || value.toDouble() > 30)
				fail("VALIDATION_FAILED", "duration_seconds must be between 3 and 30.");
			duration = int(value.toDouble());
		}
		const auto receipt = evaluate_recording_canary(
			o.value("probe").toObject(), o.value("expected").toObject(), logSegment, renderSkipped,
			outputSkipped, requireMicrophone, microphoneHealthy, duration,
			o.value("completed_at").toString(), machineKey, settingsHash);
		if (a.dry())
			return mutation(a, "canary", receipt, QJsonValue::Null, receipt);
		QString receiptPath;
		if (!store.write_receipt("record:canary", receipt, &receiptPath))
			ledgerError(store.error());
		auto result = receipt;
		result["receiptPath"] = receiptPath;
		return success(a, result);
	}
	fail("INVALID_ARGUMENT", "Unsupported ledger command.");
}
int overlay(const Args &a, const Command &c)
{
	auto view = a.val("--view");
	if (c.sub == "patch") {
		const auto url = a.need("--url");
		auto parts = overlay_url_parts(url);
		if (!parts)
			fail("VALIDATION_FAILED", "Unsupported overlay URL.");
		view = parts->view;
	}
	if (view != "chat" && view != "wall")
		fail("INVALID_ARGUMENT", "Specify --view chat or wall.");
	if (c.sub == "options")
		return list(a, c, overlay_options(view));
	QString err;
	const auto draft = overlay_draft(view, QString::fromUtf8(input(a, 8192)), &err);
	if (!draft)
		fail("VALIDATION_FAILED", err);
	if (c.sub == "draft")
		return success(a, QJsonObject{{"view", view}, {"settings", draft->settings}});
	auto url = c.sub == "patch" ? patch_overlay_url(a.need("--url"), *draft)
				    : overlay_url(*draft, a.has("--hosted"), a.val("--platform", "twitch"),
						  a.need("--channel"), false);
	if (url.isEmpty())
		fail("VALIDATION_FAILED", "Invalid overlay URL, platform, channel or settings.");
	return success(a, QJsonObject{{"url", url}});
}
[[noreturn]] void serviceError(QString e)
{
	if (e.contains("timed out", Qt::CaseInsensitive))
		fail("TIMEOUT", "Local service timed out.", 5, true);
	if (e.contains("refused", Qt::CaseInsensitive))
		fail("CONNECTION_REFUSED", "Local connection refused.", 5, true);
	if (e.contains("authentication", Qt::CaseInsensitive) || e.contains("HTTP 401") || e.contains("HTTP 403"))
		fail("AUTH_FAILED", "Local authentication failed.", 5);
	fail("UPSTREAM_ERROR", "Local service request failed.", 5, true);
}
template<class Cancel> void await(QEventLoop &loop, bool &done, int ms, Cancel cancel)
{
	// Only a network wait owns the signal handler. Explicit stdin reads
	// and short synchronous store operations retain ordinary OS signals.
	struct Signals {
		decltype(std::signal(SIGINT, signalHandler)) oldInt = std::signal(SIGINT, signalHandler);
		decltype(std::signal(SIGTERM, signalHandler)) oldTerm = std::signal(SIGTERM, signalHandler);
		~Signals()
		{
			std::signal(SIGINT, oldInt);
			std::signal(SIGTERM, oldTerm);
		}
	} signalScope;
	QTimer poll;
	QObject::connect(&poll, &QTimer::timeout, &loop, [&] {
		if (interrupted)
			loop.quit();
	});
	poll.start(25);
	QTimer deadline;
	deadline.setSingleShot(true);
	QObject::connect(&deadline, &QTimer::timeout, &loop, &QEventLoop::quit);
	deadline.start(ms);
	if (!done && !interrupted)
		loop.exec();
	if (interrupted) {
		cancel();
		fail("INTERRUPTED", "Interrupted.", 130);
	}
	if (!done) {
		cancel();
		fail("TIMEOUT", "Local request deadline exceeded.", 5, true);
	}
}
int server(const Args &a, const Command &c)
{
	if (c.sub == "mcp-list") {
		McpClient client;
		auto url = a.need("--url");
		if (!client.connectTo(url))
			fail("INVALID_ARGUMENT", "Use an explicit loopback HTTP MCP endpoint.");
		QEventLoop loop;
		bool done = false;
		QTimer poll;
		QObject::connect(&poll, &QTimer::timeout, &loop, [&] {
			if (!client.busy()) {
				done = true;
				loop.quit();
			}
		});
		poll.start(25);
		await(loop, done, 90000, [&] { client.disconnect(); });
		if (!client.ready())
			serviceError(client.status());
		auto tools = client.tools();
		client.disconnect();
		return list(a, c, tools);
	}
	const auto port = quint16(integer(a.need("--port"), 1, 65535, "--port"));
	QString key;
	if (a.has("--key-env")) {
		auto k = a.need("--key-env");
		if (!QRegularExpression("\\A[A-Za-z_][A-Za-z0-9_]*\\z").match(k).hasMatch())
			fail("INVALID_ARGUMENT", "Invalid environment variable name.");
		if (!qEnvironmentVariableIsSet(k.toLatin1().constData()))
			fail("AUTH_FAILED", "Selected key environment variable is not set.", 5);
		key = qEnvironmentVariable(k.toLatin1().constData());
	}
	QEventLoop loop;
	bool done = false;
	QString error, text;
	if (c.sub == "models") {
		LocalJsonClient client;
		QJsonObject response;
		if (!client.getModels(port, key, [&](QJsonObject r, QString e) {
			    response = r;
			    error = e;
			    done = true;
			    loop.quit();
		    }))
			fail("INVALID_ARGUMENT", "Local models request rejected.");
		await(loop, done, 10000, [&] { client.cancel(); });
		if (!error.isEmpty())
			serviceError(error);
		QJsonArray rows;
		for (const auto &id : model_ids(response))
			rows.append(QJsonObject{{"id", id}});
		return list(a, c, rows);
	}
	const auto model = a.need("--model");
	const auto maxTokens = integer(a.val("--max-tokens", "256"), 1, 2048, "--max-tokens");
	auto prompt = string(object(a, {"prompt"}), "prompt");
	auto complete = [&](QString r, QString e) {
		text = r;
		error = e;
		done = true;
		loop.quit();
	};
	std::optional<RequestCost> metrics;
	CostReceipt receipt;
	if (a.has("--metrics"))
		receipt = [&](RequestCost cost) {
			metrics = cost;
		};
	auto printHumanMetrics = [&] {
		if (metrics && a.mode == Mode::Human) {
			const auto out = QJsonDocument(request_cost_json(*metrics)).toJson(QJsonDocument::Compact);
			std::fprintf(stderr, "%s\n", out.constData());
		}
	};
	if (a.has("--stream")) {
		if (a.mode == Mode::Pretty)
			fail("INVALID_ARGUMENT", "Streaming requires compact JSON or human output.");
		StreamClient client;
		QString published;
		if (!client.chat(
			    port, model, prompt,
			    [&](QString cumulative) {
				    if (!cumulative.startsWith(published))
					    return;
				    auto delta = cumulative.mid(published.size());
				    published = cumulative;
				    if (delta.isEmpty())
					    return;
				    if (a.mode == Mode::Json)
					    write({{"event", "delta"}, {"text", delta}}, Mode::Json);
				    else {
					    auto b = delta.toUtf8();
					    std::fwrite(b.constData(), 1, size_t(b.size()), stdout);
					    std::fflush(stdout);
				    }
			    },
			    complete, key, maxTokens, receipt))
			fail("INVALID_ARGUMENT", "Invalid chat request.");
		await(loop, done, 95000, [&] { client.cancel(); });
		if (!error.isEmpty())
			serviceError(error);
		if (a.mode == Mode::Human) {
			std::puts("");
			printHumanMetrics();
			return 0;
		}
	} else {
		LlamaClient client;
		const QJsonArray messages{QJsonObject{{"role", "user"}, {"content", prompt}}};
		if (!client.chatMessages(port, model, messages, complete, key, maxTokens, false, receipt))
			fail("INVALID_ARGUMENT", "Invalid chat request.");
		await(loop, done, 95000, [&] { client.cancel(); });
		if (!error.isEmpty())
			serviceError(error);
	}
	QJsonObject data{{"text", text}};
	if (metrics && a.mode != Mode::Human)
		data["metrics"] = request_cost_json(*metrics);
	printHumanMetrics();
	return success(a, data);
}
const char *quick = "soma-cli — Local-first Soma orchestration (v0.1.0)\n\n"
		    "models     list|scan|save|remove\n"
		    "agents     list|get|save|remove\n"
		    "skills     list|enable|disable|import|remove\n"
		    "workflows  list|get|remove\n"
		    "diagnose   log|crash|recording\n"
		    "ledger     status|show|verify|capture|diff|canary\n"
		    "overlay    options|draft|url|patch\n"
		    "server     models|chat|mcp-list\n"
		    "schema     [group] [subcommand]\n\n"
		    "Flags: --json --pretty --fields --limit --cursor --dry-run --yes --input --config-dir\n"
		    "Run soma-cli <group> --help or soma-cli schema <group>.\n";
} // namespace
int main(int argc, char **argv)
{
	qInstallMessageHandler(logHandler);
	QCoreApplication app(argc, argv);
	app.setApplicationName("soma-cli");
	app.setApplicationVersion("0.1.0");
	auto mode = prescan(app.arguments());
	try {
		const auto a = parse(app.arguments(), mode);
		if (a.has("--version")) {
			if (!a.pos.isEmpty())
				fail("INVALID_ARGUMENT", "--version takes no command.");
			validateFlags(a, {});
			return success(a, QJsonObject{{"name", "soma-cli"}, {"version", "0.1.0"}});
		}
		if (a.pos.isEmpty()) {
			validateFlags(a, {});
			if (mode == Mode::Human) {
				std::fputs(quick, stdout);
				return 0;
			}
			if (a.has("--help"))
				return success(a, schema());
			fail("MISSING_COMMAND", "No command specified.");
		}
		if (a.pos[0] == "schema" || a.has("--help")) {
			validateFlags(a, {});
			const bool isSchema = a.pos[0] == "schema";
			auto parts = isSchema ? a.pos.mid(1) : a.pos;
			if (parts.size() > 2)
				fail("INVALID_ARGUMENT", "Too many schema operands.");
			return success(a, schema(parts.value(0), parts.value(1)));
		}
		auto c = lookup(a.pos.value(0), a.pos.value(1));
		if (!c || a.pos.size() != 2 + c->operands)
			fail("INVALID_ARGUMENT", "Unknown command or incorrect operand count.");
		validateFlags(a, allowed(*c));
		if (c->removal && !a.dry() && !a.has("--yes"))
			fail("CONFIRMATION_REQUIRED", "Removal requires --yes.");
		if (c->group == "models")
			return models(a, *c);
		if (c->group == "agents")
			return agents(a, *c);
		if (c->group == "skills")
			return skills(a, *c);
		if (c->group == "workflows")
			return workflows(a, *c);
		if (c->group == "diagnose")
			return diagnose(a, *c);
		if (c->group == "ledger")
			return ledger(a, *c);
		if (c->group == "overlay")
			return overlay(a, *c);
		if (c->group == "server")
			return server(a, *c);
		fail("INVALID_ARGUMENT", "Unsupported command.");
	} catch (const Error &e) {
		return failure(mode, e);
	} catch (...) {
		return failure(mode, {"INTERNAL_ERROR", "Unexpected CLI failure.", 1, false});
	}
}
