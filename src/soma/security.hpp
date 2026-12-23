#pragma once
#include <QByteArray>
#include <QRegularExpression>
#include <QString>

namespace soma {
inline QString redact_secrets(QString text)
{
	static const QRegularExpression bearer(
		R"((?i)\bBearer\s+[^\s,;]+)");
	static const QRegularExpression assignment(
		R"((?i)\b(api[_-]?key|access[_-]?token|auth(?:orization)?|ticket(?:[_-]?id)?)(\b)\s*[:=]\s*["']?[^\s,"']+["']?)");
	text.replace(bearer, QStringLiteral("Bearer [redacted]"));
	text.replace(assignment, QStringLiteral("[redacted credential]"));
	return text;
}

inline QString redact_path(QString text, const QString &path)
{
	if (!path.isEmpty())
		text.replace(path, QStringLiteral("[redacted-path]"));
	return text;
}

inline void zeroize(QByteArray &value)
{
	value.detach();
	if (!value.isEmpty())
		value.fill('\0');
	value.clear();
}

inline void zeroize(QString &value)
{
	value.detach();
	if (!value.isEmpty())
		value.fill(QChar(0));
	value.clear();
}
} // namespace soma
