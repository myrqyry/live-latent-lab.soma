#pragma once
#include "audio-graph.hpp"

namespace soma {
struct InstrumentRecipe {
	QJsonArray fields;
	QJsonObject current;
	bool available() const { return !fields.isEmpty(); }
};
inline GraphRef instrument_resolve(const FilterTarget &target)
{
	return resolve_attached_filter(target, "framerot_filter");
}
inline InstrumentRecipe instrument_schema(obs_source_t *source)
{
	if (!source)
		return {};
	calldata_t d{};
	calldata_init(&d);
	bool ok = proc_handler_call(obs_source_get_proc_handler(source), "framerot_instrument_schema_v1", &d) &&
		  calldata_bool(&d, "available");
	const auto raw = ok ? QByteArray(calldata_string(&d, "json")) : QByteArray{};
	calldata_free(&d);
	if (raw.isEmpty() || raw.size() > 32 * 1024)
		return {};
	auto root = QJsonDocument::fromJson(raw).object();
	auto fields = root.value("fields").toArray();
	auto current = root.value("current").toObject();
	if (root.value("version") != 1 || fields.isEmpty() || fields.size() > 32)
		return {};
	QSet<QString> keys;
	for (const auto &value : fields) {
		auto f = value.toObject();
		auto key = f.value("key").toString();
		auto type = f.value("type").toString();
		if (key.isEmpty() || key.size() > 64 || keys.contains(key) || !current.contains(key) ||
		    (type != "integer" && type != "boolean"))
			return {};
		if (type == "integer") {
			if (f.contains("choices")) {
				auto choices = f.value("choices").toArray();
				if (choices.isEmpty() || choices.size() > 32)
					return {};
				for (const auto &c : choices)
					if (!graph_int(c.toObject().value("value"), -10000, 10000))
						return {};
			} else if (!graph_int(f.value("min"), -10000, 10000) ||
				   !graph_int(f.value("max"), -10000, 10000) ||
				   f.value("min").toInt() > f.value("max").toInt())
				return {};
		}
		keys.insert(key);
	}
	return {fields, current};
}
inline QString instrument_error(const InstrumentRecipe &schema, const QJsonObject &patch)
{
	if (!schema.available() || patch.isEmpty() || patch.size() > schema.fields.size())
		return "Enter a nonempty instrument patch.";
	for (auto i = patch.begin(); i != patch.end(); ++i) {
		bool valid = false;
		for (const auto &value : schema.fields) {
			auto f = value.toObject();
			if (f.value("key") != i.key())
				continue;
			if (f.value("type") == "boolean")
				valid = i.value().isBool();
			else if (f.contains("choices")) {
				for (const auto &c : f.value("choices").toArray())
					valid |= i.value() == c.toObject().value("value");
			} else
				valid = graph_int(i.value(), f.value("min").toInt(), f.value("max").toInt());
			break;
		}
		if (!valid)
			return "Unknown or invalid field: " + i.key().left(64);
	}
	return {};
}
inline QString instrument_value(const QJsonObject &field, const QJsonValue &value)
{
	if (value.isBool())
		return value.toBool() ? "On" : "Off";
	for (const auto &c : field.value("choices").toArray())
		if (c.toObject().value("value") == value)
			return c.toObject().value("label").toString();
	return QString::number(value.toInt());
}
inline QString instrument_review(const InstrumentRecipe &schema, const QJsonObject &patch)
{
	QStringList lines;
	for (const auto &v : schema.fields) {
		auto f = v.toObject();
		auto key = f.value("key").toString();
		if (patch.contains(key))
			lines.append(f.value("label").toString() + ": " +
				     instrument_value(f, schema.current.value(key)) + " → " +
				     instrument_value(f, patch.value(key)));
	}
	return lines.join("\n");
}
inline QString instrument_prompt(const InstrumentRecipe &schema, const QString &request)
{
	if (!schema.available() || request.trimmed().isEmpty() || request.toUtf8().size() > 4096)
		return {};
	return "Design a Framerot MPEG-4 datamosh instrument patch. Return ONLY a JSON object of changed fields. "
	       "Use the exact provider keys, integer bounds, boolean types and choice values. "
	       "Unspecified settings stay unchanged. If editing spectral residuals or motion deltas enable layer_compressed. "
	       "Reference operations affect I-frames; predictive operations affect P-frames. Burst length must be shorter than interval. "
	       "Do not add other fields, prose or markdown.\nSchema: " +
	       QString::fromUtf8(QJsonDocument(schema.fields).toJson(QJsonDocument::Compact)) +
	       "\nCurrent instrument: " +
	       QString::fromUtf8(QJsonDocument(schema.current).toJson(QJsonDocument::Compact)) +
	       "\nDesired look: " + request;
}
inline GraphResult instrument_transaction(const FilterTarget &target, const InstrumentRecipe &schema,
					  const QJsonObject &patch, const QByteArray &baseline, bool validate)
{
	auto error = instrument_error(schema, patch);
	if (!error.isEmpty())
		return {false, error};
	auto f = instrument_resolve(target);
	if (!f || baseline.isEmpty() || graph_settings(f.get()) != baseline)
		return {false, "Target changed; reload instrument."};
	auto *typed = obs_data_create();
	for (auto i = patch.begin(); i != patch.end(); ++i) {
		auto key = i.key().toUtf8();
		if (i.value().isBool())
			obs_data_set_bool(typed, key.constData(), i.value().toBool());
		else
			obs_data_set_int(typed, key.constData(), i.value().toInt());
	}
	soma::ScopedProcCall call;
	calldata_set_ptr(call.raw(), "patch", typed);
	call.access().setString("expected", baseline);
	call.access().setBool("validate_only", validate);
	const bool called = call.call(obs_source_get_proc_handler(f.get()), "framerot_instrument_apply_v1");
	const bool ok = called && call.access().boolValue("ok");
	const auto status = called ? call.access().stringValue("status", 512)
				   : QString("Instrument authoring unavailable.");
	obs_data_release(typed);
	if (ok && validate && graph_settings(f.get()) != baseline)
		return {false, "Provider changed settings during validation."};
	if (ok && !validate) {
		auto current = instrument_schema(f.get()).current;
		for (auto i = patch.begin(); i != patch.end(); ++i)
			if (current.value(i.key()) != i.value())
				return {false, "Applied patch readback differs."};
	}
	return {ok, status};
}
} // namespace soma
