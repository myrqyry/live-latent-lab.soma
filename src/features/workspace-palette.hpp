#pragma once

#include <QApplication>
#include <QComboBox>
#include <QDialog>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPointer>
#include <QTabWidget>
#include <QVBoxLayout>
#include <functional>
#include <utility>

class SomaWorkspacePalette final : public QDialog {
public:
	SomaWorkspacePalette(QTabWidget *tabs, std::function<void(const QString &)> navigate, QWidget *parent)
		: QDialog(parent),
		  tabs_(tabs),
		  navigate_(std::move(navigate))
	{
		setObjectName("soma-navigation-palette");
		setWindowTitle("Go to Soma view");
		resize(320, 310);
		auto *layout = new QVBoxLayout(this);
		search_ = new QLineEdit(this);
		search_->setObjectName("soma-navigation-search");
		search_->setAccessibleName("Search Soma views");
		search_->setPlaceholderText("Search views…");
		results_ = new QListWidget(this);
		results_->setObjectName("soma-navigation-results");
		results_->setAccessibleName("Matching Soma views");
		results_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
		status_ = new QLabel("No matching views.", this);
		status_->setWordWrap(true);
		layout->addWidget(search_);
		layout->addWidget(results_, 1);
		layout->addWidget(status_);
		search_->installEventFilter(this);
		parent->installEventFilter(this);
		connect(search_, &QLineEdit::textChanged, this, [this] { filter(); });
		connect(search_, &QLineEdit::returnPressed, this, [this] { openView(results_->currentItem()); });
		connect(results_, &QListWidget::itemActivated, this, [this](QListWidgetItem *item) { openView(item); });
		connect(this, &QDialog::rejected, this, [this] {
			if (previousFocus_ && previousFocus_->isVisible())
				previousFocus_->setFocus(Qt::ShortcutFocusReason);
		});
	}
	void openPalette()
	{
		if (!isVisible()) {
			previousFocus_ = QApplication::focusWidget();
			search_->clear();
			filter();
			show();
		}
		raise();
		activateWindow();
		search_->setFocus(Qt::ShortcutFocusReason);
	}

protected:
	bool eventFilter(QObject *object, QEvent *event) override
	{
		if (object == parentWidget() && event->type() == QEvent::Hide && isVisible())
			reject();
		if (object == search_ && event->type() == QEvent::KeyPress && results_->count()) {
			const auto key = static_cast<QKeyEvent *>(event)->key();
			if (key == Qt::Key_Up || key == Qt::Key_Down) {
				const int next = results_->currentRow() + (key == Qt::Key_Down ? 1 : -1);
				results_->setCurrentRow(qBound(0, next, results_->count() - 1));
				return true;
			}
		}
		return QDialog::eventFilter(object, event);
	}

private:
	void filter()
	{
		const auto tokens = search_->text().simplified().split(QChar(' '), Qt::SkipEmptyParts);
		results_->clear();
		for (int i = 0; i < tabs_->count(); ++i) {
			auto *selector = tabs_->widget(i)->findChild<QComboBox *>("soma-workspace-view");
			if (!selector)
				continue;
			for (int j = 0; j < selector->count(); ++j) {
				const auto title = selector->itemText(j);
				const auto label = tabs_->tabText(i) + " / " + title;
				bool matched = true;
				for (const auto &token : tokens)
					if (!label.contains(token, Qt::CaseInsensitive)) {
						matched = false;
						break;
					}
				if (!matched)
					continue;
				auto *item = new QListWidgetItem(label, results_);
				item->setData(Qt::UserRole, title);
			}
		}
		status_->setVisible(!results_->count());
		if (results_->count())
			results_->setCurrentRow(0);
	}
	void openView(QListWidgetItem *item)
	{
		if (!item)
			return;
		const auto name = item->data(Qt::UserRole).toString();
		accept();
		navigate_(name);
	}
	QTabWidget *tabs_;
	std::function<void(const QString &)> navigate_;
	QLineEdit *search_;
	QListWidget *results_;
	QLabel *status_;
	QPointer<QWidget> previousFocus_;
};
