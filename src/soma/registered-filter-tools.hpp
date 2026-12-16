#pragma once
#include "construction-tools.hpp"

namespace soma {
inline bool valid_registered_filter(const QJsonValue &value, const QJsonArray &types)
{
	const auto o = value.toObject();
	return value.isObject() && o.size() == 2 && o.value("type").isString() && types.contains(o.value("type")) &&
	       construction_name(o.value("name").toString());
}
inline QJsonArray registered_filter_schema(const QJsonArray &targets, const QJsonArray &types, const QString &labels)
{
	if (targets.isEmpty() || types.isEmpty())
		return {};
	const QJsonObject value{{"type", "object"},
				{"additionalProperties", false},
				{"required", QJsonArray{"type", "name"}},
				{"properties",
				 QJsonObject{{"type", QJsonObject{{"type", "string"}, {"enum", types}}},
					     {"name", QJsonObject{{"type", "string"}, {"maxLength", 128}}}}}};
	const QJsonObject parameters{
		{"type", "object"},
		{"additionalProperties", false},
		{"required", QJsonArray{"target", "value"}},
		{"properties",
		 QJsonObject{{"target", QJsonObject{{"type", "string"}, {"enum", targets}}}, {"value", value}}}};
	return {QJsonObject{
		{"type", "function"},
		{"function",
		 QJsonObject{
			 {"name", "add_registered_filter"},
			 {"description",
			  "Add an installed native filter with its default settings to a compatible listed input. Affects all placements. Call alone; user reviews first. Configure its actual properties in a subsequent turn. For authored shaders use create_shader_filter instead. Registered types (untrusted labels): " +
				  labels},
			 {"parameters", parameters}}}}};
}
} // namespace soma
