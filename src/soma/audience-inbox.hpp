#pragma once
#include <callback/signal.h>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSet>
#include <QQueue>
#include <QString>
#include <atomic>
#include <chrono>
#include <cstring>
#include <mutex>
#include <optional>
#include <utility>
namespace soma {
// Copy-only callback, bounded one-slot mailbox. Global subscription permits
// late provider registration; no ownership of Chatterino or chat actions.
class AudienceInbox {
public:
	~AudienceInbox() { stop(); }
	AudienceInbox() = default;
	AudienceInbox(const AudienceInbox &) = delete;
	AudienceInbox &operator=(const AudienceInbox &) = delete;
	bool start(signal_handler_t *handler, QString platform, QString room, bool includeText)
	{
		stop();
		static const QRegularExpression scope("\\A[a-z0-9_][a-z0-9_-]{0,99}\\z");
		room = room.trimmed().toLower();
		if (!handler || (platform != "twitch" && platform != "kick") || !scope.match(room).hasMatch())
			return false;
		{
			std::lock_guard lock(mutex_);
			platform_ = platform.toUtf8();
			room_ = room.toUtf8();
			text_ = includeText;
			enabled_ = true;
		}
		handler_ = handler;
		signal_handler_connect_global(handler_, callback, this);
		return true;
	}
	void stop()
	{
		if (handler_)
			signal_handler_disconnect_global(handler_, callback, this);
		handler_ = nullptr;
		std::lock_guard lock(mutex_);
		enabled_ = false;
		dropped_ = false;
		pending_.reset();
		ids_.clear();
		order_.clear();
		++revision_;
	}
	uint64_t revision() const { return revision_.load(); }
	std::optional<QJsonObject> take()
	{
		std::lock_guard lock(mutex_);
		if (dropped_.exchange(false)) {
			pending_.reset();
			++revision_;
		}
		auto pending = std::exchange(pending_, std::nullopt);
		if (!enabled_ || !pending || std::chrono::steady_clock::now() - pending->at > std::chrono::seconds(15))
			return {};
		QJsonParseError err;
		auto doc = QJsonDocument::fromJson(pending->json, &err);
		const auto obj = doc.object();
		if (err.error != QJsonParseError::NoError || !doc.isObject() || obj.value("origin") != "live" ||
		    obj.value("platform").toString().toUtf8() != platform_ ||
		    obj.value("channelName").toString().toUtf8() != room_ ||
		    obj.value("type").toString().toUtf8() != pending->type)
			return {};
		const auto type = obj.value("type").toString();
		const auto message = obj.value("message").toObject();
		auto id = obj.value("id").toString();
		if (id.isEmpty())
			id = message.value("id").toString();
		if (id.toUtf8().size() > 256 || id.contains(QChar(0)) || (type == "message" && id.isEmpty()))
			return {};
		const auto dedup = type + "/" + id;
		if (!id.isEmpty()) {
			if (ids_.contains(dedup))
				return {};
			ids_.insert(dedup);
			order_.enqueue(dedup);
			if (order_.size() > 128)
				ids_.remove(order_.dequeue());
		}
		QJsonObject event{{"type", type},
				  {"platform", QString::fromUtf8(platform_)},
				  {"channel", QString::fromUtf8(room_)}};
		if (text_ && type == "message") {
			const auto body = message.value("text").toString();
			if (body.trimmed().isEmpty() || body.toUtf8().size() > 1024 || body.contains(QChar(0)))
				return {};
			event["text"] = body;
		}
		return event;
	}

private:
	struct Packet {
		QByteArray type, json;
		std::chrono::steady_clock::time_point at;
	};
	static QByteArray bounded(calldata_t *c, const char *key, size_t limit)
	{
		const auto *raw = calldata_string(c, key);
		if (!raw)
			return {};
		size_t n = 0;
		while (n <= limit && raw[n])
			++n;
		return n <= limit ? QByteArray(raw, qsizetype(n)) : QByteArray{};
	}
	static void callback(void *opaque, const char *name, calldata_t *c)
	{
		if (!name || strcmp(name, "chatterino7_chat_event_v1"))
			return;
		auto &self = *static_cast<AudienceInbox *>(opaque);
		std::unique_lock lock(self.mutex_, std::try_to_lock);
		if (!lock.owns_lock()) {
			self.dropped_ = true;
			++self.revision_;
			return;
		}
		if (!self.enabled_ || bounded(c, "platform", 16) != self.platform_ ||
		    bounded(c, "channel", 100) != self.room_)
			return;
		auto type = bounded(c, "type", 64);
		if (type == "message-delete" || type == "user-ban" || type == "user-timeout" || type == "system" ||
		    type == "broadcast-state-reset") {
			self.pending_.reset();
			++self.revision_;
			return;
		}
		if (type != "message" && type != "subscription" && type != "gift-subscription" && type != "cheer" &&
		    type != "raid" && type != "follow" && type != "reward-redemption")
			return;
		auto json = bounded(c, "json", 65536);
		if (json.isEmpty() || calldata_int(c, "sequence") <= 0)
			return;
		self.pending_ = Packet{std::move(type), std::move(json), std::chrono::steady_clock::now()};
	}
	signal_handler_t *handler_ = nullptr;
	std::mutex mutex_;
	QByteArray platform_, room_;
	bool enabled_ = false, text_ = false;
	std::atomic<uint64_t> revision_{0};
	std::atomic<bool> dropped_{false};
	std::optional<Packet> pending_;
	QSet<QString> ids_;
	QQueue<QString> order_;
};
} // namespace soma
