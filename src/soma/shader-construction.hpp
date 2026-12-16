#pragma once
#include "shader-tools.hpp"
#include "action-outcome.hpp"
#include <obs.h>
#include <util/bmem.h>
#include <QDir>
#include <QSaveFile>
#include <QFileInfo>
#include <QUuid>
#include <memory>
#include <optional>

namespace soma {
inline QString shader_filter_type(const QString &engine)
{
	if (!obs_initialized())
		return {};
	const auto desired = engine == "shaderfilter"  ? QString("shader_filter")
			     : engine == "hypershader" ? QString("hypershader_filter")
						       : QString{};
	if (desired.isEmpty())
		return {};
	const char *id = nullptr;
	for (size_t i = 0; obs_enum_filter_types(i, &id); ++i)
		if (id && QString::fromUtf8(id) == desired)
			return desired;
	return {};
}
inline QStringList shader_engines()
{
	QStringList result;
	for (const auto &e : {QString("shaderfilter"), QString("hypershader")})
		if (!shader_filter_type(e).isEmpty() && (e != "hypershader" || obs_get_module("hypershader")))
			result.append(e);
	return result;
}
// ShaderFilter's inline authoring contract supplies the standard uniforms,
// sampler and vertex transform. Preflight with the same template before
// adding a filter. The plugin still owns its own actual compilation.
inline QByteArray shaderfilter_effect(const QString &code)
{
	return QByteArray(R"(
uniform float4x4 ViewProj;
uniform texture2d image;
uniform float2 uv_offset;
uniform float2 uv_scale;
uniform float2 uv_pixel_interval;
uniform float2 uv_size;
uniform float rand_f;
uniform float rand_instance_f;
uniform float rand_activation_f;
uniform float elapsed_time;
uniform float elapsed_time_start;
uniform float elapsed_time_show;
uniform float elapsed_time_active;
uniform float elapsed_time_enable;
uniform int loops;
uniform float loop_second;
uniform float local_time;
sampler_state textureSampler { Filter = Linear; AddressU = Border; AddressV = Border; BorderColor = 00000000; };
struct VertData { float4 pos : POSITION; float2 uv : TEXCOORD0; };
VertData mainTransform(VertData v_in) {
 VertData vert_out;
 vert_out.pos = mul(float4(v_in.pos.xyz,1.0),ViewProj);
 vert_out.uv = v_in.uv * uv_scale + uv_offset;
 return vert_out;
}
float srgb_nonlinear_to_linear_channel(float u) {
 return (u <= 0.04045) ? (u / 12.92) : pow((u + 0.055) / 1.055, 2.4);
}
float3 srgb_nonlinear_to_linear(float3 v) {
 return float3(srgb_nonlinear_to_linear_channel(v.r),srgb_nonlinear_to_linear_channel(v.g),srgb_nonlinear_to_linear_channel(v.b));
}
)") + code.toUtf8() +
	       "\ntechnique Draw { pass { vertex_shader = mainTransform(v_in); pixel_shader = mainImage(v_in); } }\n";
}
class ShaderConstruction {
	using Source = std::unique_ptr<obs_source_t, decltype(&obs_source_release)>;
	using Data = std::unique_ptr<obs_data_t, decltype(&obs_data_release)>;
	Source source() const { return Source(obs_get_source_by_uuid(uuid_.toUtf8().constData()), obs_source_release); }

public:
	static std::optional<ShaderConstruction> prepare(const QString &uuid, const QString &sourceName,
							 const QString &collection, const QJsonValue &value)
	{
		if (collection.isEmpty() || !valid_shader_proposal(value, shader_engines()))
			return {};
		ShaderConstruction p;
		p.uuid_ = uuid;
		p.sourceName_ = sourceName;
		p.collection_ = collection;
		const auto o = value.toObject();
		p.engine_ = o.value("engine").toString();
		p.name_ = o.value("name").toString();
		p.code_ = o.value("code").toString();
		p.type_ = shader_filter_type(p.engine_);
		if (!p.matches(collection))
			return {};
		return p;
	}
	bool matches(const QString &collection) const
	{
		if (!obs_initialized() || collection != collection_ || type_.isEmpty() ||
		    shader_filter_type(engine_) != type_)
			return false;
		auto src = source();
		if (!src || obs_source_removed(src.get()) ||
		    QString::fromUtf8(obs_source_get_name(src.get())) != sourceName_ ||
		    !(obs_source_get_output_flags(src.get()) & OBS_SOURCE_VIDEO))
			return false;
		Source conflict(obs_source_get_filter_by_name(src.get(), name_.toUtf8().constData()),
				obs_source_release);
		return !conflict;
	}
	QString description() const
	{
		return QString("Add %1 filter %2 to %3 (all placements of this source). Verified means attachment and settings readback after native preflight; plugin compilation/render is not verified.\n\n%4")
			.arg(engine_ == "shaderfilter" ? "ShaderFilter" : "HyperShader", name_, sourceName_, code_);
	}
	QString apply(const QString &collection) const
	{
		if (!matches(collection))
			return "stale";
		obs_video_info video{};
		if (!obs_get_video_info(&video))
			return "Graphics unavailable; nothing attached.";
		const auto full = engine_ == "shaderfilter" ? shaderfilter_effect(code_) : code_.toUtf8();
		char *errors = nullptr;
		obs_enter_graphics();
		auto *effect = gs_effect_create(full.constData(), nullptr, &errors);
		const bool compiled = effect && gs_effect_get_technique(effect, "Draw");
		if (effect)
			gs_effect_destroy(effect);
		obs_leave_graphics();
		if (errors)
			bfree(errors);
		if (!compiled)
			return "Native shader preflight failed; nothing attached.";
		auto src = source();
		if (!matches(collection) || !src)
			return "stale";
		Data settings(obs_data_create(), obs_data_release);
		QString revision, path;
		if (engine_ == "shaderfilter") {
			obs_data_set_bool(settings.get(), "from_file", false);
			obs_data_set_string(settings.get(), "shader_text", code_.toUtf8().constData());
		} else {
			auto *module = obs_get_module("hypershader");
			if (!module)
				return "HyperShader unavailable.";
			char *dir = obs_module_get_config_path(module, "builder-applied");
			const auto folder = QString::fromUtf8(dir ? dir : "");
			bfree(dir);
			if (folder.isEmpty() || !QDir().mkpath(folder) || QFileInfo(folder).isSymLink())
				return "Shader revision directory unavailable.";
			const auto file = QUuid::createUuid().toString(QUuid::WithoutBraces) + ".effect";
			path = QDir(folder).filePath(file);
			revision = "managed/builder-applied/" + file;
			QSaveFile output(path);
			if (QFileInfo::exists(path) || !output.open(QIODevice::WriteOnly) ||
			    output.write(full) != full.size() || !output.commit())
				return "Unable to save shader revision.";
			obs_data_set_int(settings.get(), "preset", 1);
			obs_data_set_int(settings.get(), "preset_schema", 2);
			obs_data_set_string(settings.get(), "shader_file", revision.toUtf8().constData());
		}
		Source filter(obs_source_create(type_.toUtf8().constData(), name_.toUtf8().constData(), settings.get(),
						nullptr),
			      obs_source_release);
		if (!filter || obs_source_get_type(filter.get()) != OBS_SOURCE_TYPE_FILTER) {
			if (!path.isEmpty())
				QFile::remove(path);
			return "OBS refused shader filter.";
		}
		obs_source_filter_add(src.get(), filter.get());
		Data read(obs_source_get_settings(filter.get()), obs_data_release);
		const bool verified =
			obs_filter_get_parent(filter.get()) == src.get() && read &&
			(engine_ == "shaderfilter"
				 ? QString::fromUtf8(obs_data_get_string(read.get(), "shader_text")) == code_
				 : QString::fromUtf8(obs_data_get_string(read.get(), "shader_file")) == revision);
		if (!verified) {
			if (obs_filter_get_parent(filter.get()) == src.get())
				obs_source_filter_remove(src.get(), filter.get());
			// Do not remove an asynchronously loading revision until its source dies.
			filter.reset();
			if (!path.isEmpty())
				QFile::remove(path);
			return "Shader attachment failed readback.";
		}
		// "verified" means attachment + settings readback after native
		// preflight. Plugin compilation/render is disclosed in description().
		return "verified";
	}
	ActionReceipt applyReceipt(const QString &collection) const
	{
		const auto result = apply(collection);
		return receipt_for_legacy(result, EvidenceKind::AttachmentReadback);
	}

private:
	QString uuid_, sourceName_, collection_, engine_, name_, code_, type_;
};
} // namespace soma
