#pragma once
#include "llama-client.hpp"
#include "security.hpp"
#include <QElapsedTimer>
#include <QUuid>
#include <QTimer>

namespace soma {
class PeerInference final {
public:
	PeerInference()
	{
		expiry_.setSingleShot(true);
		QObject::connect(&expiry_, &QTimer::timeout, &expiry_, [this] { clear(); });
	}
	struct Result {
		QString state = "unknown", text, error;
	};
	bool configure(quint16 port, const QString &model, const QString &key)
	{
		revoke();
		if (!port || model.trimmed().isEmpty() || model.size() > 256 || key.trimmed().isEmpty() ||
		    key.size() > 1024 || key.contains(QChar(13)) || key.contains(QChar(10)))
			return false;
		port_ = port;
		model_ = model;
		key_ = key;
		return true;
	}
	bool enabled() const { return port_ != 0; }
	bool busy() const { return client_.busy(); }
	bool canSubmit(const QString &prompt)
	{
		expire();
		return enabled() && ticket_.isEmpty() &&
		       LlamaClient::validRequest(port_, model_,
						 QJsonArray{QJsonObject{{"role", "user"}, {"content", prompt}}}, key_,
						 1024);
	}
	QString submit(const QString &prompt, bool otherBusy)
	{
		expire();
		if (!enabled() || otherBusy || !ticket_.isEmpty())
			return {};
		ticket_ = QUuid::createUuid().toString(QUuid::WithoutBraces);
		result_ = {"pending", {}, {}};
		if (!client_.chat(
			    port_, model_, prompt,
			    [this](QString text, QString error) {
				    result_ = {error.isEmpty() ? "succeeded" : "failed", text, error};
				    age_.start();
				    expiry_.start(60000);
			    },
			    key_, 1024)) {
			clear();
			return {};
		}
		return ticket_;
	}
	Result read(const QString &ticket)
	{
		expire();
		return !ticket.isEmpty() && ticket == ticket_ ? result_ : Result{};
	}
	bool cancel(const QString &ticket)
	{
		expire();
		if (ticket.isEmpty() || ticket != ticket_ || !busy())
			return false;
		client_.cancel();
		result_ = {"cancelled", {}, {}};
		age_.start();
		expiry_.start(60000);
		return true;
	}
	bool release(const QString &ticket)
	{
		expire();
		if (ticket.isEmpty() || ticket != ticket_ || busy())
			return false;
		clear();
		return true;
	}
	void resetRequest()
	{
		client_.cancel();
		clear();
	}
	void revoke()
	{
		resetRequest();
		port_ = 0;
		model_.clear();
		zeroize(key_);
	}

private:
	void clear()
	{
		ticket_.clear();
		result_ = {};
		age_.invalidate();
		expiry_.stop();
	}
	void expire()
	{
		if (age_.isValid() && age_.elapsed() >= 60000)
			clear();
	}
	LlamaClient client_;
	quint16 port_ = 0;
	QString model_, key_, ticket_;
	Result result_;
	QElapsedTimer age_;
	QTimer expiry_;
};
} // namespace soma
