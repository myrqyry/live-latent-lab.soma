#pragma once
#include <QJsonObject>
#include <QJsonArray>
#include <QString>
#include <functional>
#include <cmath>
namespace soma {
// Only metadata is model-facing. The closure owns the local frozen draft.
struct VisualAuthoring {
	QJsonObject catalog;
	QString token;
	std::function<QString(const QJsonObject &)> commit;
	bool available() const
	{
		return !token.isEmpty() && bool(commit) && catalog.value("target") == "v1" &&
		       !catalog.value("modes").toArray().isEmpty();
	}
};
inline bool valid_visual_watcher_value(const QJsonValue &value, const QJsonArray &modes)
{
	const auto o = value.toObject();
	const auto name = o.value("name").toString();
	if (!value.isObject() || o.size() != 5 || name.isEmpty() || name != name.trimmed() || name.size() > 64 ||
	    !o.value("mode").isString() || !modes.contains(o.value("mode")))
		return false;
	const auto mode = o.value("mode").toString();
	if (mode != "color" && mode != "pattern" && mode != "template" && mode != "search" && mode != "features")
		return false;
	for (auto c : name)
		if (c.category() == QChar::Other_Control || c.category() == QChar::Other_Format ||
		    c.category() == QChar::Separator_Line || c.category() == QChar::Separator_Paragraph)
			return false;
	auto integer = [&](const char *key, int lo, int hi) {
		const auto v = o.value(key);
		const double n = v.toDouble(-1);
		return v.isDouble() && std::isfinite(n) && std::floor(n) == n && n >= lo && n <= hi;
	};
	return integer("enter", 1, 100) && integer("leave", 0, 99) && integer("confirm", 2, 10) &&
	       o.value("leave").toInt() < o.value("enter").toInt();
}
inline QJsonObject visual_watcher_tool(const QJsonObject &catalog)
{
	auto number = [](int lo, int hi) {
		return QJsonObject{{"type", "integer"}, {"minimum", lo}, {"maximum", hi}};
	};
	QJsonObject value{{"type", "object"},
			  {"properties",
			   QJsonObject{{"name", QJsonObject{{"type", "string"}, {"minLength", 1}, {"maxLength", 64}}},
				       {"mode", QJsonObject{{"type", "string"}, {"enum", catalog.value("modes")}}},
				       {"enter", number(1, 100)},
				       {"leave", number(0, 99)},
				       {"confirm", number(2, 10)}}},
			  {"required", QJsonArray{"name", "mode", "enter", "leave", "confirm"}},
			  {"additionalProperties", false}};
	return {{"type", "function"},
		{"function",
		 QJsonObject{
			 {"name", "create_visual_watcher"},
			 {"description",
			  "Propose saving one disarmed watcher from the explicitly shared selected visual region. Choose a listed mode; color/pattern learn the frozen local ROI, template/search use the selected reference, features use already learned descriptors. Match/release are percentages (release lower); confirm is 2–10 distinct frames. Never arms or executes automation; no raw pixels are sent."},
			 {"parameters",
			  QJsonObject{{"type", "object"},
				      {"properties", QJsonObject{{"target", QJsonObject{{"type", "string"},
											{"enum", QJsonArray{"v1"}}}},
								 {"value", value}}},
				      {"required", QJsonArray{"target", "value"}},
				      {"additionalProperties", false}}}}}};
}
} // namespace soma
