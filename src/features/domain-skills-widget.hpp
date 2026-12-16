#pragma once
#include "../soma/synapse.hpp"
#include <QComboBox>
#include <QFileDialog>
#include <QLabel>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSignalBlocker>
#include <QToolButton>
#include <QVBoxLayout>
#include <QHBoxLayout>
class SomaDomainSkillsWidget final : public QWidget {
public:
	explicit SomaDomainSkillsWidget(std::shared_ptr<soma::Synapse> runtime, QWidget *parent = nullptr)
		: QWidget(parent),
		  runtime_(std::move(runtime))
	{
		auto *layout = new QVBoxLayout(this);
		layout->setContentsMargins(0, 0, 0, 0);
		auto *toggle = new QToolButton(this);
		toggle->setText("Agent skills");
		toggle->setCheckable(true);
		toggle->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
		toggle->setArrowType(Qt::RightArrow);
		layout->addWidget(toggle);
		auto *panel = new QWidget(this);
		auto *body = new QVBoxLayout(panel);
		body->setContentsMargins(0, 0, 0, 0);
		layout->addWidget(panel);
		panel->hide();
		connect(toggle, &QToolButton::toggled, this, [panel, toggle](bool on) {
			panel->setVisible(on);
			toggle->setArrowType(on ? Qt::DownArrow : Qt::RightArrow);
		});
		auto *note = new QLabel(
			"Shared guidance for explicit Assistant and Agent requests. No new permissions. Imported skills require their name in the question.",
			panel);
		note->setWordWrap(true);
		body->addWidget(note);
		list_ = new QComboBox(panel);
		list_->setObjectName("soma-skills-list");
		body->addWidget(list_);
		preview_ = new QPlainTextEdit(panel);
		preview_->setReadOnly(true);
		preview_->setMaximumHeight(120);
		preview_->setObjectName("soma-skills-preview");
		body->addWidget(preview_);
		auto *buttons = new QHBoxLayout;
		body->addLayout(buttons);
		enabled_ = new QPushButton(panel);
		enabled_->setObjectName("soma-skills-enable");
		buttons->addWidget(enabled_);
		auto *import = new QPushButton("Import SKILL.md…", panel);
		import->setObjectName("soma-skills-import");
		buttons->addWidget(import);
		remove_ = new QPushButton("Remove", panel);
		buttons->addWidget(remove_);
		auto *reload = new QPushButton("Reload settings", panel);
		body->addWidget(reload);
		status_ = new QLabel(panel);
		status_->setTextFormat(Qt::PlainText);
		status_->setWordWrap(true);
		body->addWidget(status_);
		connect(list_, &QComboBox::currentIndexChanged, this, [this] { sync(); });
		connect(enabled_, &QPushButton::clicked, this, [this] {
			auto *s = selected();
			if (s) {
				auto name = s->name;
				bool ok = runtime_->skills().setEnabled(name, !s->enabled);
				refresh(name);
				status_->setText(ok ? "Skill selection saved." : runtime_->skills().error());
			}
		});
		connect(import, &QPushButton::clicked, this, [this] {
			auto path = QFileDialog::getOpenFileName(this, "Import text skill", {}, "Markdown (*.md)");
			if (path.isEmpty())
				return;
			QFile file(path);
			if (!file.open(QIODevice::ReadOnly) || file.size() > 128000) {
				status_->setText("Cannot read bounded Markdown file.");
				return;
			}
			auto bytes = file.read(128001);
			auto text = QString::fromUtf8(bytes);
			auto s = soma::DomainSkills::parse(text);
			if (!s || text.toUtf8() != bytes) {
				status_->setText("Invalid UTF-8 or unsupported skill frontmatter/body.");
				return;
			}
			bool ok = runtime_->skills().importMarkdown(text);
			refresh(s->name);
			status_->setText(ok ? "Imported disabled. Review before enabling."
					    : runtime_->skills().error());
		});
		connect(remove_, &QPushButton::clicked, this, [this] {
			auto *s = selected();
			if (!s || s->builtin)
				return;
			auto name = s->name;
			if (QMessageBox::question(this, "Remove skill", "Remove imported skill " + name + "?") !=
			    QMessageBox::Yes)
				return;
			bool ok = runtime_->skills().remove(name);
			refresh({});
			status_->setText(ok ? "Imported skill removed." : runtime_->skills().error());
		});
		connect(reload, &QPushButton::clicked, this, [this] {
			bool ok = runtime_->skills().load();
			refresh({});
			status_->setText(ok ? "Skill settings reloaded." : runtime_->skills().error());
		});
		import_ = import;
		refresh({});
	}

private:
	const soma::DomainSkill *selected() const
	{
		auto name = list_->currentData().toString();
		for (const auto &s : runtime_->skills().rows())
			if (s.name == name)
				return &s;
		return nullptr;
	}
	void refresh(const QString &name)
	{
		QSignalBlocker b(list_);
		list_->clear();
		for (const auto &s : runtime_->skills().rows())
			list_->addItem(s.name + (s.enabled ? " · on" : " · off"), s.name);
		int i = list_->findData(name);
		list_->setCurrentIndex(i >= 0 ? i : 0);
		sync();
	}
	void sync()
	{
		auto *s = selected();
		bool writable = runtime_->skills().writable();
		preview_->setPlainText(s ? s->description + "\n\n" + s->body : QString{});
		enabled_->setText(s && s->enabled ? "Disable" : "Enable");
		enabled_->setEnabled(s && writable);
		import_->setEnabled(writable);
		remove_->setEnabled(s && !s->builtin && writable);
		if (!runtime_->skills().available())
			status_->setText(runtime_->skills().error());
	}
	std::shared_ptr<soma::Synapse> runtime_;
	QComboBox *list_;
	QPlainTextEdit *preview_;
	QPushButton *enabled_, *import_, *remove_;
	QLabel *status_;
};
