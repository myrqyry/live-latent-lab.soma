#pragma once
#include <QJsonObject>
#include <cmath>
#include <functional>
#include <optional>

namespace soma {
struct RequestCost {
	qint64 elapsedMs = 0;
	std::optional<int> promptTokens, completionTokens;
	std::optional<double> decodeTokensPerSecond;
	std::optional<int> draftTokens, draftAcceptedTokens;
};
using CostReceipt = std::function<void(RequestCost)>;
inline RequestCost measure_request_cost(const QJsonObject &response, qint64 elapsed)
{
	const auto usage = response.value("usage").toObject();
	const auto timings = response.value("timings").toObject();
	const auto tokens = [](QJsonValue v) -> std::optional<int> {
		const double n = v.toDouble(-1);
		if (!std::isfinite(n) || n < 0 || n > 100000000 || std::floor(n) != n)
			return {};
		return static_cast<int>(n);
	};
	const double rate = timings.value("predicted_per_second").toDouble(-1);
	auto draftTokens = tokens(timings.value("draft_n"));
	auto draftAccepted = tokens(timings.value("draft_n_accepted"));
	if (!draftTokens || !draftAccepted || *draftTokens <= 0 || *draftAccepted > *draftTokens) {
		draftTokens.reset();
		draftAccepted.reset();
	}
	return {elapsed,
		tokens(usage.value("prompt_tokens")),
		tokens(usage.value("completion_tokens")),
		std::isfinite(rate) && rate > 0 && rate <= 10000000 ? std::optional<double>(rate) : std::nullopt,
		draftTokens,
		draftAccepted};
}

inline QJsonObject request_cost_json(const RequestCost &cost)
{
	QJsonObject result{{"elapsed_ms", cost.elapsedMs}};
	if (cost.promptTokens)
		result["prompt_tokens"] = *cost.promptTokens;
	if (cost.completionTokens)
		result["completion_tokens"] = *cost.completionTokens;
	if (cost.decodeTokensPerSecond)
		result["decode_tokens_per_second"] = *cost.decodeTokensPerSecond;
	if (cost.draftTokens && cost.draftAcceptedTokens) {
		result["draft_tokens"] = *cost.draftTokens;
		result["draft_accepted_tokens"] = *cost.draftAcceptedTokens;
	}
	return result;
}
} // namespace soma
