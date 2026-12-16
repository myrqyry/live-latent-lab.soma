#pragma once
#include "../soma/synapse.hpp"
#include <QComboBox>
#include <QLabel>
#include <QVBoxLayout>
#include <functional>
#include <memory>
#include <utility>

// Shared foreground provider selection, not a second runtime or credential
// store. Each workspace explicitly chooses whether to use Connections.
class SomaForegroundProvider final : public QWidget {
public:
	using Target = std::function<std::optional<soma::ExternalGenerationTarget>()>;
	using Stamp = std::pair<uint64_t, uint64_t>;
	SomaForegroundProvider(std::shared_ptr<soma::Synapse> runtime, const QString &prefix, QWidget *parent)
		: QWidget(parent),
		  runtime_(std::move(runtime))
	{
		auto *layout = new QVBoxLayout(this);
		layout->setContentsMargins(0, 0, 0, 0);
		choice_ = new QComboBox(this);
		choice_->setObjectName(prefix + "-provider");
		choice_->setAccessibleName("Local model provider");
		choice_->addItem("Managed local model");
		choice_->addItem("External model from Connections");
		layout->addWidget(choice_);
		status_ = new QLabel(this);
		status_->setTextFormat(Qt::PlainText);
		status_->setWordWrap(true);
		layout->addWidget(status_);
		connect(choice_, &QComboBox::currentIndexChanged, this, [this] {
			++epoch_;
			if (onChanged)
				onChanged();
			sync();
		});
		sync();
	}
	void setExternalTarget(Target target)
	{
		target_ = std::move(target);
		++epoch_;
		if (onChanged)
			onChanged();
		sync();
	}
	void setExternal(bool external) { choice_->setCurrentIndex(external ? 1 : 0); }
	bool external() const { return choice_->currentIndex() == 1; }
	Stamp stamp() const
	{
		if (!external())
			return {epoch_, runtime_->managed().revision()};
		const auto t = current();
		return {epoch_, t ? t->revision : 0};
	}
	bool ready() const
	{
		if (!runtime_->active())
			return false;
		if (!external())
			return runtime_->managed().ready();
		const auto t = current();
		return t &&
		       soma::LlamaClient::validRequest(t->port, t->model,
						       QJsonArray{QJsonObject{{"role", "user"}, {"content", "probe"}}},
						       t->key, 1);
	}
	void sync()
	{
		status_->setVisible(external());
		const auto t = external() ? current() : std::nullopt;
		status_->setText(t && ready() ? QString("127.0.0.1:%1 · %2 (external server controls routing)")
							.arg(t->port)
							.arg(t->model)
					      : "Set a model ID and port in Setup → Connections.");
	}
	QString unavailable() const
	{
		return external() ? "Configure the external model in Connections."
				  : "Start a managed generation model.";
	}
	bool submit(const QString &prompt, soma::LlamaClient::Completion completion, int tokens,
		    bool jsonObject = false)
	{
		return submitMessages(QJsonArray{QJsonObject{{"role", "user"}, {"content", prompt}}},
				      std::move(completion), tokens, jsonObject);
	}
	bool submitMessages(const QJsonArray &messages, soma::LlamaClient::Completion completion, int tokens,
			    bool jsonObject = false)
	{
		if (!ready())
			return false;
		if (!external())
			return runtime_->chatManagedMessages(messages, std::move(completion), tokens, jsonObject);
		const auto t = current();
		return t && runtime_->chatExternalMessages(*t, messages, std::move(completion), qMax(tokens, 1536),
							   jsonObject);
	}
	bool submitMedia(const QString &prompt, const QList<soma::LocalMedia> &media,
			 soma::LlamaClient::Completion completion, int tokens = 256)
	{
		if (!ready())
			return false;
		if (!external())
			return runtime_->chatManagedMediaBatch(prompt, media, std::move(completion), tokens);
		const auto t = current();
		return t && runtime_->chatExternalImages(*t, prompt, media, std::move(completion), qMax(tokens, 1536));
	}
	bool submitCopilot(const QString &prompt, const QJsonArray &tools, const QJsonArray &history,
			   soma::LlamaClient::Completion completion, std::function<QJsonObject(QString)> readSense = {},
			   const QString &searchProgram = {})
	{
		if (!ready())
			return false;
		if (!external())
			return runtime_->chatManagedActionTools(prompt, tools, true, std::move(completion), 1536, true,
								history, std::move(readSense), searchProgram);
		const auto t = current();
		return t && runtime_->chatExternalActionTools(*t, prompt, tools, true, std::move(completion), 2048,
							      true, history, std::move(readSense), searchProgram);
	}
	std::function<void()> onChanged;

private:
	std::optional<soma::ExternalGenerationTarget> current() const { return target_ ? target_() : std::nullopt; }
	std::shared_ptr<soma::Synapse> runtime_;
	Target target_;
	QComboBox *choice_;
	QLabel *status_;
	uint64_t epoch_ = 0;
};
