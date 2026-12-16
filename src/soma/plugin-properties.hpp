#pragma once
#include <obs.h>
#include "property-tools.hpp"
#include "action-outcome.hpp"
#include <QJsonArray>
#include <QJsonObject>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QSet>
#include <memory>
#include <optional>
#include <cmath>

namespace soma {
inline QString property_color_string(quint32 value, bool alpha)
{
	const auto rgb = ((value & 255) << 16) | (value & 0xff00) | ((value >> 16) & 255);
	auto result = QString("#%1").arg(rgb, 6, 16, QChar('0'));
	if (alpha)
		result += QString("%1").arg(value >> 24, 2, 16, QChar('0'));
	return result.toUpper();
}
inline quint32 property_native_color(const QString &s, quint32 previous)
{
	const auto rgb = s.mid(1, 6).toUInt(nullptr, 16);
	const auto alpha = s.size() == 9 ? s.mid(7, 2).toUInt(nullptr, 16) : (previous >> 24);
	return (alpha << 24) | ((rgb & 255) << 16) | (rgb & 0xff00) | ((rgb >> 16) & 255);
}
// Closed string choices can name a mode or another OBS source, but
// don't expose filesystem/URL/device identifiers as generic settings.
inline bool property_choice_string(const QString &value)
{
	if (value.toUtf8().size() > 128)
		return false;
	static const QRegularExpression allowed(R"(^[\p{L}\p{N} _().+-]*$)");
	return allowed.match(value).hasMatch();
}
inline bool property_accepts(const QJsonObject &row, const QJsonValue &value)
{
	if (!property_wire_value(value))
		return false;
	const auto type = row.value("type").toString();
	if (type == "boolean")
		return value.isBool();
	if (type == "color" || type == "color_alpha") {
		static const QRegularExpression rgb("^#[0-9A-F]{6}$"), rgba("^#[0-9A-F]{8}$");
		return value.isString() && (type == "color" ? rgb : rgba).match(value.toString()).hasMatch();
	}
	if (type == "text")
		return value.isString() && editable_property_text(value.toString());

	if (type == "choice") {
		for (const auto &v : row.value("choices").toArray())
			if (v.toObject().value("value") == value)
				return true;
		return false;
	}
	if (!value.isDouble() || !row.value("min").isDouble() || !row.value("max").isDouble())
		return false;
	const auto n = value.toDouble();
	return (type == "number" || (type == "integer" && std::floor(n) == n)) && n >= row.value("min").toDouble() &&
	       n <= row.value("max").toDouble();
}
inline QJsonValue property_read_value(obs_data_t *settings, const QByteArray &key, QString type)
{
	const auto *name = key.constData();
	if (type == "boolean")
		return obs_data_get_bool(settings, name);
	if (type == "color" || type == "color_alpha")
		return property_color_string(quint32(obs_data_get_int(settings, name)), type == "color_alpha");
	if (type == "text" || type == "string")
		return QString::fromUtf8(obs_data_get_string(settings, name));

	if (type == "integer")
		return double(obs_data_get_int(settings, name));
	return obs_data_get_double(settings, name);
}
inline void scalar_properties(obs_properties_t *props, obs_data_t *settings, QJsonArray &rows, QSet<QString> &seen,
			      bool &truncated, const QString &sourceType, int depth = 0)
{
	if (!props)
		return;
	if (depth > 4) {
		truncated = true;
		return;
	}
	for (auto *p = obs_properties_first(props); p; obs_property_next(&p)) {
		if (rows.size() >= 32) {
			truncated = true;
			return;
		}
		if (!obs_property_visible(p) || !obs_property_enabled(p))
			continue;
		const auto key = QString::fromUtf8(obs_property_name(p));
		const auto label = QString::fromUtf8(obs_property_description(p));
		static const QRegularExpression sensitive(
			"password|secret|token|credential|api.?key|auth|cookie|session.?id",
			QRegularExpression::CaseInsensitiveOption);
		if (sensitive.match(key + " " + label).hasMatch())
			continue;
		const auto type = obs_property_get_type(p);
		if (type == OBS_PROPERTY_GROUP) {
			if (obs_property_group_type(p) == OBS_GROUP_NORMAL ||
			    obs_data_get_bool(settings, key.toUtf8().constData()))
				scalar_properties(obs_property_group_content(p), settings, rows, seen, truncated,
						  sourceType, depth + 1);
			continue;
		}
		static const QRegularExpression keyPattern("^[A-Za-z0-9_.-]{1,128}$");
		if (!keyPattern.match(key).hasMatch() || seen.contains(key))
			continue;
		QJsonObject row{{"key", key}, {"label", label.left(180)}};
		QString storage;
		if (type == OBS_PROPERTY_BOOL) {
			row["type"] = "boolean";
			storage = "boolean";
		} else if (type == OBS_PROPERTY_INT) {
			row["type"] = "integer";
			storage = "integer";
			row["min"] = obs_property_int_min(p);
			row["max"] = obs_property_int_max(p);
			row["step"] = obs_property_int_step(p);
		} else if (type == OBS_PROPERTY_FLOAT) {
			row["type"] = "number";
			storage = "number";
			const auto min = obs_property_float_min(p), max = obs_property_float_max(p),
				   step = obs_property_float_step(p);
			if (!std::isfinite(min) || !std::isfinite(max) || !std::isfinite(step))
				continue;
			row["min"] = min;
			row["max"] = max;
			row["step"] = step;
		} else if (type == OBS_PROPERTY_COLOR || type == OBS_PROPERTY_COLOR_ALPHA) {
			storage = type == OBS_PROPERTY_COLOR ? "color" : "color_alpha";
			row["type"] = storage;
		} else if (type == OBS_PROPERTY_TEXT && key == "text" &&
			   (sourceType == "text_ft2_source" || sourceType == "text_gdiplus") &&
			   (obs_property_text_type(p) == OBS_TEXT_MULTILINE ||
			    obs_property_text_type(p) == OBS_TEXT_DEFAULT)) {
			// Only native rendered text, not arbitrary plugin strings, code, paths or credentials.
			if (obs_data_get_bool(settings, "from_file") || obs_data_get_bool(settings, "read_from_file"))
				continue;
			storage = "text";
			row["type"] = storage;
		} else if (type == OBS_PROPERTY_LIST) {
			const auto format = obs_property_list_format(p);
			storage = format == OBS_COMBO_FORMAT_INT      ? "integer"
				  : format == OBS_COMBO_FORMAT_FLOAT  ? "number"
				  : format == OBS_COMBO_FORMAT_BOOL   ? "boolean"
				  : format == OBS_COMBO_FORMAT_STRING ? "string"
								      : QString{};
			if (storage == "string") {
				static const QRegularExpression privateChoice(
					"file|path|url|address|device|serial",
					QRegularExpression::CaseInsensitiveOption);
				if (obs_property_list_type(p) == OBS_COMBO_TYPE_EDITABLE ||
				    privateChoice.match(key + " " + label).hasMatch())
					continue;
			}
			const auto count = obs_property_list_item_count(p);
			if (storage.isEmpty() || count > 32)
				continue;
			QJsonArray choices;
			for (size_t i = 0; i < count; ++i) {
				if (obs_property_list_item_disabled(p, i))
					continue;
				const QJsonValue v =
					storage == "string"
						? QJsonValue(QString::fromUtf8(obs_property_list_item_string(p, i)))
					: storage == "integer" ? QJsonValue(double(obs_property_list_item_int(p, i)))
					: storage == "number"  ? QJsonValue(obs_property_list_item_float(p, i))
							       : QJsonValue(obs_property_list_item_bool(p, i));
				const auto choiceLabel = QString::fromUtf8(obs_property_list_item_name(p, i));
				if (storage == "string" ? property_choice_string(v.toString()) &&
								  property_choice_string(choiceLabel)
							: scalar_property_value(v))
					choices.append(QJsonObject{{"label", choiceLabel.left(120)}, {"value", v}});
			}
			if (choices.isEmpty())
				continue;
			row["type"] = "choice";
			row["choices"] = choices;
		} else
			continue;
		row["storage"] = storage;
		const auto current = property_read_value(settings, key.toUtf8(), storage);
		if (!property_wire_value(current))
			continue;
		if (storage == "string") {
			// Never send an unlisted current value (e.g. an old local path).
			bool present = false;
			for (const auto &v : row.value("choices").toArray())
				if (v.toObject().value("value") == current)
					present = true;
			if (!present)
				continue;
		}
		row["current"] = current;
		auto candidate = rows;
		candidate.append(row);
		if (QJsonDocument(candidate).toJson(QJsonDocument::Compact).size() > 6000) {
			truncated = true;
			continue;
		}
		seen.insert(key);
		rows = candidate;
	}
}
struct PluginPropertyTarget {
	QString uuid, name, owner;
	bool filter = false;
};
using PluginSource = std::unique_ptr<obs_source_t, decltype(&obs_source_release)>;
inline PluginSource property_source(const PluginPropertyTarget &t)
{
	PluginSource src(obs_get_source_by_uuid(t.uuid.toUtf8().constData()), obs_source_release);
	if (!src || obs_source_removed(src.get()) || QString::fromUtf8(obs_source_get_name(src.get())) != t.name)
		return PluginSource(nullptr, obs_source_release);
	if (t.filter) {
		auto *parent = obs_filter_get_parent(src.get());
		if (!parent || QString::fromUtf8(obs_source_get_uuid(parent)) != t.owner)
			return PluginSource(nullptr, obs_source_release);
	} else if (obs_source_get_type(src.get()) != OBS_SOURCE_TYPE_INPUT)
		return PluginSource(nullptr, obs_source_release);
	return src;
}
inline QJsonArray plugin_property_rows(obs_source_t *source, bool &truncated)
{
	QJsonArray rows;
	if (!source)
		return rows;
	std::unique_ptr<obs_properties_t, decltype(&obs_properties_destroy)> props(obs_source_properties(source),
										   obs_properties_destroy);
	std::unique_ptr<obs_data_t, decltype(&obs_data_release)> settings(obs_source_get_settings(source),
									  obs_data_release);
	QSet<QString> seen;
	if (settings)
		scalar_properties(props.get(), settings.get(), rows, seen, truncated,
				  QString::fromUtf8(obs_source_get_unversioned_id(source)));
	return rows;
}
class PluginPropertyEdit {
public:
	static std::optional<PluginPropertyEdit> prepare(PluginPropertyTarget target, const QString &collection,
							 const QJsonValue &v)
	{
		if (collection.isEmpty() || !valid_property_edit(v))
			return {};
		auto src = property_source(target);
		if (!src)
			return {};
		PluginPropertyEdit p;
		p.target_ = std::move(target);
		p.collection_ = collection;
		p.edit_ = v.toObject();
		bool truncated = false;
		for (const auto &r : plugin_property_rows(src.get(), truncated)) {
			const auto row = r.toObject();
			if (row.value("key") == p.edit_.value("key") &&
			    row.value("current") == p.edit_.value("before") &&
			    property_accepts(row, p.edit_.value("after"))) {
				p.row_ = row;
				return p;
			}
		}
		return {};
	}
	bool matches(const QString &collection) const
	{
		if (collection != collection_)
			return false;
		auto src = property_source(target_);
		bool truncated = false;
		return src && plugin_property_rows(src.get(), truncated).contains(row_);
	}
	QString description() const
	{
		const auto show = [](QJsonValue v) {
			return v.isString() ? v.toString()
			       : v.isBool() ? QString(v.toBool() ? "true" : "false")
					    : QString::number(v.toDouble(), 'g', 12);
		};
		return QString("Change %1 — %2 (%3): %4 → %5\nApplies to the shared plugin instance. Verified means settings readback; the plugin runtime effect is not verified.")
			.arg(target_.name, row_.value("label").toString(), edit_.value("key").toString(),
			     show(edit_.value("before")), show(edit_.value("after")));
	}
	QString apply(const QString &collection) const
	{
		if (!matches(collection))
			return "stale";
		auto src = property_source(target_);
		if (!src)
			return "stale";
		std::unique_ptr<obs_data_t, decltype(&obs_data_release)> patch(obs_data_create(), obs_data_release);
		const auto key = edit_.value("key").toString().toUtf8(),
			   storage = row_.value("storage").toString().toUtf8();
		const auto after = edit_.value("after");
		if (storage == "boolean")
			obs_data_set_bool(patch.get(), key.constData(), after.toBool());
		else if (storage == "text" || storage == "string")
			obs_data_set_string(patch.get(), key.constData(), after.toString().toUtf8().constData());
		else if (storage == "color" || storage == "color_alpha") {
			std::unique_ptr<obs_data_t, decltype(&obs_data_release)> prior(
				obs_source_get_settings(src.get()), obs_data_release);
			if (!prior)
				return "stale";
			obs_data_set_int(
				patch.get(), key.constData(),
				property_native_color(after.toString(),
						      quint32(obs_data_get_int(prior.get(), key.constData()))));
		}

		else if (storage == "integer")
			obs_data_set_int(patch.get(), key.constData(), qint64(after.toDouble()));
		else
			obs_data_set_double(patch.get(), key.constData(), after.toDouble());
		obs_source_update(src.get(), patch.get());
		std::unique_ptr<obs_data_t, decltype(&obs_data_release)> read(obs_source_get_settings(src.get()),
									      obs_data_release);
		// "verified" means settings readback matched. Runtime effect is
		// not claimed here; it is disclosed in the review description.
		return read && property_read_value(read.get(), key, QString::fromUtf8(storage)) == after
			       ? "verified"
			       : "submitted; settings readback not verified";
	}
	ActionReceipt applyReceipt(const QString &collection) const
	{
		const auto result = apply(collection);
		return receipt_for_legacy(result, EvidenceKind::SettingsReadback);
	}

private:
	PluginPropertyTarget target_;
	QString collection_;
	QJsonObject edit_, row_;
};
} // namespace soma
