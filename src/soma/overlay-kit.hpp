#pragma once
#include "obs-actions.hpp"
#include "overlay-contract.hpp"
#include <QUrl>
#include <QUrlQuery>
#include <QRegularExpression>
#include <memory>
namespace soma {
inline bool overlay_browser_available()
{
	const char *id = nullptr;
	for (size_t i = 0; obs_enum_input_types(i, &id); ++i)
		if (QString::fromUtf8(id) == "browser_source")
			return true;
	return false;
}
inline QString install_overlay(const OverlayDraft &draft, bool hosted, const QString &platform, const QString &channel,
			       const SceneTarget &destination)
{
	const auto url = overlay_url(draft, hosted, platform, channel, false);
	if (url.isEmpty())
		return "Invalid overlay or explicit channel required.";
	if (!overlay_browser_available())
		return "Browser Source unavailable.";
	using Source = std::unique_ptr<obs_source_t, decltype(&obs_source_release)>;
	Source target(obs_get_source_by_uuid(destination.uuid.toUtf8().constData()), obs_source_release);
	if (!target || obs_source_removed(target.get()) ||
	    QString::fromUtf8(obs_source_get_name(target.get())) != destination.name ||
	    !obs_scene_from_source(target.get()))
		return "Destination changed.";
	const auto name = draft.view == "wall" ? "Overlay Kit Emote Wall" : "Overlay Kit Chat";
	Source existing(obs_get_source_by_name(name), obs_source_release);
	if (existing)
		return "Source name already exists; not overwritten.";
	auto *settings = obs_data_create();
	obs_data_set_string(settings, "url", url.toUtf8().constData());
	obs_data_set_int(settings, "width", 1920);
	obs_data_set_int(settings, "height", 1080);
	obs_data_set_bool(settings, "is_local_file", false);
	obs_data_set_bool(settings, "shutdown", true);
	Source created(obs_source_create("browser_source", name, settings, nullptr), obs_source_release);
	obs_data_release(settings);
	if (!created)
		return "Source creation failed.";
	auto *scene = obs_scene_from_source(target.get());
	auto *item = obs_scene_add(scene, created.get());
	if (!item) {
		obs_source_remove(created.get());
		return "Scene placement failed.";
	}
	auto *read = obs_source_get_settings(created.get());
	const bool verified = QString::fromUtf8(obs_source_get_name(created.get())) == name &&
			      QString::fromUtf8(obs_data_get_string(read, "url")) == url &&
			      obs_data_get_int(read, "width") == 1920 && obs_data_get_int(read, "height") == 1080 &&
			      obs_sceneitem_get_source(item) == created.get();
	obs_data_release(read);
	return verified ? "verified" : "Submitted; readback not verified.";
}
struct OverlayTarget {
	QString uuid, name, url;
	OverlayDraft draft;
};
inline std::optional<OverlayTarget> overlay_target(obs_source_t *source)
{
	if (!source || obs_source_removed(source) || obs_source_get_type(source) != OBS_SOURCE_TYPE_INPUT ||
	    QString::fromUtf8(obs_source_get_unversioned_id(source)) != "browser_source")
		return {};
	auto *data = obs_source_get_settings(source);
	const bool file = obs_data_get_bool(data, "is_local_file");
	const auto raw = QString::fromUtf8(obs_data_get_string(data, "url"));
	obs_data_release(data);
	if (file)
		return {};
	auto draft = read_overlay_url(raw);
	if (!draft)
		return {};
	auto uuid = QString::fromUtf8(obs_source_get_uuid(source)),
	     name = QString::fromUtf8(obs_source_get_name(source));
	if (uuid.isEmpty() || uuid.size() > 64 || name.isEmpty() || name.size() > 256)
		return {};
	return OverlayTarget{uuid, name, raw, *draft};
}
inline QVector<OverlayTarget> overlay_targets()
{
	if (!obs_initialized())
		return {};
	struct Scan {
		QVector<OverlayTarget> rows;
		size_t visited = 0;
	};
	Scan scan;
	obs_enum_sources(
		[](void *data, obs_source_t *source) {
			auto &scan = *static_cast<Scan *>(data);
			auto &rows = scan.rows;
			++scan.visited;
			if (auto target = overlay_target(source))
				rows.append(*target);
			return rows.size() < 64 && scan.visited < 512;
		},
		&scan);
	return scan.rows;
}
inline QString update_overlay(const OverlayTarget &expected, const OverlayDraft &patch)
{
	// Enumerate public sources again, not a name-only or private lookup.
	struct Lookup {
		const OverlayTarget &expected;
		obs_source_t *found = nullptr;
	};
	Lookup lookup{expected};
	obs_enum_sources(
		[](void *data, obs_source_t *source) {
			auto &l = *static_cast<Lookup *>(data);
			if (QString::fromUtf8(obs_source_get_uuid(source)) != l.expected.uuid)
				return true;
			auto target = overlay_target(source);
			if (target && target->name == l.expected.name && target->url == l.expected.url)
				l.found = obs_source_get_ref(source);
			return false;
		},
		&lookup);
	using Source = std::unique_ptr<obs_source_t, decltype(&obs_source_release)>;
	Source source(lookup.found, obs_source_release);
	if (!source)
		return "Source changed; reload.";
	const auto next = patch_overlay_url(expected.url, patch);
	if (next.isEmpty())
		return "Invalid appearance patch.";
	if (next == expected.url)
		return "No appearance changes.";
	auto *delta = obs_data_create();
	obs_data_set_string(delta, "url", next.toUtf8().constData());
	obs_source_update(source.get(), delta);
	obs_data_release(delta);
	auto after = overlay_target(source.get());
	return after && after->uuid == expected.uuid && after->name == expected.name && after->url == next
		       ? "verified"
		       : "Submitted; readback not verified.";
}
inline QString overlay_prompt(const QString &view, const QString &question, const OverlayDraft &prior)
{
	if (view != prior.view || question.trimmed().isEmpty() || question.toUtf8().size() > 1024)
		return {};
	QString rules;
	for (const auto &v : overlay_options(view)) {
		auto d = v.toObject();
		auto k = d.value("kind").toString();
		QString rule;
		if (k == "toggle")
			rule = "boolean";
		else if (k == "select") {
			QStringList choices;
			for (const auto &c : d.value("choices").toArray())
				choices.append(c.toString());
			rule = choices.join("|");
		} else
			rule = QString("%1..%2 step %3")
				       .arg(d.value("min").toDouble())
				       .arg(d.value("max").toDouble())
				       .arg(d.value("step").toDouble(1));
		rules += d.value("key").toString() + ": " + rule + "\n";
	}
	return "Design an Overlay Kit " + view +
	       " appearance. Return only a flat JSON object of changed settings. Use only these exact keys and values, no URLs, channels, HTML, CSS or extra prose.\n" +
	       rules +
	       "Current settings: " + QString::fromUtf8(QJsonDocument(prior.settings).toJson(QJsonDocument::Compact)) +
	       "\nUser request: " + question;
}
} // namespace soma
