#pragma once
#include "../soma/overlay-kit.hpp"
#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QPlainTextEdit>
#include <QSignalBlocker>
#include <QToolButton>
#include <QVBoxLayout>
#include <QMap>

// A view of the canonical draft, never a second independent source of truth.
// Unspecified fields are omitted; editing an existing URL leaves those keys alone.
class SomaOverlayFields final : public QWidget {
public:
	SomaOverlayFields(QPlainTextEdit *editor, QWidget *parent) : QWidget(parent), editor_(editor)
	{
		auto *layout = new QVBoxLayout(this);
		layout->setContentsMargins(0, 0, 0, 0);
		note_ = new QLabel(
			"Set only the appearance options you want to override. Unspecified options use Overlay Kit defaults or retain existing values.",
			this);
		note_->setWordWrap(true);
		layout->addWidget(note_);
		validation_ = new QLabel(this);
		validation_->setObjectName("soma-overlay-validation");
		validation_->setTextFormat(Qt::PlainText);
		validation_->setWordWrap(true);
		layout->addWidget(validation_);
		fields_ = new QWidget(this);
		layout->addWidget(fields_);
		connect(editor_, &QPlainTextEdit::textChanged, this, [this] { sync(); });
	}
	void setView(const QString &view)
	{
		if (view_ == view)
			return;
		view_ = view;
		auto *old = fields_;
		fields_ = new QWidget(this);
		delete static_cast<QVBoxLayout *>(layout())->replaceWidget(old, fields_);
		delete old;
		rows_.clear();
		groupButtons_.clear();
		auto *column = new QVBoxLayout(fields_);
		column->setContentsMargins(0, 0, 0, 0);
		const QStringList order{"Appearance", "Typography", "Layout & limits", "Motion & transitions",
					"Safe areas"};
		QMap<QString, QFormLayout *> groups;
		for (const auto &group : order) {
			auto *toggle = new QToolButton(fields_);
			toggle->setText(group);
			toggle->setCheckable(true);
			toggle->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
			toggle->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
			auto *body = new QWidget(fields_);
			auto *form = new QFormLayout(body);
			form->setContentsMargins(0, 0, 0, 0);
			form->setRowWrapPolicy(QFormLayout::WrapLongRows);
			form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
			groups.insert(group, form);
			groupButtons_.insert(group, toggle);
			column->addWidget(toggle);
			column->addWidget(body);
			connect(toggle, &QToolButton::toggled, body, [body, toggle](bool on) {
				body->setVisible(on);
				toggle->setArrowType(on ? Qt::DownArrow : Qt::RightArrow);
			});
			toggle->setArrowType(Qt::RightArrow);
			body->hide();
			if (group == "Appearance")
				toggle->setChecked(true);
			// Retire empty groups after the manifest has been populated.
			toggle->setProperty("soma-group", group);
			body->setProperty("soma-group", group);
		}
		for (const auto &entry : soma::overlay_options(view)) {
			const auto def = entry.toObject();
			const auto key = def.value("key").toString();
			const auto kind = def.value("kind").toString();
			Row row;
			row.def = def;
			auto *form = groups.value(groupFor(key));
			const auto label = labelFor(key);
			if (kind == "range") {
				auto *holder = new QWidget(fields_);
				auto *h = new QHBoxLayout(holder);
				h->setContentsMargins(0, 0, 0, 0);
				row.include = new QCheckBox("Set", holder);
				row.include->setObjectName("soma-overlay-include-" + key);
				row.include->setAccessibleName("Override " + label);
				h->addWidget(row.include);
				row.spin = new QDoubleSpinBox(holder);
				row.spin->setObjectName("soma-overlay-field-" + key);
				row.spin->setAccessibleName(label);
				const double step = def.value("step").toDouble(1);
				row.spin->setDecimals(step < 0.1 ? 2 : step < 1 ? 1 : 0);
				row.spin->setRange(def.value("min").toDouble(), def.value("max").toDouble());
				row.spin->setSingleStep(step);
				row.spin->setToolTip(QString("Allowed range %1–%2; step %3.")
							     .arg(row.spin->minimum())
							     .arg(row.spin->maximum())
							     .arg(step));
				row.spin->setKeyboardTracking(false);
				h->addWidget(row.spin, 1);
				form->addRow(label, holder);
				connect(row.include, &QCheckBox::toggled, this, [this, key](bool on) {
					auto &r = rows_[key];
					r.spin->setEnabled(on);
					change(key,
					       on ? QJsonValue(r.spin->value()) : QJsonValue(QJsonValue::Undefined));
				});
				connect(row.spin, &QDoubleSpinBox::valueChanged, this, [this, key, step](double value) {
					auto &r = rows_[key];
					if (!r.include->isChecked())
						return;
					// The manifest uses multiples of step. Spin box text may
					// contain an off-grid value, so make the actual value visible.
					const auto snapped = std::round(value / step) * step;
					{
						const QSignalBlocker block(r.spin);
						r.spin->setValue(snapped);
					}
					change(key, r.spin->value());
				});
			} else {
				row.choice = new QComboBox(fields_);
				row.choice->setObjectName("soma-overlay-field-" + key);
				row.choice->setAccessibleName(label);
				row.choice->addItem("Unspecified");
				if (kind == "toggle") {
					row.choice->addItem("On", true);
					row.choice->addItem("Off", false);
				} else {
					for (const auto &choice : def.value("choices").toArray())
						row.choice->addItem(labelFor(choice.toString()), choice.toString());
				}
				form->addRow(label, row.choice);
				connect(row.choice, &QComboBox::currentIndexChanged, this, [this, key](int index) {
					auto *choice = rows_[key].choice;
					change(key, index <= 0 ? QJsonValue(QJsonValue::Undefined)
							       : QJsonValue::fromVariant(choice->currentData()));
				});
			}
			rows_.insert(key, row);
		}
		for (auto *child : fields_->findChildren<QWidget *>(QString{}, Qt::FindDirectChildrenOnly)) {
			const auto group = child->property("soma-group").toString();
			if (!group.isEmpty() && groups.value(group)->rowCount() == 0)
				child->hide();
		}
		fields_->show();
		sync();
	}

private:
	struct Row {
		QJsonObject def;
		QComboBox *choice = nullptr;
		QCheckBox *include = nullptr;
		QDoubleSpinBox *spin = nullptr;
	};
	static QString groupFor(const QString &key)
	{
		if (key.contains("Safe") || key.contains("Clearance"))
			return "Safe areas";
		if (key.contains("Enter", Qt::CaseInsensitive) || key.contains("Exit", Qt::CaseInsensitive) ||
		    key == "motion" || key == "wallSpeed" || key == "wallDistance" || key == "smoothReflow")
			return "Motion & transitions";
		if (key.startsWith("font") || key == "usernameSize" || key == "letterSpacing" || key == "lineHeight" ||
		    key == "stroke" || key == "shadow")
			return "Typography";
		if (key.contains("Layout") || key.contains("Width") || key.contains("Align", Qt::CaseInsensitive) ||
		    key == "vertical" || key == "spacing" || key == "padding" || key == "spawn" || key == "max" ||
		    key == "ttl" || key == "wallMax" || key == "wallTtl" || key == "size" || key == "wallSize")
			return "Layout & limits";
		return "Appearance";
	}
	static QString labelFor(QString key)
	{
		const QMap<QString, QString> names{{"max", "Maximum messages"},
						   {"ttl", "Message lifetime (s)"},
						   {"size", "Emote size"},
						   {"wallMax", "Maximum emotes"},
						   {"wallTtl", "Emote lifetime (s)"},
						   {"wallSize", "Emote size"},
						   {"wallStyle", "Material"},
						   {"wallColor", "Color palette"},
						   {"wallFinish", "Finish"},
						   {"wallSpeed", "Motion speed"},
						   {"wallDistance", "Motion distance"},
						   {"enterMs", "Entrance duration (ms)"},
						   {"exitMs", "Exit duration (ms)"},
						   {"wallEnterMs", "Entrance duration (ms)"},
						   {"wallExitMs", "Exit duration (ms)"},
						   {"wallField", "Field effect"},
						   {"chatCrispKey", "Crisp key"},
						   {"font", "Font size"},
						   {"chatLayout", "Message layout"}};
		if (names.contains(key))
			return names.value(key);
		if (key.startsWith("wall") && key.size() > 4 && key[4].isUpper())
			key.remove(0, 4);
		else if (key.startsWith("chat") && key.size() > 4 && key[4].isUpper())
			key.remove(0, 4);
		key.replace(QRegularExpression("([a-z0-9])([A-Z])"), R"(\1 \2)");
		key.replace('-', ' ');
		if (!key.isEmpty())
			key[0] = key[0].toUpper();
		return key;
	}
	void change(const QString &key, const QJsonValue &value)
	{
		auto draft = soma::overlay_draft(view_, editor_->toPlainText());
		if (!draft)
			return;
		if (value.isUndefined())
			draft->settings.remove(key);
		else {
			if (!soma::overlay_value(rows_[key].def, value)) {
				sync();
				return;
			}
			draft->settings.insert(key, value);
		}
		const auto json = QString::fromUtf8(QJsonDocument(draft->settings).toJson(QJsonDocument::Indented));
		if (soma::overlay_draft(view_, json))
			editor_->setPlainText(json);
	}
	void sync()
	{
		QString error;
		const auto draft = soma::overlay_draft(view_, editor_->toPlainText(), &error);
		fields_->setEnabled(bool(draft));
		validation_->setText(draft ? QString("%1 appearance overrides · draft only").arg(draft->settings.size())
					   : "Invalid settings — " + error + " Correct Advanced JSON to continue.");
		if (!draft)
			return;
		QMap<QString, int> counts;
		for (auto i = draft->settings.begin(); i != draft->settings.end(); ++i)
			++counts[groupFor(i.key())];
		for (auto i = groupButtons_.begin(); i != groupButtons_.end(); ++i) {
			const auto n = counts.value(i.key());
			i.value()->setText(n ? QString("%1 (%2 set)").arg(i.key()).arg(n) : i.key());
		}
		for (auto i = rows_.begin(); i != rows_.end(); ++i) {
			auto &row = i.value();
			const auto value = draft->settings.value(i.key());
			if (row.choice) {
				const QSignalBlocker block(row.choice);
				const int index = value.isUndefined() ? 0 : row.choice->findData(value.toVariant());
				row.choice->setCurrentIndex(qMax(0, index));
			} else {
				const QSignalBlocker a(row.include), b(row.spin);
				row.include->setChecked(!value.isUndefined());
				row.spin->setValue(value.isUndefined() ? row.spin->minimum() : value.toDouble());
				row.spin->setEnabled(!value.isUndefined());
			}
		}
	}
	QPlainTextEdit *editor_;
	QLabel *note_, *validation_;
	QWidget *fields_;
	QString view_;
	QMap<QString, Row> rows_;
	QMap<QString, QToolButton *> groupButtons_;
};
