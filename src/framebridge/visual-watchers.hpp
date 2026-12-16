#pragma once

#include "pixel-snapshot.hpp"
#include "visual-search.hpp"
#include "visual-features.hpp"
#include "visual-flow.hpp"
#include <QByteArray>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRect>
#include <QUuid>
#include <algorithm>
#include <array>
#include <cmath>
#include <optional>
#include <vector>

namespace soma::visual {
constexpr int maxRules = 4, maxEvents = 32, maxGrid = 32;
constexpr uint64_t maxAgeNs = 1500000000ULL;
inline QString uuid()
{
	return QUuid::createUuid().toString(QUuid::WithoutBraces);
}
inline bool validUuid(const QString &id)
{
	return !QUuid(id).isNull() && QUuid(id).toString(QUuid::WithoutBraces) == id;
}
inline bool validName(const QString &s)
{
	return !s.isEmpty() && s == s.trimmed() && s.size() <= 64 && !s.contains(QChar(0));
}
inline bool fits(const QRect &r, int w, int h)
{
	return w > 0 && w <= 3840 && h > 0 && h <= 2160 && r.isValid() && r.x() >= 0 && r.y() >= 0 &&
	       int64_t(r.x()) + r.width() <= w && int64_t(r.y()) + r.height() <= h;
}
inline bool validStorage(const PixelFrame &f)
{
	return f.width && f.height && f.logicalWidth() <= 3840 && f.logicalHeight() <= 2160 &&
	       uint64_t(f.origin_x) + f.width <= f.logicalWidth() &&
	       uint64_t(f.origin_y) + f.height <= f.logicalHeight() &&
	       f.pixels.size() == size_t(f.width) * f.height * 4;
}
inline bool fresh(const PixelFrame &f, uint64_t now)
{
	return f.sequence && f.identity && f.captured_ns && now >= f.captured_ns && now - f.captured_ns <= maxAgeNs &&
	       validStorage(f);
}
// Deterministic center-of-cell sampling, at most 1024 pixels per rule.
// A color rule compares sampled mean RGB; a pattern compares spatial RGB.
inline QByteArray sample(const PixelFrame &f, const QRect &r, bool pattern)
{
	if (!validStorage(f) || !fits(r, int(f.logicalWidth()), int(f.logicalHeight())) ||
	    uint64_t(r.x()) < f.origin_x || uint64_t(r.y()) < f.origin_y ||
	    uint64_t(r.x()) + r.width() > uint64_t(f.origin_x) + f.width ||
	    uint64_t(r.y()) + r.height() > uint64_t(f.origin_y) + f.height)
		return {};
	const int nx = std::min(maxGrid, r.width()), ny = std::min(maxGrid, r.height());
	QByteArray out;
	out.reserve(pattern ? nx * ny * 3 : 3);
	std::array<unsigned, 3> sums{};
	for (int y = 0; y < ny; ++y)
		for (int x = 0; x < nx; ++x) {
			int px = r.x() + (2 * x + 1) * r.width() / (2 * nx),
			    py = r.y() + (2 * y + 1) * r.height() / (2 * ny);
			const auto *p = f.pixels.data() + (size_t(py - f.origin_y) * f.width + px - f.origin_x) * 4;
			for (int c = 0; c < 3; ++c) {
				if (pattern)
					out.append(char(p[c]));
				else
					sums[c] += p[c];
			}
		}
	if (!pattern)
		for (auto s : sums)
			out.append(char((s + unsigned(nx * ny / 2)) / unsigned(nx * ny)));
	return out;
}
struct Rule {
	QString id, name, source;
	int width = 0, height = 0;
	QRect region;
	bool pattern = false;
	int enter = 95, leave = 85, confirm = 3;
	QByteArray target;
	QByteArray mask;  // optional one byte per spatial sample; 0 or 1
	QSize search;     // sampled target dimensions
	QSize searchBase; // optional nominal size in logical capture pixels
	QSize nominalSize() const { return searchBase == QSize() ? search : searchBase; }
	std::optional<HsvSettings> hsv;
	ShapeKind shape = ShapeKind::Any;
	QSize featureSize;
	bool opticalFlow = false;
	bool featuring() const { return featureSize != QSize(); }
	bool searching() const { return search.isValid(); }
	bool advanced() const { return searching() || hsv.has_value() || featuring(); }
	int targetPixels() const
	{
		return searching() ? search.width() * search.height()
		       : pattern   ? std::min(maxGrid, region.width()) * std::min(maxGrid, region.height())
				   : 1;
	}
	bool valid() const
	{
		return validUuid(id) && validUuid(source) && validName(name) && fits(region, width, height) &&
		       leave >= 0 && enter <= 100 && leave < enter && confirm >= 2 && confirm <= 10 &&
		       (!searching() ||
			(pattern && search.width() >= 2 && search.height() >= 2 && search.width() <= maxGrid &&
			 search.height() <= maxGrid && region.width() <= maxSearchSide &&
			 region.height() <= maxSearchSide && region.width() >= search.width() &&
			 region.height() >= search.height() && !mask.isEmpty())) &&
		       (shape == ShapeKind::Any || (hsv && !shapeName(shape).isEmpty())) &&
		       (!hsv || (!pattern && !searching() && hsv->valid(region))) &&
		       (searchBase == QSize() ||
			(searching() && searchBase.width() >= 2 && searchBase.height() >= 2 &&
			 searchBase.width() <= 128 && searchBase.height() <= 128 &&
			 searchBase.width() <= region.width() && searchBase.height() <= region.height())) &&
		       (!opticalFlow || featuring()) &&
		       (featuring() ? (pattern && !searching() && !hsv && mask.isEmpty() &&
				       region.width() <= maxSearchSide && region.height() <= maxSearchSide &&
				       region.width() >= 32 && region.height() >= 32 &&
				       FeatureTemplate{featureSize, target}.valid())
				    : target.size() == targetPixels() * 3) &&
		       (mask.isEmpty() ||
			(pattern && mask.size() == target.size() / 3 && mask.contains(char(1)) &&
			 std::all_of(mask.begin(), mask.end(), [](char c) { return c == 0 || c == 1; })));
	}
	Match evaluate(const PixelFrame &f) const
	{
		if (!valid() || !validStorage(f) || int(f.logicalWidth()) != width || int(f.logicalHeight()) != height)
			return {};
		if (featuring())
			return findFeatures(f, region, {featureSize, target});
		if (hsv)
			return findHsv(f, region, target, *hsv, shape);
		if (searching())
			return searchTemplate(f, region, search, target, mask, nominalSize());
		const auto actual = sample(f, region, pattern);
		if (actual.size() != target.size())
			return {};
		unsigned error = 0, count = 0;
		for (qsizetype i = 0; i < actual.size(); ++i) {
			if (!mask.isEmpty() && !mask[i / 3])
				continue;
			error += unsigned(std::abs(int(uint8_t(actual[i])) - int(uint8_t(target[i]))));
			++count;
		}
		return {count ? 1.0 - double(error) / (255.0 * count) : -1, {}};
	}
	double score(const PixelFrame &f) const { return evaluate(f).score; }
	QJsonObject json() const
	{
		QJsonObject o{{"id", id},
			      {"name", name},
			      {"source", source},
			      {"width", width},
			      {"height", height},
			      {"region", QJsonArray{region.x(), region.y(), region.width(), region.height()}},
			      {"pattern", pattern},
			      {"enter", enter},
			      {"leave", leave},
			      {"confirm", confirm},
			      {"target", QString::fromLatin1(target.toBase64())}};
		if (!mask.isEmpty())
			o["mask"] = QString::fromLatin1(mask.toBase64());
		if (searching())
			o["search"] = QJsonArray{search.width(), search.height()};
		if (searchBase != QSize())
			o["search_base"] = QJsonArray{searchBase.width(), searchBase.height()};
		if (hsv)
			o["hsv"] = QJsonArray{hsv->hue, hsv->saturation, hsv->value, hsv->minArea};
		if (shape != ShapeKind::Any)
			o["shape"] = shapeName(shape);
		if (featuring())
			o["feature_size"] = QJsonArray{featureSize.width(), featureSize.height()};
		if (opticalFlow)
			o["optical_flow"] = true;
		return o;
	}
	static std::optional<Rule> decode(const QJsonObject &o)
	{
		auto integer = [](const QJsonValue &v, int min, int max) {
			return v.isDouble() && v.toDouble() == v.toInt(-1) && v.toInt(-1) >= min && v.toInt(-1) <= max;
		};
		const auto a = o.value("region").toArray();
		if (o.size() != 11 + int(o.contains("mask")) + int(o.contains("search")) +
					int(o.contains("search_base")) + int(o.contains("hsv")) +
					int(o.contains("shape")) + int(o.contains("feature_size")) +
					int(o.contains("optical_flow")) ||
		    !o.value("pattern").isBool() || !o.value("target").isString() ||
		    !integer(o.value("width"), 1, 3840) || !integer(o.value("height"), 1, 2160) ||
		    !integer(o.value("enter"), 1, 100) || !integer(o.value("leave"), 0, 99) ||
		    !integer(o.value("confirm"), 2, 10) || a.size() != 4 || !integer(a[0], 0, 3839) ||
		    !integer(a[1], 0, 2159) || !integer(a[2], 1, 3840) || !integer(a[3], 1, 2160))
			return {};
		const auto encoded = o.value("target").toString().toLatin1();
		if (encoded.size() > 4096)
			return {};
		const auto decoded = QByteArray::fromBase64Encoding(encoded, QByteArray::AbortOnBase64DecodingErrors);
		if (!decoded || decoded.decoded.toBase64() != encoded)
			return {};
		Rule r{o.value("id").toString(),
		       o.value("name").toString(),
		       o.value("source").toString(),
		       o.value("width").toInt(),
		       o.value("height").toInt(),
		       QRect(a[0].toInt(), a[1].toInt(), a[2].toInt(), a[3].toInt()),
		       o.value("pattern").toBool(),
		       o.value("enter").toInt(),
		       o.value("leave").toInt(),
		       o.value("confirm").toInt(),
		       decoded.decoded};
		if (o.contains("mask")) {
			if (!o.value("mask").isString())
				return {};
			const auto bytes = o.value("mask").toString().toLatin1();
			if (bytes.size() > 1368)
				return {};
			const auto decodedMask =
				QByteArray::fromBase64Encoding(bytes, QByteArray::AbortOnBase64DecodingErrors);
			if (!decodedMask || decodedMask.decoded.toBase64() != bytes || decodedMask.decoded.isEmpty())
				return {};
			r.mask = decodedMask.decoded;
		}
		if (o.contains("search")) {
			const auto dims = o.value("search").toArray();
			if (dims.size() != 2 || !integer(dims[0], 2, maxGrid) || !integer(dims[1], 2, maxGrid))
				return {};
			r.search = QSize(dims[0].toInt(), dims[1].toInt());
		}
		if (o.contains("search_base")) {
			const auto dims = o.value("search_base").toArray();
			if (dims.size() != 2 || !integer(dims[0], 2, 128) || !integer(dims[1], 2, 128))
				return {};
			r.searchBase = QSize(dims[0].toInt(), dims[1].toInt());
		}
		if (o.contains("hsv")) {
			const auto a = o.value("hsv").toArray();
			if (a.size() != 4 || !integer(a[0], 0, 180) || !integer(a[1], 0, 255) ||
			    !integer(a[2], 0, 255) || !integer(a[3], 1, 65536))
				return {};
			r.hsv = HsvSettings{a[0].toInt(), a[1].toInt(), a[2].toInt(), a[3].toInt()};
		}
		if (o.contains("shape")) {
			const auto kind = o.value("shape").toString();
			if (kind == "rectangle")
				r.shape = ShapeKind::Rectangle;
			else if (kind == "circle")
				r.shape = ShapeKind::Circle;
			else if (kind == "triangle")
				r.shape = ShapeKind::Triangle;
			else
				return {};
		}
		if (o.contains("feature_size")) {
			const auto a = o.value("feature_size").toArray();
			if (a.size() != 2 || !integer(a[0], 32, 128) || !integer(a[1], 32, 128))
				return {};
			r.featureSize = QSize(a[0].toInt(), a[1].toInt());
		}
		if (o.contains("optical_flow")) {
			if (!o.value("optical_flow").isBool() || !o.value("optical_flow").toBool())
				return {};
			r.opticalFlow = true;
		}
		if (!r.valid() || r.json() != o)
			return {};
		return r;
	}
};
inline std::optional<Rule> makeRule(QString name, const QString &source, const PixelFrame &f, const QRect &r,
				    bool pattern, int enter, int leave, int confirm)
{
	Rule rule{uuid(), name.trimmed(), source,  int(f.logicalWidth()), int(f.logicalHeight()), r, pattern,
		  enter,  leave,          confirm, sample(f, r, pattern)};
	if (!rule.valid())
		return {};
	return rule;
}
inline std::optional<Rule> makeHsvRule(QString name, const QString &source, const PixelFrame &f, const QRect &r,
				       QByteArray rgb, HsvSettings hsv, int enter, int leave, int confirm)
{
	Rule rule{uuid(), name.trimmed(), source,  int(f.logicalWidth()), int(f.logicalHeight()), r, false,
		  enter,  leave,          confirm, std::move(rgb)};
	rule.hsv = hsv;
	if (!rule.valid())
		return {};
	return rule;
}
inline std::optional<Rule> makeFeatureRule(QString name, const QString &source, const PixelFrame &f, const QRect &r,
					   const FeatureTemplate &feature, int enter, int leave, int confirm)
{
	Rule rule{uuid(), name.trimmed(), source,  int(f.logicalWidth()), int(f.logicalHeight()), r, true,
		  enter,  leave,          confirm, feature.bytes};
	rule.featureSize = feature.size;
	if (!rule.valid())
		return {};
	return rule;
}
// Independent captures share a lane only for the same exact UUID and size.
constexpr uint64_t watcherPixelBudget = 1920ULL * 1080;
constexpr unsigned watcherHz = 10;
struct Binding {
	QString source;
	int width = 0, height = 0;
	uint64_t identity = 0, lastFrame = 0, lastNs = 0;
	QRect region;
	bool matches(const QString &id, int w, int h) const { return source == id && width == w && height == h; }
};
inline std::optional<std::vector<Binding>> planCaptures(const std::vector<Rule> &rules)
{
	if (rules.empty() || rules.size() > maxRules)
		return {};
	std::vector<Binding> bindings;
	uint64_t pixels = 0;
	for (const auto &rule : rules) {
		if (!rule.valid() || (rule.advanced() && !searchAvailable()))
			return {};
		auto existing = std::find_if(bindings.begin(), bindings.end(), [&](const Binding &b) {
			return b.matches(rule.source, rule.width, rule.height);
		});
		if (existing != bindings.end()) {
			existing->region = existing->region.united(rule.region);
			continue;
		}
		pixels += uint64_t(rule.width) * rule.height;
		if (pixels > watcherPixelBudget)
			return {};
		bindings.push_back({rule.source, rule.width, rule.height, 0, 0, 0, rule.region});
	}
	return bindings;
}
class Registry {
	enum class State { Unknown, Matched, Lost };
	struct Track {
		State state = State::Unknown, candidate = State::Unknown;
		int count = 0;
		double score = -1;
		QRect box;
		bool predicted = false;
	};
	struct Edge {
		uint64_t seq, ns;
		QString id, edge;
		double score;
	};

public:
	const std::vector<Rule> &rules() const { return rules_; }
	bool armed() const { return armed_; }
	bool matched(size_t i) const { return armed_ && i < rules_.size() && tracks_[i].state == State::Matched; }
	bool add(Rule rule)
	{
		if (!rule.valid() || rules_.size() >= maxRules)
			return false;
		for (const auto &r : rules_)
			if (r.id == rule.id || r.name.compare(rule.name, Qt::CaseInsensitive) == 0)
				return false;
		disarm();
		rules_.push_back(std::move(rule));
		return true;
	}
	bool replace(Rule rule)
	{
		if (armed_ || !rule.valid())
			return false;
		auto it = std::find_if(rules_.begin(), rules_.end(), [&](const Rule &r) { return r.id == rule.id; });
		if (it == rules_.end())
			return false;
		for (const auto &r : rules_)
			if (r.id != rule.id && r.name.compare(rule.name, Qt::CaseInsensitive) == 0)
				return false;
		*it = std::move(rule);
		disarm();
		return true;
	}
	bool remove(const QString &id)
	{
		auto it = std::find_if(rules_.begin(), rules_.end(), [&](const Rule &r) { return r.id == id; });
		if (it == rules_.end())
			return false;
		disarm();
		rules_.erase(it);
		return true;
	}
	QByteArray serialize() const
	{
		QJsonArray a;
		for (const auto &r : rules_)
			a.append(r.json());
		return QJsonDocument(QJsonObject{{"version", 1}, {"rules", a}}).toJson(QJsonDocument::Compact);
	}
	bool load(const QByteArray &raw)
	{
		if (raw.size() > 32768)
			return false;
		QJsonParseError err;
		const auto doc = QJsonDocument::fromJson(raw, &err);
		const auto o = doc.object();
		const auto a = o.value("rules").toArray();
		if (err.error != QJsonParseError::NoError || !doc.isObject() || o.size() != 2 ||
		    o.value("version") != 1 || !o.value("rules").isArray() || a.size() > maxRules)
			return false;
		Registry next;
		for (const auto &v : a) {
			auto r = Rule::decode(v.toObject());
			if (!r || !next.add(*r))
				return false;
		}
		disarm();
		rules_ = std::move(next.rules_);
		return true;
	}
	bool arm(const QString &source, int width, int height, uint64_t identity)
	{
		disarm();
		if (!identity || !validUuid(source))
			return false;
		if (!searchAvailable() && std::any_of(rules_.begin(), rules_.end(), [&](const Rule &r) {
			    return r.source == source && r.width == width && r.height == height && r.advanced();
		    }))
			return false;
		for (const auto &r : rules_)
			if (r.source == source && r.width == width && r.height == height &&
			    (!r.advanced() || searchAvailable())) {
				bindings_.push_back({source, width, height, identity});
				break;
			}
		return armed_ = !bindings_.empty();
	}
	bool armAll(const std::vector<Binding> &bindings)
	{
		disarm();
		const auto plan = planCaptures(rules_);
		if (!plan || plan->size() != bindings.size())
			return false;
		for (size_t i = 0; i < bindings.size(); ++i)
			if (!(*plan)[i].matches(bindings[i].source, bindings[i].width, bindings[i].height) ||
			    (*plan)[i].region != bindings[i].region)
				return false;
		bindings_ = bindings;
		for (auto &binding : bindings_) {
			binding.lastFrame = 0;
			binding.lastNs = 0;
		}
		return armed_ = true;
	}
	void disarm()
	{
		armed_ = false;
		bindings_.clear();
		reset();
	}
	void gap()
	{
		if (!edges_.empty() ||
		    std::any_of(bindings_.begin(), bindings_.end(), [](const Binding &b) { return b.lastFrame != 0; }))
			reset();
	}
	using Evaluations = std::array<Match, maxRules>;
	void sample(const PixelFrame &f, const QString &source, uint64_t identity, uint64_t now,
		    const Evaluations *evaluated = nullptr)
	{
		if (!armed_)
			return;
		auto binding = std::find_if(bindings_.begin(), bindings_.end(), [&](const Binding &b) {
			return b.matches(source, int(f.logicalWidth()), int(f.logicalHeight()));
		});
		if (binding == bindings_.end() || !identity || (binding->identity && identity != binding->identity)) {
			disarm();
			return;
		}
		if (f.identity != identity || !fresh(f, now)) {
			gap();
			return;
		}
		if (!binding->identity)
			binding->identity = identity;
		if (f.sequence <= binding->lastFrame)
			return;
		// A large gap on one capture invalidates the shared event history.
		if (binding->lastNs && (f.captured_ns < binding->lastNs || f.captured_ns - binding->lastNs > maxAgeNs))
			reset();
		binding->lastFrame = f.sequence;
		binding->lastNs = f.captured_ns;
		for (size_t i = 0; i < rules_.size(); ++i) {
			const auto &r = rules_[i];
			if (!binding->matches(r.source, r.width, r.height))
				continue;
			const auto match = evaluated ? (*evaluated)[i] : r.evaluate(f);
			auto &t = tracks_[i];
			if (match.predicted) {
				if (r.opticalFlow && t.state == State::Matched && t.score * 100 >= r.enter &&
				    r.region.contains(match.box)) {
					t.box = match.box;
					t.predicted = true;
				}
				// An estimate is not a confirming frame, in either direction.
				continue;
			}
			t.score = match.score;
			t.box = match.box;
			t.predicted = false;
			if (t.score < 0) {
				t = {};
				continue;
			}
			State next = t.score * 100 >= r.enter   ? State::Matched
				     : t.score * 100 <= r.leave ? State::Lost
								: State::Unknown;
			if (next == State::Unknown || next == t.state) {
				t.candidate = State::Unknown;
				t.count = 0;
				continue;
			}
			if (t.candidate != next) {
				t.candidate = next;
				t.count = 0;
			}
			if (++t.count < r.confirm)
				continue;
			const auto old = t.state;
			t.state = next;
			t.candidate = State::Unknown;
			t.count = 0;
			if (old == State::Unknown)
				continue;
			if (edges_.size() >= maxEvents)
				edges_.erase(edges_.begin());
			edges_.push_back({++sequence_, f.captured_ns, r.id, next == State::Matched ? "matched" : "lost",
					  t.score});
		}
	}
	QJsonObject report(uint64_t now = 0) const
	{
		QJsonArray watchers, events;
		for (size_t i = 0; i < rules_.size(); ++i) {
			const auto &r = rules_[i];
			const auto &t = tracks_[i];
			const bool bound = armed_ &&
					   std::any_of(bindings_.begin(), bindings_.end(), [&](const Binding &b) {
						   return b.matches(r.source, r.width, r.height);
					   });
			QJsonObject row{{"id", r.id},
					{"name", r.name},
					{"source_uuid", r.source},
					{"mode", r.pattern ? "pattern" : "color"},
					{"armed", bound},
					{"state", !bound                      ? "disarmed"
						  : t.state == State::Matched ? "matched"
						  : t.state == State::Lost    ? "lost"
									      : "unknown"},
					{"score", t.score}};
			if (r.advanced() && bound && t.state == State::Matched && t.box.isValid() &&
			    t.score * 100 >= r.enter)
				row["box"] = QJsonArray{t.box.x(), t.box.y(), t.box.width(), t.box.height()};
			if (t.predicted && row.contains("box"))
				row["tracking"] = true;
			watchers.append(row);
		}
		for (const auto &e : edges_) {
			const qint64 age = now >= e.ns ? qint64((now - e.ns) / 1000000ULL) : 0;
			events.append(QJsonObject{{"sequence", QString::number(e.seq)},
						  {"watcher_id", e.id},
						  {"edge", e.edge},
						  {"score", e.score},
						  {"age_ms", age}});
		}
		return {{"version", 1},    {"epoch", epoch_},      {"sequence", QString::number(sequence_)},
			{"armed", armed_}, {"watchers", watchers}, {"events", events}};
	}

private:
	void reset()
	{
		epoch_ = uuid();
		sequence_ = 0;
		tracks_ = {};
		edges_.clear();
		for (auto &b : bindings_)
			b.lastFrame = b.lastNs = 0;
	}
	std::vector<Rule> rules_;
	std::array<Track, maxRules> tracks_{};
	std::vector<Edge> edges_;
	QString epoch_ = uuid();
	std::vector<Binding> bindings_;
	uint64_t sequence_ = 0;
	bool armed_ = false;
};
} // namespace soma::visual
