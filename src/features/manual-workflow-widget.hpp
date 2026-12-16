#pragma once
#include "../soma/obs-actions.hpp"
#include <QComboBox>
#include <QCheckBox>
#include <QDoubleSpinBox>
#include <QSpinBox>
#include <QFormLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QSignalBlocker>
#include <QToolButton>
#include <QVBoxLayout>
#include <QHBoxLayout>

class SomaManualWorkflowWidget final : public QWidget {
public:
	using Snapshot = std::function<soma::ActionSnapshot()>;
	using Save = std::function<QString(const QString &, const QString &, const QJsonArray &)>;
	SomaManualWorkflowWidget(Snapshot snapshot, Save save, QWidget *parent)
		: QWidget(parent),
		  snapshot_(std::move(snapshot)),
		  save_(std::move(save))
	{
		auto *layout = new QVBoxLayout(this);
		layout->setContentsMargins(0, 0, 0, 0);
		auto *toggle = new QToolButton(this);
		toggle->setObjectName("soma-manual-workflow-toggle");
		toggle->setText("Build reviewed action recipe");
		toggle->setCheckable(true);
		toggle->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
		toggle->setArrowType(Qt::RightArrow);
		layout->addWidget(toggle);
		auto *panel = new QWidget(this);
		auto *body = new QVBoxLayout(panel);
		body->setContentsMargins(0, 0, 0, 0);
		layout->addWidget(panel);
		auto *hint = new QLabel(
			"For typed OBS actions not represented in Cue Deck, build up to four desired actions, even if already satisfied. Saving does not execute them. Prepare the saved workflow to review current state before applying.",
			panel);
		hint->setWordWrap(true);
		body->addWidget(hint);
		name_ = new QLineEdit(panel);
		name_->setObjectName("soma-manual-workflow-name");
		name_->setPlaceholderText("New workflow name");
		body->addWidget(name_);
		op_ = new QComboBox(panel);
		op_->setObjectName("soma-manual-workflow-op");
		for (const auto &pair :
		     QList<QPair<QString, QString>>{{"Mute / unmute input", "set_input_mute"},
						    {"Input volume", "set_input_volume"},
						    {"Switch program scene", "set_current_program_scene"},
						    {"Source visibility", "set_scene_item_enabled"},
						    {"Filter enabled", "set_source_filter_enabled"},
						    {"Source transform", "set_scene_item_transform"}})
			op_->addItem(pair.first, pair.second);
		body->addWidget(op_);
		target_ = new QComboBox(panel);
		target_->setObjectName("soma-manual-workflow-target");
		target_->setAccessibleName("Workflow action target");
		target_->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
		target_->setMinimumContentsLength(12);
		body->addWidget(target_);
		auto *refresh = new QPushButton("Refresh action targets", panel);
		refresh->setObjectName("soma-manual-workflow-refresh");
		body->addWidget(refresh);
		state_ = new QComboBox(panel);
		state_->setObjectName("soma-manual-workflow-state");
		body->addWidget(state_);
		volume_ = new QDoubleSpinBox(panel);
		volume_->setObjectName("soma-manual-workflow-volume");
		volume_->setRange(0, 100);
		volume_->setDecimals(1);
		volume_->setSuffix("% linear gain");
		volume_->setValue(100);
		body->addWidget(volume_);
		transform_ = new QWidget(panel);
		auto *form = new QFormLayout(transform_);
		form->setContentsMargins(0, 0, 0, 0);
		form->setRowWrapPolicy(QFormLayout::WrapLongRows);
		position_ = new QCheckBox("Set position (canvas pixels)", transform_);
		scale_ = new QCheckBox("Set scale (multipliers)", transform_);
		rotate_ = new QCheckBox("Set rotation (degrees)", transform_);
		auto spin = [&](const QString &id, double low, double high, double initial) {
			auto *v = new QDoubleSpinBox(transform_);
			v->setObjectName("soma-manual-workflow-" + id);
			v->setRange(low, high);
			v->setDecimals(3);
			v->setValue(initial);
			return v;
		};
		x_ = spin("x", -32768, 32768, 0);
		y_ = spin("y", -32768, 32768, 0);
		sx_ = spin("scale-x", .01, 16, 1);
		sy_ = spin("scale-y", .01, 16, 1);
		angle_ = spin("rotation", -360, 360, 0);
		form->addRow(position_);
		form->addRow("X", x_);
		form->addRow("Y", y_);
		form->addRow(scale_);
		form->addRow("Scale X", sx_);
		form->addRow("Scale Y", sy_);
		form->addRow(rotate_);
		form->addRow("Rotation", angle_);
		anchor_ = new QCheckBox("Set position anchor", transform_);
		anchor_->setObjectName("soma-manual-workflow-set-anchor");
		anchorChoice_ = new QComboBox(transform_);
		anchorChoice_->setObjectName("soma-manual-workflow-anchor");
		for (const auto &v : soma::anchor_values())
			anchorChoice_->addItem(soma::anchor_label(v.toInt()), v.toInt());
		anchorChoice_->setToolTip(
			"Coordinates refer to the selected anchor; changing the anchor alone may move the visible source.");
		form->addRow(anchor_);
		form->addRow("Anchor", anchorChoice_);

		crop_ = new QCheckBox("Set crop (source pixels)", transform_);
		form->addRow(crop_);
		const QStringList sides{"Left", "Top", "Right", "Bottom"};
		for (int i = 0; i < 4; ++i) {
			auto *side = new QSpinBox(transform_);
			side->setObjectName("soma-manual-workflow-crop-" + sides[i].toLower());
			side->setRange(0, 32768);
			cropSides_[i] = side;
			form->addRow(sides[i], side);
		}
		body->addWidget(transform_);
		add_ = new QPushButton("Add step", panel);
		add_->setObjectName("soma-manual-workflow-add");
		body->addWidget(add_);
		steps_ = new QListWidget(panel);
		steps_->setObjectName("soma-manual-workflow-steps");
		steps_->setWordWrap(true);
		steps_->setMaximumHeight(150);
		body->addWidget(steps_);
		auto *row = new QHBoxLayout;
		up_ = new QPushButton("Up", panel);
		down_ = new QPushButton("Down", panel);
		remove_ = new QPushButton("Remove step", panel);
		up_->setObjectName("soma-manual-workflow-up");
		down_->setObjectName("soma-manual-workflow-down");
		remove_->setObjectName("soma-manual-workflow-remove");
		row->addWidget(up_);
		row->addWidget(down_);
		row->addWidget(remove_);
		body->addLayout(row);
		saveButton_ = new QPushButton("Save new workflow", panel);
		saveButton_->setObjectName("soma-manual-workflow-save");
		body->addWidget(saveButton_);
		status_ = new QLabel(panel);
		status_->setObjectName("soma-manual-workflow-status");
		status_->setTextFormat(Qt::PlainText);
		status_->setWordWrap(true);
		body->addWidget(status_);
		panel->hide();
		connect(toggle, &QToolButton::toggled, this, [=](bool on) {
			toggle->setArrowType(on ? Qt::DownArrow : Qt::RightArrow);
			panel->setVisible(on);
			if (on)
				refreshTargets();
		});
		connect(refresh, &QPushButton::clicked, this, [this] { refreshTargets(); });
		connect(op_, &QComboBox::currentIndexChanged, this, [this] { populate(); });
		connect(target_, &QComboBox::currentIndexChanged, this, [this] { sync(); });
		connect(name_, &QLineEdit::textChanged, this, [this] { sync(); });
		for (auto *v : {position_, scale_, rotate_, crop_, anchor_})
			connect(v, &QCheckBox::toggled, this, [this] { sync(); });
		connect(steps_, &QListWidget::currentRowChanged, this, [this] { sync(); });
		connect(add_, &QPushButton::clicked, this, [this] { addStep(); });
		connect(up_, &QPushButton::clicked, this, [this] { move(-1); });
		connect(down_, &QPushButton::clicked, this, [this] { move(1); });
		connect(remove_, &QPushButton::clicked, this, [this] {
			const int i = steps_->currentRow();
			if (i >= 0 && i < recipes_.size()) {
				recipes_.removeAt(i);
				delete steps_->takeItem(i);
			}
			if (recipes_.isEmpty())
				draftCollection_.clear();
			sync();
		});
		connect(saveButton_, &QPushButton::clicked, this, [this] {
			if (!snapshot_ || !save_ || !saveButton_->isEnabled())
				return;
			const auto now = snapshot_();
			soma::WorkflowReview validation;
			int skipped = 0;
			if (!validation.prepareSaved({{}, name_->text(), draftCollection_, recipes_}, now, skipped)) {
				status_->setText(
					"Targets changed or wrong collection. Refresh and rebuild the affected steps.");
				return;
			}
			const auto error = save_(name_->text(), draftCollection_, recipes_);
			if (!error.isEmpty()) {
				status_->setText(error);
				return;
			}
			clearDraft();
			refreshTargets();
			status_->setText("Workflow saved. Nothing executed. Prepare saved to review.");
		});
		populate();
	}
	void clearDraft()
	{
		recipes_ = {};
		draftCollection_.clear();
		catalog_ = {};
		steps_->clear();
		name_->clear();
		status_->clear();
		populate();
	}

private:
	QString operation() const { return op_->currentData().toString(); }
	void refreshTargets()
	{
		catalog_ = snapshot_ ? snapshot_() : soma::ActionSnapshot{};
		populate();
		status_->setText(catalog_.collection.isEmpty()
					 ? "Scene collection unavailable."
					 : "Select a target. Existing draft steps retain exact identities.");
	}
	void populate()
	{
		const auto op = operation();
		const QSignalBlocker block(target_), blockState(state_);
		target_->clear();
		target_->addItem("Select target");
		auto add = [&](QString label, QString token) {
			target_->addItem(soma::review_label(label), token);
		};
		if (op == "set_current_program_scene" && !catalog_.program.isEmpty()) {
			for (qsizetype i = 0; i < catalog_.scenes.size(); ++i)
				add(catalog_.scenes[i].name, "s" + QString::number(i + 1));
		} else if (op == "set_input_mute" || op == "set_input_volume") {
			for (qsizetype i = 0; i < catalog_.audio.size(); ++i)
				add(catalog_.audio[i].name, "a" + QString::number(i + 1));
		} else if (op == "set_scene_item_enabled" || op == "set_scene_item_transform") {
			for (qsizetype i = 0; i < catalog_.items.size(); ++i) {
				const auto &r = catalog_.items[i];
				if (op == "set_scene_item_transform" && r.transform.isEmpty())
					continue;
				add(r.ownerName + " / " + r.name + " (item " + QString::number(r.id) + ")",
				    "i" + QString::number(i + 1));
			}
		} else if (op == "set_source_filter_enabled") {
			for (qsizetype i = 0; i < catalog_.filters.size(); ++i) {
				const auto &r = catalog_.filters[i];
				add(r.ownerName + " / " + r.name, "f" + QString::number(i + 1));
			}
		}
		state_->clear();
		if (op == "set_input_mute") {
			state_->addItem("Mute", true);
			state_->addItem("Unmute", false);
		} else if (op == "set_scene_item_enabled") {
			state_->addItem("Show", true);
			state_->addItem("Hide", false);
		} else {
			state_->addItem("Enable", true);
			state_->addItem("Disable", false);
		}
		state_->setVisible(op != "set_current_program_scene" && op != "set_input_volume" &&
				   op != "set_scene_item_transform");
		volume_->setVisible(op == "set_input_volume");
		transform_->setVisible(op == "set_scene_item_transform");
		sync();
	}
	void sync()
	{
		x_->setEnabled(position_->isChecked());
		y_->setEnabled(position_->isChecked());
		sx_->setEnabled(scale_->isChecked());
		sy_->setEnabled(scale_->isChecked());
		angle_->setEnabled(rotate_->isChecked());
		anchorChoice_->setEnabled(anchor_->isChecked());
		for (auto *side : cropSides_)
			side->setEnabled(crop_->isChecked());
		add_->setEnabled(!catalog_.collection.isEmpty() && target_->currentIndex() > 0 && recipes_.size() < 4 &&
				 (draftCollection_.isEmpty() || draftCollection_ == catalog_.collection) &&
				 (operation() != "set_scene_item_transform" || position_->isChecked() ||
				  scale_->isChecked() || rotate_->isChecked() || crop_->isChecked() ||
				  anchor_->isChecked()));
		const auto i = steps_->currentRow();
		up_->setEnabled(i > 0);
		down_->setEnabled(i >= 0 && i + 1 < recipes_.size());
		remove_->setEnabled(i >= 0);
		saveButton_->setEnabled(!name_->text().trimmed().isEmpty() && soma::valid_recipe(recipes_));
	}
	void addStep()
	{
		if (!add_->isEnabled() || !snapshot_)
			return;
		const auto op = operation();
		QJsonValue value = state_->currentData().toBool();
		if (op == "set_current_program_scene")
			value = true;
		if (op == "set_input_volume")
			value = volume_->value() / 100.;
		if (op == "set_scene_item_transform") {
			QJsonObject fields;
			if (position_->isChecked()) {
				fields["x"] = x_->value();
				fields["y"] = y_->value();
			}
			if (scale_->isChecked()) {
				fields["scale_x"] = sx_->value();
				fields["scale_y"] = sy_->value();
			}
			if (rotate_->isChecked())
				fields["rotation"] = angle_->value();
			if (anchor_->isChecked())
				fields["alignment"] = anchorChoice_->currentData().toInt();
			if (crop_->isChecked()) {
				QJsonArray crop;
				for (auto *side : cropSides_)
					crop.append(side->value());
				fields["crop"] = crop;
			}
			value = fields;
		}
		soma::ActionReview action;
		const auto json = QJsonDocument(QJsonObject{{"op", op},
							    {"target", target_->currentData().toString()},
							    {"value", value}})
					  .toJson(QJsonDocument::Compact);
		if (!action.prepare(QString::fromUtf8(json), catalog_, true)) {
			status_->setText("Invalid action.");
			return;
		}
		auto next = recipes_;
		next.append(action.recipe());
		soma::WorkflowReview validation;
		int skipped = 0;
		if (!soma::valid_recipe(next) ||
		    !validation.prepareSaved({{}, {}, catalog_.collection, next}, snapshot_(), skipped)) {
			status_->setText("Duplicate, unavailable or changed target; nothing added. Refresh if needed.");
			return;
		}
		recipes_ = next;
		draftCollection_ = catalog_.collection;
		const auto recipe = action.recipe();
		if (op == "set_input_volume" || op == "set_scene_item_transform") {
			QStringList values;
			if (op == "set_input_volume")
				values.append(QString::number(volume_->value()) + "% linear");
			else
				for (const auto &key : value.toObject().keys())
					values.append(
						key + ": " +
						(key == "crop"
							 ? QString::fromUtf8(
								   QJsonDocument(value.toObject().value(key).toArray())
									   .toJson(QJsonDocument::Compact))
						 : key == "alignment"
							 ? soma::anchor_label(value.toObject().value(key).toInt())
							 : QString::number(value.toObject().value(key).toDouble())));
			steps_->addItem((op == "set_input_volume" ? "Set volume: " : "Transform: ") +
					soma::review_label(recipe.value("name").toString()) +
					(op == "set_scene_item_transform"
						 ? " in " + soma::review_label(recipe.value("owner_name").toString()) +
							   " (item " + recipe.value("item_id").toString() + ")"
						 : QString{}) +
					" · " + values.join("; "));
		} else
			steps_->addItem(action.description());
		steps_->setCurrentRow(steps_->count() - 1);
		status_->setText("Step added. Nothing executed.");
		sync();
	}
	void move(int delta)
	{
		const int i = steps_->currentRow(), j = i + delta;
		if (i < 0 || j < 0 || j >= recipes_.size())
			return;
		const auto step = recipes_.at(i);
		recipes_.removeAt(i);
		recipes_.insert(j, step);
		auto *item = steps_->takeItem(i);
		steps_->insertItem(j, item);
		steps_->setCurrentRow(j);
		sync();
	}
	Snapshot snapshot_;
	Save save_;
	soma::ActionSnapshot catalog_;
	QJsonArray recipes_;
	QString draftCollection_;
	QLineEdit *name_;
	QComboBox *op_, *target_, *state_, *anchorChoice_;
	QDoubleSpinBox *volume_, *x_, *y_, *sx_, *sy_, *angle_;
	QCheckBox *position_, *scale_, *rotate_, *crop_, *anchor_;
	QSpinBox *cropSides_[4];
	QWidget *transform_;
	QListWidget *steps_;
	QPushButton *add_, *saveButton_, *up_, *down_, *remove_;
	QLabel *status_;
};
