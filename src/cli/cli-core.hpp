#pragma once
#include <QCoreApplication>
#include <QJsonDocument>
#include <QJsonArray>
#include <QJsonObject>
#include <QFile>
#include <QFileInfo>
#include <QDir>
#include <QStandardPaths>
#include <QRegularExpression>
#include <QMap>
#include <QSet>
#include <cstdio>
#include <algorithm>
#include <cmath>
#ifdef Q_OS_WIN
#include <io.h>
#else
#include <unistd.h>
#endif

namespace soma::cli {
enum class Mode { Human, Json, Pretty };
struct Error {
	QString code, message;
	int exit;
	bool retryable = false;
};
[[noreturn]] inline void fail(QString code, QString msg, int n = 2, bool retry = false)
{
	throw Error{std::move(code), std::move(msg), n, retry};
}
inline bool tty()
{
#ifdef Q_OS_WIN
	return _isatty(_fileno(stdout)) != 0;
#else
	return isatty(STDOUT_FILENO) != 0;
#endif
}
inline const QSet<QString> valueFlags{"--format",     "--fields", "--limit",  "--cursor", "--input",
				      "--config-dir", "--dir",    "--file",   "--view",   "--platform",
				      "--channel",    "--url",    "--port",   "--model",  "--key-env",
				      "--max-tokens", "--which",  "--reason", "--canary", "--machine"};
inline const QSet<QString> boolFlags{"--json",   "--pretty",   "--no-color", "--dry-run", "--yes",
				     "--force",  "--help",     "-h",         "--version", "-V",
				     "--latest", "--previous", "--hosted",   "--stream",  "--metrics"};
struct Command {
	QString group, sub;
	int operands;
	QStringList flags, fields;
	bool mutation = false, removal = false, list = false;
};
inline const QList<Command> commands{
	{"models",
	 "list",
	 0,
	 {},
	 {"name", "embedding", "executable", "model", "gpu_layers", "context", "threads", "no_thinking", "projector",
	  "mtp_draft", "image_max_tokens", "mtp_draft_max", "self_spec", "embedding_pooling"},
	 false,
	 false,
	 true},
	{"models", "scan", 0, {"--dir"}, {"name", "path", "family", "bytes", "kind"}, false, false, true},
	{"models", "save", 0, {"--input"}, {}, true},
	{"models", "remove", 1, {}, {}, true, true},
	{"agents", "list", 0, {}, {"id", "name", "persona"}, false, false, true},
	{"agents", "get", 1, {}, {"id", "name", "persona", "memory"}},
	{"agents", "save", 0, {"--input"}, {}, true},
	{"agents", "remove", 1, {}, {}, true, true},
	{"skills", "list", 0, {}, {"name", "description", "enabled", "builtin"}, false, false, true},
	{"skills", "enable", 1, {}, {}, true},
	{"skills", "disable", 1, {}, {}, true},
	{"skills", "import", 0, {"--input"}, {}, true},
	{"skills", "remove", 1, {}, {}, true, true},
	{"workflows", "list", 0, {}, {"id", "name", "collection", "step_count"}, false, false, true},
	{"workflows", "get", 1, {}, {"id", "name", "collection", "steps"}},
	{"workflows", "remove", 1, {}, {}, true, true},
	{"diagnose", "log", 0, {"--file", "--latest", "--previous"}, {"*"}},
	{"diagnose", "crash", 0, {"--file"}, {"*"}},
	{"diagnose", "recording", 0, {"--file"}, {"*"}},
	{"overlay", "options", 0, {"--view"}, {"*"}, false, false, true},
	{"overlay", "draft", 0, {"--view", "--input"}, {}},
	{"overlay", "url", 0, {"--view", "--platform", "--channel", "--hosted", "--input"}, {}},
	{"overlay", "patch", 0, {"--url", "--input"}, {}},
	{"server", "models", 0, {"--port", "--key-env"}, {"id"}, false, false, true},
	{"server",
	 "chat",
	 0,
	 {"--port", "--model", "--key-env", "--stream", "--metrics", "--max-tokens", "--input"},
	 {}},
	{"server", "mcp-list", 0, {"--url"}, {"*"}, false, false, true},
	{"ledger", "status", 0, {}, {}, false, false, false},
	{"ledger", "show", 0, {"--which", "--machine"}, {}, false, false, false},
	{"ledger", "verify", 0, {}, {}, false, false, false},
	{"ledger", "capture", 0, {"--input", "--reason", "--canary"}, {}, true, false, false},
	{"ledger", "diff", 0, {"--input", "--which", "--machine"}, {}, false, false, false},
	{"ledger", "canary", 0, {"--input"}, {}, true, false, false}};
inline QJsonArray jsonStrings(const QStringList &l)
{
	return QJsonArray::fromStringList(l);
}
inline Mode prescan(const QStringList &argv)
{
	bool human = false, json = false, pretty = false;
	for (int i = 1; i < argv.size(); ++i) {
		const auto a = argv[i];
		if (a == "--")
			break;
		if (a == "--json")
			json = true;
		else if (a == "--pretty")
			pretty = true;
		else if (valueFlags.contains(a) && i + 1 < argv.size() &&
			 (argv[i + 1] == "-" || !argv[i + 1].startsWith('-'))) {
			const auto v = argv[++i];
			if (a == "--format") {
				human |= v == "human";
				json |= v == "json";
			}
		}
	}
	if (human)
		return Mode::Human;
	if (pretty)
		return Mode::Pretty;
	if (json || qEnvironmentVariable("SOMA_ROBOT") == "1" || qEnvironmentVariable("SOMA_OUTPUT") == "json" ||
	    !tty())
		return Mode::Json;
	return Mode::Human;
}
struct Args {
	Mode mode;
	QStringList pos, fields;
	QMap<QString, QString> vals;
	QSet<QString> flags;
	int limit = 50, offset = 0;
	bool has(const QString &k) const { return flags.contains(k) || vals.contains(k); }
	QString val(const QString &k, QString fallback = {}) const { return vals.value(k, fallback); }
	QString need(const QString &k) const
	{
		if (!vals.contains(k) || val(k).isEmpty())
			fail("INVALID_ARGUMENT", "Missing required " + k + ".");
		return val(k);
	}
	bool dry() const { return has("--dry-run"); }
};
inline int integer(const QString &s, int lo, int hi, const QString &label)
{
	bool ok = false;
	const auto n = s.toInt(&ok);
	if (!ok || !QRegularExpression("\\A[0-9]+\\z").match(s).hasMatch() || n < lo || n > hi)
		fail("INVALID_ARGUMENT", label + " out of range.");
	return n;
}
inline QString cursor(int n)
{
	return QString::fromLatin1(QByteArray::number(n).toBase64());
}
inline Args parse(const QStringList &argv, Mode mode)
{
	Args a{mode};
	bool stop = false;
	for (int i = 1; i < argv.size(); ++i) {
		auto v = argv[i];
		if (!stop && v == "--") {
			stop = true;
			continue;
		}
		if (stop || !v.startsWith('-') || v == "-") {
			a.pos << v;
			continue;
		}
		if (v == "-h")
			v = "--help";
		if (v == "-V")
			v = "--version";
		if (v == "--force")
			v = "--yes";
		if (a.has(v))
			fail("INVALID_ARGUMENT", "Repeated flag: " + v);
		if (boolFlags.contains(v)) {
			a.flags.insert(v);
			continue;
		}
		if (!valueFlags.contains(v))
			fail("UNKNOWN_FLAG", "Unknown flag: " + v);
		if (i + 1 == argv.size() || (argv[i + 1].startsWith('-') && argv[i + 1] != "-"))
			fail("INVALID_ARGUMENT", "Missing value for " + v);
		a.vals[v] = argv[++i];
	}
	if (a.has("--format") && a.val("--format") != "json" && a.val("--format") != "human")
		fail("INVALID_ARGUMENT", "Invalid --format.");
	if (a.has("--json") && a.val("--format") == "human")
		fail("INVALID_ARGUMENT", "Conflicting output modes.");
	if (a.has("--limit"))
		a.limit = integer(a.val("--limit"), 1, 256, "--limit");
	if (a.has("--cursor")) {
		auto s = a.val("--cursor");
		if (s.size() > 16)
			fail("INVALID_ARGUMENT", "Invalid cursor.");
		auto bytes = QByteArray::fromBase64(s.toLatin1());
		a.offset = integer(QString::fromLatin1(bytes), 0, 2147483647, "--cursor");
		if (cursor(a.offset) != s)
			fail("INVALID_ARGUMENT", "Invalid cursor.");
	}
	if (a.has("--fields")) {
		a.fields = a.val("--fields").split(',');
		QSet<QString> seen;
		for (auto &f : a.fields) {
			f = f.trimmed();
			if (f.isEmpty() || seen.contains(f) || f.size() > 256 || f.split('.').contains(QString{}))
				fail("INVALID_ARGUMENT", "Invalid field projection.");
			seen.insert(f);
		}
		if (a.fields.size() > 64)
			fail("INVALID_ARGUMENT", "Too many fields.");
	}
	return a;
}
inline const Command *lookup(const QString &g, const QString &s)
{
	for (const auto &c : commands)
		if (c.group == g && c.sub == s)
			return &c;
	return nullptr;
}
inline QStringList allowed(const Command &c)
{
	QStringList result = c.flags;
	if (c.group == "models" || c.group == "agents" || c.group == "skills" || c.group == "workflows" ||
	    c.group == "diagnose" || c.group == "ledger")
		result << "--config-dir";
	if (c.mutation)
		result << "--dry-run";
	if (c.removal)
		result << "--yes" << "--force";
	if (c.list)
		result << "--limit" << "--cursor";
	if (!c.fields.isEmpty())
		result << "--fields";
	return result;
}
inline const QStringList universal{"--json", "--pretty", "--format", "--no-color", "--help", "--version"};
inline void validateFlags(const Args &a, const QStringList &specific)
{
	for (auto f : a.flags)
		if (!universal.contains(f) && !specific.contains(f))
			fail("INVALID_ARGUMENT", "Flag not supported by command: " + f);
	for (auto f : a.vals.keys())
		if (!universal.contains(f) && !specific.contains(f))
			fail("INVALID_ARGUMENT", "Option not supported by command: " + f);
}
// Schema describes only supported commands; domain validation remains authoritative.
inline QJsonObject inputSpec(const Command &c)
{
	if (!c.flags.contains("--input"))
		return {};
	if (c.group == "skills")
		return {{"format", "markdown"}, {"max_bytes", 128000}};
	if (c.group == "overlay")
		return {{"format", "json_object"},
			{"max_bytes", 8192},
			{"settings_from", "overlay options --view chat|wall"}};
	if (c.group == "ledger")
		return {{"format", "json_object"},
			{"max_bytes", 524288},
			{"secret_handling", "redacted before persistence; secret markers refused"}};
	QJsonObject fields;
	QStringList required;
	if (c.group == "models") {
		required = {"name", "executable", "model"};
		for (auto k : QStringList{"name", "executable", "model", "projector", "mtp_draft"})
			fields[k] = "string";
		for (auto k : QStringList{"gpu_layers", "context", "threads", "image_max_tokens", "mtp_draft_max"})
			fields[k] = "integer";
		for (auto k : QStringList{"no_thinking", "embedding", "self_spec"})
			fields[k] = "boolean";
	} else if (c.group == "agents") {
		required = {"name", "persona"};
		for (auto k : QStringList{"id", "name", "persona", "memory"})
			fields[k] = "string";
	} else if (c.group == "server") {
		required = {"prompt"};
		fields["prompt"] = "string";
	}
	return {{"format", "json_object"},
		{"max_bytes", 262144},
		{"fields", fields},
		{"required", jsonStrings(required)}};
}
inline QJsonObject schema(const QString &group = {}, const QString &sub = {})
{
	QJsonObject groups;
	for (const auto &c : commands) {
		if (!group.isEmpty() && group != c.group)
			continue;
		if (!sub.isEmpty() && sub != c.sub)
			continue;
		auto g = groups.value(c.group).toObject();
		QJsonObject spec{{"operands", c.operands},
				 {"flags", jsonStrings(allowed(c))},
				 {"fields", jsonStrings(c.fields)},
				 {"mutates", c.mutation}};
		auto input = inputSpec(c);
		if (!input.isEmpty())
			spec["input"] = input;
		if (c.removal)
			spec["confirmation"] = "--yes (unless --dry-run)";
		g[c.sub] = spec;
		groups[c.group] = g;
	}
	if (groups.isEmpty() && !group.isEmpty() && !(group == "schema" && sub.isEmpty()))
		fail("INVALID_ARGUMENT", "Unknown schema command.");
	QJsonObject out{{"version", "0.1.0"},
			{"global_flags", jsonStrings(universal)},
			{"exit_codes", QJsonObject{{"success", 0},
						   {"runtime", 1},
						   {"usage", 2},
						   {"not_found", 3},
						   {"conflict", 4},
						   {"service", 5},
						   {"interrupted", 130}}}};
	if (group.isEmpty()) {
		groups["schema"] = QJsonObject{};
		out["commands"] = groups;
	} else {
		out["command"] = group;
		if (!sub.isEmpty()) {
			out["subcommand"] = sub;
			out["spec"] = groups.value(group).toObject().value(sub);
		} else
			out["spec"] = groups.value(group).toObject();
	}
	return out;
}
inline void write(const QJsonObject &o, Mode m)
{
	auto b = QJsonDocument(o).toJson(m == Mode::Json ? QJsonDocument::Compact : QJsonDocument::Indented);
	if (m == Mode::Pretty) {
		QByteArray compactIndent;
		for (auto line : b.split('\n')) {
			int n = 0;
			while (n < line.size() && line[n] == ' ')
				++n;
			compactIndent += QByteArray(n / 2, ' ') + line.mid(n) + '\n';
		}
		if (b.endsWith('\n'))
			compactIndent.chop(1);
		b = compactIndent;
	}
	std::fwrite(b.constData(), 1, size_t(b.size()), stdout);
	if (!b.endsWith('\n'))
		std::fputc('\n', stdout);
	std::fflush(stdout);
}
inline int success(const Args &a, const QJsonValue &v, QJsonObject meta = {})
{
	if (a.mode == Mode::Human && v.isObject()) {
		auto render = [](const QJsonObject &o) {
			for (auto it = o.begin(); it != o.end(); ++it) {
				auto b = QJsonDocument(QJsonArray{it.value()}).toJson(QJsonDocument::Compact);
				b = b.mid(1, b.size() - 2);
				auto k = QJsonDocument(QJsonArray{it.key()}).toJson(QJsonDocument::Compact);
				k = k.mid(2, k.size() - 4);
				std::fprintf(stdout, "%s: %s\n", k.constData(), b.constData());
			}
		};
		auto o = v.toObject();
		if (o.value("items").isArray()) {
			const auto rows = o.value("items").toArray();
			for (const auto r : rows) {
				render(r.toObject());
				std::fputc('\n', stdout);
			}
			render(meta);
		} else {
			render(o);
			render(meta);
		}
		std::fflush(stdout);
		return 0;
	}
	QJsonObject o{{"ok", true}, {"data", v}};
	if (!meta.isEmpty())
		o["meta"] = meta;
	write(o, a.mode);
	return 0;
}
inline int failure(Mode mode, const Error &e)
{
	if (mode == Mode::Human) {
		auto msg = e.message;
		msg.replace(QRegularExpression("[\\x00-\\x1f\\x7f]"), "?");
		std::fprintf(stderr, "error [%s]: %s\n", qPrintable(e.code), qPrintable(msg));
	} else {
		QJsonObject err{{"code", e.code}, {"message", e.message}, {"retryable", e.retryable}};
		if (e.code == "CONFIRMATION_REQUIRED")
			err["suggestions"] = QJsonArray{"Re-run with --yes to confirm deletion."};
		if (e.code == "MISSING_COMMAND" || e.code == "UNKNOWN_FLAG")
			err["suggestions"] = QJsonArray{"Run soma-cli --help or soma-cli schema."};
		write({{"ok", false}, {"error", err}}, mode);
	}
	return e.exit;
}
inline QByteArray input(const Args &a, qint64 cap = 262144)
{
	auto path = a.need("--input");
	QFile f;
	if (path == "-") {
		if (!f.open(stdin, QIODevice::ReadOnly))
			fail("IO_ERROR", "Cannot read stdin.", 1);
	} else {
		QFileInfo info(path);
		if (!info.exists())
			fail("FILE_NOT_FOUND", "Input file not found.", 3);
		if (!info.isFile() || info.isSymLink())
			fail("INVALID_ARGUMENT", "Input must be a regular file.");
		f.setFileName(path);
		if (!f.open(QIODevice::ReadOnly))
			fail("IO_ERROR", "Cannot read input.", 1);
	}
	QByteArray out;
	while (out.size() <= cap) {
		const auto chunk = f.read(qMin<qint64>(65536, cap + 1 - out.size()));
		if (chunk.isEmpty())
			break;
		out += chunk;
	}
	if (f.error() != QFileDevice::NoError)
		fail("IO_ERROR", "Input read failed.", 1);
	if (out.size() > cap)
		fail("VALIDATION_FAILED", "Input exceeds byte limit.");
	return out;
}
inline QJsonObject object(const Args &a, const QStringList &keys)
{
	QJsonParseError e;
	auto d = QJsonDocument::fromJson(input(a), &e);
	if (e.error != QJsonParseError::NoError || !d.isObject())
		fail("VALIDATION_FAILED", "Expected JSON object.");
	auto o = d.object();
	for (auto k : o.keys())
		if (!keys.contains(k))
			fail("VALIDATION_FAILED", "Unknown input field: " + k);
	return o;
}
inline QString string(const QJsonObject &o, const QString &k, QString fallback = {})
{
	if (!o.contains(k))
		return fallback;
	if (!o.value(k).isString())
		fail("VALIDATION_FAILED", "Expected string: " + k);
	return o.value(k).toString();
}
inline int number(const QJsonObject &o, const QString &k, int fallback)
{
	if (!o.contains(k))
		return fallback;
	auto v = o.value(k);
	double x = v.toDouble();
	if (!v.isDouble() || !std::isfinite(x) || x != std::floor(x) || x < 0 || x > 2147483647)
		fail("VALIDATION_FAILED", "Expected nonnegative integer: " + k);
	return int(x);
}
inline bool boolean(const QJsonObject &o, const QString &k, bool fallback = false)
{
	if (!o.contains(k))
		return fallback;
	if (!o.value(k).isBool())
		fail("VALIDATION_FAILED", "Expected boolean: " + k);
	return o.value(k).toBool();
}
inline QString config(const Args &a)
{
	auto path = a.val("--config-dir", qEnvironmentVariable("SOMA_CONFIG_DIR"));
	if (path.isEmpty()) {
#ifdef Q_OS_WIN
		path = QDir(qEnvironmentVariable("APPDATA")).filePath("obs-studio/plugin_config/live-latent-lab-soma");
#elif defined(Q_OS_MACOS)
		path = QDir::home().filePath(
			"Library/Application Support/obs-studio/plugin_config/live-latent-lab-soma");
#else
		path = QDir(QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation))
			       .filePath("obs-studio/plugin_config/live-latent-lab-soma");
#endif
	}
	return QDir(path).absolutePath();
}
inline QString storePath(const Args &a, const QString &name)
{
	auto p = QDir(config(a)).filePath(name);
	QFileInfo i(p);
	if (i.isSymLink() || (i.exists() && !i.isFile()))
		fail("IO_ERROR", "Store must be a regular non-symlink file.", 1);
	return p;
}
inline QJsonObject project(QJsonObject row, const QStringList &fields)
{
	if (fields.isEmpty())
		return row;
	QJsonObject result;
	for (const auto &f : fields) {
		QJsonValue cur(row);
		for (const auto &part : f.split('.')) {
			if (!cur.isObject() || !cur.toObject().contains(part))
				fail("INVALID_ARGUMENT", "Unknown field: " + f);
			cur = cur.toObject().value(part);
		}
		result[f] = cur;
	}
	return result;
}
inline int list(const Args &a, const Command &c, const QJsonArray &rows)
{
	for (const auto &f : a.fields) {
		if (!c.fields.contains("*") && !c.fields.contains(f))
			fail("INVALID_ARGUMENT", "Unknown field: " + f);
		// Dynamic schemas cannot establish a projection for an empty result.
		if (rows.isEmpty() && c.fields.contains("*"))
			fail("INVALID_ARGUMENT", "Cannot resolve fields on an empty dynamic result.");
	}
	if (a.offset > rows.size())
		fail("INVALID_ARGUMENT", "Cursor exceeds result size.");
	QJsonArray page;
	const int end = a.offset + qMin(a.limit, int(rows.size()) - a.offset);
	// Validate against every row, not just the requested page.
	for (int i = 0; i < rows.size(); ++i) {
		auto o = project(rows.at(i).toObject(), a.fields);
		if (i >= a.offset && i < end)
			page.append(o);
	}
	QJsonObject meta{{"total", rows.size()}, {"truncated", end < rows.size()}};
	if (end < rows.size())
		meta["next_cursor"] = cursor(end);
	return success(a, QJsonObject{{"items", page}}, meta);
}
inline void storeError(const QString &e, bool load = false)
{
	if (e.contains("busy", Qt::CaseInsensitive))
		fail("LOCK_BUSY", e, 4, true);
	if (e.contains("changed", Qt::CaseInsensitive))
		fail("CONFLICT", e, 4, true);
	if (load && e.startsWith("Cannot read", Qt::CaseInsensitive))
		fail("IO_ERROR", e, 1);
	if (load)
		fail("STORAGE_CORRUPT", e, 1);
	if (e.startsWith("Cannot", Qt::CaseInsensitive) ||
	    e.startsWith("Workflow storage unavailable", Qt::CaseInsensitive) ||
	    e.startsWith("Skill settings unavailable", Qt::CaseInsensitive))
		fail("IO_ERROR", e, 1);
	fail("VALIDATION_FAILED", e.isEmpty() ? "Store rejected operation." : e);
}
inline void missing()
{
	fail("RESOURCE_NOT_FOUND", "Resource not found.", 3);
}
template<class T> inline void load(T &store)
{
	if (!store.load())
		storeError(store.error(), true);
}
inline int mutation(const Args &a, QString action, QJsonObject result, QJsonValue before = {}, QJsonValue after = {})
{
	if (a.dry())
		return success(a,
			       QJsonObject{{"dry_run", true},
					   {"action", action},
					   {"diff", QJsonObject{{"before", before}, {"after", after}}}},
			       {{"dry_run", true}});
	return success(a, result);
}
} // namespace soma::cli
