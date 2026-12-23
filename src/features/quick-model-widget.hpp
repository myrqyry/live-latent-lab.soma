#pragma once
#include "../soma/synapse.hpp"
#include <QComboBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QPointer>
#include <QSignalBlocker>
#include <QSizePolicy>
#include <QTimer>
#include <QVBoxLayout>
#include <QWidget>
#include <memory>
#include <optional>

// A shortcut to an existing role runtime, not a second model
// owner. Selection alone never launches a model or changes sharing/context.
class SomaQuickModelWidget final : public QWidget {
public:
	explicit SomaQuickModelWidget(std::shared_ptr<soma::Synapse> runtime, QWidget *parent = nullptr,
				      bool embedding = false)
		: QWidget(parent),
		  runtime_(std::move(runtime)),
		  embedding_(embedding)
	{
		auto *layout = new QVBoxLayout(this);
		layout->setContentsMargins(0, 0, 0, 0);
		const QString prefix = embedding_ ? "soma-embedding-quick-" : "soma-quick-";
		auto *row = new QHBoxLayout;
		profiles_ = new QComboBox(this);
		profiles_->setObjectName(prefix + "profile");
		profiles_->setAccessibleName(embedding_ ? "Saved embedding model profile"
							: "Saved generation model profile");
		profiles_->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
		profiles_->setMinimumContentsLength(8);
		row->addWidget(profiles_, 1);
		start_ = new QPushButton("Start", this);
		start_->setObjectName(prefix + "start");
		stop_ = new QPushButton("Stop", this);
		stop_->setObjectName(prefix + "stop");
		stop_->setToolTip(embedding_
					  ? "Stop only Soma’s owned embedding server."
					  : "Stop Soma’s owned generation server, not external or embedding servers.");
		row->addWidget(start_);
		row->addWidget(stop_);
		layout->addLayout(row);
		status_ = new QLabel(this);
		status_->setObjectName(prefix + "status");
		status_->setTextFormat(Qt::PlainText);
		status_->setWordWrap(true);
		status_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
		layout->addWidget(status_);
		connect(profiles_, &QComboBox::currentIndexChanged, this, [this] {
			error_.clear();
			sync();
		});
		connect(start_, &QPushButton::clicked, this, [this] {
			if (!runtime_->active() || model().running())
				return;
			const auto config = selected();
			if (!config)
				return;
			error_.clear();
			const auto name = profiles_->currentText();
			if (!runtime_->startManaged(*config))
				error_ = runtime_->modelAdmissionStatus();
			else if (!runtime_->profiles().remember(name, embedding_))
				error_ = runtime_->profiles().error();
			sync();
		});
		connect(stop_, &QPushButton::clicked, this, [this] {
			if (model().running()) {
				if (embedding_)
					runtime_->stopEmbedding();
				else
					runtime_->stopManaged();
			}
			sync();
		});
		QPointer<SomaQuickModelWidget> guard(this);
		modelListener_ = model().listeners().add([guard] {
			if (guard)
				guard->sync();
		});
		profileListener_ = runtime_->profiles().listeners().add([guard] {
			if (guard)
				guard->sync();
		});
		sync();
	}

	~SomaQuickModelWidget() override
	{
		model().listeners().remove(modelListener_);
		runtime_->profiles().listeners().remove(profileListener_);
	}

private:
	soma::ManagedModel &model() const { return embedding_ ? runtime_->embeddingModel() : runtime_->managed(); }
	std::optional<soma::ManagedModel::Config> selected() const
	{
		if (profiles_->currentIndex() <= 0 || !runtime_->profiles().available())
			return {};
		for (const auto &row : runtime_->profiles().rows())
			if (row.config.embedding == embedding_ && row.name == profiles_->currentText())
				return row.config;
		return {};
	}
	void sync()
	{
		QStringList names{embedding_ ? "Embedding profile" : "Generation profile"};
		if (runtime_->profiles().available())
			for (const auto &row : runtime_->profiles().rows())
				if (row.config.embedding == embedding_)
					names.append(row.name);
		if (names != names_) {
			const auto previous = profiles_->currentIndex() > 0 ? profiles_->currentText()
					      : names_.isEmpty()            ? runtime_->profiles().lastUsed(embedding_)
									    : QString{};
			const QSignalBlocker blocker(profiles_);
			profiles_->clear();
			profiles_->addItems(names);
			const int index = names.indexOf(previous, 1);
			profiles_->setCurrentIndex(index > 0 ? index : 0);
			names_ = names;
		}
		const bool running = model().running();
		const bool active = runtime_->active();
		if (running)
			error_.clear();
		profiles_->setEnabled(active && !running && names.size() > 1);
		start_->setEnabled(active && !running && selected().has_value());
		start_->setToolTip(running             ? "Stop the current model first."
				   : !active           ? "Soma is shutting down."
				   : names.size() <= 1 ? "Save a profile for this role in Models first."
				   : !selected()       ? "Choose a saved profile for this role."
						       : "Explicitly start the selected local model.");
		stop_->setEnabled(running);
		const auto message = QString(embedding_ ? "Embeddings: " : "Generation: ") +
				     (error_.isEmpty() ? model().status() : error_);
		if (status_->text() != message)
			status_->setText(message);
	}
	std::shared_ptr<soma::Synapse> runtime_;
	bool embedding_;
	QComboBox *profiles_;
	QPushButton *start_, *stop_;
	QLabel *status_;
	QStringList names_;
	QString error_;
	quint64 modelListener_ = 0, profileListener_ = 0;
};
