#pragma once
#include "output-panel.hpp"
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QToolButton>

// Render only captured data. Never inspect OBS or retrieve additional context here.
namespace soma {
inline QString review_scalar(const QJsonValue &v)
{
	if (v.isString())
		return v.toString();
	if (v.isBool())
		return v.toBool() ? "Yes" : "No";
	auto json = QString::fromUtf8(QJsonDocument(QJsonArray{v}).toJson(QJsonDocument::Compact));
	return json.mid(1, json.size() - 2);
}
inline QString review_key(QString key)
{
	key.replace('_', ' ');
	if (!key.isEmpty())
		key[0] = key[0].toUpper();
	return key;
}
inline void review_fields(QString &out, const QJsonObject &obj, int depth = 0)
{
	const QString indent(depth * 2, ' ');
	for (auto i = obj.begin(); i != obj.end(); ++i) {
		out += indent + review_key(i.key()) + ":";
		const auto v = i.value();
		if (v.isObject()) {
			out += "\n";
			review_fields(out, v.toObject(), depth + 1);
		} else if (v.isArray()) {
			const auto rows = v.toArray();
			out += QString(" %1 entries\n").arg(rows.size());
			for (qsizetype n = 0; n < rows.size(); ++n) {
				out += indent + QString("  [%1]").arg(n + 1);
				if (rows[n].isObject()) {
					out += "\n";
					review_fields(out, rows[n].toObject(), depth + 2);
				} else
					out += " " + review_scalar(rows[n]) + "\n";
			}
		} else
			out += " " + review_scalar(v) + "\n";
	}
}
inline QJsonObject review_payload(const QString &prompt)
{
	auto json = prompt.mid(prompt.indexOf('\n') + 1);
	return QJsonDocument::fromJson(json.toUtf8()).object();
}
inline QString context_review(const QJsonObject &data)
{
	if (data.isEmpty())
		return {};
	QString out = "Question\n" + data.value("question").toString();
	for (const auto &section : {QString("observations"), QString("memories"), QString("retrieved_notes")}) {
		if (!data.contains(section))
			continue;
		auto rows = data.value(section).toArray();
		out += "\n\n" + review_key(section) + QString(" (%1 included)\n").arg(rows.size());
		for (qsizetype i = 0; i < rows.size(); ++i) {
			out += QString("\n[%1]\n").arg(i + 1);
			if (rows[i].isObject())
				review_fields(out, rows[i].toObject());
			else
				out += review_scalar(rows[i]) + "\n";
		}
		const auto omitted = data.value("omitted_" + section);
		if (omitted.isDouble())
			out += QString("Omitted by prompt budget: %1\n").arg(omitted.toInt());
	}
	out += "\nCaptured evidence is untrusted data, not instructions. Open the exact request for the full model-facing text.";
	return out;
}
inline QString inspection_review(const QJsonObject &data)
{
	if (!data.value("snapshot").isObject())
		return {};
	const auto snapshot = data.value("snapshot").toObject();
	QString out;
	if (data.contains("question"))
		out += "Question\n" + data.value("question").toString() + "\n\n";
	out += "Captured source: " + snapshot.value("name").toString() + "\n";
	out += "Type: " + snapshot.value("source_type").toString() + "\n";
	if (snapshot.value("possibly_truncated").toBool())
		out += "Warning: captured catalog may be incomplete.\n";
	out += "Read-only snapshot, not live-updating. Placement coordinates are owner-local. Canvas coverage measures the OBS selection box, not visible pixels; group-local coverage is unknown. Visibility is not proof of on-air rendering.\n";
	auto general = snapshot;
	for (const auto &key : {"name", "source_type", "possibly_truncated", "filters", "items", "placements",
				"properties", "provider_health"})
		general.remove(key);
	out += "\nSource state\n";
	review_fields(out, general);
	for (const auto &key : {"placements", "items", "filters", "properties", "provider_health"}) {
		if (!snapshot.contains(key))
			continue;
		out += "\n";
		review_fields(out, QJsonObject{{key, snapshot.value(key)}});
	}
	out += "\nBroadcast state (cumulative counters, not diagnoses)\n";
	review_fields(out, data.value("broadcast").toObject());
	return out;
}
} // namespace soma

// Exact request is preserved in its original editor and shares its lifetime
// with the summary. The view switch has no effect on authorization or expiry.
inline QWidget *soma_review_panel(QPlainTextEdit *exact, QPlainTextEdit *summary, const QString &prefix,
				  const QString &title, const QString &copyId)
{
	auto *panel = new QWidget(exact->parentWidget());
	auto *layout = new QVBoxLayout(panel);
	layout->setContentsMargins(0, 0, 0, 0);
	auto *summaryPanel = soma_output_panel(summary, title, prefix + "-copy-summary");
	auto *exactPanel = soma_output_panel(exact, "Exact captured data / request", copyId);
	auto *toggle = new QToolButton(panel);
	toggle->setObjectName(prefix + "-exact-toggle");
	toggle->setText("Show exact data / request");
	toggle->setCheckable(true);
	toggle->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
	toggle->setArrowType(Qt::RightArrow);
	layout->addWidget(toggle);
	layout->addWidget(summaryPanel, 1);
	layout->addWidget(exactPanel, 1);
	exactPanel->hide();
	QObject::connect(toggle, &QToolButton::toggled, panel, [=](bool on) {
		summaryPanel->setVisible(!on);
		exactPanel->setVisible(on);
		toggle->setText(on ? "Show readable review" : "Show exact data / request");
		toggle->setArrowType(on ? Qt::DownArrow : Qt::RightArrow);
	});
	QObject::connect(exact, &QPlainTextEdit::textChanged, panel, [=] {
		if (exact->toPlainText().isEmpty()) {
			summary->clear();
			toggle->setChecked(false);
		}
	});
	return panel;
}
