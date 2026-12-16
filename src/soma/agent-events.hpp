#pragma once
#include <QJsonArray>
#include <QJsonObject>
#include <QMap>
#include <QRegularExpression>
#include <optional>
namespace soma {
// Sample the existing bounded perception window, not new inference. A
// first observation establishes a baseline, score jitter is not an event.
class AgentSignalGate {
public:
	void clear() { previous_.clear(); }
	std::optional<QJsonObject> observe(const QJsonArray &evidence)
	{
		QMap<QString, Sample> next;
		std::optional<QJsonObject> changed;
		static const QRegularExpression score(" \\(score [0-9.eE+\\-]+\\)");
		for (const auto &v : evidence) {
			auto row = v.toObject();
			const auto family = row.value("family").toString(), kind = row.value("kind").toString(),
				   channel = row.value("channel").toString();
			const auto text = row.value("text").toString();
			bool validSeq = false;
			const auto seq = row.value("sequence").toString().toULongLong(&validSeq);
			const auto age = row.value("receipt_age_ms").toInt(-1);
			if (!validSeq || !seq || age < 0 || age >= 15000 || channel.isEmpty() || channel.size() > 160 ||
			    text.isEmpty() || text.toUtf8().size() > 1024 ||
			    !((family == "Sound" && kind == "classification") ||
			      (family == "Sight" &&
			       (kind == "face" || kind == "body" || kind == "hand" || kind == "whole body"))))
				continue;
			const auto key = family + "/" + channel + "/" + kind;
			if (next.contains(key) || next.size() >= 2)
				continue;
			auto signature = text;
			signature.remove(score);
			next.insert(key, {seq, signature});
			const auto old = previous_.constFind(key);
			if (!changed && old != previous_.constEnd() && seq > old->seq && signature != old->signature)
				changed = QJsonObject{{"family", family},
						      {"kind", kind},
						      {"channel", channel},
						      {"text", text},
						      {"sequence", QString::number(seq)}};
		}
		previous_ = std::move(next);
		return changed;
	}

private:
	struct Sample {
		qulonglong seq;
		QString signature;
	};
	QMap<QString, Sample> previous_;
};
} // namespace soma
