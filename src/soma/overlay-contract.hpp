#pragma once
#include "overlay-options.hpp"
#include <QJsonDocument>
#include <QJsonArray>
#include <QJsonObject>
#include <QUrl>
#include <QUrlQuery>
#include <QRegularExpression>
#include <optional>
#include <cmath>
namespace soma {
struct OverlayDraft {
	QString view;
	QJsonObject settings;
};
inline QJsonArray overlay_options(const QString &view)
{
	QJsonArray rows;
	static const auto manifest = QJsonDocument::fromJson(overlayOptionsJson).array();
	for (const auto &v : manifest)
		if (v.toObject().value("view") == view)
			rows.append(v);
	return rows;
}
inline bool overlay_value(const QJsonObject &def, const QJsonValue &value)
{
	auto kind = def.value("kind").toString();
	if (kind == "toggle")
		return value.isBool();
	if (kind == "select")
		return value.isString() && def.value("choices").toArray().contains(value);
	if (kind != "range" || !value.isDouble())
		return false;
	auto n = value.toDouble(), step = def.value("step").toDouble(1);
	return std::isfinite(n) && n >= def.value("min").toDouble() && n <= def.value("max").toDouble() && step > 0 &&
	       std::abs(std::round(n / step) * step - n) <= 0.00001;
}
inline std::optional<OverlayDraft> overlay_draft(const QString &view, const QString &json, QString *error = nullptr)
{
	if (error)
		error->clear();
	const auto fail = [error](const QString &message) -> std::optional<OverlayDraft> {
		if (error)
			*error = message;
		return {};
	};
	if (view != "wall" && view != "chat")
		return fail("Unknown overlay view.");
	if (json.toUtf8().size() > 8192 || json.contains(QChar(0)))
		return fail("Settings exceed the 8192-byte limit or contain a null character.");
	QJsonParseError e;
	auto doc = QJsonDocument::fromJson(json.toUtf8(), &e);
	if (e.error != QJsonParseError::NoError)
		return fail(QString("JSON at byte %1: %2").arg(e.offset).arg(e.errorString()));
	if (!doc.isObject() || doc.object().size() > 60)
		return fail("Use a JSON object with at most 60 settings.");
	const auto options = overlay_options(view);
	const auto settings = doc.object();
	for (auto i = settings.begin(); i != settings.end(); ++i) {
		bool found = false;
		for (const auto &v : options) {
			auto def = v.toObject();
			if (def.value("key") != i.key())
				continue;
			found = true;
			if (!overlay_value(def, i.value())) {
				const auto kind = def.value("kind").toString();
				if (kind == "toggle")
					return fail(i.key() + ": expected true or false.");
				if (kind == "range")
					return fail(QString("%1: use %2–%3 in increments of %4.")
							    .arg(i.key())
							    .arg(def.value("min").toDouble())
							    .arg(def.value("max").toDouble())
							    .arg(def.value("step").toDouble()));
				QStringList choices;
				for (const auto &choice : def.value("choices").toArray())
					choices << choice.toString();
				return fail(i.key() + ": choose " + choices.join(", ") + ".");
			}
			break;
		}
		if (!found)
			return fail(i.key() + ": unsupported setting for this overlay.");
	}
	return OverlayDraft{view, settings};
}
inline QString overlay_url(const OverlayDraft &draft, bool hosted, const QString &platform, const QString &channel,
			   bool preview)
{
	if (!overlay_draft(draft.view, QString::fromUtf8(QJsonDocument(draft.settings).toJson(QJsonDocument::Compact))))
		return {};
	if (platform != "twitch" && platform != "kick")
		return {};
	auto room = channel.trimmed().toLower();
	if (room.startsWith('#'))
		room.remove(0, 1);
	if (!preview && !QRegularExpression(platform == "kick" ? "\\A[a-z0-9_-]{1,40}\\z" : "\\A[a-z0-9_]{1,25}\\z")
				 .match(room)
				 .hasMatch())
		return {};
	QUrl url((hosted ? QString("https://overlay-kit-myrqyry.vercel.app") : QString("http://127.0.0.1:5219")) + "/" +
		 draft.view + ".html");
	QUrlQuery query;
	for (const auto &v : overlay_options(draft.view)) {
		const auto def = v.toObject();
		const auto value = draft.settings.value(def.value("key").toString());
		if (value.isUndefined())
			continue;
		auto text = value.isBool()     ? (value.toBool() ? QString("1") : QString("0"))
			    : value.isDouble() ? QString::number(value.toDouble(), 'g', 15)
					       : value.toString();
		query.addQueryItem(def.value("query").toString(), text);
	}
	if (preview) {
		query.addQueryItem("preview", "1");
		query.addQueryItem("live", "0");
	} else {
		query.addQueryItem("channel", room);
		if (platform == "kick")
			query.addQueryItem("platform", "kick");
	}
	url.setQuery(query);
	return url.toString(QUrl::FullyEncoded);
}
// Studio imports explicit appearance options; it owns the preview renderer
// and its editor storage. This link carries no source/room selection.
inline QString overlay_studio_url(const OverlayDraft &draft, bool hosted)
{
	if (draft.settings.isEmpty())
		return {};
	QUrl url(overlay_url(draft, hosted, "twitch", "", true));
	if (url.isEmpty())
		return {};
	QUrlQuery q(url);
	q.removeAllQueryItems("preview");
	q.removeAllQueryItems("live");
	url.setPath("/");
	url.setQuery(q);
	return url.toString(QUrl::FullyEncoded);
}
// Existing URL is opaque except for recognized appearance fields. Preserve
// untouched query segments (including repeats and encoding) and fragments.
struct OverlayUrlParts {
	QString base, fragment, view;
	QStringList fields;
};
inline QString overlay_decode(QString value)
{
	value.replace('+', ' ');
	return QUrl::fromPercentEncoding(value.toUtf8());
}
inline QString overlay_field_key(const QString &field)
{
	return overlay_decode(field.section('=', 0, 0));
}
inline std::optional<OverlayUrlParts> overlay_url_parts(const QString &raw)
{
	if (raw.toUtf8().size() > 16384 || raw.contains(QChar(0)))
		return {};
	const QUrl url(raw, QUrl::StrictMode);
	if (!url.isValid() || !url.userInfo().isEmpty())
		return {};
	const bool local = url.scheme() == "http" && (url.host() == "127.0.0.1" || url.host() == "localhost") &&
			   url.port() == 5219;
	const bool hosted = url.scheme() == "https" && url.host() == "overlay-kit-myrqyry.vercel.app" &&
			    url.port(-1) == -1;
	const bool pages = url.scheme() == "https" && url.host() == "myrqyry.github.io" && url.port(-1) == -1;
	if (!local && !hosted && !pages)
		return {};
	const auto path = url.path(QUrl::FullyEncoded);
	const auto prefix = pages ? QString("/overlay-kit/") : QString("/");
	QString view;
	if (path == prefix + "chat.html")
		view = "chat";
	else if (path == prefix + "wall.html")
		view = "wall";
	else
		return {};
	const auto hash = raw.indexOf('#');
	const auto head = hash < 0 ? raw : raw.left(hash);
	const auto q = head.indexOf('?');
	OverlayUrlParts parts{q < 0 ? head : head.left(q), hash < 0 ? QString{} : raw.mid(hash), view, {}};
	if (q >= 0 && !head.mid(q + 1).isEmpty())
		parts.fields = head.mid(q + 1).split('&');
	if (parts.fields.size() > 256)
		return {};
	for (const auto &field : parts.fields) {
		auto key = overlay_field_key(field);
		if (key == "profile" || key == "profileMode" || key == "preview")
			return {};
	}
	return parts;
}
inline std::optional<OverlayDraft> read_overlay_url(const QString &raw)
{
	auto parts = overlay_url_parts(raw);
	if (!parts)
		return {};
	OverlayDraft draft{parts->view, {}};
	for (const auto &field : parts->fields) {
		const auto query = overlay_field_key(field);
		for (const auto &v : overlay_options(parts->view)) {
			auto def = v.toObject();
			if (def.value("query") != query)
				continue;
			const auto key = def.value("key").toString();
			if (draft.settings.contains(key))
				return {};
			const auto text = overlay_decode(field.section('=', 1));
			QJsonValue value;
			auto kind = def.value("kind").toString();
			if (kind == "toggle") {
				if (text == "1" || text == "true")
					value = true;
				else if (text == "0" || text == "false")
					value = false;
				else
					return {};
			} else if (kind == "range") {
				bool ok = false;
				auto number = text.toDouble(&ok);
				if (!ok || text.trimmed().isEmpty())
					return {};
				value = number;
			} else
				value = text;
			if (!overlay_value(def, value))
				return {};
			draft.settings[key] = value;
			break;
		}
	}
	return draft;
}
inline QString patch_overlay_url(const QString &raw, const OverlayDraft &patch)
{
	auto parts = overlay_url_parts(raw);
	auto current = read_overlay_url(raw);
	if (!parts || !current || patch.view != parts->view ||
	    !overlay_draft(patch.view, QString::fromUtf8(QJsonDocument(patch.settings).toJson(QJsonDocument::Compact))))
		return {};
	bool changed = false;
	for (const auto &v : overlay_options(patch.view)) {
		auto def = v.toObject();
		auto key = def.value("key").toString(), query = def.value("query").toString();
		auto value = patch.settings.value(key);
		if (value.isUndefined() || current->settings.value(key) == value)
			continue;
		changed = true;
		auto text = value.isBool()     ? (value.toBool() ? QString("1") : QString("0"))
			    : value.isDouble() ? QString::number(value.toDouble(), 'g', 15)
					       : value.toString();
		auto field = query + "=" + QString::fromLatin1(QUrl::toPercentEncoding(text));
		bool replaced = false;
		for (auto &old : parts->fields)
			if (overlay_field_key(old) == query) {
				old = field;
				replaced = true;
				break;
			}
		if (!replaced)
			parts->fields.append(field);
	}
	if (!changed)
		return raw;
	auto next =
		parts->base + (parts->fields.isEmpty() ? QString{} : "?" + parts->fields.join('&')) + parts->fragment;
	if (next.toUtf8().size() > 16384)
		return {};
	return next;
}
// Handoff only the supported appearance subset to the existing origin.
// Never pass an existing source's channel, unrecognized keys or fragment.
inline QString overlay_edit_studio_url(const QString &raw, const OverlayDraft &patch)
{
	auto next = patch_overlay_url(raw, patch);
	if (next.isEmpty())
		return {};
	auto merged = read_overlay_url(next);
	if (!merged)
		return {};
	auto appearance = overlay_studio_url(*merged, false);
	if (appearance.isEmpty())
		return {};
	QUrl studio(next);
	auto path = studio.path();
	studio.setPath(path.left(path.lastIndexOf('/') + 1));
	studio.setFragment(QString{});
	studio.setQuery(QUrlQuery(QUrl(appearance)));
	return studio.toString(QUrl::FullyEncoded);
}
} // namespace soma
