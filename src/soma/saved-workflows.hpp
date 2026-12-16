#pragma once
#include "native-action-tools.hpp"
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QLockFile>
#include <QSaveFile>
#include <QUuid>
#include <QVector>
#include <optional>
#include <algorithm>
namespace soma {
inline bool recipe_text(const QJsonValue &v, int max, bool empty = false)
{
	return v.isString() && (empty || !v.toString().trimmed().isEmpty()) && v.toString().toUtf8().size() <= max &&
	       !v.toString().contains(QChar(0));
}
inline bool valid_recipe(const QJsonArray &steps)
{
	if (steps.isEmpty() || steps.size() > 4 || QJsonDocument(steps).toJson(QJsonDocument::Compact).size() > 8192)
		return false;
	QStringList seen;
	for (const auto &v : steps) {
		auto o = v.toObject();
		auto op = o.value("op").toString();
		auto value = o.value("value");
		if (o.size() != 7 || !action_tool_names().contains(op) || !recipe_text(o.value("uuid"), 64) ||
		    !recipe_text(o.value("name"), 1024) || !recipe_text(o.value("owner"), 64, true) ||
		    !recipe_text(o.value("owner_name"), 1024, true) || !recipe_text(o.value("item_id"), 32))
			return false;
		bool ok = false;
		auto id = o.value("item_id").toString().toLongLong(&ok);
		if (!ok || QString::number(id) != o.value("item_id").toString())
			return false;
		bool item = op == "set_scene_item_enabled" || op == "set_scene_item_transform",
		     filter = op == "set_source_filter_enabled";
		if (item || filter) {
			if (o.value("owner").toString().isEmpty() || o.value("owner_name").toString().isEmpty() ||
			    (item ? id <= 0 : id != 0))
				return false;
		} else if (id != 0 || !o.value("owner").toString().isEmpty() ||
			   !o.value("owner_name").toString().isEmpty())
			return false;
		if (op == "set_scene_item_transform") {
			if (!valid_transform_value(value))
				return false;
		} else if (op == "set_input_volume") {
			if (!value.isDouble() || !std::isfinite(value.toDouble()) || value.toDouble() < 0 ||
			    value.toDouble() > 1)
				return false;
		} else if (!value.isBool() || (op == "set_current_program_scene" && !value.toBool()))
			return false;
		auto key = op == "set_current_program_scene"
				   ? op
				   : op + ":" + o.value("owner").toString() + ":" + o.value("uuid").toString() + ":" +
					     QString::number(id);
		if (seen.contains(key))
			return false;
		seen.append(key);
	}
	return true;
}
struct SavedWorkflow {
	QString id, name, collection;
	QJsonArray steps;
};
class SavedWorkflows {
public:
	explicit SavedWorkflows(QString file = {}, bool preview = false) : file_(std::move(file)), preview_(preview) {}
	const QVector<SavedWorkflow> &rows() const { return rows_; }
	bool available() const { return loaded_; }
	QString error() const { return error_; }
	uint64_t revision() const { return revision_; }
	std::optional<SavedWorkflow> find(const QString &id) const
	{
		for (const auto &r : rows_)
			if (r.id == id)
				return r;
		return {};
	}
	bool load()
	{
		++revision_;
		loaded_ = false;
		rows_.clear();
		snapshot_.clear();
		error_.clear();
		if (file_.isEmpty())
			return fail("Workflow storage unavailable.");
		QFile f(file_);
		existed_ = f.exists();
		if (QFileInfo(file_).isSymLink())
			return fail("Workflow storage symlink refused.");
		if (!existed_) {
			loaded_ = true;
			return true;
		}
		if (!f.open(QIODevice::ReadOnly) || f.size() > 262144)
			return fail("Cannot read bounded workflows.");
		auto bytes = f.read(262145);
		QJsonParseError e;
		auto doc = QJsonDocument::fromJson(bytes, &e);
		auto root = doc.object();
		if (e.error != QJsonParseError::NoError || bytes.size() > 262144 || root.size() != 2 ||
		    root.value("version") != 1 || !root.value("workflows").isArray() ||
		    root.value("workflows").toArray().size() > 32)
			return fail("Invalid workflows; preserved.");
		QVector<SavedWorkflow> next;
		for (const auto &v : root.value("workflows").toArray()) {
			auto o = v.toObject();
			SavedWorkflow r{o.value("id").toString(), o.value("name").toString(),
					o.value("collection").toString(), o.value("steps").toArray()};
			if (o.size() != 4 || !valid(r) || std::any_of(next.begin(), next.end(), [&](const auto &n) {
				    return n.id == r.id || (n.collection == r.collection && n.name == r.name);
			    }))
				return fail("Invalid or duplicate workflow; preserved.");
			next.append(r);
		}
		rows_ = next;
		snapshot_ = bytes;
		loaded_ = true;
		return true;
	}
	bool save(QString name, const QString &collection, const QJsonArray &steps)
	{
		SavedWorkflow r{QUuid::createUuid().toString(QUuid::WithoutBraces), name.trimmed(), collection, steps};
		if (!loaded_ || rows_.size() >= 32 || !valid(r) ||
		    std::any_of(rows_.begin(), rows_.end(),
				[&](const auto &n) { return n.collection == r.collection && n.name == r.name; }))
			return fail("Invalid, duplicate or excess workflow.");
		auto next = rows_;
		next.append(r);
		return write(next);
	}
	bool remove(const QString &id)
	{
		auto next = rows_;
		auto i = std::find_if(next.begin(), next.end(), [&](const auto &r) { return r.id == id; });
		if (i == next.end())
			return fail("Workflow not found.");
		next.erase(i);
		return write(next);
	}

private:
	static bool valid(const SavedWorkflow &r)
	{
		return !QUuid(r.id).isNull() && QUuid(r.id).toString(QUuid::WithoutBraces) == r.id &&
		       recipe_text(r.name, 128) && recipe_text(r.collection, 1024) && valid_recipe(r.steps);
	}
	bool fail(QString e)
	{
		error_ = std::move(e);
		return false;
	}
	bool write(const QVector<SavedWorkflow> &next)
	{
		if (!loaded_)
			return fail("Workflow storage unavailable.");
		QJsonArray rows;
		for (const auto &r : next)
			rows.append(QJsonObject{{"id", r.id},
						{"name", r.name},
						{"collection", r.collection},
						{"steps", r.steps}});
		auto bytes =
			QJsonDocument(QJsonObject{{"version", 1}, {"workflows", rows}}).toJson(QJsonDocument::Compact);
		if (bytes.size() > 262144)
			return fail("Workflow file limit reached.");
		if (preview_) {
			rows_ = next;
			error_.clear();
			return true;
		}
		if (!QDir().mkpath(QFileInfo(file_).absolutePath()))
			return fail("Cannot create workflow storage.");
		QLockFile lock(file_ + ".lock");
		if (!lock.tryLock(0))
			return fail("Workflow storage busy.");
		QFile current(file_);
		if (QFileInfo(file_).isSymLink() || current.exists() != existed_ ||
		    (existed_ && (!current.open(QIODevice::ReadOnly) || current.read(262145) != snapshot_))) {
			loaded_ = false;
			++revision_;
			return fail("Workflow storage changed; reload. Preserved.");
		}
		current.close();
		QSaveFile f(file_);
		if (!f.open(QIODevice::WriteOnly) ||
		    !f.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner) ||
		    f.write(bytes) != bytes.size() || !f.commit())
			return fail("Cannot save workflows.");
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
	QVector<SavedWorkflow> rows_;
	bool loaded_ = false, existed_ = false;
	uint64_t revision_ = 0;
};
} // namespace soma
