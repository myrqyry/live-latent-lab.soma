#pragma once
#include "redaction.hpp"
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonValue>
#include <QLockFile>
#include <QMap>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QVector>
#include <algorithm>

namespace soma {
inline constexpr int kSettingsLedgerVersion = 1;
inline constexpr int kSettingsLedgerDiffLimit = 250;

namespace ledger_detail {
inline const QRegularExpression &machine_key_pattern()
{
	static const QRegularExpression pattern(QStringLiteral("^machine-[a-f0-9]{12}$"));
	return pattern;
}

inline QString safe_name(const QString &value)
{
	QString out = value.toLower();
	out.replace(QRegularExpression(QStringLiteral("[^a-z0-9-]+")), QStringLiteral("-"));
	out.replace(QRegularExpression(QStringLiteral("-+")), QStringLiteral("-"));
	if (out.startsWith(QLatin1Char('-')))
		out.remove(0, 1);
	if (out.endsWith(QLatin1Char('-')))
		out.chop(1);
	return out.isEmpty() ? QStringLiteral("unnamed") : out;
}

inline QString stamp()
{
	return QDateTime::currentDateTimeUtc()
		.toString(Qt::ISODateWithMs)
		.replace(QLatin1Char(':'), QLatin1Char('-'))
		.replace(QLatin1Char('.'), QLatin1Char('-'));
}

inline QJsonValue canonical_value(const QJsonValue &value)
{
	if (value.isObject()) {
		const auto object = value.toObject();
		auto keys = object.keys();
		std::sort(keys.begin(), keys.end());
		QJsonObject out;
		for (const auto &key : keys)
			out.insert(key, canonical_value(object.value(key)));
		return out;
	}
	if (value.isArray()) {
		QJsonArray out;
		for (const QJsonValue item : value.toArray())
			out.append(canonical_value(item));
		return out;
	}
	return value;
}

inline QByteArray canonical_json(const QJsonValue &value)
{
	if (value.isObject())
		return QJsonDocument(canonical_value(value).toObject()).toJson(QJsonDocument::Compact);
	if (value.isArray())
		return QJsonDocument(canonical_value(value).toArray()).toJson(QJsonDocument::Compact);
	if (value.isUndefined())
		return QJsonDocument(QJsonObject{}).toJson(QJsonDocument::Compact);
	return QJsonDocument(QJsonArray{value}).toJson(QJsonDocument::Compact);
}

inline QString hash_json(const QJsonValue &value)
{
	return QString::fromLatin1(QCryptographicHash::hash(canonical_json(value), QCryptographicHash::Sha256).toHex());
}

inline const QSet<QString> &volatile_keys()
{
	static const QSet<QString> keys{
		QStringLiteral("activity"),
		QStringLiteral("capturedAt"),
		QStringLiteral("dryRun"),
		QStringLiteral("encoderSessionCount"),
		QStringLiteral("latestLog"),
		QStringLiteral("outputActive"),
		QStringLiteral("outputBytes"),
		QStringLiteral("outputCongestion"),
		QStringLiteral("outputDuration"),
		QStringLiteral("outputReconnecting"),
		QStringLiteral("outputSkippedFrames"),
		QStringLiteral("outputTimecode"),
		QStringLiteral("canvasUuid"),
		QStringLiteral("currentPreviewSceneUuid"),
		QStringLiteral("currentProgramSceneUuid"),
		QStringLiteral("currentSceneTransitionUuid"),
		QStringLiteral("inputUuid"),
		QStringLiteral("sceneUuid"),
		QStringLiteral("sourceUuid"),
		QStringLiteral("transitionUuid"),
		QStringLiteral("sourceLog"),
		QStringLiteral("state"),
		QStringLiteral("stateDir"),
		QStringLiteral("stats"),
		QStringLiteral("streaming"),
		QStringLiteral("recording"),
		QStringLiteral("replay_buffer"),
		QStringLiteral("virtual_camera"),
		QStringLiteral("studio_mode"),
		QStringLiteral("performance"),
		QStringLiteral("stream_output"),
		QStringLiteral("record_output"),
		QStringLiteral("program_scene"),
		QStringLiteral("total_bytes"),
		QStringLiteral("total_frames"),
		QStringLiteral("dropped_frames"),
		QStringLiteral("reconnecting"),
		QStringLiteral("average_render_ms"),
		QStringLiteral("render_total_frames"),
		QStringLiteral("render_lagged_frames"),
		QStringLiteral("video_total_frames"),
		QStringLiteral("video_skipped_frames"),
		QStringLiteral("active_fps"),
		QStringLiteral("historical_log"),
		QStringLiteral("historical_crash"),
		QStringLiteral("recording_health"),
		QStringLiteral("recording_media_probe"),
		QStringLiteral("audio_catalog_may_be_truncated"),
	};
	return keys;
}

inline QJsonValue stable_value(const QJsonValue &value, const QString &key = {})
{
	if (value.isArray()) {
		QJsonArray out;
		for (const QJsonValue item : value.toArray())
			out.append(stable_value(item, key));
		return out;
	}
	if (value.isObject()) {
		const bool settingsObject = key == QLatin1String("settings");
		const auto object = value.toObject();
		QJsonObject out;
		for (auto it = object.begin(); it != object.end(); ++it) {
			const auto child = it.key();
			if (volatile_keys().contains(child) || detail::is_secret_key(child))
				continue;
			if (settingsObject && child == QLatin1String("path"))
				continue;
			const auto projected = stable_value(it.value(), child);
			if (!projected.isUndefined())
				out.insert(child, projected);
		}
		if (out.isEmpty() && !object.isEmpty())
			return QJsonValue::Undefined;
		return out;
	}
	return value;
}

inline QString array_item_key(const QJsonValue &value)
{
	const auto encoded = QJsonDocument(QJsonArray{value}).toJson(QJsonDocument::Compact);
	if (encoded.size() >= 2 && encoded.startsWith('[') && encoded.endsWith(']'))
		return QString::fromUtf8(encoded.mid(1, encoded.size() - 2));
	return QString::fromUtf8(encoded);
}

inline QJsonValue diff_value(const QJsonValue &value)
{
	return value.isUndefined() ? QJsonValue(QJsonValue::Null) : value;
}

inline QJsonObject change_entry(const QString &path, const QString &change, const QJsonValue &before,
				const QJsonValue &after)
{
	return QJsonObject{{QStringLiteral("path"), path.isEmpty() ? QStringLiteral("$") : path},
			   {QStringLiteral("change"), change},
			   {QStringLiteral("before"), diff_value(before)},
			   {QStringLiteral("after"), diff_value(after)}};
}

inline void append_all(QJsonArray &target, const QJsonArray &items)
{
	for (const auto &item : items)
		target.append(item);
}

inline QJsonArray diff_json(const QJsonValue &before, const QJsonValue &after, const QString &path = {})
{
	if (canonical_json(before) == canonical_json(after))
		return {};
	const bool beforeArray = before.isArray(), afterArray = after.isArray();
	if (beforeArray || afterArray) {
		if (!beforeArray || !afterArray)
			return {change_entry(path, QStringLiteral("changed"), before, after)};
		const auto leftArray = before.toArray(), rightArray = after.toArray();
		const auto allPrimitive = [](const QJsonArray &array) {
			for (const auto &item : array)
				if (item.isObject() || item.isArray())
					return false;
			return true;
		};
		if (allPrimitive(leftArray) && allPrimitive(rightArray)) {
			QMap<QString, QJsonValue> left, right;
			for (const auto &item : leftArray)
				left.insert(array_item_key(item), item);
			for (const auto &item : rightArray)
				right.insert(array_item_key(item), item);
			QStringList keys = left.keys();
			for (const auto &key : right.keys())
				if (!left.contains(key))
					keys.append(key);
			keys.sort();
			QJsonArray differences;
			for (const auto &key : keys) {
				const auto childPath = (path.isEmpty() ? QStringLiteral("$") : path) +
						       QStringLiteral("[value=") + key + QLatin1Char(']');
				if (!left.contains(key))
					differences.append(change_entry(childPath, QStringLiteral("added"),
									QJsonValue::Null, right.value(key)));
				else if (!right.contains(key))
					differences.append(change_entry(childPath, QStringLiteral("removed"),
									left.value(key), QJsonValue::Null));
			}
			return differences;
		}
		static const QStringList identityKeys{QStringLiteral("inputName"),  QStringLiteral("outputName"),
						      QStringLiteral("sceneName"),  QStringLiteral("sourceName"),
						      QStringLiteral("filterName"), QStringLiteral("transitionName"),
						      QStringLiteral("canvasName"), QStringLiteral("uuid"),
						      QStringLiteral("name"),       QStringLiteral("id")};
		const auto identity = [](const QJsonValue &item, QString *key) {
			if (!item.isObject())
				return false;
			const auto object = item.toObject();
			for (const auto &candidate : identityKeys) {
				const auto value = object.value(candidate);
				if (!value.isString() && !value.isDouble() && !value.isBool())
					continue;
				const auto text = value.isString()   ? value.toString()
						  : value.isDouble() ? QString::number(value.toDouble())
								     : QString(value.toBool() ? "true" : "false");
				if (text.isEmpty())
					continue;
				*key = candidate + QLatin1Char('=') + text;
				return true;
			}
			return false;
		};
		QMap<QString, QJsonValue> left, right;
		bool identityComplete = true;
		for (const auto &item : leftArray) {
			QString key;
			if (!identity(item, &key) || left.contains(key)) {
				identityComplete = false;
				break;
			}
			left.insert(key, item);
		}
		if (identityComplete) {
			for (const auto &item : rightArray) {
				QString key;
				if (!identity(item, &key) || right.contains(key)) {
					identityComplete = false;
					break;
				}
				right.insert(key, item);
			}
		}
		if (identityComplete) {
			QStringList keys = left.keys();
			for (const auto &key : right.keys())
				if (!left.contains(key))
					keys.append(key);
			keys.sort();
			QJsonArray differences;
			for (const auto &key : keys) {
				const auto childPath = (path.isEmpty() ? QStringLiteral("$") : path) +
						       QLatin1Char('[') + key + QLatin1Char(']');
				if (!left.contains(key))
					differences.append(change_entry(childPath, QStringLiteral("added"),
									QJsonValue::Null, right.value(key)));
				else if (!right.contains(key))
					differences.append(change_entry(childPath, QStringLiteral("removed"),
									left.value(key), QJsonValue::Null));
				else
					append_all(differences,
						   diff_json(left.value(key), right.value(key), childPath));
			}
			return differences;
		}
		QJsonArray differences;
		const int length = qMax(leftArray.size(), rightArray.size());
		for (int index = 0; index < length; ++index) {
			const auto childPath =
				(path.isEmpty() ? QStringLiteral("$") : path) + QStringLiteral("[%1]").arg(index);
			if (index >= leftArray.size())
				differences.append(change_entry(childPath, QStringLiteral("added"), QJsonValue::Null,
								rightArray.at(index)));
			else if (index >= rightArray.size())
				differences.append(change_entry(childPath, QStringLiteral("removed"),
								leftArray.at(index), QJsonValue::Null));
			else
				append_all(differences,
					   diff_json(leftArray.at(index), rightArray.at(index), childPath));
		}
		return differences;
	}
	const bool beforeObject = before.isObject(), afterObject = after.isObject();
	if (beforeObject || afterObject) {
		if (!beforeObject || !afterObject)
			return {change_entry(path, QStringLiteral("changed"), before, after)};
		const auto left = before.toObject(), right = after.toObject();
		QStringList keys = left.keys();
		for (const auto &key : right.keys())
			if (!left.contains(key))
				keys.append(key);
		keys.sort();
		QJsonArray differences;
		for (const auto &key : keys) {
			const auto childPath = path.isEmpty() ? key : path + QLatin1Char('.') + key;
			if (!left.contains(key))
				differences.append(change_entry(childPath, QStringLiteral("added"), QJsonValue::Null,
								right.value(key)));
			else if (!right.contains(key))
				differences.append(change_entry(childPath, QStringLiteral("removed"), left.value(key),
								QJsonValue::Null));
			else
				append_all(differences, diff_json(left.value(key), right.value(key), childPath));
		}
		return differences;
	}
	return {change_entry(path, QStringLiteral("changed"), before, after)};
}

inline bool resolve_under(const QString &root, const QString &relative, QString &resolved, QString &error)
{
	if (relative.isEmpty() || QDir::isAbsolutePath(relative)) {
		error = QStringLiteral("Audit pointer escapes machine directory");
		return false;
	}
	const auto cleaned = QDir::cleanPath(relative);
	if (cleaned == QLatin1String("..") || cleaned.startsWith(QLatin1String("../")) ||
	    cleaned.contains(QLatin1String("/../")) || cleaned.startsWith(QLatin1String("..\\"))) {
		error = QStringLiteral("Audit pointer escapes machine directory");
		return false;
	}
	resolved = QDir(root).filePath(cleaned);
	const auto relativeBack =
		QDir(QDir(root).absolutePath()).relativeFilePath(QFileInfo(resolved).absoluteFilePath());
	if (relativeBack.startsWith(QLatin1String("..")) || QDir::isAbsolutePath(relativeBack)) {
		error = QStringLiteral("Audit pointer escapes machine directory");
		return false;
	}
	const auto canonicalRoot = QFileInfo(root).canonicalFilePath();
	const auto canonicalTarget = QFileInfo(resolved).canonicalFilePath();
	if (!canonicalRoot.isEmpty() && !canonicalTarget.isEmpty()) {
		const auto canonicalRelative = QDir(canonicalRoot).relativeFilePath(canonicalTarget);
		if (canonicalRelative.startsWith(QLatin1String("..")) || QDir::isAbsolutePath(canonicalRelative)) {
			error = QStringLiteral("Resolved audit pointer escapes machine directory");
			return false;
		}
	}
	return true;
}

inline bool read_bounded_json(const QString &path, qint64 maxBytes, QJsonObject &out, QString &error)
{
	QFileInfo info(path);
	if (info.isSymLink()) {
		error = QStringLiteral("Refusing symbolic link");
		return false;
	}
	if (!info.exists() || !info.isFile()) {
		error = QStringLiteral("File not found or not regular");
		return false;
	}
	if (info.size() > maxBytes) {
		error = QStringLiteral("File exceeds size limit");
		return false;
	}
	QFile file(path);
	if (!file.open(QIODevice::ReadOnly)) {
		error = QStringLiteral("Cannot read file");
		return false;
	}
	const auto bytes = file.read(maxBytes + 1);
	if (file.error() != QFileDevice::NoError) {
		error = QStringLiteral("Cannot read file");
		return false;
	}
	if (bytes.size() > maxBytes) {
		error = QStringLiteral("File exceeds size limit");
		return false;
	}
	QJsonParseError parse;
	const auto document = QJsonDocument::fromJson(bytes, &parse);
	if (parse.error != QJsonParseError::NoError || !document.isObject()) {
		error = QStringLiteral("Invalid JSON object");
		return false;
	}
	out = document.object();
	return true;
}

inline bool write_atomic(const QString &target, const QByteArray &bytes, QString &error)
{
	if (!QDir().mkpath(QFileInfo(target).absolutePath())) {
		error = QStringLiteral("Cannot create state directory");
		return false;
	}
	QSaveFile file(target);
	if (!file.open(QIODevice::WriteOnly)) {
		error = QStringLiteral("Cannot open state file for writing");
		return false;
	}
	file.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner);
	if (file.write(bytes) != bytes.size() || !file.commit()) {
		error = QStringLiteral("Cannot commit state file");
		return false;
	}
	return true;
}

inline bool read_pointer(const QString &machineDir, const QString &pointerName, QJsonObject &pointer,
			 QJsonObject &document, QString &error)
{
	const auto pointerPath = QDir(machineDir).filePath(pointerName + QStringLiteral(".json"));
	QFileInfo pointerInfo(pointerPath);
	if (!pointerInfo.exists() || pointerInfo.isSymLink() || !pointerInfo.isFile()) {
		error = QStringLiteral("No ") + pointerName + QStringLiteral(" snapshot exists");
		return false;
	}
	if (!read_bounded_json(pointerPath, 1024 * 1024, pointer, error))
		return false;
	if (pointer.value(QStringLiteral("kind")).toString() != QLatin1String("soma-audit-pointer") ||
	    pointer.value(QStringLiteral("version")).toInt() != kSettingsLedgerVersion) {
		error = QStringLiteral("Invalid audit pointer");
		return false;
	}
	QString target;
	if (!resolve_under(machineDir, pointer.value(QStringLiteral("target")).toString(), target, error))
		return false;
	QFileInfo targetInfo(target);
	if (targetInfo.isSymLink() || !targetInfo.isFile()) {
		error = QStringLiteral("Audit target not found or not a regular file");
		return false;
	}
	if (!read_bounded_json(target, 10 * 1024 * 1024, document, error))
		return false;
	if (document.value(QStringLiteral("kind")).toString() != QLatin1String("soma-settings-audit") ||
	    document.value(QStringLiteral("version")).toInt() != kSettingsLedgerVersion) {
		error = QStringLiteral("Invalid audit target");
		return false;
	}
	return true;
}
} // namespace ledger_detail

inline QByteArray canonical_settings_json(const QJsonValue &value)
{
	return ledger_detail::canonical_json(value);
}

inline QString hash_settings_json(const QJsonValue &value)
{
	return ledger_detail::hash_json(value);
}

inline QJsonObject machine_identity(const QJsonObject &inventory)
{
	if (inventory.value(QStringLiteral("machine")).isObject())
		return inventory.value(QStringLiteral("machine")).toObject();
	if (inventory.value(QStringLiteral("hardware")).isObject())
		return inventory.value(QStringLiteral("hardware")).toObject();
	return {};
}

inline QString build_machine_key(const QJsonObject &machine)
{
	QJsonObject identity;
	for (const char *key : {"host", "architecture", "cpu", "logicalProcessors", "ramGiB"}) {
		const auto name = QString::fromLatin1(key);
		if (machine.contains(name))
			identity.insert(name, machine.value(name));
	}
	QJsonArray gpus;
	for (const QJsonValue raw : machine.value(QStringLiteral("gpus")).toArray()) {
		if (gpus.size() >= 16)
			break;
		const auto gpu = raw.toObject();
		gpus.append(QJsonObject{{QStringLiteral("name"), gpu.value(QStringLiteral("name"))},
					{QStringLiteral("memoryMiB"), gpu.value(QStringLiteral("memoryMiB"))}});
	}
	identity.insert(QStringLiteral("gpus"), gpus);
	return QStringLiteral("machine-") + ledger_detail::hash_json(identity).left(12);
}

inline QString public_machine_key(const QString &machineKey)
{
	if (ledger_detail::machine_key_pattern().match(machineKey.toLower()).hasMatch())
		return machineKey.toLower();
	return QStringLiteral("legacy-") + ledger_detail::hash_json(machineKey).left(12);
}

inline QJsonObject build_decision_surface(const QJsonObject &inventory)
{
	const auto stable = ledger_detail::stable_value(inventory);
	const auto redacted = redact_json(stable);
	return redacted.isObject() ? redacted.toObject() : QJsonObject{};
}

inline QJsonObject build_ledger_hashes(const QJsonObject &inventory, const QJsonObject &surface)
{
	QJsonObject hashes;
	hashes.insert(QStringLiteral("settings"), ledger_detail::hash_json(surface));
	const QJsonValue hardwareValue = inventory.value(QStringLiteral("hardware")).isObject()
						 ? inventory.value(QStringLiteral("hardware"))
						 : inventory.value(QStringLiteral("machine"));
	hashes.insert(QStringLiteral("hardware"), ledger_detail::hash_json(ledger_detail::stable_value(hardwareValue)));
	const QJsonValue capabilities = inventory.value(QStringLiteral("capabilities"));
	hashes.insert(QStringLiteral("capabilities"),
		      ledger_detail::hash_json(ledger_detail::stable_value(capabilities)));
	return hashes;
}

inline QJsonArray settings_diff(const QJsonValue &before, const QJsonValue &after, const QString &path = {})
{
	return ledger_detail::diff_json(before, after, path);
}

inline bool valid_canary_receipt(const QJsonObject &receipt)
{
	static const QRegularExpression machineBinding(QStringLiteral("^[A-Za-z0-9_-]{1,128}$"));
	static const QRegularExpression hashBinding(QStringLiteral("^[a-f0-9]{64}$"));
	return receipt.value(QStringLiteral("kind")).toString() == QLatin1String("soma-canary-receipt") &&
	       receipt.value(QStringLiteral("version")).toInt() == 2 &&
	       receipt.value(QStringLiteral("command")).toString() == QLatin1String("record:canary") &&
	       receipt.value(QStringLiteral("ok")).toBool(false) &&
	       receipt.value(QStringLiteral("classification")).toString() == QLatin1String("WORKS") &&
	       machineBinding.match(receipt.value(QStringLiteral("machineKey")).toString()).hasMatch() &&
	       hashBinding.match(receipt.value(QStringLiteral("settingsHash")).toString()).hasMatch();
}

class SettingsLedger {
public:
	explicit SettingsLedger(QString stateDir) : stateDir_(QDir(std::move(stateDir)).absolutePath()) {}
	const QString &stateDir() const { return stateDir_; }
	const QString &error() const { return error_; }

	bool capture(const QString &reason, const QJsonObject &inventory, const QString &canaryReceiptPath = {},
		     QJsonObject *result = nullptr, bool preview = false)
	{
		error_.clear();
		const auto trimmedReason = reason.trimmed();
		if (trimmedReason.isEmpty() || reason.toUtf8().size() > 128 || reason.contains(QChar(0))) {
			error_ = QStringLiteral("Capture reason must be a short non-empty string");
			return false;
		}
		const auto redactedValue = redact_json(inventory);
		if (!redactedValue.isObject()) {
			error_ = QStringLiteral("Inventory must be a JSON object");
			return false;
		}
		const auto redacted = redactedValue.toObject();
		if (contains_secret(redacted)) {
			error_ = QStringLiteral("Inventory still contains a secret-like value after redaction");
			return false;
		}
		const auto surface = build_decision_surface(redacted);
		if (contains_secret(surface)) {
			error_ = QStringLiteral("Decision surface still contains a secret-like value");
			return false;
		}
		const auto machine = machine_identity(redacted);
		const auto machineKey = build_machine_key(machine);
		const auto machineDirName = ledger_detail::safe_name(machineKey);
		const auto hashes = build_ledger_hashes(redacted, surface);
		const auto capturedAt = QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs);
		QJsonObject verification;
		QString classification = QStringLiteral("observed");
		if (!canaryReceiptPath.isEmpty()) {
			QJsonObject summary;
			if (!read_canary_receipt(canaryReceiptPath, machineKey,
						 hashes.value(QStringLiteral("settings")).toString(), &summary))
				return false;
			verification = summary;
			classification = QStringLiteral("verified-good");
		}
		QJsonObject document{
			{QStringLiteral("kind"), QStringLiteral("soma-settings-audit")},
			{QStringLiteral("version"), kSettingsLedgerVersion},
			{QStringLiteral("capturedAt"), capturedAt},
			{QStringLiteral("reason"), redact_text(reason)},
			{QStringLiteral("classification"), classification},
			{QStringLiteral("machineKey"), machineKey},
			{QStringLiteral("coverage"),
			 QJsonObject{
				 {QStringLiteral("completeFor"),
				  QJsonArray{QStringLiteral("machine and runtime fingerprint"),
					     QStringLiteral(
						     "public OBS production snapshot and declared inspection values"),
					     QStringLiteral("settings hashes and path-level drift")}},
				 {QStringLiteral("deliberatelyExcluded"),
				  QJsonArray{
					  QStringLiteral("stream keys, passwords, tokens and credentials"),
					  QStringLiteral("plugin-private settings not exposed by Soma"),
					  QStringLiteral(
						  "ephemeral output paths, UUIDs, counters, logs and live show state"),
					  QStringLiteral(
						  "explicitly selected historical log/crash, recording health and media probe diagnostics")}}}},
			{QStringLiteral("hashes"), hashes},
			{QStringLiteral("decisionSurface"), surface},
			{QStringLiteral("inventory"), redacted}};
		if (!verification.isEmpty())
			document.insert(QStringLiteral("verification"), verification);
		if (contains_secret(document)) {
			error_ = QStringLiteral("Refusing to persist secret-like content");
			return false;
		}
		if (preview) {
			if (result) {
				*result = QJsonObject{{QStringLiteral("ok"), true},
						      {QStringLiteral("command"), QStringLiteral("ledger capture")},
						      {QStringLiteral("preview"), true},
						      {QStringLiteral("machineKey"), public_machine_key(machineKey)},
						      {QStringLiteral("capturedAt"), capturedAt},
						      {QStringLiteral("reason"), redact_text(reason)},
						      {QStringLiteral("classification"), classification},
						      {QStringLiteral("hashes"), hashes}};
			}
			return true;
		}
		const auto machineDir = QDir(stateDir_).filePath(QStringLiteral("audits/") + machineDirName);
		const auto snapshotsDir = QDir(machineDir).filePath(QStringLiteral("snapshots"));
		if (!QDir().mkpath(snapshotsDir)) {
			error_ = QStringLiteral("Cannot create audit directory");
			return false;
		}
		QLockFile lock(QDir(machineDir).filePath(QStringLiteral("ledger.lock")));
		if (!lock.tryLock(0)) {
			error_ = QStringLiteral("Ledger storage busy.");
			return false;
		}
		const auto safeReason = ledger_detail::safe_name(redact_text(reason));
		auto target = QDir(snapshotsDir)
				      .filePath(ledger_detail::stamp() + QLatin1Char('-') + safeReason +
						QStringLiteral(".json"));
		for (int suffix = 2; QFileInfo::exists(target); ++suffix)
			target =
				QDir(snapshotsDir)
					.filePath(ledger_detail::stamp() + QLatin1Char('-') + safeReason +
						  QLatin1Char('-') + QString::number(suffix) + QStringLiteral(".json"));
		if (!ledger_detail::write_atomic(target, QJsonDocument(document).toJson(QJsonDocument::Indented),
						 error_)) {
			lock.unlock();
			return false;
		}
		const QJsonObject pointer{
			{QStringLiteral("kind"), QStringLiteral("soma-audit-pointer")},
			{QStringLiteral("version"), kSettingsLedgerVersion},
			{QStringLiteral("machineKey"), machineKey},
			{QStringLiteral("updatedAt"), capturedAt},
			{QStringLiteral("classification"), classification},
			{QStringLiteral("target"), QStringLiteral("snapshots/") + QFileInfo(target).fileName()},
			{QStringLiteral("settingsHash"), hashes.value(QStringLiteral("settings"))},
			{QStringLiteral("capabilitiesHash"), hashes.value(QStringLiteral("capabilities"))},
			{QStringLiteral("hardwareHash"), hashes.value(QStringLiteral("hardware"))}};
		const auto latestPath = QDir(machineDir).filePath(QStringLiteral("latest.json"));
		if (!ledger_detail::write_atomic(latestPath, QJsonDocument(pointer).toJson(QJsonDocument::Indented),
						 error_)) {
			lock.unlock();
			return false;
		}
		auto lastKnownGoodPath = QString();
		if (classification == QLatin1String("verified-good")) {
			lastKnownGoodPath = QDir(machineDir).filePath(QStringLiteral("last-known-good.json"));
			if (!ledger_detail::write_atomic(lastKnownGoodPath,
							 QJsonDocument(pointer).toJson(QJsonDocument::Indented),
							 error_)) {
				lock.unlock();
				return false;
			}
		}
		lock.unlock();
		if (result) {
			*result = QJsonObject{
				{QStringLiteral("ok"), true},
				{QStringLiteral("command"), QStringLiteral("ledger capture")},
				{QStringLiteral("machineKey"), public_machine_key(machineKey)},
				{QStringLiteral("capturedAt"), capturedAt},
				{QStringLiteral("reason"), redact_text(reason)},
				{QStringLiteral("classification"), classification},
				{QStringLiteral("hashes"), hashes},
				{QStringLiteral("auditPath"), QDir(stateDir_).relativeFilePath(target)},
				{QStringLiteral("latestPointerPath"), QDir(stateDir_).relativeFilePath(latestPath)},
				{QStringLiteral("lastKnownGoodPointerPath"),
				 lastKnownGoodPath.isEmpty()
					 ? QJsonValue(QJsonValue::Null)
					 : QJsonValue(QDir(stateDir_).relativeFilePath(lastKnownGoodPath))}};
		}
		return true;
	}

	QJsonObject status() const
	{
		QJsonArray machines;
		const QDir root(QDir(stateDir_).filePath(QStringLiteral("audits")));
		const auto entries = root.exists() ? root.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name)
						   : QFileInfoList{};
		for (const auto &entry : entries) {
			const auto latest = pointer_summary(entry.absoluteFilePath(), QStringLiteral("latest"));
			const auto good = pointer_summary(entry.absoluteFilePath(), QStringLiteral("last-known-good"));
			QJsonObject row{{QStringLiteral("machineKey"), public_machine_key(entry.fileName())}};
			row.insert(QStringLiteral("latest"),
				   latest.isEmpty() ? QJsonValue(QJsonValue::Null) : QJsonValue(latest));
			row.insert(QStringLiteral("lastKnownGood"),
				   good.isEmpty() ? QJsonValue(QJsonValue::Null) : QJsonValue(good));
			machines.append(row);
		}
		return QJsonObject{{QStringLiteral("ok"), !machines.isEmpty()},
				   {QStringLiteral("initialized"), !machines.isEmpty()},
				   {QStringLiteral("machineCount"), machines.size()},
				   {QStringLiteral("machines"), machines}};
	}

	bool show(const QString &which, const QString &requestedMachine, QJsonObject *result)
	{
		error_.clear();
		const auto pointerName = pointer_name(which);
		if (pointerName.isEmpty()) {
			error_ = QStringLiteral("Use --which latest or good");
			return false;
		}
		const QDir root(QDir(stateDir_).filePath(QStringLiteral("audits")));
		const auto entries = root.exists() ? root.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name)
						   : QFileInfoList{};
		QString chosen;
		if (!requestedMachine.isEmpty()) {
			for (const auto &entry : entries) {
				if (entry.fileName() == ledger_detail::safe_name(requestedMachine) ||
				    entry.fileName() == requestedMachine ||
				    public_machine_key(entry.fileName()) == requestedMachine.toLower()) {
					chosen = entry.absoluteFilePath();
					break;
				}
			}
			if (chosen.isEmpty()) {
				error_ = QStringLiteral("No machine ledger matches ") + requestedMachine;
				return false;
			}
		} else if (entries.size() == 1) {
			chosen = entries.first().absoluteFilePath();
		} else if (entries.isEmpty()) {
			error_ = QStringLiteral("No ledger exists; run ledger capture");
			return false;
		} else {
			error_ = QStringLiteral("Multiple machine ledgers exist; pass --machine");
			return false;
		}
		QJsonObject pointer, document;
		if (!ledger_detail::read_pointer(chosen, pointerName, pointer, document, error_))
			return false;
		const auto auditPath = QDir(stateDir_).relativeFilePath(
			QDir(chosen).filePath(pointer.value(QStringLiteral("target")).toString()));
		QJsonObject data{{QStringLiteral("ok"), true},
				 {QStringLiteral("command"), QStringLiteral("ledger show")},
				 {QStringLiteral("machineKey"),
				  public_machine_key(pointer.value(QStringLiteral("machineKey")).toString())},
				 {QStringLiteral("which"), which},
				 {QStringLiteral("auditPath"), auditPath},
				 {QStringLiteral("capturedAt"), document.value(QStringLiteral("capturedAt"))},
				 {QStringLiteral("reason"), document.value(QStringLiteral("reason"))},
				 {QStringLiteral("classification"), document.value(QStringLiteral("classification"))},
				 {QStringLiteral("hashes"), document.value(QStringLiteral("hashes"))},
				 {QStringLiteral("decisionSurface"),
				  document.value(QStringLiteral("decisionSurface"))}};
		if (document.contains(QStringLiteral("coverage")))
			data.insert(QStringLiteral("coverage"), document.value(QStringLiteral("coverage")));
		if (document.contains(QStringLiteral("verification")))
			data.insert(QStringLiteral("verification"), document.value(QStringLiteral("verification")));
		if (result)
			*result = data;
		return true;
	}

	bool diff(const QString &which, const QJsonObject &inventory, const QString &requestedMachine,
		  QJsonObject *result)
	{
		error_.clear();
		const auto pointerName = pointer_name(which);
		if (pointerName.isEmpty()) {
			error_ = QStringLiteral("Use --which latest or good");
			return false;
		}
		const auto redactedValue = redact_json(inventory);
		if (!redactedValue.isObject()) {
			error_ = QStringLiteral("Inventory must be a JSON object");
			return false;
		}
		const auto redacted = redactedValue.toObject();
		if (contains_secret(redacted)) {
			error_ = QStringLiteral("Inventory still contains a secret-like value after redaction");
			return false;
		}
		const auto machineKey = build_machine_key(machine_identity(redacted));
		const auto machineDirName = requestedMachine.isEmpty() ? ledger_detail::safe_name(machineKey)
								       : ledger_detail::safe_name(requestedMachine);
		const auto rootDir = QDir(stateDir_).filePath(QStringLiteral("audits"));
		auto machineDir = QDir(rootDir).filePath(machineDirName);
		QJsonObject pointer, document;
		QString readError;
		if (QFileInfo::exists(QDir(machineDir).filePath(pointerName + QStringLiteral(".json")))) {
			if (!ledger_detail::read_pointer(machineDir, pointerName, pointer, document, error_))
				return false;
		} else {
			bool found = false;
			if (machineKey.startsWith(QLatin1String("machine-"))) {
				const auto suffix = machineKey.mid(8);
				const QDir audits(rootDir);
				for (const auto &entry :
				     audits.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name)) {
					if (entry.fileName() == machineDirName ||
					    !entry.fileName().endsWith(QLatin1Char('-') + suffix, Qt::CaseInsensitive))
						continue;
					if (ledger_detail::read_pointer(entry.absoluteFilePath(), pointerName, pointer,
									document, readError)) {
						machineDir = entry.absoluteFilePath();
						found = true;
						break;
					}
				}
			}
			if (!found) {
				error_ = QStringLiteral("No ") + pointerName + QStringLiteral(" snapshot exists for ") +
					 public_machine_key(machineKey) + QStringLiteral("; run ledger capture");
				return false;
			}
		}
		const auto expectedHashes = document.value(QStringLiteral("hashes")).toObject();
		const auto expectedSurface = document.value(QStringLiteral("decisionSurface")).toObject();
		const auto expectedHash = expectedHashes.value(QStringLiteral("settings")).toString();
		if (ledger_detail::hash_json(expectedSurface) != expectedHash) {
			error_ = QStringLiteral("Audit integrity check failed: ") +
				 QDir(stateDir_).relativeFilePath(machineDir);
			return false;
		}
		const auto currentSurface = build_decision_surface(redacted);
		const auto differences = ledger_detail::diff_json(expectedSurface, currentSurface);
		QJsonArray shown;
		for (qsizetype i = 0; i < differences.size() && i < kSettingsLedgerDiffLimit; ++i)
			shown.append(differences.at(i));
		const auto baselinePath = QDir(stateDir_).relativeFilePath(
			QDir(machineDir).filePath(pointer.value(QStringLiteral("target")).toString()));
		if (result) {
			*result = QJsonObject{
				{QStringLiteral("ok"), differences.isEmpty()},
				{QStringLiteral("command"), QStringLiteral("ledger diff")},
				{QStringLiteral("classification"),
				 differences.isEmpty() ? QStringLiteral("MATCH") : QStringLiteral("DRIFT")},
				{QStringLiteral("machineKey"),
				 public_machine_key(pointer.value(QStringLiteral("machineKey")).toString())},
				{QStringLiteral("against"), which},
				{QStringLiteral("baselinePath"), baselinePath},
				{QStringLiteral("baselineCapturedAt"), document.value(QStringLiteral("capturedAt"))},
				{QStringLiteral("baselineClassification"),
				 document.value(QStringLiteral("classification"))},
				{QStringLiteral("baselineHash"), expectedHash},
				{QStringLiteral("currentHash"), ledger_detail::hash_json(currentSurface)},
				{QStringLiteral("differenceCount"), differences.size()},
				{QStringLiteral("differences"), shown},
				{QStringLiteral("truncated"), differences.size() > kSettingsLedgerDiffLimit}};
		}
		return true;
	}

	QJsonObject verify() const
	{
		const auto audits = verify_audits();
		const auto receipts = verify_receipts();
		QJsonArray failures = audits.value(QStringLiteral("failures")).toArray();
		for (const QJsonValue failure : receipts.value(QStringLiteral("failures")).toArray())
			failures.append(failure);
		return QJsonObject{{QStringLiteral("ok"), failures.isEmpty()},
				   {QStringLiteral("machineCount"), audits.value(QStringLiteral("machineCount"))},
				   {QStringLiteral("count"), audits.value(QStringLiteral("count"))},
				   {QStringLiteral("receiptCount"), receipts.value(QStringLiteral("count"))},
				   {QStringLiteral("failures"), failures}};
	}

	QJsonObject verify_audits() const
	{
		QJsonArray failures;
		int machineCount = 0, count = 0;
		const QDir root(QDir(stateDir_).filePath(QStringLiteral("audits")));
		if (root.exists()) {
			for (const auto &machineEntry :
			     root.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name)) {
				++machineCount;
				const auto machineDir = machineEntry.absoluteFilePath();
				const QDir snapshots(QDir(machineDir).filePath(QStringLiteral("snapshots")));
				QStringList names;
				if (snapshots.exists())
					for (const auto &item : snapshots.entryInfoList(
						     QStringList{QStringLiteral("*.json")}, QDir::Files, QDir::Name))
						names.append(item.fileName());
				names.sort();
				for (const auto &name : names) {
					++count;
					const auto file = snapshots.filePath(name);
					QJsonObject document;
					QString parseError;
					if (!ledger_detail::read_bounded_json(file, 10 * 1024 * 1024, document,
									      parseError)) {
						failures.append(name + QStringLiteral(": ") + parseError);
						continue;
					}
					auto fail = [&](const QString &message) {
						failures.append(name + QStringLiteral(": ") + message);
					};
					if (document.value(QStringLiteral("kind")).toString() !=
						    QLatin1String("soma-settings-audit") ||
					    document.value(QStringLiteral("version")).toInt() !=
						    kSettingsLedgerVersion) {
						fail(QStringLiteral("invalid schema"));
						continue;
					}
					const auto documentMachineKey =
						document.value(QStringLiteral("machineKey")).toString();
					if (ledger_detail::safe_name(documentMachineKey) != machineEntry.fileName())
						fail(QStringLiteral("machine key mismatch"));
					if (contains_secret(document)) {
						fail(QStringLiteral("secret-like value"));
						continue;
					}
					if (!document.value(QStringLiteral("inventory")).isObject() ||
					    !document.value(QStringLiteral("decisionSurface")).isObject() ||
					    !document.value(QStringLiteral("hashes")).isObject()) {
						fail(QStringLiteral("missing document sections"));
						continue;
					}
					const auto recomputed = build_ledger_hashes(
						document.value(QStringLiteral("inventory")).toObject(),
						document.value(QStringLiteral("decisionSurface")).toObject());
					const auto hashes = document.value(QStringLiteral("hashes")).toObject();
					for (const auto &key : {QStringLiteral("settings"), QStringLiteral("hardware"),
								QStringLiteral("capabilities")}) {
						if (recomputed.value(key).toString() != hashes.value(key).toString())
							fail(key + QStringLiteral(" hash mismatch"));
					}
				}
				for (const auto &pointerName :
				     {QStringLiteral("latest"), QStringLiteral("last-known-good")}) {
					const auto pointerPath =
						QDir(machineDir).filePath(pointerName + QStringLiteral(".json"));
					if (!QFileInfo::exists(pointerPath)) {
						if (pointerName == QLatin1String("latest") && !names.isEmpty())
							failures.append(QStringLiteral("missing latest pointer"));
						continue;
					}
					QJsonObject pointer, document;
					QString pointerError;
					if (!ledger_detail::read_pointer(machineDir, pointerName, pointer, document,
									 pointerError)) {
						failures.append(pointerName + QStringLiteral(".json: ") + pointerError);
						continue;
					}
					const auto hashes = document.value(QStringLiteral("hashes")).toObject();
					if (pointer.value(QStringLiteral("settingsHash")).toString() !=
						    hashes.value(QStringLiteral("settings")).toString() ||
					    pointer.value(QStringLiteral("capabilitiesHash")).toString() !=
						    hashes.value(QStringLiteral("capabilities")).toString() ||
					    pointer.value(QStringLiteral("hardwareHash")).toString() !=
						    hashes.value(QStringLiteral("hardware")).toString())
						failures.append(pointerName +
								QStringLiteral(".json: pointer hash mismatch"));
					if (pointerName == QLatin1String("last-known-good") &&
					    document.value(QStringLiteral("classification")).toString() !=
						    QLatin1String("verified-good"))
						failures.append(QStringLiteral(
							"last-known-good.json: target is not verified-good"));
				}
			}
		}
		return QJsonObject{{QStringLiteral("ok"), failures.isEmpty()},
				   {QStringLiteral("machineCount"), machineCount},
				   {QStringLiteral("count"), count},
				   {QStringLiteral("failures"), failures}};
	}

	QJsonObject verify_receipts() const
	{
		QJsonArray failures;
		int count = 0;
		const QDir root(QDir(stateDir_).filePath(QStringLiteral("receipts")));
		if (root.exists()) {
			for (const auto &info :
			     root.entryInfoList(QStringList{QStringLiteral("*.json")}, QDir::Files, QDir::Name)) {
				++count;
				QJsonObject receipt;
				QString parseError;
				if (!ledger_detail::read_bounded_json(info.absoluteFilePath(), 5 * 1024 * 1024, receipt,
								      parseError)) {
					failures.append(info.fileName() + QStringLiteral(": ") + parseError);
					continue;
				}
				if (contains_secret(receipt))
					failures.append(info.fileName() + QStringLiteral(": secret-like value"));
			}
		}
		return QJsonObject{{QStringLiteral("ok"), failures.isEmpty()},
				   {QStringLiteral("count"), count},
				   {QStringLiteral("failures"), failures}};
	}

	bool write_receipt(const QString &command, const QJsonObject &payload, QString *path = nullptr,
			   bool preview = false)
	{
		error_.clear();
		const auto redactedValue = redact_json(payload);
		if (!redactedValue.isObject()) {
			error_ = QStringLiteral("Receipt must be a JSON object");
			return false;
		}
		const auto redacted = redactedValue.toObject();
		if (contains_secret(redacted)) {
			error_ = QStringLiteral("Refusing to write receipt containing secret-like content");
			return false;
		}
		if (preview) {
			if (path)
				path->clear();
			return true;
		}
		const auto directory = QDir(stateDir_).filePath(QStringLiteral("receipts"));
		if (!QDir().mkpath(directory)) {
			error_ = QStringLiteral("Cannot create receipt directory");
			return false;
		}
		QLockFile lock(QDir(directory).filePath(QStringLiteral("receipts.lock")));
		if (!lock.tryLock(0)) {
			error_ = QStringLiteral("Receipt storage busy.");
			return false;
		}
		const auto prefix = ledger_detail::stamp() + QLatin1Char('-') + ledger_detail::safe_name(command);
		auto target = QDir(directory).filePath(prefix + QStringLiteral(".json"));
		for (int suffix = 2; QFileInfo::exists(target); ++suffix)
			target = QDir(directory).filePath(prefix + QLatin1Char('-') + QString::number(suffix) +
							  QStringLiteral(".json"));
		if (!ledger_detail::write_atomic(target, QJsonDocument(redacted).toJson(QJsonDocument::Indented),
						 error_)) {
			lock.unlock();
			return false;
		}
		lock.unlock();
		if (path)
			*path = target;
		return true;
	}

private:
	static QString pointer_name(const QString &which)
	{
		if (which == QLatin1String("latest"))
			return QStringLiteral("latest");
		if (which == QLatin1String("good"))
			return QStringLiteral("last-known-good");
		return {};
	}

	QJsonObject pointer_summary(const QString &machineDir, const QString &pointerName) const
	{
		QJsonObject pointer, document;
		QString error;
		if (!ledger_detail::read_pointer(machineDir, pointerName, pointer, document, error))
			return {};
		return QJsonObject{{QStringLiteral("capturedAt"), document.value(QStringLiteral("capturedAt"))},
				   {QStringLiteral("reason"), document.value(QStringLiteral("reason"))},
				   {QStringLiteral("classification"), document.value(QStringLiteral("classification"))},
				   {QStringLiteral("settingsHash"), pointer.value(QStringLiteral("settingsHash"))},
				   {QStringLiteral("capabilitiesHash"),
				    pointer.value(QStringLiteral("capabilitiesHash"))},
				   {QStringLiteral("auditPath"), pointer.value(QStringLiteral("target"))}};
	}

	bool read_canary_receipt(const QString &path, const QString &expectedMachineKey,
				 const QString &expectedSettingsHash, QJsonObject *summary)
	{
		const auto receiptsRoot = QDir(stateDir_).filePath(QStringLiteral("receipts"));
		auto candidate = QDir::isRelativePath(path) ? QDir(receiptsRoot).filePath(path) : path;
		candidate = QFileInfo(candidate).absoluteFilePath();
		const auto relative = QDir(QDir(receiptsRoot).absolutePath()).relativeFilePath(candidate);
		if (relative.isEmpty() || relative.startsWith(QLatin1String("..")) || QDir::isAbsolutePath(relative)) {
			error_ = QStringLiteral("Canary receipt must be inside the ledger receipts directory");
			return false;
		}
		QFileInfo info(candidate);
		if (!info.exists() || info.isSymLink() || !info.isFile()) {
			error_ = QStringLiteral("Canary receipt not found or not a regular file");
			return false;
		}
		const auto relativeCheck = QDir(QFileInfo(receiptsRoot).canonicalFilePath().isEmpty()
							? receiptsRoot
							: QFileInfo(receiptsRoot).canonicalFilePath())
						   .relativeFilePath(info.canonicalFilePath());
		if (relativeCheck.isEmpty() || relativeCheck.startsWith(QLatin1String("..")) ||
		    QDir::isAbsolutePath(relativeCheck)) {
			error_ = QStringLiteral("Canary receipt escapes the ledger receipts directory");
			return false;
		}
		QJsonObject receipt;
		if (!ledger_detail::read_bounded_json(candidate, 5 * 1024 * 1024, receipt, error_))
			return false;
		if (contains_secret(receipt)) {
			error_ = QStringLiteral("Canary receipt contains a secret-like value");
			return false;
		}
		if (!valid_canary_receipt(receipt)) {
			error_ =
				QStringLiteral("Last-known-good can only advance from a passing record:canary receipt");
			return false;
		}
		if (receipt.value(QStringLiteral("machineKey")).toString() != expectedMachineKey ||
		    receipt.value(QStringLiteral("settingsHash")).toString() != expectedSettingsHash) {
			error_ = QStringLiteral("Canary receipt is bound to a different machine or settings snapshot");
			return false;
		}
		if (summary) {
			*summary = QJsonObject{
				{QStringLiteral("receiptPath"), QDir(stateDir_).relativeFilePath(candidate)},
				{QStringLiteral("completedAt"), receipt.value(QStringLiteral("completedAt"))},
				{QStringLiteral("machineKey"), receipt.value(QStringLiteral("machineKey"))},
				{QStringLiteral("settingsHash"), receipt.value(QStringLiteral("settingsHash"))},
				{QStringLiteral("actual"), receipt.value(QStringLiteral("actual"))},
				{QStringLiteral("checks"), receipt.value(QStringLiteral("checks"))}};
		}
		return true;
	}

	QString stateDir_;
	QString error_;
};
} // namespace soma
