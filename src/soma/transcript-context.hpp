#pragma once
// Adapted from CreatorsInsightEngine d23cd6f: manualTranscriptSource,
// transcriptChunker and transcriptRetrievalService. Native bounded variant.
#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QStringDecoder>
#include <QStringList>
#include <QHash>
#include <QSet>
#include <algorithm>
#include <cmath>
#include <optional>

namespace soma {
inline std::optional<QStringList> import_transcript(const QByteArray &bytes, QString suffix)
{
	if (bytes.isEmpty() || bytes.size() > 1024 * 1024 ||
	    !QStringList{"txt", "md", "srt", "vtt"}.contains(suffix.toLower()))
		return {};
	QStringDecoder decoder(QStringDecoder::Utf8);
	QString text = decoder(bytes);
	if (decoder.hasError() || text.contains(QChar(0)))
		return {};
	text.replace("\r\n", "\n").replace('\r', '\n');
	const QRegularExpression cue(
		R"(^\s*((?:\d{1,4}:)?\d{2}:\d{2})[.,]\d{1,3}\s*-->\s*(?:\d{1,4}:)?\d{2}:\d{2}[.,]\d{1,3}(?:\s|$))");
	QStringList lines;
	if (suffix.toLower() == "srt" || suffix.toLower() == "vtt" || text.startsWith("WEBVTT")) {
		for (const auto &block : text.split(QRegularExpression(R"(\n[ \t]*\n)"), Qt::SkipEmptyParts)) {
			auto rows = block.split('\n');
			for (int i = 0; i < rows.size(); ++i) {
				auto m = cue.match(rows[i]);
				if (!m.hasMatch())
					continue;
				auto stamp = m.captured(1);
				if (stamp.startsWith("00:") && stamp.count(':') == 2)
					stamp.remove(0, 3);
				auto speech =
					rows.mid(i + 1).join(' ').remove(QRegularExpression("<[^>]*>")).simplified();
				if (!speech.isEmpty())
					lines.append("[" + stamp + "] " + speech);
				break;
			}
		}
	} else {
		for (const auto &row : text.split('\n')) {
			auto line = row.trimmed();
			if (!line.isEmpty())
				lines.append(line);
		}
	}
	if (lines.isEmpty() || lines.size() > 30000)
		return {};
	return lines;
}

inline QHash<QString, int> transcript_terms(const QString &text)
{
	static const QSet<QString> stop = {"and",  "are",  "the",   "for", "from", "how",  "that", "this", "was",
					   "what", "when", "where", "who", "why",  "with", "you",  "about"};
	static const QRegularExpression word(R"([\p{L}\p{N}]+)");
	QHash<QString, int> terms;
	auto matches = word.globalMatch(text.toLower());
	while (matches.hasNext()) {
		auto term = matches.next().captured();
		if (term.size() > 2 && term.size() <= 64 && !stop.contains(term))
			++terms[term];
	}
	return terms;
}
inline QJsonArray retrieve_transcript(const QStringList &lines, const QString &query)
{
	// Chunk by bytes as well as lines; keep caption markers verbatim.
	struct Chunk {
		QString text;
		double score = 0;
	};
	QList<Chunk> chunks;
	QString current;
	const auto terms = transcript_terms(query);
	auto push = [&] {
		if (current.isEmpty())
			return;
		const auto words = transcript_terms(current);
		double score = 0;
		for (auto i = terms.begin(); i != terms.end(); ++i)
			if (words.contains(i.key()))
				score += i.value() * (1 + std::log1p(words.value(i.key())));
		chunks.append({current, score});
	};
	for (const auto &line : lines) {
		// Long individual lines are split without manufacturing timestamps.
		for (int pos = 0; pos < line.size();) {
			int count = qMin(350, int(line.size()) - pos);
			if (pos + count < line.size() && line.at(pos + count - 1).isHighSurrogate())
				--count;
			const auto part = line.mid(pos, count);
			if (!current.isEmpty() && (current + "\n" + part).toUtf8().size() > 1400) {
				push();
				current.clear();
			}
			if (!current.isEmpty())
				current += '\n';
			current += part;
			pos += count;
		}
	}
	push();
	std::stable_sort(chunks.begin(), chunks.end(),
			 [](const Chunk &a, const Chunk &b) { return a.score > b.score; });
	QJsonArray result;
	const bool matched = !chunks.isEmpty() && chunks.first().score > 0;
	for (const auto &chunk : chunks) {
		if (result.size() >= 4 || (matched && chunk.score <= 0))
			break;
		auto candidate = result;
		candidate.append(chunk.text);
		if (QJsonDocument(candidate).toJson(QJsonDocument::Compact).size() > 6500)
			break;
		result = candidate;
	}
	return result;
}
} // namespace soma
