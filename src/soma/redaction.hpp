#pragma once
#include <QJsonArray>
#include <QJsonObject>
#include <QJsonValue>
#include <QRegularExpression>
#include <QString>
#include <QUrl>
#include <QUrlQuery>
#include <QVector>

namespace soma::detail {
inline const QRegularExpression &secret_key_pattern()
{
	static const QRegularExpression pattern(
		QStringLiteral("(^|[_-])(password|passwd|token|secret|api[_-]?key|authorization|cookie|stream[_-]?key|"
			       "access[_-]?key|refresh[_-]?token)($|[_-])|^(?:key|password|passwd|refreshToken|"
			       "accessToken|apiKey|streamKey|authorization|cookie|cookieId)$"),
		QRegularExpression::CaseInsensitiveOption);
	return pattern;
}

inline const QRegularExpression &embedded_url_pattern()
{
	static const QRegularExpression pattern(QStringLiteral("\\b(?:https?|rtmps?|wss?):\\/\\/[^\\s<>\"']+"),
						QRegularExpression::CaseInsensitiveOption);
	return pattern;
}

inline const QRegularExpression &user_profile_pattern()
{
	static const QRegularExpression pattern(
		QStringLiteral("(?:[A-Za-z]:[\\\\/]Users[\\\\/][^\\\\/\\s\"']+|/home/[^/\\s\"']+|/Users/[^/\\s\"']+)"));
	return pattern;
}

inline const QRegularExpression &webhook_pattern()
{
	static const QRegularExpression pattern(
		QStringLiteral("(https://(?:canary\\.)?discord(?:app)?\\.com/api/webhooks/)\\d+/[^?\\s\"']+"),
		QRegularExpression::CaseInsensitiveOption);
	return pattern;
}

inline const QVector<QRegularExpression> &sensitive_text_patterns()
{
	static const QVector<QRegularExpression> patterns{
		QRegularExpression(QStringLiteral("ya29\\.[A-Za-z0-9._-]+")),
		QRegularExpression(QStringLiteral("1//[A-Za-z0-9._-]+")),
		QRegularExpression(QStringLiteral("Bearer\\s+[A-Za-z0-9._~+\\/-]+=*"),
				   QRegularExpression::CaseInsensitiveOption),
		QRegularExpression(QStringLiteral("\\beyJ[A-Za-z0-9_-]+\\.[A-Za-z0-9_-]+\\.[A-Za-z0-9_-]+\\b")),
		QRegularExpression(QStringLiteral("\\bgh(?:p|o|u|s|r)_[A-Za-z0-9]{20,}\\b")),
		QRegularExpression(QStringLiteral("\\bgithub_pat_[A-Za-z0-9_]{20,}\\b")),
		QRegularExpression(QStringLiteral("\\b(?:AKIA|ASIA)[A-Z0-9]{16}\\b")),
		QRegularExpression(QStringLiteral("\\bsk-(?:proj-)?[A-Za-z0-9_-]{20,}\\b")),
		QRegularExpression(QStringLiteral("\\b(?:xox(?:b|p|a|r|s|e)|xapp)-[A-Za-z0-9-]{10,}\\b")),
	};
	return patterns;
}

inline bool is_secret_key(const QString &key)
{
	return secret_key_pattern().match(key).hasMatch();
}

inline bool is_redacted_token(const QString &value)
{
	return value == QStringLiteral("[REDACTED]") ||
	       value.compare(QStringLiteral("%5BREDACTED%5D"), Qt::CaseInsensitive) == 0;
}

inline bool url_contains_secret(const QUrl &url)
{
	if (!url.isValid())
		return false;
	if (!url.userName().isEmpty() && !is_redacted_token(url.userName()))
		return true;
	if (!url.password().isEmpty() && !is_redacted_token(url.password()))
		return true;
	QUrlQuery query(url);
	for (const auto &item : query.queryItems(QUrl::FullyDecoded))
		if (is_secret_key(item.first) && !item.second.isEmpty() && !is_redacted_token(item.second))
			return true;
	return false;
}

inline QString redact_url(const QString &value)
{
	static const QRegularExpression scheme(QStringLiteral("^(?:https?|rtmps?|wss?):\\/\\/"),
					       QRegularExpression::CaseInsensitiveOption);
	if (!scheme.match(value).hasMatch())
		return value;
	QUrl url(value);
	if (!url.isValid())
		return value;
	bool changed = false;
	if (!url.userName().isEmpty() && !is_redacted_token(url.userName())) {
		url.setUserName(QStringLiteral("[REDACTED]"));
		changed = true;
	}
	if (!url.password().isEmpty() && !is_redacted_token(url.password())) {
		url.setPassword(QStringLiteral("[REDACTED]"));
		changed = true;
	}
	QUrlQuery query(url);
	bool queryChanged = false;
	const auto items = query.queryItems(QUrl::FullyDecoded);
	for (const auto &item : items) {
		if (is_secret_key(item.first) && !is_redacted_token(item.second)) {
			query.removeAllQueryItems(item.first);
			query.addQueryItem(item.first, QStringLiteral("[REDACTED]"));
			queryChanged = true;
		}
	}
	if (queryChanged) {
		url.setQuery(query);
		changed = true;
	}
	return changed ? url.toString() : value;
}

inline QString redact_text_impl(const QString &value)
{
	QString result = value;
	// Webhook tokens live in the URL path; redact them before generic URL parsing.
	result.replace(webhook_pattern(), QStringLiteral("\\1[REDACTED]"));
	result.replace(user_profile_pattern(), QStringLiteral("%USERPROFILE%"));
	QString urls;
	qsizetype last = 0;
	const auto &urlPattern = embedded_url_pattern();
	for (auto it = urlPattern.globalMatch(result); it.hasNext();) {
		const auto match = it.next();
		urls += result.mid(last, match.capturedStart() - last);
		urls += redact_url(match.captured(0));
		last = match.capturedEnd();
	}
	if (last > 0)
		result = urls + result.mid(last);
	for (const auto &pattern : sensitive_text_patterns())
		result.replace(pattern, QStringLiteral("[REDACTED]"));
	return result;
}

inline bool contains_embedded_secret(const QString &value)
{
	if (redact_url(value) != value)
		return true;
	const auto &urlPattern = embedded_url_pattern();
	for (auto it = urlPattern.globalMatch(value); it.hasNext();) {
		const auto match = it.next();
		const QUrl url(match.captured(0));
		if (url_contains_secret(url))
			return true;
	}
	if (webhook_pattern().match(value).hasMatch())
		return true;
	for (const auto &pattern : sensitive_text_patterns())
		if (pattern.match(value).hasMatch())
			return true;
	return false;
}
} // namespace soma::detail

namespace soma {
inline QString redact_text(const QString &value)
{
	return detail::redact_text_impl(value);
}

inline QJsonValue redact_json(const QJsonValue &value, const QString &key = {})
{
	if (!key.isEmpty() && detail::is_secret_key(key)) {
		if (value.isNull() || value.isUndefined() || value.isBool() ||
		    (value.isString() &&
		     (value.toString().isEmpty() || value.toString() == QStringLiteral("[REDACTED]"))))
			return value;
		return QStringLiteral("[REDACTED]");
	}
	if (value.isArray()) {
		QJsonArray out;
		for (const QJsonValue item : value.toArray())
			out.append(redact_json(item));
		return out;
	}
	if (value.isObject()) {
		QJsonObject out;
		const auto object = value.toObject();
		for (auto it = object.begin(); it != object.end(); ++it)
			out.insert(it.key(), redact_json(it.value(), it.key()));
		return out;
	}
	if (value.isString())
		return detail::redact_text_impl(value.toString());
	return value;
}

inline bool contains_secret(const QJsonValue &value, const QString &key = {})
{
	if (!key.isEmpty() && detail::is_secret_key(key)) {
		if (value.isNull() || value.isUndefined() || value.isBool())
			return false;
		if (value.isString()) {
			const auto text = value.toString();
			return !text.isEmpty() && text != QStringLiteral("[REDACTED]");
		}
		return true;
	}
	if (value.isArray()) {
		for (const QJsonValue item : value.toArray())
			if (contains_secret(item))
				return true;
		return false;
	}
	if (value.isObject()) {
		const auto object = value.toObject();
		for (auto it = object.begin(); it != object.end(); ++it)
			if (contains_secret(it.value(), it.key()))
				return true;
		return false;
	}
	if (value.isString())
		return detail::contains_embedded_secret(value.toString());
	return false;
}
} // namespace soma
