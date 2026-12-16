#pragma once
#include "registered-filter-tools.hpp"
#include "plugin-properties.hpp"
#include <obs.h>

namespace soma {
inline bool registered_filter_compatible(uint32_t source, uint32_t filter)
{
	if (filter & (OBS_SOURCE_DEPRECATED | OBS_SOURCE_CAP_DISABLED))
		return false;
	const bool audio = source & OBS_SOURCE_AUDIO, video = source & OBS_SOURCE_VIDEO,
		   async = source & OBS_SOURCE_ASYNC;
	const bool fa = filter & OBS_SOURCE_AUDIO, fv = filter & OBS_SOURCE_VIDEO, fs = filter & OBS_SOURCE_ASYNC;
	// Mirror the native OBS asynchronous/effect filter compatibility rules,
	// additionally require video for effect filters.
	if (fa || fs)
		return !(fv && !video) && (audio || async) && (!fa || audio) && (async || fa);
	return video;
}
inline bool registered_filter_type(const QString &type, uint32_t flags)
{
	const char *id = nullptr;
	for (size_t i = 0; obs_enum_filter_types(i, &id); ++i)
		if (id && QString::fromUtf8(id) == type)
			return registered_filter_compatible(flags, obs_get_source_output_flags(id));
	return false;
}
class RegisteredFilter {
public:
	static std::optional<RegisteredFilter> prepare(PluginPropertyTarget target, const QString &collection,
						       const QJsonValue &value)
	{
		const auto o = value.toObject();
		if (collection.isEmpty() || target.filter ||
		    !valid_registered_filter(value, QJsonArray{o.value("type")}))
			return {};
		RegisteredFilter p;
		p.target_ = std::move(target);
		p.collection_ = collection;
		p.type_ = o.value("type").toString();
		p.name_ = o.value("name").toString();
		if (!p.matches(collection))
			return {};
		return p;
	}
	bool matches(const QString &collection) const
	{
		if (collection != collection_)
			return false;
		auto src = property_source(target_);
		if (!src || !registered_filter_type(type_, obs_source_get_output_flags(src.get())))
			return false;
		PluginSource conflict(obs_source_get_filter_by_name(src.get(), name_.toUtf8().constData()),
				      obs_source_release);
		return !conflict;
	}
	QString description() const
	{
		return QString("Add %1 (%2) as %3 to %4 using native default settings. Affects every placement of this input.")
			.arg(QString::fromUtf8(obs_source_get_display_name(type_.toUtf8().constData())), type_, name_,
			     target_.name);
	}
	QString apply(const QString &collection) const
	{
		if (!matches(collection))
			return "stale";
		auto src = property_source(target_);
		if (!src)
			return "stale";
		PluginSource filter(obs_source_create(type_.toUtf8().constData(), name_.toUtf8().constData(), nullptr,
						      nullptr),
				    obs_source_release);
		if (!filter || obs_source_get_type(filter.get()) != OBS_SOURCE_TYPE_FILTER ||
		    QString::fromUtf8(obs_source_get_id(filter.get())) != type_)
			return "OBS refused filter creation";
		obs_source_filter_add(src.get(), filter.get());
		PluginSource actual(obs_source_get_filter_by_name(src.get(), name_.toUtf8().constData()),
				    obs_source_release);
		if (actual.get() == filter.get() && obs_filter_get_parent(filter.get()) == src.get())
			return "verified";
		if (obs_filter_get_parent(filter.get()) == src.get())
			obs_source_filter_remove(src.get(), filter.get());
		return "Filter attachment not verified";
	}

private:
	PluginPropertyTarget target_;
	QString collection_, type_, name_;
};
} // namespace soma
