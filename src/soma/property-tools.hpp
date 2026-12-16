#pragma once
#include "construction-tools.hpp"
#include <optional>
namespace soma {
inline QJsonArray property_tools(const QJsonArray &ids)
{
	if (ids.isEmpty())
		return {};
	const auto target = QJsonObject{{"type", "string"}, {"enum", ids}};
	const auto scalar = QJsonObject{{"type", QJsonArray{"number", "boolean", "string"}}};
	const auto edit =
		QJsonObject{{"type", "object"},
			    {"additionalProperties", false},
			    {"required", QJsonArray{"key", "before", "after"}},
			    {"properties", QJsonObject{{"key", QJsonObject{{"type", "string"}, {"maxLength", 128}}},
						       {"before", scalar},
						       {"after", scalar}}}};
	return {QJsonObject{
			{"type", "function"},
			{"function",
			 QJsonObject{
				 {"name", "read_plugin_properties"},
				 {"description",
				  "Read current editable numeric, boolean, color, closed dropdown choices and supported native rendered-text properties for a listed source or filter. Call alone when needed for a property question or edit."},
				 {"parameters", QJsonObject{{"type", "object"},
							    {"additionalProperties", false},
							    {"required", QJsonArray{"target"}},
							    {"properties", QJsonObject{{"target", target}}}}}}}},
		QJsonObject{
			{"type", "function"},
			{"function",
			 QJsonObject{
				 {"name", "set_plugin_property"},
				 {"description",
				  "After read_plugin_properties, propose one property edit using its exact key and current value as before; after must satisfy returned type/range/choices. Colors use uppercase #RRGGBB or #RRGGBBAA as returned. Text changes use plain rendered text; dropdown edits use exact listed values, not labels or invented values. Applies to the shared source/filter. Call alone."},
				 {"parameters",
				  QJsonObject{{"type", "object"},
					      {"additionalProperties", false},
					      {"required", QJsonArray{"target", "value"}},
					      {"properties", QJsonObject{{"target", target}, {"value", edit}}}}}}}}};
}
inline bool scalar_property_value(const QJsonValue &v)
{
	return v.isBool() ||
	       (v.isDouble() && std::isfinite(v.toDouble()) && std::abs(v.toDouble()) <= 9007199254740991.0);
}
inline bool editable_property_text(const QString &s)
{
	if (s.toUtf8().size() > 1024)
		return false;
	for (const auto c : s)
		if ((c.category() == QChar::Other_Control && c != '\n' && c != '\t') ||
		    c.category() == QChar::Other_Format || c.category() == QChar::Separator_Line ||
		    c.category() == QChar::Separator_Paragraph)
			return false;
	return true;
}
inline bool property_wire_value(const QJsonValue &v)
{
	return scalar_property_value(v) || (v.isString() && editable_property_text(v.toString()));
}
inline bool valid_property_edit(const QJsonValue &v)
{
	const auto o = v.toObject();
	static const QRegularExpression key("^[A-Za-z0-9_.-]{1,128}$");
	return v.isObject() && o.size() == 3 && key.match(o.value("key").toString()).hasMatch() &&
	       property_wire_value(o.value("before")) && property_wire_value(o.value("after")) &&
	       o.value("before").type() == o.value("after").type() && o.value("before") != o.value("after");
}
inline std::optional<QJsonObject> decode_property_read(const QJsonObject &response, const QJsonArray &schema)
{
	QJsonArray ids;
	for (const auto &v : schema) {
		const auto f = v.toObject().value("function").toObject();
		if (f.value("name") == "read_plugin_properties")
			ids = f.value("parameters")
				      .toObject()
				      .value("properties")
				      .toObject()
				      .value("target")
				      .toObject()
				      .value("enum")
				      .toArray();
	}
	const auto choices = response.value("choices").toArray();
	if (choices.size() != 1 || ids.isEmpty())
		return {};
	const auto choice = choices.first().toObject(), msg = choice.value("message").toObject();
	const auto calls = msg.value("tool_calls").toArray();
	if (choice.value("finish_reason") != "tool_calls" || msg.value("role") != "assistant" || calls.size() != 1)
		return {};
	const auto call = calls.first().toObject(), fn = call.value("function").toObject();
	const auto id = call.value("id").toString();
	if (call.value("type") != "function" || fn.value("name") != "read_plugin_properties" || id.isEmpty() ||
	    id.size() > 128 || id.contains(QChar(0)))
		return {};
	const auto raw = fn.value("arguments").toString().toUtf8();
	if (raw.size() > 256)
		return {};
	QJsonParseError e{};
	const auto doc = QJsonDocument::fromJson(raw, &e);
	const auto args = doc.object();
	if (e.error != QJsonParseError::NoError || !doc.isObject() || args.size() != 1 ||
	    !ids.contains(args.value("target")))
		return {};
	return QJsonObject{{"id", id}, {"target", args.value("target")}};
}
inline bool property_proposal_grounded(const QString &proposal, const QJsonObject &read)
{
	const auto doc = QJsonDocument::fromJson(proposal.toUtf8());
	const auto rows = doc.isArray() ? doc.array() : doc.isObject() ? QJsonArray{doc.object()} : QJsonArray{};
	for (const auto &v : rows) {
		const auto o = v.toObject();
		if (o.value("op") != "set_plugin_property")
			continue;
		const auto edit = o.value("value").toObject();
		if (rows.size() != 1 || o.value("target") != read.value("target"))
			return false;
		bool found = false;
		for (const auto &p : read.value("properties").toArray()) {
			const auto r = p.toObject();
			if (r.value("key") == edit.value("key") && r.value("current") == edit.value("before"))
				found = true;
		}
		if (!found)
			return false;
	}
	return true;
}
} // namespace soma
