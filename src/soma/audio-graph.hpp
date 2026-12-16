#pragma once
#include "obs-actions.hpp"
#include "proc-call.hpp"
#include <QFileInfo>
#include <QDir>
#include <QSet>
#include <QMap>
#include <cmath>
#include <memory>

namespace soma {
struct GraphEffect {
	QString id, name, category;
	QJsonArray parameters;
};
using GraphCatalog = QMap<QString, GraphEffect>;
inline GraphCatalog graph_catalog(const QByteArray &raw)
{
	GraphCatalog out;
	if (raw.isEmpty() || raw.size() > 512 * 1024)
		return out;
	auto doc = QJsonDocument::fromJson(raw);
	if (!doc.isObject() || doc.object().value("schema") != 1)
		return out;
	auto root = doc.object();
	auto add = [&](const QJsonValue &v, bool utility) {
		auto o = v.toObject();
		auto id = o.value("id").toString(), name = o.value("name").toString();
		if (utility ? id != "gain"
			    : (!id.startsWith("native:") || o.value("format") != "native" ||
			       o.value("compatible") != true || o.value("graph_supported") != true))
			return;
		if (id.size() > 128 || name.isEmpty() || name.size() > 160 || !o.value("parameters").isArray())
			return;
		auto params = o.value("parameters").toArray();
		if (params.size() > 24 || out.contains(id))
			return;
		QSet<QString> keys;
		for (const auto &p : params) {
			auto x = p.toObject();
			auto key = x.value("key").toString();
			if (key.isEmpty() || key.size() > 64 || keys.contains(key))
				return;
			keys.insert(key);
			auto type = x.value("type").toString();
			if (type == "number") {
				auto lo = x.value("min"), hi = x.value("max");
				if (!lo.isDouble() || !hi.isDouble() || !std::isfinite(lo.toDouble()) ||
				    !std::isfinite(hi.toDouble()) || lo.toDouble() > hi.toDouble())
					return;
			} else if (type == "choice") {
				auto choices = x.value("choices").toArray();
				if (choices.isEmpty() || choices.size() > 64)
					return;
				for (const auto &c : choices)
					if (!c.toObject().value("value").isDouble())
						return;
			} else
				return;
		}
		out.insert(id, {id, name, utility ? "Utility" : o.value("category").toString().left(80), params});
	};
	for (const auto &v : root.value("effects").toArray()) {
		if (out.size() >= 128)
			return {};
		add(v, false);
	}
	for (const auto &v : root.value("graph_utilities").toArray())
		add(v, true);
	return out;
}
inline bool graph_int(const QJsonValue &v, int lo, int hi)
{
	return v.isDouble() && std::isfinite(v.toDouble()) && v.toDouble() >= lo && v.toDouble() <= hi &&
	       std::floor(v.toDouble()) == v.toDouble();
}
inline bool graph_keys(const QJsonObject &o, std::initializer_list<const char *> keys)
{
	for (auto i = o.begin(); i != o.end(); ++i) {
		bool found = false;
		for (auto key : keys)
			found |= i.key() == key;
		if (!found)
			return false;
	}
	return true;
}
// Consumer restricts proposals to native catalog effects and static DAGs.
// HyperDSP remains the authoritative validator (including duplicate JSON keys,
// topology, layout, actual DSP parameter semantics and admission).
inline QString graph_draft_error(const QString &raw, const GraphCatalog &catalog)
{
	if (raw.toUtf8().size() > 64 * 1024 || raw.trimmed().isEmpty())
		return "Empty or oversized graph.";
	auto doc = QJsonDocument::fromJson(raw.toUtf8());
	if (!doc.isObject())
		return "Return a JSON object.";
	auto root = doc.object();
	if (!graph_keys(root, {"schema", "nodes", "output"}) || root.value("schema") != 1 ||
	    !root.value("nodes").isArray())
		return "Use schema 1 with nodes and output only.";
	auto nodes = root.value("nodes").toArray();
	if (nodes.size() > 16 || !graph_int(root.value("output"), nodes.isEmpty() ? -1 : 0, int(nodes.size()) - 1))
		return "Invalid node count or output.";
	int edges = 0;
	for (const auto &value : nodes) {
		auto node = value.toObject();
		auto id = node.value("effect").toString();
		if (!value.isObject() || !graph_keys(node, {"effect", "inputs", "params"}) || !catalog.contains(id))
			return "Unknown or unselected native effect: " + id.left(128);
		if (!node.value("inputs").isArray())
			return "Each node requires inputs.";
		auto inputs = node.value("inputs").toArray();
		edges += int(inputs.size());
		if (inputs.isEmpty() || inputs.size() > 8 || edges > 32)
			return "Too many or missing graph inputs.";
		for (const auto &e : inputs) {
			auto edge = e.toObject();
			auto w = edge.value("weight");
			if (!e.isObject() || !graph_keys(edge, {"source", "weight"}) ||
			    !graph_int(edge.value("source"), -1, int(nodes.size()) - 1) || !w.isDouble() ||
			    !std::isfinite(w.toDouble()) || w.toDouble() < -4 || w.toDouble() > 4)
				return "Invalid edge.";
		}
		if (node.contains("params") && !node.value("params").isObject())
			return "Invalid parameters.";
		auto params = node.value("params").toObject();
		for (auto it = params.begin(); it != params.end(); ++it) {
			bool matched = false;
			for (const auto &p : catalog.value(id).parameters) {
				auto spec = p.toObject();
				if (spec.value("key").toString() != it.key())
					continue;
				auto v = it.value();
				if (!v.isDouble() || !std::isfinite(v.toDouble()))
					break;
				if (spec.value("type") == "number")
					matched = v.toDouble() >= spec.value("min").toDouble() &&
						  v.toDouble() <= spec.value("max").toDouble();
				else
					for (const auto &choice : spec.value("choices").toArray())
						matched |= v == choice.toObject().value("value");
				break;
			}
			if (!matched)
				return "Invalid parameter " + it.key().left(64) + " on " + id;
		}
	}
	return {};
}
inline QString graph_prompt(const QString &request, const GraphCatalog &selected)
{
	if (request.trimmed().isEmpty() || request.toUtf8().size() > 4096 || selected.isEmpty() || selected.size() > 8)
		return {};
	QJsonArray effects;
	for (const auto &e : selected) {
		QJsonArray params;
		for (const auto &p : e.parameters) {
			auto s = p.toObject();
			QJsonObject compact{{"key", s.value("key")}, {"type", s.value("type")}};
			if (s.value("type") == "number") {
				compact["min"] = s.value("min");
				compact["max"] = s.value("max");
			} else {
				QJsonArray choices;
				for (const auto &c : s.value("choices").toArray())
					choices.append(c.toObject().value("value"));
				compact["choices"] = choices;
			}
			params.append(compact);
		}
		effects.append(QJsonObject{{"id", e.id}, {"name", e.name}, {"params", params}});
	}
	auto prompt =
		QString("Create a HyperDSP audio effect graph. Return ONLY a JSON object with schema:1, nodes, output. "
			"Each node has effect (exact catalog ID), params (optional numeric values), inputs (array of {source,weight}). "
			"Source -1 is original audio; nonnegative indices refer to earlier nodes. Weight -4 to 4. "
			"Output is last node index. Use a simple serial chain unless requested otherwise. "
			"At most 16 nodes, 32 edges. Do not include routes, macros, external plugins, code, prose or markdown. "
			"Use only these effects and parameter limits: ") +
		QString::fromUtf8(QJsonDocument(effects).toJson(QJsonDocument::Compact)) +
		"\nRequested sound: " + request;
	return prompt.toUtf8().size() <= 32768 ? prompt : QString{};
}
using GraphRef = std::unique_ptr<obs_source_t, decltype(&obs_source_release)>;
inline GraphRef resolve_attached_filter(const FilterTarget &target, const char *type)
{
	GraphRef result(nullptr, obs_source_release);
	if (!obs_initialized() || target.owner.isEmpty() || target.uuid.isEmpty())
		return result;
	GraphRef parent(obs_get_source_by_uuid(target.owner.toUtf8().constData()), obs_source_release);
	if (!parent || obs_source_removed(parent.get()) || source_name(parent.get()) != target.ownerName)
		return result;
	// Private inputs are not public action targets, even if a UUID is supplied.
	GraphRef publicParent(obs_get_source_by_name(target.ownerName.toUtf8().constData()), obs_source_release);
	if (publicParent.get() != parent.get())
		return result;
	struct Find {
		const FilterTarget &target;
		GraphRef &result;
		const char *type;
	};
	Find ctx{target, result, type};
	obs_source_enum_filters(
		parent.get(),
		[](obs_source_t *, obs_source_t *f, void *opaque) {
			auto &c = *static_cast<Find *>(opaque);
			auto *id = obs_source_get_unversioned_id(f);
			if (id && !strcmp(id, c.type) && !obs_source_removed(f) && obs_source_enabled(f) &&
			    source_uuid(f) == c.target.uuid && source_name(f) == c.target.name)
				c.result.reset(obs_source_get_ref(f));
		},
		&ctx);
	return result;
}
inline GraphRef graph_resolve(const FilterTarget &target)
{
	return resolve_attached_filter(target, "hyperdsp_graph_filter");
}
inline QByteArray graph_settings(obs_source_t *target)
{
	if (!target)
		return {};
	auto *s = obs_source_get_settings(target);
	QByteArray json = s ? QByteArray(obs_data_get_json(s)) : QByteArray{};
	obs_data_release(s);
	return json.size() <= 256 * 1024 ? json : QByteArray{};
}
inline QString graph_current(obs_source_t *target)
{
	if (!target)
		return {};
	auto *s = obs_source_get_settings(target);
	QString raw = s ? QString::fromUtf8(obs_data_get_string(s, "graph_json")) : QString{};
	obs_data_release(s);
	return raw;
}
struct GraphResult {
	bool ok = false;
	QString status;
};
inline GraphResult graph_transaction(const FilterTarget &target, const QString &raw, const GraphCatalog &catalog,
				     const QByteArray &expected, bool validateOnly)
{
	auto error = graph_draft_error(raw, catalog);
	if (!error.isEmpty())
		return {false, error};
	auto f = graph_resolve(target);
	if (!f || expected.isEmpty() || graph_settings(f.get()) != expected)
		return {false, "Target missing or changed. Reload before applying."};
	soma::ScopedProcCall call;
	call.access().setString("graph", raw);
	call.access().setBool("validate_only", validateOnly);
	const bool called = call.call(obs_source_get_proc_handler(f.get()), "hyperdsp_graph_apply_v1");
	const bool ok = called && call.access().boolValue("ok");
	QString status = called ? call.access().stringValue("status", 512)
				: "HyperDSP validation procedure unavailable.";
	if (ok && validateOnly && graph_settings(f.get()) != expected)
		return {false, "Target changed during validation; reload."};
	if (ok && !validateOnly && graph_current(f.get()) != raw)
		return {false, "Provider accepted, but graph readback differs."};
	return {ok, status};
}
inline QString graph_catalog_tool()
{
	if (!obs_initialized())
		return {};
	auto *module = obs_get_module("hyperdsp");
	if (!module)
		return {};
	auto path = QString::fromUtf8(obs_get_module_binary_path(module));
	if (path.isEmpty())
		return {};
	const QDir bin = QFileInfo(path).absoluteDir();
#ifdef _WIN32
	const QString tool = "hyperdsp-effects.exe";
#else
	const QString tool = "hyperdsp-effects";
#endif
	// Only the packaged sibling of the actually loaded module, never PATH
	// or a model-supplied executable. Development builds place it beside it.
	for (const auto &p : {bin.filePath("../../tools/" + tool), bin.filePath(tool)}) {
		QFileInfo file(p);
		if (file.isFile() && file.isExecutable())
			return file.canonicalFilePath();
	}
	return {};
}
} // namespace soma
