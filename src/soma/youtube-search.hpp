#pragma once
#include "construction-tools.hpp"
#include <QProcess>
#include <QPointer>
#include <QTimer>
#include <QFileInfo>
#include <QSet>
#include <functional>
#include <optional>

namespace soma {
inline bool valid_youtube_query(const QString &query)
{
	if (query.trimmed() != query || query.isEmpty() || query.toUtf8().size() > 240 || query.contains("://") ||
	    query.contains('@'))
		return false;
	for (const auto c : query)
		if (c.category() == QChar::Other_Control || c.category() == QChar::Other_Format ||
		    c.category() == QChar::Separator_Line || c.category() == QChar::Separator_Paragraph)
			return false;
	return true;
}
inline QJsonObject youtube_search_tool()
{
	return {{"type", "function"},
		{"function",
		 QJsonObject{
			 {"name", "search_youtube"},
			 {"description",
			  "Find actual YouTube videos by title or description when the user asks to find, play or add a video. Sends only a short search phrase to YouTube, not chat history. Call alone before answering or proposing source creation. Use returned video URLs only. Do not search for unrelated requests."},
			 {"parameters",
			  QJsonObject{{"type", "object"},
				      {"additionalProperties", false},
				      {"required", QJsonArray{"query"}},
				      {"properties", QJsonObject{{"query", QJsonObject{{"type", "string"},
										       {"maxLength", 240}}}}}}}}}};
}
inline std::optional<QJsonObject> decode_youtube_search(const QJsonObject &response, const QJsonArray &schema)
{
	if (!schema.contains(youtube_search_tool()))
		return {};
	const auto choices = response.value("choices").toArray();
	if (choices.size() != 1)
		return {};
	const auto choice = choices.first().toObject(), msg = choice.value("message").toObject();
	const auto calls = msg.value("tool_calls").toArray();
	if (choice.value("finish_reason") != "tool_calls" || msg.value("role") != "assistant" || calls.size() != 1)
		return {};
	const auto call = calls.first().toObject(), fn = call.value("function").toObject();
	const auto id = call.value("id").toString();
	if (call.value("type") != "function" || fn.value("name") != "search_youtube" || id.isEmpty() ||
	    id.size() > 128 || id.contains(QChar(0)))
		return {};
	const auto raw = fn.value("arguments").toString().toUtf8();
	if (raw.size() > 1500)
		return {};
	QJsonParseError error{};
	const auto doc = QJsonDocument::fromJson(raw, &error);
	const auto args = doc.object();
	const auto query = args.value("query").toString();
	if (error.error != QJsonParseError::NoError || !doc.isObject() || args.size() != 1 ||
	    !valid_youtube_query(query))
		return {};
	return QJsonObject{{"id", id}, {"query", query}};
}
inline QJsonObject youtube_search_results(const QByteArray &bytes)
{
	QJsonParseError error{};
	const auto doc = QJsonDocument::fromJson(bytes, &error);
	if (bytes.size() > 524288 || error.error != QJsonParseError::NoError || !doc.isObject() ||
	    !doc.object().value("entries").isArray())
		return {{"status", "invalid_result"}, {"videos", QJsonArray{}}};
	QSet<QString> seen;
	QJsonArray rows;
	const auto clean = [](QString s, int n) {
		return s.remove(QChar(0)).simplified().left(n);
	};
	for (const auto &entry : doc.object().value("entries").toArray()) {
		const auto o = entry.toObject();
		const auto id = o.value("id").toString();
		static const QRegularExpression videoId("^[A-Za-z0-9_-]{11}$");
		if (!videoId.match(id).hasMatch())
			continue;
		const auto url = youtube_video_url("https://www.youtube.com/watch?v=" + id);
		const auto title = clean(o.value("title").toString(), 200);
		if (url.isEmpty() || title.isEmpty() || seen.contains(url))
			continue;
		seen.insert(url);
		QJsonObject row{{"title", title}, {"url", url}};
		const auto channel = clean(o.value("channel").toString(o.value("uploader").toString()), 120);
		if (!channel.isEmpty())
			row["channel"] = channel;
		const auto duration = o.value("duration").toDouble(-1);
		if (std::isfinite(duration) && duration >= 0 && duration <= 86400 * 30)
			row["duration_seconds"] = duration;
		rows.append(row);
		if (rows.size() >= 5)
			break;
	}
	return {{"status", rows.isEmpty() ? "no_results" : "received"}, {"videos", rows}};
}
// In a search continuation, media construction must use a returned video.
// Other mutations are not justified by a media lookup.
inline bool search_proposal_grounded(const QString &proposal, const QJsonObject &result)
{
	const auto doc = QJsonDocument::fromJson(proposal.toUtf8());
	const auto actions = doc.isArray() ? doc.array() : doc.isObject() ? QJsonArray{doc.object()} : QJsonArray{};
	if (actions.size() != 1 || result.value("status") != "received")
		return false;
	const auto action = actions.first().toObject();
	if (!construction_tool_names().contains(action.value("op").toString()))
		return false;
	QSet<QString> urls;
	for (const auto &v : result.value("videos").toArray())
		urls.insert(v.toObject().value("url").toString());
	bool media = false;
	for (const auto &v : action.value("value").toObject().value("layers").toArray()) {
		const auto o = v.toObject();
		const auto kind = o.value("kind");
		if (kind != "browser" && kind != "streaming_media")
			continue;
		const auto url = youtube_video_url(o.value("url").toString());
		if (url.isEmpty() || !urls.contains(url))
			return false;
		media = true;
	}
	return media;
}
class YoutubeSearch final : public QObject {
public:
	using Completion = std::function<void(QJsonObject)>;
	~YoutubeSearch() override { cancel(); }
	bool busy() const { return !process_.isNull(); }
	void cancel()
	{
		if (auto *p = process_.data()) {
			process_.clear();
			p->disconnect(this);
			p->kill();
			p->deleteLater();
		}
		completion_ = {};
		bytes_.clear();
	}
	bool start(const QString &program, const QString &query, Completion done)
	{
		if (busy() || !done || !QFileInfo(program).isAbsolute() || !QFileInfo(program).isExecutable() ||
		    !valid_youtube_query(query))
			return false;
		auto *p = new QProcess(this);
		process_ = p;
		completion_ = std::move(done);
		bytes_.clear();
		p->setProgram(program);
		p->setArguments({"--ignore-config", "--no-plugin-dirs", "--no-cache-dir", "--flat-playlist",
				 "--dump-single-json", "--skip-download", "--no-warnings", "--no-progress",
				 "--socket-timeout", "8", "--retries", "0", "--use-extractors", "youtube:search", "--",
				 "ytsearch5:" + query});
		connect(p, &QProcess::readyReadStandardOutput, this, [this, p] {
			if (process_ != p)
				return;
			bytes_ += p->readAllStandardOutput();
			if (bytes_.size() > 524288)
				finish({{"status", "response_too_large"}, {"videos", QJsonArray{}}});
		});
		connect(p, &QProcess::readyReadStandardError, p, [p] { p->readAllStandardError(); });
		connect(p, &QProcess::errorOccurred, this, [this, p](QProcess::ProcessError e) {
			if (process_ == p && e == QProcess::FailedToStart)
				finish({{"status", "extractor_unavailable"}, {"videos", QJsonArray{}}});
		});
		connect(p, qOverload<int, QProcess::ExitStatus>(&QProcess::finished), this,
			[this, p](int code, QProcess::ExitStatus exit) {
				if (process_ != p)
					return;
				bytes_ += p->readAllStandardOutput();
				finish(code == 0 && exit == QProcess::NormalExit
					       ? youtube_search_results(bytes_)
					       : QJsonObject{{"status", "search_failed"}, {"videos", QJsonArray{}}});
			});
		auto *timer = new QTimer(p);
		timer->setSingleShot(true);
		connect(timer, &QTimer::timeout, this, [this, p] {
			if (process_ == p)
				finish({{"status", "timeout"}, {"videos", QJsonArray{}}});
		});
		timer->start(20000);
		p->start();
		return true;
	}

private:
	void finish(QJsonObject result)
	{
		auto done = std::move(completion_);
		cancel();
		if (done)
			done(result);
	}
	QPointer<QProcess> process_;
	Completion completion_;
	QByteArray bytes_;
};
} // namespace soma
