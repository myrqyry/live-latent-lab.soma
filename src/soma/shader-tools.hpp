#pragma once
#include "construction-tools.hpp"

namespace soma {
inline bool valid_shader_proposal(const QJsonValue &value, const QStringList &engines)
{
	if (!value.isObject())
		return false;
	const auto o = value.toObject();
	const auto code = o.value("code").toString(), engine = o.value("engine").toString();
	if (o.size() != 3 || !engines.contains(engine) || !construction_name(o.value("name").toString()) ||
	    code.trimmed().isEmpty() || code.toUtf8().size() > 3000 || code.contains(QChar(0)) || code.contains('#') ||
	    code.contains(QString(3, QChar(96))))
		return false;
	if (engine == "shaderfilter")
		return code.contains("mainImage") && !code.contains("technique Draw");
	return engine == "hypershader" && code.contains("technique Draw");
}
inline QJsonArray shader_tool_schema(int items, const QStringList &engines)
{
	if (items <= 0 || items > 64 || engines.isEmpty())
		return {};
	QJsonArray ids, choices;
	for (int i = 1; i <= items; ++i)
		ids.append("i" + QString::number(i));
	for (const auto &e : engines)
		choices.append(e);
	const QJsonObject fields{{"engine", QJsonObject{{"type", "string"}, {"enum", choices}}},
				 {"name", QJsonObject{{"type", "string"}, {"maxLength", 128}}},
				 {"code", QJsonObject{{"type", "string"}, {"maxLength", 3000}}}};
	const QJsonObject schema{{"type", "object"},
				 {"additionalProperties", false},
				 {"required", QJsonArray{"engine", "name", "code"}},
				 {"properties", fields}};
	const QJsonObject parameters{
		{"type", "object"},
		{"additionalProperties", false},
		{"required", QJsonArray{"target", "value"}},
		{"properties",
		 QJsonObject{{"target", QJsonObject{{"type", "string"}, {"enum", ids}}}, {"value", schema}}}};
	QString description =
		"Write and propose a native shader filter for the source of a listed placement (affects every placement of that shared source). Use only an installed engine listed in engine enum. If both are installed, explain alternatives when asked, honor requested engine; ShaderFilter for simple single-pass effects, HyperShader for native effect controls/audio. Call alone. No includes, files or external shader formats. ";
	if (engines.contains("shaderfilter"))
		description +=
			"ShaderFilter: inline OBS HLSL body float4 mainImage(VertData v_in) : TARGET; image.Sample(textureSampler,v_in.uv), elapsed_time, uv_size are supplied by the plugin template. Do not redeclare template uniforms or technique. ";
	if (engines.contains("hypershader"))
		description +=
			"HyperShader: full self-contained OBS .effect with ViewProj, image, sampler_state, vertex/pixel functions and technique Draw; use native hs_time, hs_resolution, audio_level/audio_band0..7 if declared. UI comments @min @max @step @label; no includes. ";
	return {QJsonObject{{"type", "function"},
			    {"function", QJsonObject{{"name", "create_shader_filter"},
						     {"description", description},
						     {"parameters", parameters}}}}};
}
} // namespace soma
