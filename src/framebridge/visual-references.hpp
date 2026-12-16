#pragma once
#include "visual-watchers.hpp"

namespace soma::visual {
constexpr int maxReferences = 8;
struct Reference {
	QString id, name;
	int width = 0, height = 0;
	QByteArray rgba;
	bool valid() const
	{
		if (!validUuid(id) || !validName(name) || width < 1 || width > maxGrid || height < 1 ||
		    height > maxGrid || rgba.size() != width * height * 4)
			return false;
		for (qsizetype i = 3; i < rgba.size(); i += 4)
			if (uint8_t(rgba[i]) >= 128)
				return true;
		return false;
	}
	static std::optional<Reference> capture(QString name, const PixelFrame &f, const QRect &r)
	{
		if (!fits(r, int(f.width), int(f.height)) || f.pixels.size() != size_t(f.width) * f.height * 4)
			return {};
		Reference out{uuid(), name.trimmed(), std::min(maxGrid, r.width()), std::min(maxGrid, r.height()), {}};
		out.rgba.reserve(out.width * out.height * 4);
		for (int y = 0; y < out.height; ++y)
			for (int x = 0; x < out.width; ++x) {
				const int px = r.x() + (2 * x + 1) * r.width() / (2 * out.width),
					  py = r.y() + (2 * y + 1) * r.height() / (2 * out.height);
				const auto *p = f.pixels.data() + (size_t(py) * f.width + px) * 4;
				out.rgba.append(reinterpret_cast<const char *>(p), 4);
			}
		if (!out.valid())
			return {};
		return out;
	}
	QJsonObject json() const
	{
		return {{"id", id},
			{"name", name},
			{"width", width},
			{"height", height},
			{"rgba", QString::fromLatin1(rgba.toBase64())}};
	}
	static std::optional<Reference> decode(const QJsonObject &o)
	{
		if (o.size() != 5 || !o.value("rgba").isString())
			return {};
		const auto encoded = o.value("rgba").toString().toLatin1();
		if (encoded.size() > 5464)
			return {};
		const auto bytes = QByteArray::fromBase64Encoding(encoded, QByteArray::AbortOnBase64DecodingErrors);
		if (!bytes || bytes.decoded.toBase64() != encoded)
			return {};
		Reference r{o.value("id").toString(), o.value("name").toString(), o.value("width").toInt(),
			    o.value("height").toInt(), bytes.decoded};
		if (!r.valid() || r.json() != o)
			return {};
		return r;
	}
};
inline std::optional<Rule> makeReferenceRule(QString name, const QString &source, const PixelFrame &f,
					     const QRect &region, const Reference &ref, int enter, int leave,
					     int confirm)
{
	if (!ref.valid() || !fits(region, int(f.width), int(f.height)))
		return {};
	auto r = makeRule(name, source, f, region, true, enter, leave, confirm);
	if (!r)
		return {};
	const int nx = std::min(maxGrid, region.width()), ny = std::min(maxGrid, region.height());
	r->target.clear();
	for (int y = 0; y < ny; ++y)
		for (int x = 0; x < nx; ++x) {
			const int sx = (2 * x + 1) * ref.width / (2 * nx), sy = (2 * y + 1) * ref.height / (2 * ny);
			const auto *p = ref.rgba.constData() + (sy * ref.width + sx) * 4;
			r->target.append(p, 3);
			r->mask.append(char(uint8_t(p[3]) >= 128));
		}
	if (!r->valid())
		return {};
	return r;
}
inline std::optional<Rule> makeSearchRule(QString name, const QString &source, const PixelFrame &f, const QRect &region,
					  const Reference &ref, int enter, int leave, int confirm)
{
	if (!ref.valid() || !fits(region, int(f.logicalWidth()), int(f.logicalHeight())))
		return {};
	Rule r{uuid(), name.trimmed(), source, int(f.logicalWidth()), int(f.logicalHeight()), region, true, enter,
	       leave,  confirm,        {}};
	r.search = QSize(ref.width, ref.height);
	for (qsizetype i = 0; i < ref.rgba.size(); i += 4) {
		r.target.append(ref.rgba.constData() + i, 3);
		r.mask.append(char(uint8_t(ref.rgba[i + 3]) >= 128));
	}
	if (!r.valid())
		return {};
	return r;
}
class ReferenceLibrary {
public:
	const std::vector<Reference> &items() const { return items_; }
	const Reference *find(const QString &id) const
	{
		for (const auto &r : items_)
			if (r.id == id)
				return &r;
		return nullptr;
	}
	bool add(Reference r)
	{
		if (!r.valid() || items_.size() >= maxReferences)
			return false;
		for (const auto &item : items_)
			if (item.id == r.id || item.name.compare(r.name, Qt::CaseInsensitive) == 0)
				return false;
		items_.push_back(std::move(r));
		return true;
	}
	bool setMask(const QString &id, const QByteArray &mask)
	{
		for (auto &r : items_) {
			if (r.id != id)
				continue;
			if (mask.size() != r.width * r.height || !mask.contains(char(1)) ||
			    !std::all_of(mask.begin(), mask.end(), [](char c) { return c == 0 || c == 1; }))
				return false;
			for (qsizetype i = 0; i < mask.size(); ++i)
				r.rgba[i * 4 + 3] = char(mask[i] ? 255 : 0);
			return true;
		}
		return false;
	}
	bool remove(const QString &id)
	{
		auto it = std::find_if(items_.begin(), items_.end(), [&](const auto &r) { return r.id == id; });
		if (it == items_.end())
			return false;
		items_.erase(it);
		return true;
	}
	QByteArray serialize() const
	{
		QJsonArray rows;
		for (const auto &r : items_)
			rows.append(r.json());
		return QJsonDocument(QJsonObject{{"version", 1}, {"references", rows}}).toJson(QJsonDocument::Compact);
	}
	bool load(const QByteArray &raw)
	{
		if (raw.size() > 65536)
			return false;
		QJsonParseError err;
		const auto doc = QJsonDocument::fromJson(raw, &err);
		const auto o = doc.object();
		const auto rows = o.value("references").toArray();
		if (err.error != QJsonParseError::NoError || !doc.isObject() || o.size() != 2 ||
		    o.value("version") != 1 || !o.value("references").isArray() || rows.size() > maxReferences)
			return false;
		ReferenceLibrary next;
		for (const auto &row : rows) {
			auto r = Reference::decode(row.toObject());
			if (!r || !next.add(*r))
				return false;
		}
		items_ = std::move(next.items_);
		return true;
	}

private:
	std::vector<Reference> items_;
};
} // namespace soma::visual
