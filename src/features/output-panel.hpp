#pragma once
#include <QApplication>
#include <QClipboard>
#include <QHBoxLayout>
#include <QLabel>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSizePolicy>
#include <QVBoxLayout>
#include <QWidget>

// Copy only the currently visible output on an explicit operator click.
// The editor retains its existing identity, plain-text rendering and state.
inline QWidget *soma_output_panel(QPlainTextEdit *editor, const QString &title, const QString &copyId)
{
	auto *panel = new QWidget(editor->parentWidget());
	auto *layout = new QVBoxLayout(panel);
	layout->setContentsMargins(0, 0, 0, 0);
	auto *row = new QHBoxLayout;
	auto *label = new QLabel(title, panel);
	label->setWordWrap(true);
	label->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
	row->addWidget(label, 1);
	auto *copy = new QPushButton("Copy", panel);
	copy->setObjectName(copyId);
	copy->setAccessibleName("Copy " + title);
	copy->setToolTip("Copy all displayed plain text to the system clipboard.");
	row->addWidget(copy);
	layout->addLayout(row);
	layout->addWidget(editor, 1);
	copy->setEnabled(!editor->toPlainText().isEmpty());
	QObject::connect(editor, &QPlainTextEdit::textChanged, copy,
			 [copy, editor] { copy->setEnabled(!editor->toPlainText().isEmpty()); });
	QObject::connect(copy, &QPushButton::clicked, editor, [editor] {
		if (!editor->toPlainText().isEmpty())
			QApplication::clipboard()->setText(editor->toPlainText());
	});
	return panel;
}
