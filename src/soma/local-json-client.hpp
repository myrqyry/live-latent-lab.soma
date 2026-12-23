#pragma once
#include "security.hpp"
#include <QJsonDocument>
#include <QJsonArray>
#include <QStringList>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkProxy>
#include <QNetworkReply>
#include <QPointer>
#include <QTimer>
#include <functional>
#include <utility>

namespace soma {
// Model IDs are opaque server-provided labels, not instructions.
inline QStringList model_ids(const QJsonObject &response)
{
	QStringList result;
	const auto rows = response.value("data").toArray();
	for (qsizetype i = 0; i < qMin<qsizetype>(rows.size(), 512) && result.size() < 128; ++i) {
		const auto id = rows.at(i).toObject().value("id").toString();
		if (id.isEmpty() || id != id.trimmed() || id.size() > 256 || result.contains(id))
			continue;
		bool valid = true;
		for (const auto c : id)
			if (c.category() == QChar::Other_Control)
				valid = false;
		if (valid)
			result.append(id);
	}
	return result;
}

// Control-thread-only, one request at a time. No automatic retry of writes.
class LocalJsonClient final : public QObject {
public:
	using Completion = std::function<void(QJsonObject, QString)>;
	explicit LocalJsonClient(QObject *parent = nullptr) : QObject(parent)
	{
		manager_.setProxy(QNetworkProxy::NoProxy);
	}
	~LocalJsonClient() override { cancel(); }
	bool busy() const { return !reply_.isNull(); }
	void cancel()
	{
		zeroize(key_);
		if (auto *reply = reply_.data()) {
			reply_.clear();
			reply->disconnect(this);
			reply->abort();
			reply->deleteLater();
		}
	}
	bool getModels(quint16 port, const QString &key, Completion completion)
	{
		return request(port, "/v1/models", key, {}, std::move(completion), true);
	}
	bool post(quint16 port, const QString &path, const QString &key, const QJsonObject &body, Completion completion)
	{
		return request(port, path, key, body, std::move(completion), false);
	}

private:
	bool request(quint16 port, const QString &path, const QString &key, const QJsonObject &body,
		     Completion completion, bool get)
	{
		if (!port || busy() || !completion || key.size() > 1024 || key.contains(QChar(13)) ||
		    key.contains(QChar(10)) || !path.startsWith("/v1/"))
			return false;
		key_ = key.toUtf8();
		auto payload = QJsonDocument(body).toJson(QJsonDocument::Compact);
		if (payload.size() > 262144) {
			zeroize(key_);
			return false;
		}
		QNetworkRequest http(QUrl(QStringLiteral("http://127.0.0.1:%1").arg(port) + path));
		http.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
		if (!key_.isEmpty())
			http.setRawHeader("Authorization", "Bearer " + key_);
		http.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
		http.setTransferTimeout(get ? 5000 : 60000);
		auto *reply = get ? manager_.get(http) : manager_.post(http, payload);
		reply_ = reply;
		reply->setReadBufferSize(65536);
		auto *timer = new QTimer(reply);
		timer->setSingleShot(true);
		connect(timer, &QTimer::timeout, reply, [reply] {
			reply->setProperty("soma-timeout", true);
			reply->abort();
		});
		timer->start(get ? 8000 : 90000);
		connect(reply, &QNetworkReply::readyRead, this, [reply] {
			auto bytes = reply->property("soma-body").toByteArray();
			if (reply->bytesAvailable() > 1048576 - bytes.size()) {
				reply->setProperty("soma-overflow", true);
				reply->abort();
				return;
			}
			bytes += reply->readAll();
			reply->setProperty("soma-body", bytes);
		});
		connect(reply, &QNetworkReply::finished, this, [this, reply, completion = std::move(completion)] {
			if (reply_ != reply)
				return;
			reply_.clear();
			auto bytes = reply->property("soma-body").toByteArray();
			const auto code = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
			QString error;
			QJsonObject result;
			if (reply->property("soma-overflow").toBool() ||
			    reply->bytesAvailable() > 1048576 - bytes.size())
				error = "Local response exceeded the 1 MiB limit.";
			else if (reply->property("soma-timeout").toBool() ||
				 reply->error() == QNetworkReply::TimeoutError)
				error = "Local server timed out. Check that it is running and responsive.";
			else if (code == 401 || code == 403)
				error = QString("Local server rejected authentication (HTTP %1). Check the API key and permissions.")
						.arg(code);
			else if (code == 404)
				error = "Local endpoint not found (HTTP 404). Check the port and OpenAI-compatible API.";
			else if (code >= 300 && code < 400)
				error = "Local server returned a redirect; redirects are not followed.";
			else if (reply->error() == QNetworkReply::ConnectionRefusedError)
				error = "Local connection refused. Start the server or check the port.";
			else if (reply->error() != QNetworkReply::NoError || code < 200 || code >= 300)
				error = code ? QString("Local request failed (HTTP %1).").arg(code)
					     : QString("Local connection failed. Check the server and port.");
			else {
				bytes += reply->readAll();
				QJsonParseError parse;
				const auto doc = QJsonDocument::fromJson(bytes, &parse);
				if (parse.error != QJsonParseError::NoError || !doc.isObject())
					error = QStringLiteral("Invalid JSON response");
				else
					result = doc.object();
			}
			reply->deleteLater();
			zeroize(key_);
			completion(result, error);
		});
		return true;
	}

	QNetworkAccessManager manager_;
	QPointer<QNetworkReply> reply_;
	QByteArray key_;
};
} // namespace soma
