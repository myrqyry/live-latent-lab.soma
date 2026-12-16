#pragma once
#include <QCheckBox>
#include <QComboBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QMap>
#include <QPlainTextEdit>
#include <QSignalBlocker>
#include <QVBoxLayout>
#include <cmath>
#include <algorithm>
#include <QStringList>
#include <functional>
#include <optional>

// The exact JSON editor is authoritative. Only simple scalar properties are
// edited here; arbitrary schemas/extra keys remain available in Advanced JSON.
class SomaMcpFields final : public QWidget {
public:
	explicit SomaMcpFields(QPlainTextEdit *args, QWidget *parent) : QWidget(parent), args_(args)
	{
		auto *column = new QVBoxLayout(this);
		column->setContentsMargins(0, 0, 0, 0);
		hint_ = new QLabel(this);
		hint_->setTextFormat(Qt::PlainText);
		hint_->setWordWrap(true);
		column->addWidget(hint_);
		connect(args_, &QPlainTextEdit::textChanged, this, [this] { sync(); });
	}
	std::function<void()> onChanged;
	bool validInput() const { return pending_.isEmpty(); }
	void setSchema(const QJsonObject &schema)
	{
		if (schema == schema_ && form_)
			return;
		schema_ = schema;
		pending_.clear();
		delete form_;
		rows_.clear();
		form_ = new QWidget(this);
		auto *layout = new QFormLayout(form_);
		layout->setContentsMargins(0, 0, 0, 0);
		layout->setRowWrapPolicy(QFormLayout::WrapLongRows);
		layout->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
		static_cast<QVBoxLayout *>(this->layout())->addWidget(form_);
		const auto props = schema.value("properties").toObject();
		const auto required = schema.value("required").toArray();
		for (auto i = props.begin(); i != props.end() && rows_.size() < 32; ++i) {
			const auto key = i.key();
			const auto def = i.value().toObject();
			const auto type = def.value("type").toString();
			if (key.isEmpty() || key.size() > 128 ||
			    (type != "string" && type != "integer" && type != "number" && type != "boolean"))
				continue;
			// Avoid misleading controls for alternative/reference schemas.
			bool complex = false;
			for (const auto &keyword : {"$ref", "oneOf", "anyOf", "allOf", "not", "if", "const"})
				complex |= def.contains(keyword);
			if (complex)
				continue;
			Row row;
			row.type = type;
			row.required = required.contains(key);
			auto *label = new QLabel(key + (row.required ? " (required)" : ""), form_);
			label->setTextFormat(Qt::PlainText);
			label->setWordWrap(true);
			const auto description = def.value("description").toString().left(512);
			auto *holder = new QWidget(form_);
			auto *h = new QHBoxLayout(holder);
			h->setContentsMargins(0, 0, 0, 0);
			row.include = new QCheckBox("Set", holder);
			row.include->setObjectName("soma-mcp-include-" + key);
			row.include->setAccessibleName("Include " + key);
			h->addWidget(row.include);
			const auto choices = def.value("enum").toArray();
			if (def.contains("enum")) {
				if (choices.isEmpty() || choices.size() > 64 ||
				    std::any_of(choices.begin(), choices.end(),
						[&](const QJsonValue &v) { return !matches(type, v); })) {
					delete holder;
					delete label;
					continue;
				}
			}
			if (!choices.isEmpty() || type == "boolean") {
				row.combo = new QComboBox(holder);
				row.combo->setObjectName("soma-mcp-field-" + key);
				row.combo->setAccessibleName(key);
				const auto values = choices.isEmpty() ? QJsonArray{false, true} : choices;
				for (const auto &v : values)
					row.combo->addItem(v.isString() ? v.toString() : scalarText(v), v.toVariant());
				row.combo->setToolTip(description);
				h->addWidget(row.combo, 1);
				connect(row.combo, &QComboBox::currentIndexChanged, this, [this, key] { edited(key); });
			} else {
				row.line = new QLineEdit(holder);
				row.line->setObjectName("soma-mcp-field-" + key);
				row.line->setAccessibleName(key);
				row.line->setToolTip(description);
				row.line->setPlaceholderText(type == "string"    ? "Text"
							     : type == "integer" ? "Integer"
										 : "Number");
				h->addWidget(row.line, 1);
				connect(row.line, &QLineEdit::textChanged, this, [this, key] { edited(key); });
			}
			layout->addRow(label, holder);
			rows_.insert(key, row);
			connect(row.include, &QCheckBox::toggled, this, [this, key] { edited(key); });
		}
		sync();
	}

private:
	struct Row {
		QString type;
		bool required = false;
		QCheckBox *include = nullptr;
		QLineEdit *line = nullptr;
		QComboBox *combo = nullptr;
	};
	static bool matches(const QString &type, const QJsonValue &v)
	{
		if (type == "string")
			return v.isString();
		if (type == "boolean")
			return v.isBool();
		return v.isDouble() && std::isfinite(v.toDouble()) &&
		       (type != "integer" || std::trunc(v.toDouble()) == v.toDouble());
	}
	static QString scalarText(const QJsonValue &v)
	{
		auto text = QString::fromUtf8(QJsonDocument(QJsonArray{v}).toJson(QJsonDocument::Compact));
		return text.mid(1, text.size() - 2);
	}
	std::optional<QJsonObject> object() const
	{
		auto raw = args_->toPlainText().toUtf8();
		if (raw.size() > 8192)
			return {};
		QJsonParseError error;
		auto doc = QJsonDocument::fromJson(raw, &error);
		if (error.error != QJsonParseError::NoError || !doc.isObject())
			return {};
		return doc.object();
	}
	void edited(const QString &key)
	{
		auto draft = object();
		if (!draft || !rows_.contains(key))
			return;
		auto &row = rows_[key];
		if (!pending_.isEmpty() && pending_ != key) {
			// Keep the unfinished numeric edit intact. The other edit
			// cannot silently discard it or become an unreviewed call.
			syncRows(*draft, pending_);
			return;
		}
		pending_.clear();
		if (!row.include->isChecked())
			draft->remove(key);
		else {
			QJsonValue value;
			if (row.combo)
				value = QJsonValue::fromVariant(row.combo->currentData());
			else if (row.type == "string")
				value = row.line->text();
			else {
				const auto text = row.line->text();
				QJsonParseError error;
				const auto doc = QJsonDocument::fromJson("[" + text.toUtf8() + "]", &error);
				if (error.error == QJsonParseError::NoError && doc.isArray() && doc.array().size() == 1)
					value = doc.array().first();
			}
			if (!matches(row.type, value)) {
				pending_ = key;
				if (row.line)
					row.line->setEnabled(true);
				hint_->setText("Finish the " + key + " " + row.type +
					       " value, or clear Set. Nothing sent.");
				if (onChanged)
					onChanged();
				return;
			}
			draft->insert(key, value);
		}
		const auto json = QString::fromUtf8(QJsonDocument(*draft).toJson(QJsonDocument::Compact));
		if (json.toUtf8().size() > 8192) {
			pending_ = key;
			hint_->setText("Argument limit exceeded. Shorten " + key + " or clear Set.");
			if (onChanged)
				onChanged();
			return;
		}
		if (args_->toPlainText() != json)
			args_->setPlainText(json);
		else
			sync();
		if (onChanged)
			onChanged();
	}
	void syncRows(const QJsonObject &draft, const QString &skip = {})
	{
		for (auto i = rows_.begin(); i != rows_.end(); ++i) {
			if (i.key() == skip)
				continue;
			auto &r = i.value();
			const auto v = draft.value(i.key());
			const bool present = !v.isUndefined();
			int index = r.combo && present ? r.combo->findData(v.toVariant()) : 0;
			const bool supported = !present || (matches(r.type, v) && (!r.combo || index >= 0));
			const QSignalBlocker includeBlock(r.include);
			r.include->setChecked(present);
			r.include->setEnabled(supported);
			if (r.combo) {
				const QSignalBlocker b(r.combo);
				r.combo->setCurrentIndex(supported ? index : -1);
				r.combo->setEnabled(present && supported);
			} else {
				const QSignalBlocker b(r.line);
				r.line->setText(present && supported
							? (r.type == "string" ? v.toString() : scalarText(v))
							: QString{});
				r.line->setEnabled(present && supported);
			}
		}
	}
	void sync()
	{
		pending_.clear();
		if (!form_)
			return;
		const auto draft = object();
		form_->setEnabled(bool(draft));
		if (!draft) {
			hint_->setText("Correct Advanced arguments JSON before using fields.");
			return;
		}
		syncRows(*draft);
		QStringList missing;
		for (const auto &v : schema_.value("required").toArray())
			if (v.isString() && !draft->contains(v.toString()))
				missing << v.toString().left(128);
		const auto props = schema_.value("properties").toObject();
		hint_->setText(
			(schema_.isEmpty()
				 ? QString("Select a tool.")
				 : QString("%1 native scalar fields. Other values and constraints use Advanced JSON; server validates schema.")
					   .arg(rows_.size())) +
			(missing.isEmpty() ? QString{} : "\nRequired keys not set: " + missing.join(", ")) +
			(props.size() > rows_.size() ? "\nSome properties require Advanced JSON." : ""));
	}
	QPlainTextEdit *args_;
	QLabel *hint_;
	QWidget *form_ = nullptr;
	QJsonObject schema_;
	QMap<QString, Row> rows_;
	QString pending_;
};
