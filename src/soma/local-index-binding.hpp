#pragma once
#include "managed-model.hpp"
#include "vector-index.hpp"
#include "state-listeners.hpp"
#include <QThread>
#include <functional>
#include <memory>
namespace soma {
// Explicit bind: hash the exact launch artifacts off the GUI thread.
// Index operations use the same revision-checked, single-lane ownership.
class LocalIndexBinding final : public QObject {
public:
	Q_DISABLE_COPY_MOVE(LocalIndexBinding);
	using IndexOperation = std::function<void(VectorIndex &)>;
	using IndexCompletion = std::function<void(bool, QString)>;
	LocalIndexBinding(ManagedModel &model, QString root) : model_(model), root_(std::move(root)) {}
	~LocalIndexBinding() override { shutdown(); }
	bool busy() const { return worker_ != nullptr || indexWorker_ != nullptr; }
	uint64_t bindingRevision() const { return bindingRevision_; }
	StateListenerSet &listeners() { return listeners_; }
	QString status() const
	{
		if (worker_)
			return "Verifying embedding artifacts…";
		if (indexWorker_)
			return "Updating local index…";
		if (root_.isEmpty())
			return "Local index storage unavailable.";
		if (usable())
			return "Bound space: " + space_.left(16) + "…";
		return status_.isEmpty() ? QString("Bind a ready managed embedding model first.") : status_;
	}
	bool bind()
	{
		if (closed_ || busy() || root_.isEmpty())
			return false;
		StateListenerNotification notification(listeners_);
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
				listeners_.notify();
				return;
			}
			space_ = *result;
			status_.clear();
			listeners_.notify();
		});
		worker_->start();
		return true;
	}
	bool runIndex(IndexOperation operation, IndexCompletion completion)
	{
		StateListenerNotification notification(listeners_);
		if (closed_ || indexWorker_ || !usable() || !operation || !completion) {
			if (completion)
				completion(false, closed_ ? QStringLiteral("Local index is shut down.")
							  : QStringLiteral("Local index is busy or unavailable."));
			return false;
		}
		const auto root = root_, space = space_;
		const auto binding = bindingRevision_, revision = revision_;
		indexWorker_ = QThread::create([root, space, operation = std::move(operation)] {
			VectorIndex index(root, space);
			operation(index);
		});
		auto *thread = indexWorker_;
		connect(thread, &QThread::finished, this,
			[this, thread, binding, revision, completion = std::move(completion)]() mutable {
				if (indexWorker_ != thread)
					return;
				auto *finished = indexWorker_;
				indexWorker_ = nullptr;
				finished->wait();
				delete finished;
				const bool current = !closed_ && bindingRevision_ == binding && revision_ == revision &&
						     usable();
				completion(
					current,
					current ? QString{}
						: QStringLiteral("Embedding space changed; index result discarded."));
				listeners_.notify();
			});
		indexWorker_->start();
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
		StateListenerNotification notification(listeners_);
		closed_ = true;
		space_.clear();
		stopWorker(worker_);
		stopWorker(indexWorker_);
	}

private:
	static void stopWorker(QThread *&worker)
	{
		if (!worker)
			return;
		worker->disconnect();
		worker->requestInterruption();
		worker->wait();
		delete worker;
		worker = nullptr;
	}
	ManagedModel &model_;
	QString root_, space_, status_;
	uint64_t revision_ = 0, bindingRevision_ = 0;
	QThread *worker_ = nullptr, *indexWorker_ = nullptr;
	bool closed_ = false;
	StateListenerSet listeners_;
};
} // namespace soma
