#pragma once
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLockFile>
#include <QRegularExpression>
#include <QSaveFile>
#include <QVector>
#include <algorithm>
#include <optional>
namespace soma {
struct DomainSkill {
	QString name, description, body;
	bool enabled = true, builtin = false;
};
// Adapted from Stagehand .agents/skills/obs-*/SKILL.md. Native tools, not
// WebSocket method names, are authoritative in Soma. Originals stay intact.
inline QVector<DomainSkill> builtin_domain_skills()
{
	return {{"obs-scene-director", "Scene layout, sources, transforms and layering.",
		 "Identify the exact scene and source. Distinguish source UUID from owner-local scene item ID; a source may appear in multiple scenes. Inspect current transform, canvas, group ownership and visibility before proposing a layout change. Preserve unrelated properties. Distinguish preview from program and transitions from scene switches. Prefer a small reversible proposal. Only use offered native tools; unsupported transforms, ordering or creation require a manual recommendation. Confirm each change and distinguish verified readback from acknowledgement.",
		 true, true},
		{"obs-audio-engineer", "Microphones, levels, mute, tracks, monitoring and sync.",
		 "Determine whether the fault affects local monitoring, recording, stream, or all three. Monitoring is not broadcast track routing. Identify the exact input; inspect mute, gain, monitoring, track mask, sync offset and filters where available. For crackling, consider clipping, sample rates, CPU overload and feedback; metadata alone cannot prove the cause. Linear gain is not dB. Never alter tracks merely to experiment. Only propose offered operations; confirm and read back state, not sound quality.",
		 true, true},
		{"obs-show-operator", "Stream, recording, replay, studio mode and preflight.",
		 "Determine whether OBS is rehearsing or on air. Unknown output state is not inactive. Prefer read-only preflight: stream/record state, replay buffer, virtual camera, studio mode and transitions where available. Distinguish preview from program, output configuration and dropped frames from root cause. Start/stop/trigger operations require confirmation and independent state verification; never blindly retry a timeout. If an operation is not offered, explain the manual path rather than inventing a tool.",
		 true, true},
		{"obs-overlay-designer", "Overlay Kit chat, emote walls and browser-source design.",
		 "Determine whether the request is Chat, Emote Wall or unsupported content. Reuse Overlay Kit only through actually offered capabilities and validated options. Consider canvas size, safe margins, contrast, motion and density. A small preview does not prove full-canvas appearance. Distinguish synthetic preview from live audience delivery. Prepare a draft before installation; avoid duplicate sources, confirm changes, and read back where supported. Do not claim overlay composition or installation if the tools are absent.",
		 true, true}};
}
inline QString skill_guidance(const QVector<DomainSkill> &skills)
{
	QString result;
	for (const auto &s : skills) {
		const auto entry = "Skill " + s.name + ":\n" + s.body + "\n";
		if ((result + entry).toUtf8().size() > 4096)
			continue;
		result += entry;
	}
	return result;
}
inline QString skill_names(const QVector<DomainSkill> &skills)
{
	QStringList names;
	for (const auto &s : skills)
		names.append(s.name);
	return names.isEmpty() ? QString("none") : names.join(", ");
}
class DomainSkills {
public:
	explicit DomainSkills(QString file = {}, bool preview = false) : file_(std::move(file)), preview_(preview) {}
	const QVector<DomainSkill> &rows() const { return rows_; }
	QString error() const { return error_; }
	uint64_t revision() const { return revision_; }
	bool available() const { return loaded_; }
	bool writable() const { return loaded_ && !file_.isEmpty(); }
	static std::optional<DomainSkill> parse(QString text)
	{
		if (text.toUtf8().size() > 128000 || text.contains(QChar(0)))
			return {};
		text.replace("\r\n", "\n");
		if (!text.startsWith("---\n"))
			return {};
		auto end = text.indexOf("\n---\n", 4);
		if (end < 0)
			return {};
		QString name, description;
		bool seenName = false, seenDescription = false;
		for (const auto &line : text.mid(4, end - 4).split('\n')) {
			auto colon = line.indexOf(':');
			if (colon < 0)
				continue;
			auto key = line.left(colon).trimmed(), val = line.mid(colon + 1).trimmed();
			if (val.size() >= 2 && ((val.startsWith('"') && val.endsWith('"')) ||
						(val.startsWith('\'') && val.endsWith('\''))))
				val = val.mid(1, val.size() - 2);
			if (key == "name") {
				if (seenName)
					return {};
				seenName = true;
				name = val;
			}
			if (key == "description") {
				if (seenDescription)
					return {};
				seenDescription = true;
				description = val;
			}
		}
		DomainSkill s{name, description, text.mid(end + 5).trimmed(), false, false};
		return valid(s) ? std::optional<DomainSkill>(s) : std::nullopt;
	}
	bool load()
	{
		++revision_;
		loaded_ = false;
		rows_.clear();
		error_.clear();
		snapshot_.clear();
		auto next = builtin_domain_skills();
		if (file_.isEmpty()) {
			rows_ = next;
			loaded_ = true;
			return true;
		}
		QFile f(file_);
		existed_ = f.exists();
		if (QFileInfo(file_).isSymLink())
			return fail("Skill settings symlink refused.");
		if (!existed_) {
			rows_ = next;
			loaded_ = true;
			return true;
		}
		if (!f.open(QIODevice::ReadOnly) || f.size() > 262144)
			return fail("Cannot read bounded skill settings.");
		auto bytes = f.read(262145);
		QJsonParseError err;
		auto doc = QJsonDocument::fromJson(bytes, &err);
		auto root = doc.object();
		if (bytes.size() > 262144 || err.error != QJsonParseError::NoError || root.value("version") != 1 ||
		    !root.value("disabled").isArray() || !root.value("imported").isArray() ||
		    root.value("imported").toArray().size() > 12)
			return fail("Invalid skill settings; preserved.");
		QStringList seen;
		for (const auto &v : root.value("disabled").toArray()) {
			auto name = v.toString();
			auto it = std::find_if(next.begin(), next.end(), [&](const auto &s) { return s.name == name; });
			if (it == next.end() || seen.contains(name))
				return fail("Invalid disabled skill; preserved.");
			seen.append(name);
			it->enabled = false;
		}
		for (const auto &v : root.value("imported").toArray()) {
			auto o = v.toObject();
			DomainSkill s{o.value("name").toString(), o.value("description").toString(),
				      o.value("body").toString(), o.value("enabled").toBool(), false};
			if (!o.value("enabled").isBool() || !valid(s) || contains(next, s.name))
				return fail("Invalid or duplicate skill; preserved.");
			next.append(s);
		}
		rows_ = next;
		snapshot_ = bytes;
		loaded_ = true;
		return true;
	}
	bool setEnabled(const QString &name, bool enabled)
	{
		auto next = rows_;
		for (auto &s : next)
			if (s.name == name) {
				if (s.enabled == enabled)
					return writable();
				s.enabled = enabled;
				return write(next);
			}
		return fail("Skill not found.");
	}
	bool importMarkdown(const QString &markdown)
	{
		auto s = parse(markdown);
		if (!s || rows_.size() >= 16 || contains(rows_, s->name))
			return fail("Invalid, duplicate or excess skill.");
		auto next = rows_;
		next.append(*s);
		return write(next);
	}
	bool remove(const QString &name)
	{
		auto next = rows_;
		auto it = std::find_if(next.begin(), next.end(),
				       [&](const auto &s) { return s.name == name && !s.builtin; });
		if (it == next.end())
			return fail("Only imported skills can be removed.");
		next.erase(it);
		return write(next);
	}
	QVector<DomainSkill> select(const QString &question) const
	{
		if (!loaded_ || question.toUtf8().size() > 8192)
			return {};
		const auto q = question.toLower();
		auto match = [&](const QString &pattern) {
			return QRegularExpression(pattern).match(q).hasMatch();
		};
		QVector<QPair<int, DomainSkill>> ranked;
		for (const auto &s : rows_) {
			if (!s.enabled)
				continue;
			int score = 0;
			if (match("(?<![a-z0-9_-])" + QRegularExpression::escape(s.name) + "(?![a-z0-9_-])"))
				score = 100;
			else if (s.name == "obs-scene-director")
				score = match("\\b(scene[s]?|source[s]?|webcam|camera|resize|crop|transform|layout|layering|position)\\b")
						? 3
						: 0;
			else if (s.name == "obs-audio-engineer")
				score = match("\\b(mic|microphone[s]?|audio|sound|volume|gain|mute|unmute|monitoring|echo|crackling|clipping|sync|noise|tracks?)\\b")
						? 4
						: 0;
			else if (s.name == "obs-show-operator")
				score = match("\\b(recording|record|broadcast|replay|streaming|studio mode|virtual cam|preflight|go live|transition[s]?)\\b")
						? 3
						: 0;
			else if (s.name == "obs-overlay-designer")
				score = match("\\b(overlay[s]?|overlaykit|overlay kit|emotes?|chatbox|chat box|chat|browser source|nameplate|widget[s]?)\\b")
						? 3
						: 0;
			// Imported skills require explicit invocation by name. No body-driven routing.
			if (score > 0)
				ranked.append({score, s});
		}
		std::stable_sort(ranked.begin(), ranked.end(),
				 [](const auto &a, const auto &b) { return a.first > b.first; });
		QVector<DomainSkill> out;
		for (const auto &r : ranked) {
			if (out.size() == 3)
				break;
			auto next = out;
			next.append(r.second);
			if (skill_guidance(next).toUtf8().size() > skill_guidance(out).toUtf8().size())
				out = next;
		}
		return out;
	}

private:
	static bool valid(const DomainSkill &s)
	{
		static const QRegularExpression name("\\A[a-z0-9][a-z0-9_-]{0,63}\\z");
		return name.match(s.name).hasMatch() && !s.description.trimmed().isEmpty() &&
		       s.description.toUtf8().size() <= 300 && !s.body.trimmed().isEmpty() &&
		       s.body.toUtf8().size() <= 4000 && !s.description.contains(QChar(0)) &&
		       !s.body.contains(QChar(0));
	}
	static bool contains(const QVector<DomainSkill> &rows, const QString &name)
	{
		return std::any_of(rows.begin(), rows.end(), [&](const auto &s) { return s.name == name; });
	}
	bool fail(QString e)
	{
		error_ = std::move(e);
		return false;
	}
	bool write(const QVector<DomainSkill> &next)
	{
		if (!writable())
			return fail("Skill settings unavailable.");
		QJsonArray disabled, imported;
		for (const auto &s : next)
			if (s.builtin) {
				if (!s.enabled)
					disabled.append(s.name);
			} else
				imported.append(QJsonObject{{"name", s.name},
							    {"description", s.description},
							    {"body", s.body},
							    {"enabled", s.enabled}});
		auto bytes = QJsonDocument(QJsonObject{{"version", 1}, {"disabled", disabled}, {"imported", imported}})
				     .toJson(QJsonDocument::Compact);
		if (bytes.size() > 262144)
			return fail("Skill file limit reached.");
		if (preview_) {
			rows_ = next;
			error_.clear();
			return true;
		}
		if (!QDir().mkpath(QFileInfo(file_).absolutePath()))
			return fail("Cannot create skill settings.");
		QLockFile lock(file_ + ".lock");
		if (!lock.tryLock(0))
			return fail("Skill settings busy.");
		QFile current(file_);
		if (QFileInfo(file_).isSymLink() || current.exists() != existed_ ||
		    (existed_ && (!current.open(QIODevice::ReadOnly) || current.read(262145) != snapshot_))) {
			loaded_ = false;
			++revision_;
			return fail("Skill settings changed; reload. Preserved.");
		}
		current.close();
		QSaveFile f(file_);
		if (!f.open(QIODevice::WriteOnly) ||
		    !f.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner) ||
		    f.write(bytes) != bytes.size() || !f.commit())
			return fail("Cannot save skill settings.");
		rows_ = next;
		snapshot_ = bytes;
		existed_ = true;
		++revision_;
		error_.clear();
		return true;
	}
	QString file_, error_;
	bool preview_ = false;
	QByteArray snapshot_;
	QVector<DomainSkill> rows_;
	bool loaded_ = false, existed_ = false;
	uint64_t revision_ = 0;
};
} // namespace soma
