#pragma once
#include "vector-index.hpp"
namespace soma {
// A review is a bounded snapshot of authored metadata, not raw media or
// permission to execute. Revalidate the exact records against the live
// selected index at dispatch, not just the vector dimension or alias.
class LocalRecall {
public:
	static std::optional<LocalRecall> prepare(const QJsonObject &receipt, const QString &space, uint64_t revision,
						  VectorIndex &index)
	{
		if (space.isEmpty() || receipt.value("space") != space ||
		    receipt.value("binding_revision") != QString::number(revision) || !receipt.value("data").isArray())
			return {};
		auto data = receipt.value("data").toArray();
		if (data.isEmpty() || data.size() > 5)
			return {};
		LocalRecall review;
		review.space_ = space;
		review.revision_ = revision;
		for (const auto v : data) {
			auto h = v.toObject();
			const auto score = h.value("score");
			const auto cosine = h.value("cosine_score");
			const auto id = h.value("id").toString();
			if (!score.isDouble() || !std::isfinite(score.toDouble()) || score.toDouble() < -1 ||
			    score.toDouble() > 1 || (cosine.isUndefined() ? false : !cosine.isDouble()) ||
			    (cosine.isDouble() && (!std::isfinite(cosine.toDouble()) || cosine.toDouble() < -1 ||
			                           cosine.toDouble() > 1)) ||
			    id.isEmpty() ||
			    std::any_of(review.rows_.begin(), review.rows_.end(),
					[&](const QJsonValue &n) { return n.toObject().value("id") == id; }))
				return {};
			review.rows_.append(QJsonObject{{"id", id},
							{"mime", h.value("mime")},
							{"source", h.value("source")},
							{"note", h.value("note")},
							{"created", h.value("created")},
							{"score", score},
							{"cosine_score", cosine.isUndefined() ? score : cosine}});
		}
		if (!review.current(space, revision, index))
			return {};
		return review;
	}
	bool sameBinding(const QString &space, uint64_t revision) const
	{
		return !space_.isEmpty() && space_ == space && revision_ == revision;
	}
	bool current(const QString &space, uint64_t revision, VectorIndex &index) const
	{
		if (!sameBinding(space, revision))
			return false;
		auto rows = index.rows();
		if (!rows)
			return false;
		for (const auto v : rows_) {
			const auto h = v.toObject();
			const auto it = std::find_if(rows->begin(), rows->end(), [&](const VectorIndex::Row &r) {
				return r.id == h.value("id").toString();
			});
			if (it == rows->end() || h.value("mime") != it->mime || h.value("source") != it->source ||
			    h.value("note") != it->note || h.value("created") != it->created)
				return false;
		}
		return true;
	}
	QJsonArray evidence() const
	{
		QJsonArray result;
		for (const auto v : rows_) {
			auto h = v.toObject();
			result.append(QJsonObject{{"scope", "shared-local"},
						  {"embedding_space", space_},
						  {"record_id", h.value("id")},
						  {"modality", h.value("mime")},
						  {"source_uri", h.value("source")},
						  {"created_utc", h.value("created")},
						  {"cosine_similarity", h.value("cosine_score")},
						  {"ranking_score", h.value("score")},
						  {"raw_media_available", false},
						  {"text", h.value("note")}});
		}
		return result;
	}

private:
	QString space_;
	uint64_t revision_ = 0;
	QJsonArray rows_;
};
} // namespace soma
