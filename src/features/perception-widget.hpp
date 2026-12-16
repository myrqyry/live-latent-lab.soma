#pragma once
#include "output-panel.hpp"
#include "../soma/synapse.hpp"
#include <QPointer>
#include <memory>
#include <QComboBox>
#include <QJsonArray>
#include <QJsonObject>
#include <QLabel>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QTimer>
#include <QVBoxLayout>
#include <QWidget>
#include <functional>

class SomaPerceptionWidget final : public QWidget {
public:
	using Discover = std::function<soma::Perception()>;
	using Read = soma::Synapse::Read;
	SomaPerceptionWidget(Discover discover, std::shared_ptr<soma::Synapse> runtime, QWidget *parent = nullptr)
		: QWidget(parent),
		  discover_(std::move(discover)),
		  runtime_(std::move(runtime))
	{
		auto *layout = new QVBoxLayout(this);
		layout->addWidget(new QLabel(QStringLiteral("Sight channel"), this));
		sight_ = new QComboBox(this);
		sight_->setObjectName("soma-sight-channel");
		layout->addWidget(sight_);
		layout->addWidget(new QLabel(QStringLiteral("Sound channel"), this));
		sound_ = new QComboBox(this);
		sound_->setObjectName("soma-sound-channel");
		layout->addWidget(sound_);
		refresh_ = new QPushButton(QStringLiteral("Discover channels"), this);
		start_ = new QPushButton(QStringLiteral("Start perception"), this);
		start_->setObjectName("soma-perception-start");
		stop_ = new QPushButton(QStringLiteral("Stop and clear"), this);
		stop_->setObjectName("soma-perception-stop");
		layout->addWidget(refresh_);
		layout->addWidget(start_);
		layout->addWidget(stop_);
		output_ = new QPlainTextEdit(this);
		output_->setObjectName("soma-context-preview");
		output_->setReadOnly(true);
		output_->setPlaceholderText(
			QStringLiteral("Opt-in session context (30 seconds; never stored automatically)"));
		layout->addWidget(soma_output_panel(output_, "Session context", "soma-perception-copy"), 1);
		connect(refresh_, &QPushButton::clicked, this, [this] { refresh(); });
		connect(start_, &QPushButton::clicked, this, [this] {
			const auto selected =
				[](QComboBox *combo,
				   const std::vector<soma::Endpoint> &rows) -> std::optional<soma::Endpoint> {
				const int index = combo->currentIndex() - 1;
				if (index < 0 || static_cast<size_t>(index) >= rows.size())
					return {};
				return rows[static_cast<size_t>(index)];
			};
			runtime_->startPerception(selected(sight_, sightRows_), selected(sound_, soundRows_));
		});
		connect(stop_, &QPushButton::clicked, this, [this] { reset(); });
		QPointer<SomaPerceptionWidget> guard(this);
		runtime_->onChanged = [guard] {
			if (guard)
				guard->sync();
		};
		refresh();
		sync();
	}
	QJsonArray evidence() { return runtime_->evidence(); }
	void reset()
	{
		runtime_->stopPerception();
		refresh();
	}
	void collectionChanged() { reset(); }

private:
	void setRunning(bool running)
	{
		refresh_->setEnabled(!running && bool(discover_));
		start_->setEnabled(!running && runtime_->active());
		stop_->setEnabled(running);
		sight_->setEnabled(!running);
		sound_->setEnabled(!running);
	}
	void refresh()
	{
		auto inventory = discover_ ? discover_() : soma::Perception{};
		fill(sight_, inventory.sight, sightRows_, soma::Family::Sight);
		fill(sound_, inventory.sound, soundRows_, soma::Family::Sound);
		const auto restore = [](QComboBox *combo, std::vector<soma::Endpoint> &rows,
					const std::optional<soma::Endpoint> &selected) {
			if (!selected)
				return;
			for (size_t i = 0; i < rows.size(); ++i)
				if (rows[i].channel == selected->channel && rows[i].kind == selected->kind) {
					combo->setCurrentIndex(static_cast<int>(i + 1));
					return;
				}
			rows.push_back(*selected);
			combo->addItem(QString::fromStdString(selected->label) +
				       QStringLiteral(" (selected; unavailable)"));
			combo->setCurrentIndex(combo->count() - 1);
		};
		restore(sight_, sightRows_, runtime_->sightSelection());
		restore(sound_, soundRows_, runtime_->soundSelection());
	}
	static void fill(QComboBox *combo, const soma::Inventory &inventory, std::vector<soma::Endpoint> &rows,
			 soma::Family family)
	{
		combo->clear();
		rows.clear();
		combo->addItem(QStringLiteral("None"));
		if (!inventory.valid)
			return;
		for (const auto &row : inventory.rows) {
			if (!row.enabled || row.ambiguous || (family == soma::Family::Sound && row.kind == "speech"))
				continue;
			rows.push_back(row);
			combo->addItem(QString::fromStdString(row.label));
		}
	}
	void sync()
	{
		setRunning(runtime_->running());
		output_->setPlainText(runtime_->status());
	}

	Discover discover_;
	std::shared_ptr<soma::Synapse> runtime_;
	QComboBox *sight_, *sound_;
	QPushButton *refresh_, *start_, *stop_;
	QPlainTextEdit *output_;
	std::vector<soma::Endpoint> sightRows_, soundRows_;
};
