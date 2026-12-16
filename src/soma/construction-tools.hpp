#pragma once
#include <QJsonArray>
#include <QJsonObject>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QStringList>
#include <QUrl>
#include <QUrlQuery>
#include <cmath>

namespace soma {
inline QStringList construction_tool_names()
{
	return {"create_scene", "add_scene_layers"};
}
inline bool construction_name(const QString &name)
{
	if (name.isEmpty() || name.trimmed() != name || name.toUtf8().size() > 128)
		return false;
	for (const auto c : name)
		if (c.category() == QChar::Other_Control || c.category() == QChar::Other_Format ||
		    c.category() == QChar::Separator_Line || c.category() == QChar::Separator_Paragraph)
			return false;
	return true;
}
inline bool construction_number(const QJsonValue &v, double min, double max, bool integer = true)
{
	const auto n = v.toDouble();
	return v.isDouble() && std::isfinite(n) && n >= min && n <= max && (!integer || std::floor(n) == n);
}
inline bool public_https_url(const QString &raw)
{
	if (raw.size() > 2048 || raw.contains(QChar(0)) || raw.contains('\n') || raw.contains('\r') ||
	    raw.contains('\\'))
		return false;
	const QUrl url(raw, QUrl::StrictMode);
	const auto host = url.host().toLower();
	static const QRegularExpression domain(R"(^[a-z0-9](?:[a-z0-9.-]*[a-z0-9])?\.[a-z][a-z0-9-]*$)");
	return url.isValid() && url.scheme() == "https" && url.userInfo().isEmpty() &&
	       (url.port() == -1 || url.port() == 443) && domain.match(host).hasMatch() && !host.endsWith(".local") &&
	       !host.endsWith(".localhost") && !host.endsWith(".internal") && !host.endsWith(".test") &&
	       !host.endsWith(".home") && !host.endsWith(".lan");
}
inline QString youtube_video_url(const QString &raw)
{
	if (!public_https_url(raw))
		return {};
	const QUrl url(raw, QUrl::StrictMode);
	const auto host = url.host().toLower(), path = url.path();
	QString id;
	if (host == "youtu.be")
		id = path.mid(1);
	else if (QStringList{"youtube.com", "www.youtube.com", "m.youtube.com", "youtube-nocookie.com",
			     "www.youtube-nocookie.com"}
			 .contains(host)) {
		if (path == "/watch")
			id = QUrlQuery(url).queryItemValue("v");
		else
			for (const auto &prefix : {QString("/embed/"), QString("/shorts/"), QString("/live/")})
				if (path.startsWith(prefix))
					id = path.mid(prefix.size());
	}
	static const QRegularExpression token("^[A-Za-z0-9_-]{11}$");
	return token.match(id).hasMatch() ? "https://www.youtube.com/watch?v=" + id : QString{};
}
inline QString browser_layer_url(const QString &raw)
{
	const auto video = youtube_video_url(raw);
	if (!video.isEmpty())
		return "https://www.youtube.com/embed/" + video.right(11) + "?autoplay=1";
	return public_https_url(raw) ? raw : QString{};
}
inline bool valid_construction(const QString &op, const QJsonValue &value,
			       const QStringList &kinds = {"color", "text", "existing"})
{
	if (!construction_tool_names().contains(op) || !value.isObject())
		return false;
	const auto o = value.toObject();
	const bool create = op == "create_scene";
	if (o.size() != (create ? 2 : 1) || !o.value("layers").isArray() ||
	    (create && !construction_name(o.value("name").toString())))
		return false;
	const auto layers = o.value("layers").toArray();
	if (layers.size() > 4 || (!create && layers.isEmpty()))
		return false;
	QStringList names;
	if (create)
		names.append(o.value("name").toString());
	for (const auto &v : layers) {
		const auto l = v.toObject();
		const auto kind = l.value("kind").toString(), name = l.value("name").toString();
		if (!v.isObject() || !kinds.contains(kind) || !construction_name(name) ||
		    !construction_number(l.value("x"), -32768, 32768) ||
		    !construction_number(l.value("y"), -32768, 32768) ||
		    (l.contains("scale") && !construction_number(l.value("scale"), .01, 8, false)))
			return false;
		const int base = 4 + (l.contains("scale") ? 1 : 0);
		if (kind == "color") {
			static const QRegularExpression rgb("^#[0-9A-Fa-f]{6}$");
			if (l.size() != base + 3 || !rgb.match(l.value("color").toString()).hasMatch() ||
			    !construction_number(l.value("width"), 1, 8192) ||
			    !construction_number(l.value("height"), 1, 8192))
				return false;
		} else if (kind == "text") {
			const auto text = l.value("text").toString();
			if (l.size() != base + 2 || text.trimmed().isEmpty() || text.contains(QChar(0)) ||
			    text.toUtf8().size() > 1024 || !construction_number(l.value("font_size"), 8, 256))
				return false;
		} else if (kind == "browser") {
			if (l.size() != base + 3 || browser_layer_url(l.value("url").toString()).isEmpty() ||
			    !construction_number(l.value("width"), 16, 4096) ||
			    !construction_number(l.value("height"), 16, 4096))
				return false;
		} else if (kind == "streaming_media") {
			if (l.size() != base + 1 || youtube_video_url(l.value("url").toString()).isEmpty())
				return false;
		} else if (kind == "existing") {
			if (l.size() != base)
				return false;
		} else
			return false;
		if (names.contains(name))
			return false;
		names.append(name);
	}
	return QJsonDocument(o).toJson(QJsonDocument::Compact).size() <= 3600;
}
inline QJsonArray construction_tool_schema(int scenes, const QStringList &kinds)
{
	QJsonArray tools;
	QJsonArray types;
	for (const auto &kind : kinds)
		types.append(kind);
	const auto integer = [](int min, int max) {
		return QJsonObject{{"type", "integer"}, {"minimum", min}, {"maximum", max}};
	};
	const QJsonObject name{{"type", "string"}, {"maxLength", 128}};
	const QJsonObject layer{
		{"type", "object"},
		{"additionalProperties", false},
		{"required", QJsonArray{"kind", "name", "x", "y"}},
		{"properties",
		 QJsonObject{{"kind", QJsonObject{{"type", "string"}, {"enum", types}}},
			     {"name", name},
			     {"x", integer(-32768, 32768)},
			     {"y", integer(-32768, 32768)},
			     {"scale", QJsonObject{{"type", "number"}, {"minimum", .01}, {"maximum", 8}}},
			     {"color",
			      QJsonObject{{"type", "string"}, {"description", "Hex RGB #RRGGBB, required for color."}}},
			     {"width", integer(1, 8192)},
			     {"height", integer(1, 8192)},
			     {"text", QJsonObject{{"type", "string"}, {"maxLength", 1024}}},
			     {"font_size", integer(8, 256)},
			     {"url", QJsonObject{{"type", "string"}, {"maxLength", 2048}}}}}};
	auto add = [&](const QString &op, const QString &description, const QJsonArray &targets, bool create) {
		QJsonObject properties{{"layers", QJsonObject{{"type", "array"},
							      {"items", layer},
							      {"maxItems", 4},
							      {"minItems", create ? 0 : 1}}}};
		QJsonArray required{"layers"};
		if (create) {
			properties["name"] = name;
			required.append("name");
		}
		tools.append(QJsonObject{
			{"type", "function"},
			{"function",
			 QJsonObject{
				 {"name", op},
				 {"description", description},
				 {"parameters",
				  QJsonObject{
					  {"type", "object"},
					  {"additionalProperties", false},
					  {"required", QJsonArray{"target", "value"}},
					  {"properties",
					   QJsonObject{{"target", QJsonObject{{"type", "string"}, {"enum", targets}}},
						       {"value", QJsonObject{{"type", "object"},
									     {"additionalProperties", false},
									     {"required", required},
									     {"properties", properties}}}}}}}}}});
	};
	const QString instructions =
		" Layers are ordered bottom to top, coordinates are absolute canvas pixels from top-left. Up to four. color requires color,width,height; text requires text,font_size; existing requires exact existing public source name, reuses its settings. Every layer requires kind,name,x,y; optional uniform scale. New source names must be unique. No local files or arbitrary plugins. If browser is listed, it accepts HTTPS url,width,height (YouTube links become embed URLs; search pages are not a selected video). If streaming_media is listed, use it preferentially for an exact YouTube video URL, with url only. Respect an explicit Browser Source choice. Never invent video IDs; if no exact URL is known, use search_youtube when available; otherwise ask for a link or offer a Browser Source YouTube search page. Call construction alone, not combined with other mutations.";
	add("create_scene",
	    "Build a new OBS scene with the specified name and layers without switching program." + instructions,
	    {"collection"}, true);
	if (scenes > 0 && scenes <= 64 && !kinds.isEmpty()) {
		QJsonArray targets;
		for (int i = 1; i <= scenes; ++i)
			targets.append("s" + QString::number(i));
		add("add_scene_layers", "Add new or existing source layers to the listed scene." + instructions,
		    targets, false);
	}
	return tools;
}
} // namespace soma
