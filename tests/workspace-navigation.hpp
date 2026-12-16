#pragma once
#include <QComboBox>
#include <QTabWidget>
#include <QStackedWidget>
#include <QScrollArea>

inline bool somaSelectView(QTabWidget *tabs, const QString &name)
{
	if (!tabs)
		return false;
	for (int i = 0; i < tabs->count(); ++i) {
		auto *selector = tabs->widget(i)->findChild<QComboBox *>("soma-workspace-view");
		if (!selector)
			continue;
		const int index = selector->findText(name);
		if (index < 0)
			continue;
		selector->setCurrentIndex(index);
		tabs->setCurrentIndex(i);
		return true;
	}
	return false;
}
inline QString somaCurrentView(QTabWidget *tabs)
{
	auto *selector = tabs && tabs->currentWidget()
				 ? tabs->currentWidget()->findChild<QComboBox *>("soma-workspace-view")
				 : nullptr;
	return selector ? selector->currentText() : QString{};
}
