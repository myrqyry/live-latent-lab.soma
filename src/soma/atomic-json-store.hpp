#pragma once
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QLockFile>
#include <QSaveFile>

namespace soma {
enum class AtomicJsonError { None, Busy, Changed, ReadFailed, CreateFailed, WriteFailed, TooLarge, Symlink };
class AtomicJsonStore {
public:
	struct ReadResult {
		AtomicJsonError error = AtomicJsonError::None;
		QByteArray bytes;
		bool existed = false;
	};
	static ReadResult read(const QString &file, qint64 maxBytes)
	{
		if (file.isEmpty() || maxBytes < 0)
			return {AtomicJsonError::ReadFailed, {}, false};
		if (QFileInfo(file).isSymLink())
			return {AtomicJsonError::Symlink, {}, true};
		QFile input(file);
		const bool existed = input.exists();
		if (!existed)
			return {};
		if (!input.open(QIODevice::ReadOnly) || input.size() > maxBytes)
			return {AtomicJsonError::ReadFailed, {}, true};
		auto bytes = input.read(maxBytes + 1);
		if (bytes.size() > maxBytes)
			return {AtomicJsonError::TooLarge, {}, true};
		return {AtomicJsonError::None, bytes, true};
	}
	static AtomicJsonError write(const QString &file, const QByteArray &bytes, const QByteArray &snapshot,
				     bool existed, qint64 maxBytes, bool preview = false)
	{
		if (bytes.size() > maxBytes)
			return AtomicJsonError::TooLarge;
		if (preview)
			return AtomicJsonError::None;
		if (file.isEmpty() || !QDir().mkpath(QFileInfo(file).absolutePath()))
			return AtomicJsonError::CreateFailed;
		QLockFile lock(file + ".lock");
		if (!lock.tryLock(0))
			return AtomicJsonError::Busy;
		QFile current(file);
		if (QFileInfo(file).isSymLink() || current.exists() != existed ||
		    (existed && (!current.open(QIODevice::ReadOnly) || current.read(maxBytes + 1) != snapshot)))
			return AtomicJsonError::Changed;
		current.close();
		QSaveFile output(file);
		if (!output.open(QIODevice::WriteOnly) ||
		    !output.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner) ||
		    output.write(bytes) != bytes.size() || !output.commit())
			return AtomicJsonError::WriteFailed;
		return AtomicJsonError::None;
	}
};
} // namespace soma
