#pragma once
#include "request-cost.hpp"
#include <QElapsedTimer>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkProxy>
#include <QNetworkReply>
#include <QPointer>
#include <QStringDecoder>
#include <QTimer>
#include <cstdint>
#include <functional>
#include <utility>

namespace soma {
// Bounded OpenAI-compatible SSE reader. Separate final content from
// provider-reported reasoning; no implicit fallback or retry.
class StreamClient final : public QObject {
public:
	using Progress = std::function<void(QString)>;
	using Completion = std::function<void(QString, QString)>;
	using CostReceipt = soma::CostReceipt;
	StreamClient() { network_.setProxy(QNetworkProxy::NoProxy); }
	~StreamClient() override { cancel(); }
	bool busy() const { return !reply_.isNull(); }
	void cancel()
	{
		++epoch_;
		if (auto *reply = reply_.data()) {
			reply_.clear();
			reply->disconnect(this);
			reply->abort();
			reply->deleteLater();
		}
		reset();
	}
	static bool validRequest(quint16 port, const QString &model, const QString &prompt, const QString &key,
				 int maxTokens)
	{
		return port && !model.trimmed().isEmpty() && model.size() <= 256 && !prompt.trimmed().isEmpty() &&
		       prompt.toUtf8().size() <= 32768 && maxTokens >= 1 && maxTokens <= 2048 && key.size() <= 1024 &&
		       !key.contains(QChar(13)) && !key.contains(QChar(10));
	}
	bool chat(quint16 port, const QString &model, const QString &prompt, Progress progress, Completion completion,
		  const QString &key, int maxTokens, CostReceipt receipt = {})
	{
		if (busy() || !completion || !validRequest(port, model, prompt, key, maxTokens))
			return false;
		reset();
		const auto epoch = ++epoch_;
		QNetworkRequest request(QUrl(QStringLiteral("http://127.0.0.1:%1/v1/chat/completions").arg(port)));
		request.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
		request.setRawHeader("Accept", "text/event-stream");
		if (!key.isEmpty())
			request.setRawHeader("Authorization", "Bearer " + key.toUtf8());
		request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
		request.setTransferTimeout(60000);
		QJsonObject body{{"model", model},
				 {"messages", QJsonArray{QJsonObject{{"role", "user"}, {"content", prompt}}}},
				 {"max_tokens", maxTokens},
				 {"stream", true}};
		if (receipt)
			body["stream_options"] = QJsonObject{{"include_usage", true}};
		QElapsedTimer age;
		age.start();
		auto *reply = network_.post(request, QJsonDocument(body).toJson(QJsonDocument::Compact));
		reply_ = reply;
		reply->setReadBufferSize(65536);
		auto *timer = new QTimer(reply);
		timer->setSingleShot(true);
		connect(timer, &QTimer::timeout, reply, [reply] { reply->abort(); });
		timer->start(90000);
		connect(reply, &QNetworkReply::readyRead, this, [this, reply, progress, epoch] {
			if (epoch != epoch_ || reply_ != reply)
				return;
			if (!consume(reply)) {
				reply->abort();
				return;
			}
			if (progress && !text_.isEmpty() && text_ != published_) {
				published_ = text_;
				progress(text_);
			}
		});
		connect(reply, &QNetworkReply::finished, this,
			[this, reply, progress, epoch, completion = std::move(completion), receipt = std::move(receipt),
			 age] {
				if (epoch != epoch_ || reply_ != reply)
					return;
				const bool parsed = consume(reply);
				const bool terminated = parsed && !failed_ && done_ &&
							reply->error() == QNetworkReply::NoError;
				const bool success = terminated && finishedChoice_ && !text_.trimmed().isEmpty();
				const auto result = success ? text_ : QString{};
				const auto failure =
					success ? QString{}
						: QStringLiteral("Incomplete or invalid local stream (HTTP %1)")
							  .arg(reply->attribute(
									    QNetworkRequest::HttpStatusCodeAttribute)
								       .toInt());
				const bool publish = success && progress && published_ != text_;
				const auto cost = terminated && receipt
							  ? std::optional<RequestCost>(
								    measure_request_cost(costFields_, age.elapsed()))
							  : std::nullopt;
				reply_.clear();
				reply->deleteLater();
				reset();
				// Callbacks can cancel, replace or destroy this client.
				const QPointer<StreamClient> guard(this);
				if (cost)
					receipt(*cost);
				if (!guard || guard->epoch_ != epoch)
					return;
				if (publish)
					progress(result);
				if (guard && guard->epoch_ == epoch)
					completion(result, failure);
			});
		return true;
	}

private:
	bool consume(QNetworkReply *reply)
	{
		if (failed_)
			return false;
		const auto contentType = reply->header(QNetworkRequest::ContentTypeHeader).toString();
		if (reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt() != 200 ||
		    contentType.section(';', 0, 0).trimmed().compare("text/event-stream", Qt::CaseInsensitive) != 0 ||
		    reply->bytesAvailable() > 1048576 - received_) {
			failed_ = true;
			return false;
		}
		auto bytes = reply->readAll();
		received_ += bytes.size();
		buffer_ += bytes;
		while (true) {
			const auto end = buffer_.indexOf('\n', readOffset_);
			if (end < 0)
				break;
			auto line = buffer_.mid(readOffset_, end - readOffset_);
			readOffset_ = end + 1;
			if (line.endsWith('\r'))
				line.chop(1);
			if (line.size() > 65536 || !parseLine(line)) {
				failed_ = true;
				return false;
			}
		}
		if (readOffset_ == buffer_.size() || readOffset_ > 65536) {
			buffer_.remove(0, readOffset_);
			readOffset_ = 0;
		}
		if (buffer_.size() - readOffset_ > 65536) {
			failed_ = true;
			return false;
		}
		return true;
	}
	bool parseLine(const QByteArray &line)
	{
		if (!line.isEmpty() && !line.startsWith("data:"))
			return true;
		if (line.startsWith("data:")) {
			if (done_)
				return false;
			auto data = line.mid(5);
			if (data.startsWith(' '))
				data.remove(0, 1);
			if (!event_.isEmpty())
				event_ += '\n';
			event_ += data;
			return event_.size() <= 65536;
		}
		if (event_.isEmpty())
			return true;
		const auto payload = std::exchange(event_, QByteArray{});
		QStringDecoder decoder(QStringDecoder::Utf8);
		decoder(payload);
		if (decoder.hasError())
			return false;
		if (payload == "[DONE]") {
			done_ = true;
			return true;
		}
		QJsonParseError error;
		const auto doc = QJsonDocument::fromJson(payload, &error);
		const auto object = doc.object();
		if (error.error != QJsonParseError::NoError || !doc.isObject() || object.contains("error"))
			return false;
		const auto choicesValue = object.value("choices");
		if (!choicesValue.isArray() && !(choicesValue.isUndefined() && (object.value("usage").isObject() ||
										object.value("timings").isObject())))
			return false;
		const auto choices = choicesValue.toArray();
		if (choices.isEmpty()) {
			captureCost(object);
			return true; // optional usage-only event, including empty completion
		}
		if (choices.size() != 1 || !choices.first().isObject() || finishedChoice_)
			return false;
		const auto choice = choices.first().toObject();
		const auto reason = choice.value("finish_reason");
		if (reason.isString() && !reason.toString().isEmpty()) {
			if (reason.toString() != "stop" && reason.toString() != "length")
				return false;
			finishedChoice_ = true;
			captureCost(doc.object());
		}
		const auto delta = choice.value("delta").toObject();
		const auto content = delta.value("content");
		if (!content.isUndefined() && !content.isNull() && !content.isString())
			return false;
		text_ += content.toString();
		return text_.size() <= 262144;
	}
	void captureCost(const QJsonObject &event)
	{
		for (const auto *key : {"usage", "timings"}) {
			const auto value = event.value(key);
			if (value.isObject() && !value.toObject().isEmpty())
				costFields_.insert(key, value);
		}
	}
	void reset()
	{
		buffer_.clear();
		readOffset_ = 0;
		event_.clear();
		text_.clear();
		published_.clear();
		costFields_ = {};
		received_ = 0;
		done_ = failed_ = finishedChoice_ = false;
	}
	QNetworkAccessManager network_;
	QPointer<QNetworkReply> reply_;
	uint64_t epoch_ = 0;
	QByteArray buffer_, event_;
	qsizetype readOffset_ = 0;
	QString text_, published_;
	QJsonObject costFields_;
	qsizetype received_ = 0;
	bool done_ = false, failed_ = false, finishedChoice_ = false;
};
} // namespace soma
