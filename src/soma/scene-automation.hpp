#pragma once
#include "obs-actions.hpp"
namespace soma {
// One session-scoped authorization. Never persist arming, never chain scene
// switches, never infer or queue an action after the observed scene is gone.
class SceneAutomation {
public:
	using Read = std::function<ActionSnapshot()>;
	using Receipt = std::function<void(QString)>;
	static constexpr qint64 cooldownMs = 5000;
	bool arm(const SavedWorkflow &recipe, const QString &trigger, const ActionSnapshot &now, uint64_t revision)
	{
		disarm("Not armed.");
		if (now.program.isEmpty() || trigger.isEmpty() || recipe.collection != now.collection ||
		    !valid_recipe(recipe.steps))
			return reject("Invalid collection, scene or recipe.");
		for (const auto &v : recipe.steps)
			if (v.toObject().value("op") == "set_current_program_scene")
				return reject("Scene-switch steps are manual only; save a recipe without them.");
		QString name;
		int matches = 0;
		for (const auto &s : now.scenes)
			if (s.uuid == trigger) {
				name = s.name;
				++matches;
			}
		int satisfied = 0;
		WorkflowReview preflight;
		if (matches != 1 || name.isEmpty() || !preflight.prepareSaved(recipe, now, satisfied))
			return reject("Scene or recipe targets unavailable.");
		recipe_ = recipe;
		trigger_ = trigger;
		triggerName_ = name;
		lastScene_ = now.program;
		revision_ = revision;
		lastRun_ = -1;
		armed_ = true;
		status_ = "Waiting for future entry.";
		return true;
	}
	bool armed() const { return armed_; }
	bool pending(uint64_t ticket) const { return armed_ && ticket && pending_ == ticket; }
	QString status() const
	{
		return armed_ ? "Armed: " + review_label(recipe_.name) + " on entry to " + review_label(triggerName_) +
					" — " + status_
			      : status_;
	}
	uint64_t revision() const { return revision_; }
	void disarm(QString reason)
	{
		++epoch_;
		pending_ = 0;
		armed_ = false;
		recipe_ = {};
		trigger_.clear();
		triggerName_.clear();
		lastScene_.clear();
		status_ = std::move(reason);
	}
	uint64_t observe(const ActionSnapshot &now, uint64_t revision, qint64 elapsed)
	{
		if (!armed_)
			return 0;
		if (!valid(now, revision)) {
			disarm("Disarmed: collection, scene or workflow changed.");
			return 0;
		}
		if (now.program == lastScene_)
			return 0;
		lastScene_ = now.program;
		pending_ = 0;
		if (running_) {
			disarm("Disarmed: scene changed during execution.");
			return 0;
		}
		if (now.program != trigger_) {
			status_ = "Waiting for entry.";
			return 0;
		}
		if (lastRun_ >= 0 && elapsed - lastRun_ < cooldownMs) {
			status_ = "Entry skipped during 5-second cooldown.";
			return 0;
		}
		pending_ = ++epoch_;
		status_ = "Scene entry pending.";
		return pending_;
	}
	bool run(uint64_t ticket, const Read &read, uint64_t revision, qint64 elapsed, const Receipt &receipt)
	{
		if (!armed_ || !ticket || pending_ != ticket || running_ || !read || !receipt)
			return false;
		pending_ = 0;
		auto now = read();
		if (!valid(now, revision)) {
			disarm("Disarmed: collection, scene or workflow changed.");
			return false;
		}
		if (now.program != trigger_) {
			status_ = "Scene left before execution.";
			return false;
		}
		lastRun_ = elapsed;
		const auto recipe = recipe_;
		const auto epoch = epoch_;
		WorkflowReview review;
		int satisfied = 0;
		if (!review.prepareSaved(recipe, now, satisfied)) {
			disarm("Disarmed: recipe preflight failed.");
			receipt(status());
			return false;
		}
		running_ = true;
		int applied = 0;
		bool ok = true;
		while (review.remaining() > 0) {
			now = read();
			if (!armed_ || epoch_ != epoch || !valid(now, revision) || now.program != trigger_) {
				ok = false;
				break;
			}
			auto desc = review.description().section(QChar(10), 0, 0);
			auto result = review.apply(now);
			receipt(desc + ": " + result);
			if (result != "verified") {
				ok = false;
				break;
			}
			++applied;
		}
		running_ = false;
		if (!armed_ || epoch_ != epoch)
			return false;
		if (!ok) {
			disarm("Disarmed: automatic workflow stopped after " + QString::number(applied) +
			       " verified step(s).");
			receipt(status());
			return false;
		}
		status_ = QString("%1 verified, %2 already satisfied.").arg(applied).arg(satisfied);
		receipt(status());
		return true;
	}

private:
	bool reject(QString s)
	{
		status_ = std::move(s);
		return false;
	}
	bool valid(const ActionSnapshot &now, uint64_t revision) const
	{
		if (revision != revision_ || now.program.isEmpty() || now.collection != recipe_.collection)
			return false;
		int matches = 0;
		for (const auto &s : now.scenes)
			if (s.uuid == trigger_ && s.name == triggerName_)
				++matches;
		return matches == 1;
	}
	SavedWorkflow recipe_;
	QString trigger_, triggerName_, lastScene_, status_ = "Not armed.";
	uint64_t revision_ = 0, epoch_ = 0, pending_ = 0;
	qint64 lastRun_ = -1;
	bool armed_ = false, running_ = false;
};
} // namespace soma
