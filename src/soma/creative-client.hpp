#pragma once
#include <obs.h>
#include <callback/proc.h>
#include "proc-call.hpp"
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStringList>
#include <QVector>
#include <cstring>
#include <memory>

namespace soma {
enum class CreativeKind { Speech, Image, Music };
struct CreativeTarget {
	QString uuid, name;
	CreativeKind kind = CreativeKind::Speech;
};
struct CreativeStatus {
	bool connected = false, available = false, running = false, loaded = false, promptAvailable = false;
	QString backend, status;
	qint64 completed = 0, failed = 0, frames = 0, played = 0, started = 0, progress = 0;
	QStringList actions;
};
using CreativeRef = std::unique_ptr<obs_source_t, decltype(&obs_source_release)>;
inline const char *creative_type(CreativeKind kind)
{
	return kind == CreativeKind::Speech  ? "lll.sound.tts_source"
	       : kind == CreativeKind::Image ? "lll.sight.generator"
					     : "lll.sound.audio_diffusion_source";
}
inline QVector<CreativeTarget> creative_targets()
{
	QVector<CreativeTarget> rows;
	if (!obs_initialized())
		return rows;
	obs_enum_sources(
		[](void *opaque, obs_source_t *source) {
			auto &out = *static_cast<QVector<CreativeTarget> *>(opaque);
			if (out.size() >= 64)
				return false;
			const auto *id = obs_source_get_unversioned_id(source);
			if (!id || obs_source_removed(source) || obs_source_get_type(source) != OBS_SOURCE_TYPE_INPUT)
				return true;
			const bool speech = !strcmp(id, creative_type(CreativeKind::Speech));
			const bool image = !strcmp(id, creative_type(CreativeKind::Image));
			if (!speech && !image && strcmp(id, creative_type(CreativeKind::Music)))
				return true;
			const auto uuid = QString::fromUtf8(obs_source_get_uuid(source));
			const auto name = QString::fromUtf8(obs_source_get_name(source));
			if (!uuid.isEmpty() && uuid.size() <= 64 && name.size() <= 256)
				out.append({uuid, name,
					    speech  ? CreativeKind::Speech
					    : image ? CreativeKind::Image
						    : CreativeKind::Music});
			return true;
		},
		&rows);
	return rows;
}
inline CreativeRef creative_resolve(const CreativeTarget &target)
{
	CreativeRef result(nullptr, obs_source_release);
	if (target.uuid.isEmpty())
		return result;
	for (const auto &r : creative_targets()) {
		if (r.uuid == target.uuid && r.name == target.name && r.kind == target.kind) {
			result.reset(obs_get_source_by_uuid(r.uuid.toUtf8().constData()));
			break;
		}
	}
	if (result && (obs_source_removed(result.get()) ||
		       QString::fromUtf8(obs_source_get_unversioned_id(result.get())) != creative_type(target.kind) ||
		       QString::fromUtf8(obs_source_get_name(result.get())) != target.name))
		result.reset();
	return result;
}
inline QString bounded_string(calldata_t *call, const char *key, size_t max)
{
	const auto *v = calldata_string(call, key);
	if (!v)
		return {};
	size_t n = 0;
	while (n <= max && v[n])
		++n;
	if (n > max)
		return {};
	return QString::fromUtf8(v, static_cast<qsizetype>(n));
}
inline QStringList creative_manifest(proc_handler_t *handler)
{
	calldata_t c{};
	QStringList result;
	const auto raw = proc_handler_call(handler, "mqr_source_actions_v1", &c) ? bounded_string(&c, "json", 4096)
										 : QString{};
	calldata_free(&c);
	QJsonParseError error;
	const auto doc = QJsonDocument::fromJson(raw.toUtf8(), &error);
	if (error.error != QJsonParseError::NoError || !doc.isArray() || doc.array().size() > 16)
		return {};
	QStringList seen;
	for (const auto &v : doc.array()) {
		if (!v.isObject())
			return {};
		const auto obj = v.toObject();
		const auto id = obj.value("id").toString();
		const auto label = obj.value("label").toString();
		if (id.isEmpty() || id.size() > 64 || label.isEmpty() || label.size() > 256 || seen.contains(id))
			return {};
		seen.append(id);
		if (id == "start" || id == "stop")
			result.append(id);
	}
	return result;
}
inline CreativeStatus creative_status(const CreativeTarget &target)
{
	CreativeStatus status;
	auto source = creative_resolve(target);
	if (!source)
		return status;
	status.connected = true;
	auto *h = obs_source_get_proc_handler(source.get());
	calldata_t c{};
	if (target.kind == CreativeKind::Speech) {
		status.available = proc_handler_call(h, "sound_tts_local_route_v1", &c) &&
				   calldata_bool(&c, "available") && obs_source_enabled(source.get());
		status.backend = bounded_string(&c, "backend", 64);
		calldata_free(&c);
		c = {};
		if (proc_handler_call(h, "sound_tts_status_v1", &c)) {
			status.completed = calldata_int(&c, "completed");
			status.failed = calldata_int(&c, "failed");
		}
		status.status = status.available ? "Local speech destination ready for admission"
						 : "Local-only route unavailable";
	} else if (target.kind == CreativeKind::Music) {
		status.promptAvailable = proc_handler_call(h, "sound_diffusion_prompt_route_v1", &c) &&
					 calldata_bool(&c, "available") && obs_source_enabled(source.get());
		calldata_free(&c);
		c = {};
		if (proc_handler_call(h, "sound_diffusion_status_v1", &c)) {
			status.started = calldata_int(&c, "started");
			status.completed = calldata_int(&c, "completed");
			status.played = calldata_int(&c, "played");
			status.failed = calldata_int(&c, "failed");
			status.progress = calldata_int(&c, "progress");
			status.status = bounded_string(&c, "message", 1024);
		}
	} else {
		status.promptAvailable = proc_handler_call(h, "sight_generator_prompt_route_v1", &c) &&
					 calldata_bool(&c, "available") && obs_source_enabled(source.get());
		calldata_free(&c);
		c = {};
		status.actions = creative_manifest(h);
		status.available = !status.actions.isEmpty();
		if (proc_handler_call(h, "sight_generator_stats_v1", &c)) {
			status.running = calldata_bool(&c, "running");
			status.loaded = calldata_bool(&c, "loaded");
			status.frames = calldata_int(&c, "frames");
			status.status = bounded_string(&c, "status", 1024);
		}
	}
	calldata_free(&c);
	return status;
}
struct CreativeSubmission {
	QString outcome;
	qint64 request = 0;
};
inline QString creative_speak(const CreativeTarget &target, const QString &text)
{
	const auto bytes = text.toUtf8();
	if (target.kind != CreativeKind::Speech || text.trimmed().isEmpty() || bytes.size() > 16384 ||
	    text.contains(QChar(0)))
		return "refused";
	auto source = creative_resolve(target);
	if (!source || !obs_source_enabled(source.get()))
		return "unavailable";
	auto *h = obs_source_get_proc_handler(source.get());
	calldata_t c{};
	const bool local = proc_handler_call(h, "sound_tts_local_route_v1", &c) && calldata_bool(&c, "available");
	calldata_free(&c);
	if (!local)
		return "local-only route unavailable";
	c = {};
	calldata_set_string(&c, "text", bytes.constData());
	const bool called = proc_handler_call(h, "sound_tts_enqueue_local_v1", &c);
	const bool accepted = called && calldata_bool(&c, "accepted");
	calldata_free(&c);
	return accepted ? "accepted" : "refused";
}
// Prefer the optional ticketed local-only procedure. Legacy fallback is
// permitted only when the procedure is absent, never after a refusal.
inline CreativeSubmission creative_speak_ticket(const CreativeTarget &target, const QString &text)
{
	const auto bytes = text.toUtf8();
	if (target.kind != CreativeKind::Speech || text.trimmed().isEmpty() || bytes.size() > 16384 ||
	    text.contains(QChar(0)))
		return {"refused"};
	auto source = creative_resolve(target);
	if (!source || !obs_source_enabled(source.get()))
		return {"unavailable"};
	auto *h = obs_source_get_proc_handler(source.get());
	calldata_t c{};
	const bool local = proc_handler_call(h, "sound_tts_local_route_v1", &c) && calldata_bool(&c, "available");
	calldata_free(&c);
	if (!local)
		return {"local-only route unavailable"};
	c = {};
	calldata_set_string(&c, "text", bytes.constData());
	const bool called = proc_handler_call(h, "sound_tts_enqueue_local_ticket_v1", &c);
	const bool accepted = called && calldata_bool(&c, "accepted");
	const auto request = calldata_int(&c, "request");
	calldata_free(&c);
	if (!called) {
		const auto legacy = creative_speak(target, text);
		return {legacy == "accepted" ? "accepted; request ID unavailable" : legacy, 0};
	}
	return accepted ? CreativeSubmission{request > 0 ? "accepted" : "accepted; request ID unavailable", request}
			: CreativeSubmission{"refused"};
}
inline CreativeSubmission creative_prompt(const CreativeTarget &target, const QString &text)
{
	const auto bytes = text.toUtf8();
	if (target.kind == CreativeKind::Speech || text.trimmed().isEmpty() ||
	    bytes.size() > (target.kind == CreativeKind::Image ? 8192 : 7500) || text.contains(QChar(0)) ||
	    text.contains('<') || text.contains('>'))
		return {"refused"};
	auto source = creative_resolve(target);
	if (!source || !obs_source_enabled(source.get()))
		return {"unavailable"};
	auto *h = obs_source_get_proc_handler(source.get());
	calldata_t c{};
	const bool available = proc_handler_call(h,
						 target.kind == CreativeKind::Image ? "sight_generator_prompt_route_v1"
										    : "sound_diffusion_prompt_route_v1",
						 &c) &&
			       calldata_bool(&c, "available");
	calldata_free(&c);
	if (!available)
		return {"prompt route unavailable"};
	c = {};
	calldata_set_string(&c, "prompt", bytes.constData());
	const bool accepted = proc_handler_call(h,
						target.kind == CreativeKind::Image
							? "sight_generator_enqueue_prompt_v1"
							: "sound_diffusion_enqueue_prompt_v1",
						&c) &&
			      calldata_bool(&c, "accepted");
	const auto request = calldata_int(&c, "request");
	calldata_free(&c);
	if (!accepted)
		return {"refused"};
	return {request > 0 ? "accepted" : "accepted; request ID unavailable", request};
}
// An exact source-instance ticket; never infer completion from counters.
inline QString creative_request_status(const CreativeTarget &target, qint64 request)
{
	if (request <= 0)
		return "unsupported";
	auto source = creative_resolve(target);
	if (!source)
		return "unknown";
	calldata_t c{};
	calldata_set_int(&c, "request", request);
	const bool called = proc_handler_call(obs_source_get_proc_handler(source.get()),
					      target.kind == CreativeKind::Image ? "sight_generator_request_status_v1"
					      : target.kind == CreativeKind::Speech
						      ? "sound_tts_request_status_v1"
						      : "sound_diffusion_request_status_v1",
					      &c);
	const auto state = called ? bounded_string(&c, "state", 64) : QString{};
	calldata_free(&c);
	if (!called)
		return "unsupported";
	if (state == "queued" || state == "running" || state == "failed" || state == "cancelled" ||
	    (target.kind == CreativeKind::Image && state == "image_published") ||
	    (target.kind == CreativeKind::Music && (state == "audio_ready" || state == "audio_submitted")) ||
	    (target.kind == CreativeKind::Speech && state == "audio_submitted"))
		return state;
	return "unknown";
}
inline QString creative_action(const CreativeTarget &target, const QString &id)
{
	if (target.kind != CreativeKind::Image || (id != "start" && id != "stop"))
		return "refused";
	auto source = creative_resolve(target);
	if (!source || (id == "start" && !obs_source_enabled(source.get())))
		return "unavailable";
	auto *h = obs_source_get_proc_handler(source.get());
	if (!creative_manifest(h).contains(id))
		return "unavailable";
	soma::ScopedProcCall call;
	call.access().setString("id", id);
	const bool accepted = call.call(h, "mqr_source_action_v1") && call.access().boolValue("accepted");
	return accepted ? "accepted" : "refused";
}
} // namespace soma
