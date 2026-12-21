#pragma once
#include "construction-tools.hpp"
#include <obs.h>
#include <graphics/vec4.h>
#include <cmath>
#include <memory>
#include <optional>
#include <vector>

namespace soma {
inline QString construction_input_type(const char *base)
{
	if (!obs_initialized())
		return {};
	const char *latest = obs_get_latest_input_type_id(base);
	if (!latest)
		return {};
	const char *id = nullptr;
	for (size_t i = 0; obs_enum_input_types(i, &id); ++i)
		if (id && QString::fromUtf8(id) == QString::fromUtf8(latest))
			return QString::fromUtf8(id);
	return {};
}
inline QString construction_type(const QString &kind)
{
	if (kind == "color")
		return construction_input_type("color_source");
	if (kind == "browser")
		return construction_input_type("browser_source");
	if (kind == "streaming_media")
		return construction_input_type("streaming_media_youtube");

	if (kind == "text") {
		auto id = construction_input_type("text_gdiplus");
		return id.isEmpty() ? construction_input_type("text_ft2_source") : id;
	}
	return {};
}
inline QStringList construction_kinds()
{
	QStringList kinds{"existing"};
	for (const auto &kind : {QString("color"), QString("text"), QString("browser"), QString("streaming_media")})
		if (!construction_type(kind).isEmpty())
			kinds.append(kind);
	return kinds;
}
class SceneConstruction {
	using Source = std::unique_ptr<obs_source_t, decltype(&obs_source_release)>;
	using Scene = std::unique_ptr<obs_scene_t, decltype(&obs_scene_release)>;
	using Data = std::unique_ptr<obs_data_t, decltype(&obs_data_release)>;
	using Item = std::unique_ptr<obs_sceneitem_t, decltype(&obs_sceneitem_release)>;
	struct Layer {
		QJsonObject spec;
		QString identity; // Existing input UUID or new source type ID.
	};
	static Source byName(const QString &name)
	{
		return Source(obs_get_source_by_name(name.toUtf8().constData()), obs_source_release);
	}
	static Source byUuid(const QString &id)
	{
		return Source(obs_get_source_by_uuid(id.toUtf8().constData()), obs_source_release);
	}
	static bool live(obs_source_t *s, const QString &name)
	{
		return s && !obs_source_removed(s) && QString::fromUtf8(obs_source_get_name(s)) == name;
	}
	static bool existing(obs_source_t *s, const QString &name)
	{
		return live(s, name) && obs_source_get_type(s) == OBS_SOURCE_TYPE_INPUT;
	}
	static long long nativeColor(const QString &rgb)
	{
		const auto red = rgb.mid(1, 2).toUInt(nullptr, 16);
		const auto green = rgb.mid(3, 2).toUInt(nullptr, 16);
		const auto blue = rgb.mid(5, 2).toUInt(nullptr, 16);
		struct vec4 color;
		vec4_set(&color, red / 255.0f, green / 255.0f, blue / 255.0f, 1.0f);
		return qint64(vec4_to_rgba(&color));
	}
	static bool settingsMatch(obs_source_t *source, const Layer &layer)
	{
		const auto kind = layer.spec.value("kind").toString();
		if (kind == "existing")
			return true;
		Data settings(obs_source_get_settings(source), obs_data_release);
		if (!settings)
			return false;
		if (kind == "color")
			return obs_data_get_int(settings.get(), "width") == layer.spec.value("width").toInt() &&
			       obs_data_get_int(settings.get(), "height") == layer.spec.value("height").toInt() &&
			       obs_data_get_int(settings.get(), "color") ==
				       nativeColor(layer.spec.value("color").toString());
		if (kind == "streaming_media")
			return QString::fromUtf8(obs_data_get_string(settings.get(), "url")) ==
				       youtube_video_url(layer.spec.value("url").toString()) &&
			       !obs_data_get_bool(settings.get(), "remote_requests");
		if (kind == "browser")
			return QString::fromUtf8(obs_data_get_string(settings.get(), "url")) ==
				       browser_layer_url(layer.spec.value("url").toString()) &&
			       !obs_data_get_bool(settings.get(), "is_local_file") &&
			       obs_data_get_int(settings.get(), "width") == layer.spec.value("width").toInt() &&
			       obs_data_get_int(settings.get(), "height") == layer.spec.value("height").toInt();
		Data font(obs_data_get_obj(settings.get(), "font"), obs_data_release);
		return font &&
		       QString::fromUtf8(obs_data_get_string(settings.get(), "text")) ==
			       layer.spec.value("text").toString() &&
		       obs_data_get_int(font.get(), "size") == layer.spec.value("font_size").toInt();
	}

public:
	static std::optional<SceneConstruction> prepare(const QString &op, const QString &ownerUuid,
							const QString &ownerName, const QString &collection,
							const QJsonValue &value)
	{
		if (!obs_initialized() || collection.isEmpty() || !valid_construction(op, value, construction_kinds()))
			return {};
		SceneConstruction plan;
		plan.create_ = op == "create_scene";
		plan.collection_ = collection;
		plan.owner_ = ownerUuid;
		plan.name_ = plan.create_ ? value.toObject().value("name").toString() : ownerName;
		for (const auto &v : value.toObject().value("layers").toArray()) {
			const auto spec = v.toObject();
			const auto kind = spec.value("kind").toString(), name = spec.value("name").toString();
			QString identity;
			if (kind == "existing") {
				auto source = byName(name);
				if (!existing(source.get(), name))
					return {};
				identity = QString::fromUtf8(obs_source_get_uuid(source.get()));
			} else
				identity = construction_type(kind);
			if (identity.isEmpty())
				return {};
			plan.layers_.push_back({spec, identity});
		}
		if (!plan.matches(collection))
			return {};
		return plan;
	}
	bool matches(const QString &collection) const
	{
		if (!obs_initialized() || collection_ != collection)
			return false;
		if (create_) {
			if (byName(name_))
				return false;
		} else {
			auto owner = byUuid(owner_);
			if (!live(owner.get(), name_) || !obs_scene_from_source(owner.get()))
				return false;
		}
		for (const auto &l : layers_) {
			const auto name = l.spec.value("name").toString(), kind = l.spec.value("kind").toString();
			if (kind == "existing") {
				auto source = byUuid(l.identity);
				if (!existing(source.get(), name))
					return false;
			} else if (byName(name) || construction_type(kind) != l.identity)
				return false;
		}
		return true;
	}
	QString description() const
	{
		QStringList lines{(create_ ? "Create scene: " : "Add layers to scene: ") + name_};
		for (const auto &l : layers_) {
			const auto &o = l.spec;
			const auto kind = o.value("kind").toString();
			auto line = QString("%1 · %2 at (%3, %4)")
					    .arg(kind, o.value("name").toString())
					    .arg(o.value("x").toInt())
					    .arg(o.value("y").toInt());
			if (o.contains("scale"))
				line += QString(" · scale %1").arg(o.value("scale").toDouble());
			if (kind == "color")
				line += QString(" · %1 × %2 · %3")
						.arg(o.value("width").toInt())
						.arg(o.value("height").toInt())
						.arg(o.value("color").toString());
			if (kind == "text")
				line += QString(" · %1 px\n%2")
						.arg(o.value("font_size").toInt())
						.arg(o.value("text").toString());
			if (kind == "browser")
				line += " · Browser Source\n" + browser_layer_url(o.value("url").toString());
			if (kind == "streaming_media")
				line += " · Streaming Media Source\n" + youtube_video_url(o.value("url").toString());
			lines.append(line);
		}
		if (create_)
			lines.append("Program scene stays unchanged.");
		return lines.join('\n');
	}
	QString apply(const QString &collection) const
	{
		if (!matches(collection))
			return "stale";
		// Keep all references until placement/readback completes. Only objects
		// created by this invocation are eligible for failure cleanup.
		Scene created(nullptr, obs_scene_release);
		Source owner(nullptr, obs_source_release);
		if (create_)
			created.reset(obs_scene_create(name_.toUtf8().constData()));
		else
			owner = byUuid(owner_);
		auto *scene = create_ ? created.get() : (owner ? obs_scene_from_source(owner.get()) : nullptr);
		if (!scene)
			return "OBS refused scene creation";
		std::vector<Source> sources;
		std::vector<bool> fresh;
		std::vector<Item> items;
		auto rollback = [&] {
			for (auto &item : items)
				if (item)
					obs_sceneitem_remove(item.get());
			for (size_t i = 0; i < sources.size(); ++i)
				if (fresh[i] && sources[i])
					obs_source_remove(sources[i].get());
			if (created)
				obs_source_remove(obs_scene_get_source(created.get()));
			return QString("Construction failed; newly added layers removed.");
		};
		for (const auto &l : layers_) {
			const auto kind = l.spec.value("kind").toString(), name = l.spec.value("name").toString();
			Source source(nullptr, obs_source_release);
			if (kind == "existing")
				source = byUuid(l.identity);
			else {
				Data settings(obs_data_create(), obs_data_release);
				if (kind == "color") {
					obs_data_set_int(settings.get(), "color",
							 nativeColor(l.spec.value("color").toString()));
					obs_data_set_int(settings.get(), "width", l.spec.value("width").toInt());
					obs_data_set_int(settings.get(), "height", l.spec.value("height").toInt());
				} else if (kind == "browser") {
					obs_data_set_string(
						settings.get(), "url",
						browser_layer_url(l.spec.value("url").toString()).toUtf8().constData());
					obs_data_set_bool(settings.get(), "is_local_file", false);
					obs_data_set_bool(settings.get(), "shutdown", true);
					obs_data_set_int(settings.get(), "width", l.spec.value("width").toInt());
					obs_data_set_int(settings.get(), "height", l.spec.value("height").toInt());
				} else if (kind == "streaming_media") {
					obs_data_set_string(
						settings.get(), "url",
						youtube_video_url(l.spec.value("url").toString()).toUtf8().constData());
					obs_data_set_bool(settings.get(), "remote_requests", false);
				} else {
					Data defaults(obs_get_source_defaults(l.identity.toUtf8().constData()),
						      obs_data_release);
					Data font(defaults ? obs_data_get_obj(defaults.get(), "font") : nullptr,
						  obs_data_release);
					if (!font)
						font.reset(obs_data_create());
					if (!*obs_data_get_string(font.get(), "face")) {
#ifdef _WIN32
						obs_data_set_string(font.get(), "face", "Arial");
#else
						obs_data_set_string(font.get(), "face", "DejaVu Sans");
#endif
					}
					obs_data_set_int(font.get(), "size", l.spec.value("font_size").toInt());
					obs_data_set_obj(settings.get(), "font", font.get());
					obs_data_set_string(settings.get(), "text",
							    l.spec.value("text").toString().toUtf8().constData());
				}
				source.reset(obs_source_create(l.identity.toUtf8().constData(),
							       name.toUtf8().constData(), settings.get(), nullptr));
			}
			fresh.push_back(kind != "existing");
			sources.push_back(std::move(source));
			auto *src = sources.back().get();
			if (!existing(src, name) || !settingsMatch(src, l))
				return rollback();
			auto *item = obs_scene_add(scene, src);
			if (!item)
				return rollback();
			obs_sceneitem_addref(item);
			items.emplace_back(item, obs_sceneitem_release);
			obs_transform_info info{};
			obs_sceneitem_get_info2(item, &info);
			info.pos.x = l.spec.value("x").toInt();
			info.pos.y = l.spec.value("y").toInt();
			info.alignment = OBS_ALIGN_LEFT | OBS_ALIGN_TOP;
			const float scale = l.spec.value("scale").toDouble(1);
			info.scale.x = scale;
			info.scale.y = scale;
			obs_sceneitem_set_info2(item, &info);
			obs_transform_info actual{};
			obs_sceneitem_get_info2(item, &actual);
			if (obs_sceneitem_get_source(item) != src || obs_sceneitem_get_scene(item) != scene ||
			    actual.pos.x != info.pos.x || actual.pos.y != info.pos.y ||
			    actual.alignment != info.alignment || std::abs(actual.scale.x - scale) > 1e-6 ||
			    std::abs(actual.scale.y - scale) > 1e-6 || !obs_sceneitem_visible(item))
				return rollback();
		}
		if (!live(obs_scene_get_source(scene), name_))
			return rollback();
		return "verified";
	}

private:
	bool create_ = false;
	QString name_, owner_, collection_;
	std::vector<Layer> layers_;
};
} // namespace soma
