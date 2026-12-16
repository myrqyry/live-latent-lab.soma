#pragma once
#include <QJsonDocument>
#include <QJsonObject>
#include <QString>
#include <obs.h>
#include <callback/proc.h>
#include <optional>

namespace soma {

// Non-owning, lifetime-bound wrapper around one provider proc_handler call.
// The caller still owns the calldata_t; this only centralises the
// init-free discipline, handler null check and bounded field access.
class ProcCall {
public:
	explicit ProcCall(calldata_t *data) : data_(data) {}
	ProcCall(const ProcCall &) = delete;
	ProcCall &operator=(const ProcCall &) = delete;

	static constexpr size_t MaxString = 32768;

	bool call(proc_handler_t *handler, const char *name)
	{
		called_ = false;
		if (!data_ || !handler || !name)
			return false;
		called_ = proc_handler_call(handler, name, data_);
		return called_;
	}
	bool called() const { return called_; }

	bool has(const char *key) const
	{
		if (!data_ || !key)
			return false;
		bool present = false;
		if (calldata_get_bool(data_, key, &present))
			return true;
		long long asInt = 0;
		if (calldata_get_int(data_, key, &asInt))
			return true;
		double asDouble = 0;
		if (calldata_get_float(data_, key, &asDouble))
			return true;
		const char *asString = nullptr;
		if (calldata_get_string(data_, key, &asString))
			return true;
		return false;
	}
	bool boolValue(const char *key, bool fallback = false) const
	{
		if (!data_ || !key)
			return fallback;
		bool value = fallback;
		return calldata_get_bool(data_, key, &value) ? value : fallback;
	}
	qint64 intValue(const char *key, qint64 fallback = 0) const
	{
		if (!data_ || !key)
			return fallback;
		long long value = fallback;
		return calldata_get_int(data_, key, &value) ? static_cast<qint64>(value) : fallback;
	}
	QString stringValue(const char *key, size_t max = MaxString) const
	{
		if (!data_)
			return {};
		const char *v = calldata_string(data_, key);
		if (!v)
			return {};
		size_t n = 0;
		while (n <= max && v[n])
			++n;
		if (n > max)
			return {};
		return QString::fromUtf8(v, static_cast<qsizetype>(n));
	}
	std::optional<QJsonObject> jsonValue(const char *key, size_t maxBytes = MaxString) const
	{
		const auto raw = stringValue(key, maxBytes);
		if (raw.isEmpty())
			return std::nullopt;
		QJsonParseError error{};
		const auto doc = QJsonDocument::fromJson(raw.toUtf8(), &error);
		if (error.error != QJsonParseError::NoError || !doc.isObject())
			return std::nullopt;
		return doc.object();
	}
	void setString(const char *key, const QString &value)
	{
		if (!data_)
			return;
		const auto utf8 = value.toUtf8();
		calldata_set_string(data_, key, utf8.constData());
	}
	void setBool(const char *key, bool value)
	{
		if (data_)
			calldata_set_bool(data_, key, value);
	}
	void setInt(const char *key, qint64 value)
	{
		if (data_)
			calldata_set_int(data_, key, value);
	}

private:
	calldata_t *data_ = nullptr;
	bool called_ = false;
};

// Owns a calldata_t for a single provider procedure call.
class ScopedProcCall {
public:
	ScopedProcCall() { calldata_init(&data_); }
	~ScopedProcCall() { calldata_free(&data_); }
	ScopedProcCall(const ScopedProcCall &) = delete;
	ScopedProcCall &operator=(const ScopedProcCall &) = delete;

	bool call(proc_handler_t *handler, const char *name) { return access_.call(handler, name); }
	ProcCall &access() { return access_; }
	calldata_t *raw() { return &data_; }

private:
	calldata_t data_{};
	ProcCall access_{&data_};
};

} // namespace soma
