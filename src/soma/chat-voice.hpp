#pragma once
#include "creative-client.hpp"
#include "inventory.hpp"
#include <QString>
#include <QStringList>

namespace soma {
struct DictationSample {
	bool ready = false;
	uint64_t sequence = 0;
	QString text;
};
enum class DictationResult { Unchanged, Added, Invalid };
class DictationWindow {
public:
	bool start(const DictationSample &sample)
	{
		cancel();
		if (!sample.ready)
			return false;
		sequence_ = sample.sequence;
		active_ = true;
		return true;
	}
	DictationResult accept(const DictationSample &sample)
	{
		if (!active_ || !sample.ready || sample.sequence < sequence_) {
			cancel();
			return DictationResult::Invalid;
		}
		if (sample.sequence == sequence_)
			return DictationResult::Unchanged;
		if (sample.sequence - sequence_ != 1 || sample.text.trimmed().isEmpty() ||
		    sample.text.contains(QChar(0))) {
			cancel();
			return DictationResult::Invalid;
		}
		auto next = text_.isEmpty() ? sample.text.trimmed() : text_ + " " + sample.text.trimmed();
		if (next.toUtf8().size() > 2048) {
			cancel();
			return DictationResult::Invalid;
		}
		sequence_ = sample.sequence;
		text_ = std::move(next);
		return DictationResult::Added;
	}
	bool active() const { return active_; }
	QString text() const { return text_; }
	QString finish()
	{
		auto result = text_;
		cancel();
		return result;
	}
	void cancel()
	{
		active_ = false;
		sequence_ = 0;
		text_.clear();
	}

private:
	bool active_ = false;
	uint64_t sequence_ = 0;
	QString text_;
};
// Read the selected native final segment, including its baseline sequence
// even if the previous text has expired. Resolve the exact parent/filter
// every time, never fall back to another microphone or partial result.
inline DictationSample dictation_sample(const Endpoint &endpoint)
{
	if (!obs_initialized() || endpoint.kind != "transcript" || !endpoint.enabled || endpoint.ambiguous)
		return {};
	const auto key = QString::fromStdString(endpoint.channel).split('/');
	if (key.size() != 2 || key[0].isEmpty() || key[1].isEmpty())
		return {};
	CreativeRef parent(obs_get_source_by_uuid(key[0].toUtf8().constData()), obs_source_release);
	if (!parent || obs_source_removed(parent.get()) || !obs_source_enabled(parent.get()))
		return {};
	struct Search {
		QString uuid;
		obs_source_t *filter = nullptr;
	};
	Search search{key[1]};
	obs_source_enum_filters(
		parent.get(),
		[](obs_source_t *, obs_source_t *f, void *p) {
			auto &s = *static_cast<Search *>(p);
			if (!s.filter && !obs_source_removed(f) && obs_source_enabled(f) &&
			    QString::fromUtf8(obs_source_get_uuid(f)) == s.uuid &&
			    QString::fromUtf8(obs_source_get_unversioned_id(f)) == "lll.sound.stt_filter")
				s.filter = obs_source_get_ref(f);
		},
		&search);
	CreativeRef filter(search.filter, obs_source_release);
	if (!filter || obs_filter_get_parent(filter.get()) != parent.get())
		return {};
	calldata_t c{};
	DictationSample out;
	if (proc_handler_call(obs_source_get_proc_handler(filter.get()), "sound_stt_read_v1", &c)) {
		auto seq = calldata_int(&c, "sequence");
		out.ready = seq >= 0 && bounded_string(&c, "status", 64) == "ready";
		out.sequence = seq >= 0 ? uint64_t(seq) : 0;
		if (calldata_bool(&c, "available"))
			out.text = bounded_string(&c, "text", 16384);
	}
	calldata_free(&c);
	return out;
}
inline bool monitor_only_route(obs_monitoring_type monitoring, uint32_t mixers)
{
	return monitoring == OBS_MONITORING_TYPE_MONITOR_ONLY && mixers == 0;
}
inline bool monitor_only_target(const CreativeTarget &target)
{
	auto s = creative_resolve(target);
	return s && obs_source_enabled(s.get()) && !obs_source_muted(s.get()) &&
	       monitor_only_route(obs_source_get_monitoring_type(s.get()), obs_source_get_audio_mixers(s.get()));
}
} // namespace soma
