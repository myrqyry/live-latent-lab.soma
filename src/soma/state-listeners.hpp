#pragma once
#include <QVector>
#include <algorithm>
#include <functional>
#include <utility>

namespace soma {
class StateListenerSet {
public:
	using Callback = std::function<void()>;
	quint64 add(Callback callback)
	{
		if (!callback)
			return 0;
		const auto id = next_++;
		rows_.append({id, std::move(callback)});
		return id;
	}
	void remove(quint64 id)
	{
		for (qsizetype i = 0; i < rows_.size(); ++i)
			if (rows_[i].id == id) {
				rows_.removeAt(i);
				return;
			}
	}
	void clear() { rows_.clear(); }
	void notify()
	{
		const auto snapshot = rows_;
		for (const auto &row : snapshot) {
			const bool present = std::any_of(rows_.begin(), rows_.end(),
							         [&](const Entry &current) { return current.id == row.id; });
			if (present && row.callback)
				row.callback();
		}
	}

private:
	struct Entry {
		quint64 id;
		Callback callback;
	};
	QVector<Entry> rows_;
	quint64 next_ = 1;
};
class StateListenerNotification {
public:
	explicit StateListenerNotification(StateListenerSet &listeners) : listeners_(listeners) {}
	~StateListenerNotification() { listeners_.notify(); }
	StateListenerNotification(const StateListenerNotification &) = delete;
	StateListenerNotification &operator=(const StateListenerNotification &) = delete;

private:
	StateListenerSet &listeners_;
};
} // namespace soma
