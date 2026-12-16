#pragma once
#include <QJsonArray>
#include <QJsonObject>
#include <QJsonDocument>
#include <QStringList>
#include <cmath>
#include <optional>
#include "construction-tools.hpp"
#include "shader-tools.hpp"
#include "property-tools.hpp"
#include "registered-filter-tools.hpp"
#include "visual-authoring.hpp"
namespace soma {
// A closed vocabulary. This module returns proposals only; native mutation
// remains exclusively in ActionReview/WorkflowReview.
inline QStringList action_tool_names()
{
	return {"set_input_mute",         "set_input_volume",          "set_current_program_scene",
		"set_scene_item_enabled", "set_source_filter_enabled", "set_scene_item_transform"};
}
// OBS alignment flags: horizontal left=1/right=2, vertical top=4/bottom=8.
inline QString anchor_label(int value)
{
	switch (value) {
	case 0:
		return "Center";
	case 1:
		return "Center left";
	case 2:
		return "Center right";
	case 4:
		return "Top center";
	case 5:
		return "Top left";
	case 6:
		return "Top right";
	case 8:
		return "Bottom center";
	case 9:
		return "Bottom left";
	case 10:
		return "Bottom right";
	default:
		return "Unknown";
	}
}
inline QJsonArray anchor_values()
{
	return {0, 1, 2, 4, 5, 6, 8, 9, 10};
}
inline QString anchor_contract()
{
	return "alignment is the OBS position anchor: 0=center, 1=center-left, 2=center-right, 4=top-center, 5=top-left, 6=top-right, 8=bottom-center, 9=bottom-left, 10=bottom-right. Changing only the anchor keeps x/y fixed and may move the visible source.";
}
inline bool valid_transform_value(const QJsonValue &v)
{
	if (!v.isObject())
		return false;
	auto o = v.toObject();
	if (o.isEmpty() || o.size() > 7 || o.contains("x") != o.contains("y") ||
	    o.contains("scale_x") != o.contains("scale_y"))
		return false;
	for (auto i = o.begin(); i != o.end(); ++i) {
		if (i.key() == "alignment") {
			if (!i.value().isDouble() || !anchor_values().contains(i.value()))
				return false;
			continue;
		}
		if (i.key() == "crop") {
			const auto sides = i.value().toArray();
			if (!i.value().isArray() || sides.size() != 4)
				return false;
			for (const auto &side : sides) {
				const double n = side.toDouble(-1);
				if (!side.isDouble() || !std::isfinite(n) || n < 0 || n > 32768 || std::floor(n) != n)
					return false;
			}
			continue;
		}
		if (!i.value().isDouble() || !std::isfinite(i.value().toDouble()))
			return false;
		const double n = i.value().toDouble();
		if (i.key() == "x" || i.key() == "y") {
			if (std::abs(n) > 32768)
				return false;
		} else if (i.key() == "scale_x" || i.key() == "scale_y") {
			if (n < 0.01 || n > 16)
				return false;
		} else if (i.key() == "rotation") {
			if (std::abs(n) > 360)
				return false;
		} else
			return false;
	}
	return true;
}
inline QJsonArray action_tool_schema(int audio, int scenes, int items, int filters, const QJsonArray &placements = {})
{
	QJsonArray tools;
	auto add = [&](QString name, QString description, QString prefix, int count, QJsonObject value,
		       QJsonArray ids = {}) {
		if ((ids.isEmpty() && count <= 0) || count > 64 || ids.size() > 64)
			return;
		for (int i = 1; i <= count; ++i)
			ids.append(prefix + QString::number(i));
		tools.append(QJsonObject{
			{"type", "function"},
			{"function",
			 QJsonObject{{"name", name},
				     {"description", description},
				     {"parameters",
				      QJsonObject{{"type", "object"},
						  {"properties", QJsonObject{{"target", QJsonObject{{"type", "string"},
												    {"enum", ids}}},
									     {"value", value}}},
						  {"required", QJsonArray{"target", "value"}},
						  {"additionalProperties", false}}}}}});
	};
	const QJsonObject boolean{{"type", "boolean"}};
	add("set_input_mute", "Propose input mute. true means muted/silent; false means unmuted.", "a", audio, boolean);
	add("set_input_volume", "Propose input volume as linear gain 0 to 1.", "a", audio,
	    {{"type", "number"}, {"minimum", 0}, {"maximum", 1}});
	add("set_current_program_scene", "Propose switching the current program scene; value must be true.", "s",
	    scenes, {{"type", "boolean"}, {"enum", QJsonArray{true}}});
	add("set_scene_item_enabled", "Propose visibility. true shows; false hides the scene item.", "i", items,
	    boolean);
	add("set_source_filter_enabled", "Propose filter enabled state. true enables; false disables.", "f", filters,
	    boolean);
	if (!placements.isEmpty()) {
		auto number = [](double min, double max) {
			return QJsonObject{{"type", "number"}, {"minimum", min}, {"maximum", max}};
		};
		add("set_scene_item_transform",
		    "Propose absolute position (x and y canvas pixels), scale (scale_x and scale_y multipliers) rotation (degrees), crop [left,top,right,bottom] in source pixels, and/or alignment. Crop requires all four nonnegative integer sides and must leave at least two pixels in each dimension. Include both members of a changed pair; omit unchanged fields. Only unlocked unbounded visual placements. " +
			    anchor_contract(),
		    "i", 0,
		    {{"type", "object"},
		     {"properties",
		      QJsonObject{{"x", number(-32768, 32768)},
				  {"y", number(-32768, 32768)},
				  {"scale_x", number(.01, 16)},
				  {"scale_y", number(.01, 16)},
				  {"rotation", number(-360, 360)},
				  {"alignment", QJsonObject{{"type", "integer"}, {"enum", anchor_values()}}},
				  {"crop", QJsonObject{{"type", "array"},
						       {"minItems", 4},
						       {"maxItems", 4},
						       {"items", QJsonObject{{"type", "integer"},
									     {"minimum", 0},
									     {"maximum", 32768}}}}}}},
		     {"additionalProperties", false}},
		    placements);
	}

	return tools;
}
inline QString decode_action_calls(const QJsonObject &response, const QJsonArray &schema, bool multi)
{
	const auto choices = response.value("choices").toArray();
	if (choices.size() != 1)
		return {};
	const auto choice = choices.first().toObject(), message = choice.value("message").toObject();
	if (choice.value("finish_reason") != "tool_calls" || message.value("role") != "assistant")
		return {};
	const auto calls = message.value("tool_calls").toArray();
	if (calls.isEmpty() || calls.size() > (multi ? 4 : 1))
		return {};
	QStringList seen;
	QJsonArray actions;
	for (const auto &v : calls) {
		const auto call = v.toObject(), fn = call.value("function").toObject();
		const auto name = fn.value("name").toString(), id = call.value("id").toString();
		if (call.value("type") != "function" || id.isEmpty() || id.size() > 256 || seen.contains(id) ||
		    (!action_tool_names().contains(name) && !construction_tool_names().contains(name) &&
		     name != "create_shader_filter" && name != "set_plugin_property" &&
		     name != "add_registered_filter" && name != "create_visual_watcher"))
			return {};
		seen.append(id);
		const auto args = fn.value("arguments").toString().toUtf8();
		if (args.isEmpty() || args.size() > 4096)
			return {};
		QJsonParseError error;
		auto doc = QJsonDocument::fromJson(args, &error);
		auto obj = doc.object();
		if (error.error != QJsonParseError::NoError || !doc.isObject() || obj.size() != 2 ||
		    !obj.value("target").isString() || !obj.contains("value"))
			return {};
		const auto target = obj.value("target"), value = obj.value("value");
		bool listed = false;
		for (const auto &entry : schema) {
			const auto def = entry.toObject().value("function").toObject();
			if (def.value("name") == name) {
				const auto ids = def.value("parameters")
							 .toObject()
							 .value("properties")
							 .toObject()
							 .value("target")
							 .toObject()
							 .value("enum")
							 .toArray();
				listed = ids.contains(target);
				break;
			}
		}
		if (!listed)
			return {};
		if (name == "create_visual_watcher") {
			if (calls.size() != 1)
				return {};
			QJsonArray modes;
			for (const auto &entry : schema) {
				const auto def = entry.toObject().value("function").toObject();
				if (def.value("name") == name)
					modes = def.value("parameters")
							.toObject()
							.value("properties")
							.toObject()
							.value("value")
							.toObject()
							.value("properties")
							.toObject()
							.value("mode")
							.toObject()
							.value("enum")
							.toArray();
			}
			if (!valid_visual_watcher_value(value, modes))
				return {};
		} else if (name == "add_registered_filter") {
			if (calls.size() != 1)
				return {};
			QJsonArray types;
			for (const auto &entry : schema) {
				const auto f = entry.toObject().value("function").toObject();
				if (f.value("name") == name)
					types = f.value("parameters")
							.toObject()
							.value("properties")
							.toObject()
							.value("value")
							.toObject()
							.value("properties")
							.toObject()
							.value("type")
							.toObject()
							.value("enum")
							.toArray();
			}
			if (!valid_registered_filter(value, types))
				return {};
		} else if (name == "set_plugin_property") {
			if (calls.size() != 1 || !valid_property_edit(value))
				return {};
		} else if (name == "create_shader_filter") {
			if (calls.size() != 1)
				return {};
			QStringList engines;
			for (const auto &entry : schema) {
				const auto def = entry.toObject().value("function").toObject();
				if (def.value("name") != name)
					continue;
				const auto types = def.value("parameters")
							   .toObject()
							   .value("properties")
							   .toObject()
							   .value("value")
							   .toObject()
							   .value("properties")
							   .toObject()
							   .value("engine")
							   .toObject()
							   .value("enum")
							   .toArray();
				for (const auto &v : types)
					engines.append(v.toString());
			}
			if (!valid_shader_proposal(value, engines))
				return {};
		} else if (construction_tool_names().contains(name)) {
			if (calls.size() != 1)
				return {};
			QStringList kinds;
			for (const auto &entry : schema) {
				const auto def = entry.toObject().value("function").toObject();
				if (def.value("name") != name)
					continue;
				const auto types = def.value("parameters")
							   .toObject()
							   .value("properties")
							   .toObject()
							   .value("value")
							   .toObject()
							   .value("properties")
							   .toObject()
							   .value("layers")
							   .toObject()
							   .value("items")
							   .toObject()
							   .value("properties")
							   .toObject()
							   .value("kind")
							   .toObject()
							   .value("enum")
							   .toArray();
				for (const auto &v : types)
					kinds.append(v.toString());
			}
			if (!valid_construction(name, value, kinds))
				return {};
		} else if (name == "set_scene_item_transform") {
			if (!valid_transform_value(value))
				return {};
		} else if (name == "set_input_volume") {
			if (!value.isDouble() || !std::isfinite(value.toDouble()) || value.toDouble() < 0 ||
			    value.toDouble() > 1)
				return {};
		} else if (!value.isBool() || (name == "set_current_program_scene" && !value.toBool()))
			return {};
		actions.append(QJsonObject{{"op", name}, {"target", target}, {"value", value}});
	}
	return QString::fromUtf8((multi ? QJsonDocument(actions) : QJsonDocument(actions.first().toObject()))
					 .toJson(QJsonDocument::Compact));
}
inline QJsonObject perception_tool()
{
	return {{"type", "function"},
		{"function",
		 QJsonObject{
			 {"name", "read_perception"},
			 {"description",
			  "Read existing Sight tracking, Sound transcript/classification, or explicitly shared Visual region RGB/luma statistics when relevant. Both means Sight and Sound only. No recording or capture starts. Visual returns numeric evidence, not images. Results may be unavailable or stale."},
			 {"parameters",
			  QJsonObject{{"type", "object"},
				      {"properties",
				       QJsonObject{{"family", QJsonObject{{"type", "string"},
									  {"enum", QJsonArray{"Sight", "Sound", "Both",
											      "Visual"}}}}}},
				      {"required", QJsonArray{"family"}},
				      {"additionalProperties", false}}}}}};
}
inline std::optional<QJsonObject> decode_perception_call(const QJsonObject &response, const QJsonArray &schema)
{
	if (!schema.contains(perception_tool()))
		return {};
	const auto choices = response.value("choices").toArray();
	if (choices.size() != 1)
		return {};
	const auto choice = choices.first().toObject(), msg = choice.value("message").toObject();
	const auto calls = msg.value("tool_calls").toArray();
	if (choice.value("finish_reason") != "tool_calls" || msg.value("role") != "assistant" || calls.size() != 1)
		return {};
	const auto call = calls.first().toObject(), fn = call.value("function").toObject();
	const auto id = call.value("id").toString();
	if (call.value("type") != "function" || fn.value("name") != "read_perception" || id.isEmpty() ||
	    id.size() > 128 || id.contains(QChar(0)))
		return {};
	const auto raw = fn.value("arguments").toString().toUtf8();
	if (raw.size() > 256)
		return {};
	QJsonParseError error{};
	const auto doc = QJsonDocument::fromJson(raw, &error);
	const auto args = doc.object();
	const auto family = args.value("family").toString();
	if (error.error != QJsonParseError::NoError || !doc.isObject() || args.size() != 1 ||
	    !QStringList{"Sight", "Sound", "Both", "Visual"}.contains(family))
		return {};
	return QJsonObject{{"id", id}, {"family", family}};
}
// Typed conversation outcome. Ordinary text is never decoded as an action.
inline std::optional<QJsonObject> decode_copilot_reply(const QJsonObject &response, const QJsonArray &schema,
						       bool multi)
{
	const auto choices = response.value("choices").toArray();
	if (choices.size() != 1)
		return {};
	const auto choice = choices.first().toObject(), msg = choice.value("message").toObject();
	if (msg.value("role") != "assistant")
		return {};
	if (choice.value("finish_reason") == "tool_calls") {
		const auto proposal = decode_action_calls(response, schema, multi);
		if (proposal.isEmpty())
			return {};
		return QJsonObject{{"proposal", proposal}};
	}
	const auto calls = msg.value("tool_calls");
	if (choice.value("finish_reason") != "stop" ||
	    (!calls.isUndefined() && !calls.isNull() && (!calls.isArray() || !calls.toArray().isEmpty())))
		return {};
	const auto text = msg.value("content").toString();
	if (text.trimmed().isEmpty() || text.contains(QChar(0)) || text.toUtf8().size() > 16384)
		return {};
	return QJsonObject{{"text", text}};
}
} // namespace soma
