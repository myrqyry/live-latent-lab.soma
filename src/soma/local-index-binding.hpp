#pragma once
#include "managed-model.hpp"
#include "vector-index.hpp"
#include <QThread>
#include <memory>
namespace soma {
// Explicit bind: hash the exact launch artifacts off the GUI thread.
// The ready model and revision are revalidated before every operation.
class LocalIndexBinding final : public QObject {
public:
	LocalIndexBinding(ManagedModel &model, QString root) : model_(model), root_(std::move(root)) {}
	~LocalIndexBinding() override { shutdown(); }
	bool busy() const { return worker_ != nullptr; }
	uint64_t bindingRevision() const { return bindingRevision_; }
	QString status() const
	{
		if (busy())
			return "Verifying embedding artifacts…";
		if (root_.isEmpty())
			return "Local index storage unavailable.";
		if (usable())
			return "Bound space: " + space_.left(16) + "… (raw-v1)";
		return status_.isEmpty() ? QString("Bind a ready managed embedding model first.") : status_;
	}
	bool bind()
	{
		if (closed_ || busy() || root_.isEmpty())
			return false;
		const auto spec = model_.embeddingSpace();
		if (!spec) {
			status_ = "Ready embedding model or unchanged artifacts required.";
			return false;
		}
		space_.clear();
		++bindingRevision_;
		revision_ = model_.revision();
		auto result = std::make_shared<QString>();
		worker_ = QThread::create([spec, result] {
			*result = spec->fingerprint([] { return QThread::currentThread()->isInterruptionRequested(); });
		});
		auto *thread = worker_;
		connect(worker_, &QThread::finished, this, [this, result, thread] {
			if (worker_ != thread)
				return;
			auto *finished = worker_;
			worker_ = nullptr;
			finished->wait();
			delete finished;
			if (model_.revision() != revision_ || !model_.embeddingSpace() || result->isEmpty()) {
				status_ = "Embedding artifacts changed or verification failed; index not bound.";
				return;
			}
			space_ = *result;
			status_.clear();
		});
		worker_->start();
		return true;
	}
	bool usable() const
	{
		return !closed_ && !busy() && !space_.isEmpty() && revision_ == model_.revision() &&
		       model_.embeddingSpace().has_value();
	}
	QString identity() const { return usable() ? space_ : QString{}; }
	std::optional<VectorIndex> index() const
	{
		if (!usable())
			return {};
		return VectorIndex(root_, space_);
	}
	void shutdown()
	{
		closed_ = true;
		space_.clear();
		if (worker_) {
			disconnect(worker_, nullptr, this, nullptr);
			worker_->requestInterruption();
			worker_->wait();
			delete worker_;
			worker_ = nullptr;
		}
	}

private:
	ManagedModel &model_;
	QString root_, space_, status_;
	uint64_t revision_ = 0, bindingRevision_ = 0;
	QThread *worker_ = nullptr;
	bool closed_ = false;
};
} // namespace soma
