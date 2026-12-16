#pragma once
#include <QJsonObject>
#include <QString>
#include <optional>

namespace soma {

// Explicit review/mutation results. "verified" is reserved for a
// readback-confirmed mutation; every other outcome says what happened
// without turning a failure or unverified apply into success.
enum class ActionOutcome {
	None,
	Verified,
	AlreadySatisfied,
	Stale,
	Refused,
	Unverified,
	Failed,
};

inline QString action_outcome_name(ActionOutcome o)
{
	switch (o) {
	case ActionOutcome::None:
		return QStringLiteral("no proposal");
	case ActionOutcome::Verified:
		return QStringLiteral("verified");
	case ActionOutcome::AlreadySatisfied:
		return QStringLiteral("already satisfied");
	case ActionOutcome::Stale:
		return QStringLiteral("stale");
	case ActionOutcome::Refused:
		return QStringLiteral("refused");
	case ActionOutcome::Unverified:
		return QStringLiteral("submitted; readback not verified");
	case ActionOutcome::Failed:
		return QStringLiteral("failed");
	}
	return QStringLiteral("failed");
}

// Where the claimed effect was observed. Readback is the strongest evidence
// available in-process; provider-ack/deferred are honest lower tiers.
enum class EvidenceKind {
	Precondition,
	NativeReadback,
	SettingsReadback,
	AttachmentReadback,
	ProviderAck,
	DeferredEffect,
};

struct ActionReceipt {
	ActionOutcome outcome = ActionOutcome::Failed;
	EvidenceKind evidence = EvidenceKind::Precondition;

	bool verified() const { return outcome == ActionOutcome::Verified; }
	QString name() const { return action_outcome_name(outcome); }
	QJsonObject toJson() const
	{
		return QJsonObject{{QStringLiteral("outcome"), name()},
				   {QStringLiteral("evidence"),
				    evidence == EvidenceKind::NativeReadback     ? QStringLiteral("native-readback")
				    : evidence == EvidenceKind::SettingsReadback ? QStringLiteral("settings-readback")
				    : evidence == EvidenceKind::AttachmentReadback
					    ? QStringLiteral("attachment-readback")
				    : evidence == EvidenceKind::ProviderAck    ? QStringLiteral("provider-ack")
				    : evidence == EvidenceKind::DeferredEffect ? QStringLiteral("deferred-effect")
									       : QStringLiteral("precondition")}};
	}
};

// Parse the legacy string results shared by reviewed action executors.
inline ActionOutcome action_outcome_from(const QString &value)
{
	if (value == QLatin1String("verified"))
		return ActionOutcome::Verified;
	if (value == QLatin1String("already satisfied"))
		return ActionOutcome::AlreadySatisfied;
	if (value == QLatin1String("no proposal"))
		return ActionOutcome::None;
	if (value == QLatin1String("stale"))
		return ActionOutcome::Stale;
	if (value == QLatin1String("refused"))
		return ActionOutcome::Refused;
	if (value == QLatin1String("submitted; readback not verified") ||
	    value == QLatin1String("submitted; readback not yet verified") ||
	    value == QLatin1String("submitted; settings readback not verified"))
		return ActionOutcome::Unverified;
	return ActionOutcome::Failed;
}

inline ActionReceipt make_receipt(ActionOutcome outcome, EvidenceKind evidence)
{
	return {outcome, evidence};
}

inline ActionReceipt make_receipt(const QString &legacy, EvidenceKind evidence)
{
	return {action_outcome_from(legacy), evidence};
}

// Attach the evidence tier implied by an executor's string result.
inline ActionReceipt receipt_for_legacy(const QString &legacy, EvidenceKind tier = EvidenceKind::NativeReadback)
{
	const auto outcome = action_outcome_from(legacy);
	EvidenceKind evidence = tier;
	if (outcome == ActionOutcome::Stale || outcome == ActionOutcome::None || outcome == ActionOutcome::Refused ||
	    outcome == ActionOutcome::Failed)
		evidence = EvidenceKind::Precondition;
	return {outcome, evidence};
}

} // namespace soma
