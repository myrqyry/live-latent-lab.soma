#pragma once
#include "llama-client.hpp"
#include <QtEndian>

namespace soma {
// Bound the complete RIFF response before accepting it as a local file.
inline constexpr qsizetype max_speech_wav_bytes = 4 * 1024 * 1024;
inline bool valid_speech_wav(const QByteArray &wav)
{
	if (wav.size() < 44 || wav.size() > max_speech_wav_bytes || !wav.startsWith("RIFF") || wav.mid(8, 4) != "WAVE")
		return false;
	const auto u16 = [&](qsizetype offset) {
		return qFromLittleEndian<quint16>(wav.constData() + offset);
	};
	const auto u32 = [&](qsizetype offset) {
		return qFromLittleEndian<quint32>(wav.constData() + offset);
	};
	if (u32(4) != quint32(wav.size() - 8))
		return false;
	bool format = false, data = false;
	quint16 align = 0;
	for (qsizetype pos = 12; pos < wav.size();) {
		if (wav.size() - pos < 8)
			return false;
		const auto size = qsizetype(u32(pos + 4));
		const auto payload = pos + 8;
		if (size > wav.size() - payload || (size & 1) > wav.size() - payload - size)
			return false;
		const auto kind = wav.mid(pos, 4);
		if (kind == "fmt ") {
			if (format || size < 16 || u16(payload) != 1 || u16(payload + 14) != 16)
				return false;
			const auto channels = u16(payload + 2);
			const auto rate = u32(payload + 4);
			align = u16(payload + 12);
			if (!channels || channels > 2 || rate < 8000 || rate > 96000 || align != channels * 2 ||
			    u32(payload + 8) != rate * align)
				return false;
			format = true;
		} else if (kind == "data") {
			if (!format || data || !size || size % align)
				return false;
			data = true;
		}
		pos = payload + size + (size & 1);
	}
	return format && data;
}

// Authenticated, bounded, control-thread-only speech from the SAME managed
// model. No external playback, subprocess, cloud fallback or retries.
class LocalSpeechClient final : public QObject {
public:
	using Completion = std::function<void(QByteArray, QString)>;
	LocalSpeechClient() { network_.setProxy(QNetworkProxy::NoProxy); }
	~LocalSpeechClient() override { cancel(); }
	bool busy() const { return !reply_.isNull(); }
	void cancel()
	{
		if (auto *r = reply_.data()) {
			reply_.clear();
			r->disconnect(this);
			r->abort();
			r->deleteLater();
		}
		bytes_.clear();
	}
	bool synthesize(quint16 port, const QString &model, const QString &text, Completion completion,
			const QString &key)
	{
		if (busy() || !completion || key.trimmed().isEmpty() || text.toUtf8().size() > 1024 ||
		    !LlamaClient::validRequest(port, model,
					       QJsonArray{QJsonObject{{"role", "user"}, {"content", text}}}, key, 1))
			return false;
		QNetworkRequest request(QUrl(QString("http://127.0.0.1:%1/v1/audio/speech").arg(port)));
		request.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
		request.setRawHeader("Authorization", "Bearer " + key.toUtf8());
		request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
		request.setTransferTimeout(60000);
		const QJsonObject body{{"model", model},
				       {"input", text},
				       {"voice", "female"},
				       {"response_format", "wav"}};
		bytes_.clear();
		overflow_ = false;
		const auto r = network_.post(request, QJsonDocument(body).toJson(QJsonDocument::Compact));
		reply_ = r;
		r->setReadBufferSize(65536);
		auto *deadline = new QTimer(r);
		deadline->setSingleShot(true);
		connect(deadline, &QTimer::timeout, r, [r] {
			r->setProperty("soma-timeout", true);
			r->abort();
		});
		deadline->start(90000);
		connect(r, &QNetworkReply::readyRead, this, [this, r] {
			if (r->bytesAvailable() > max_speech_wav_bytes - bytes_.size()) {
				overflow_ = true;
				r->abort();
				return;
			}
			bytes_ += r->readAll();
		});
		connect(r, &QNetworkReply::finished, this, [this, r, completion = std::move(completion)] {
			if (reply_ != r)
				return;
			reply_.clear();
			const auto code = r->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
			QString error;
			if (overflow_ || r->bytesAvailable() > max_speech_wav_bytes - bytes_.size())
				error = "Local speech exceeded the 4 MiB response limit.";
			else if (r->property("soma-timeout").toBool() || r->error() == QNetworkReply::TimeoutError)
				error = "Local speech request timed out.";
			else if (code != 200 || r->error() != QNetworkReply::NoError)
				error = code ? QString("Local speech failed (HTTP %1).").arg(code)
					     : QStringLiteral("Local speech connection failed.");
			else {
				bytes_ += r->readAll();
				const auto mime = r->header(QNetworkRequest::ContentTypeHeader)
							  .toString()
							  .section(';', 0, 0)
							  .trimmed();
				if ((mime != "audio/wav" && mime != "audio/x-wav") || !valid_speech_wav(bytes_))
					error = "Local model did not return a complete PCM16 WAV.";
			}
			auto result = std::exchange(bytes_, {});
			r->deleteLater();
			completion(error.isEmpty() ? result : QByteArray{}, error);
		});
		return true;
	}

private:
	QNetworkAccessManager network_;
	QPointer<QNetworkReply> reply_;
	QByteArray bytes_;
	bool overflow_ = false;
};
} // namespace soma
