#include "framebridge/visual-watchers.hpp"
#include "framebridge/visual-references.hpp"
#include <cstdio>
#include <cstdlib>
#define CHECK(x) do {if(!(x)){std::fprintf(stderr,"FAIL %d: %s\n",__LINE__,#x);std::abort();}}while(0)
int main()
{
	using namespace soma::visual;
	PixelFrame frame;
	frame.width = 4;
	frame.height = 4;
	frame.identity = 7;
	frame.sequence = 1;
	frame.captured_ns = 100;
	frame.pixels.resize(64);
	for (size_t i = 0; i < 64; i += 4) {
		frame.pixels[i] = 255;
		frame.pixels[i + 3] = 255;
	}
	const QString source = "d19ca35a-cde3-447a-bd5c-f15dc25c9e48";
	auto color = makeRule("Red", source, frame, QRect(0, 0, 4, 4), false, 95, 85, 2);
	auto pattern = makeRule("Pattern", source, frame, QRect(0, 0, 4, 4), true, 95, 85, 2);
	CHECK(color && pattern && color->score(frame) == 1 && pattern->score(frame) == 1);
	CHECK(!makeRule("Invalid", source, frame, QRect(3, 3, 2, 2), false, 95, 85, 2));
	CHECK(!makeRule("Invalid", source, frame, QRect(0, 0, 4, 4), false, 85, 95, 2));
	Registry r;
	CHECK(r.add(*color) && r.add(*pattern));
	CHECK(!r.add(*color));
	auto raw = r.serialize();
	Registry restored;
	CHECK(restored.load(raw) && restored.rules().size() == 2 && restored.serialize() == raw);
	CHECK(!restored.load("{\"version\":99,\"rules\":[]}"));
	CHECK(restored.serialize() == raw);
	CHECK(r.arm(source, 4, 4, 7));
	r.sample(frame, source, 7, 100);
	r.sample(frame, source, 7, 100); // same publication cannot confirm
	CHECK(r.report().value("watchers").toArray()[0].toObject().value("state") == "unknown");
	frame.sequence = 2;
	frame.captured_ns = 200;
	r.sample(frame, source, 7, 200);
	CHECK(r.report().value("watchers").toArray()[0].toObject().value("state") == "matched");
	CHECK(r.report().value("events").toArray().isEmpty()); // baseline is not an edge
	for (size_t i = 0; i < 64; i += 4) {
		frame.pixels[i] = 0;
		frame.pixels[i + 2] = 255;
	}
	frame.sequence = 3;
	frame.captured_ns = 300;
	r.sample(frame, source, 7, 300);
	CHECK(r.report().value("events").toArray().isEmpty());
	frame.sequence = 4;
	frame.captured_ns = 400;
	r.sample(frame, source, 7, 400);
	CHECK(r.report().value("events").toArray().size() == 2);
	CHECK(r.report().value("events").toArray()[0].toObject().value("edge") == "lost");
	r.sample(frame, source, 7, 2000000000ULL);
	CHECK(r.report().value("events").toArray().isEmpty()); // stale is not a transition
	CHECK(r.report().value("watchers").toArray()[0].toObject().value("state") == "unknown");
	r.sample(frame, source, 8, 2000000000ULL);
	CHECK(!r.armed());
	CHECK(!r.arm(source, 8, 4, 8));
	// Equal mean colors, opposite spatial arrangement: only pattern notices.
	auto split = frame;
	for (size_t i = 0; i < split.pixels.size(); i += 4) {
		split.pixels[i] = i < 32 ? 255 : 0;
		split.pixels[i + 2] = i < 32 ? 0 : 255;
	}
	auto spatial = makeRule("Spatial", source, split, QRect(0, 0, 4, 4), true, 95, 85, 2);
	auto mean = makeRule("Mean", source, split, QRect(0, 0, 4, 4), false, 95, 85, 2);
	std::rotate(split.pixels.begin(), split.pixels.begin() + 32, split.pixels.end());
	CHECK(spatial && mean && spatial->score(split) < .4 && mean->score(split) == 1);
	Registry bounded;
	CHECK(bounded.add(*color) && bounded.arm(source, 4, 4, 7));
	auto put = [&](int red, int blue) {
		for (size_t i = 0; i < frame.pixels.size(); i += 4) {
			frame.pixels[i] = uint8_t(red);
			frame.pixels[i + 2] = uint8_t(blue);
		}
		++frame.sequence;
		frame.captured_ns += 100;
		bounded.sample(frame, source, 7, frame.captured_ns);
	};
	put(255, 0);
	put(255, 0);
	put(180, 0);
	put(180, 0); // 90% similarity: deadband holds the state
	CHECK(bounded.report().value("watchers").toArray()[0].toObject().value("state") == "matched");
	CHECK(bounded.report().value("events").toArray().isEmpty());
	put(0, 255);
	put(255, 0);
	put(0, 255); // interrupted confirmation
	CHECK(bounded.report().value("events").toArray().isEmpty());
	put(0, 255);
	for (int i = 0; i < 40; ++i) {
		if (i % 2 == 0) {
			put(255, 0);
			put(255, 0);
		} else {
			put(0, 255);
			put(0, 255);
		}
	}
	auto ring = bounded.report();
	CHECK(ring.value("events").toArray().size() == maxEvents);
	CHECK(ring.value("sequence") == "41");
	CHECK(ring.value("events").toArray().first().toObject().value("sequence") == "10");
	auto epoch = ring.value("epoch");
	bounded.gap();
	CHECK(bounded.report().value("epoch") != epoch && bounded.report().value("events").toArray().isEmpty());
	put(255, 0);
	put(255, 0);
	CHECK(bounded.report().value("events").toArray().isEmpty());
	auto malformed = color->json();
	malformed["target"] = "not base64";
	CHECK(!Rule::decode(malformed));
	malformed = color->json();
	malformed["confirm"] = 2.5;
	CHECK(!Rule::decode(malformed));
	CHECK(bounded.remove(color->id) && !bounded.armed() && bounded.rules().empty());
	PixelFrame ref = frame;
	for (size_t i = 0; i < ref.pixels.size(); i += 4) {
		ref.pixels[i] = 255;
		ref.pixels[i + 2] = 0;
		ref.pixels[i + 3] = i < 32 ? 255 : 0;
	}
	auto crop = Reference::capture("Icon", ref, QRect(0, 0, 4, 4));
	CHECK(crop && crop->width == 4 && crop->height == 4);
	ReferenceLibrary library, reload;
	CHECK(library.add(*crop) && !library.add(*crop));
	CHECK(reload.load(library.serialize()) && reload.serialize() == library.serialize());
	auto masked = makeReferenceRule("Icon watcher", source, ref, QRect(0, 0, 4, 4), *crop, 95, 85, 2);
	CHECK(masked && masked->score(ref) == 1);
	for (size_t i = 32; i < ref.pixels.size(); i += 4) {
		ref.pixels[i] = 0;
		ref.pixels[i + 2] = 255;
	}
	CHECK(masked->score(ref) == 1);
	ref.pixels[0] = 0;
	ref.pixels[2] = 255;
	CHECK(masked->score(ref) < 1);
	Registry withMask, restoredMask;
	CHECK(withMask.add(*masked) && restoredMask.load(withMask.serialize()));
	CHECK(restoredMask.rules()[0].score(ref) == masked->score(ref));
	CHECK(restoredMask.report().value("watchers").toArray()[0].toObject().value("mode") == "pattern");
	auto badMask = masked->json();
	badMask["mask"] = QString::fromLatin1(QByteArray(16, 0).toBase64());
	CHECK(!Rule::decode(badMask));
	QByteArray newMask(16, 0);
	newMask[0] = 1;
	CHECK(library.setMask(crop->id, newMask));
	const auto *edited = library.find(crop->id);
	CHECK(edited && uint8_t(edited->rgba[3]) == 255 && uint8_t(edited->rgba[7]) == 0);
	const auto editedBytes = edited->rgba;
	CHECK(!library.setMask(crop->id, QByteArray(16, 0)));
	CHECK(!library.setMask(crop->id, QByteArray(16, 2)));
	CHECK(!library.setMask(crop->id, QByteArray(15, 1)));
	CHECK(library.find(crop->id)->rgba == editedBytes);
	CHECK(masked->mask.count(char(1)) == 8);
	CHECK(library.remove(crop->id) && library.items().empty() && masked->score(ref) < 1);
	CHECK(!reload.load("{\"version\":99,\"references\":[]}") && reload.items().size() == 1);
	const QString other = "aaaaaaaa-aaaa-aaaa-aaaa-aaaaaaaaaaaa";
	auto second = *color;
	second.id = uuid();
	second.name = "Second";
	second.source = other;
	Registry multi;
	CHECK(multi.add(*color) && multi.add(second));
	auto bindings = planCaptures(multi.rules());
	CHECK(bindings && bindings->size() == 2);
	CHECK(multi.armAll(*bindings));
	PixelFrame a = frame, b = frame;
	a.identity = 101;
	b.identity = 202;
	a.sequence = b.sequence = 1;
	a.captured_ns = b.captured_ns = 100;
	for (size_t i = 0; i < a.pixels.size(); i += 4) {
		a.pixels[i] = b.pixels[i] = 255;
		a.pixels[i + 2] = b.pixels[i + 2] = 0;
	}
	multi.sample(a, source, 101, 100);
	multi.sample(b, other, 202, 100);
	++a.sequence;
	++b.sequence;
	multi.sample(a, source, 101, 100);
	multi.sample(b, other, 202, 100);
	auto rows = multi.report().value("watchers").toArray();
	CHECK(rows[0].toObject().value("state") == "matched" && rows[1].toObject().value("state") == "matched");
	for (size_t i = 0; i < b.pixels.size(); i += 4) {
		b.pixels[i] = 0;
		b.pixels[i + 2] = 255;
	}
	++b.sequence;
	multi.sample(b, other, 202, 100);
	++b.sequence;
	multi.sample(b, other, 202, 100);
	rows = multi.report().value("watchers").toArray();
	CHECK(rows[0].toObject().value("state") == "matched" && rows[1].toObject().value("state") == "lost");
	CHECK(multi.report().value("events").toArray().size() == 1);
	CHECK(multi.report().value("events").toArray()[0].toObject().value("watcher_id") == second.id);
	multi.sample(a, source, 102, 100);
	CHECK(!multi.armed() && multi.report().value("events").toArray().isEmpty());
	auto huge = *color;
	huge.width = 1920;
	huge.height = 1080;
	auto huge2 = second;
	huge2.width = 1920;
	huge2.height = 1080;
	CHECK(!planCaptures({huge, huge2}));
	CHECK(planCaptures({*color, *pattern})->size() == 1);
	PixelFrame full;
	full.width = 8;
	full.height = 6;
	full.identity = 11;
	full.sequence = 1;
	full.captured_ns = 100;
	full.pixels.resize(8 * 6 * 4);
	for (int y = 0; y < 6; ++y)
		for (int x = 0; x < 8; ++x) {
			auto *p = full.pixels.data() + (y * 8 + x) * 4;
			p[0] = x * 20;
			p[1] = y * 30;
			p[2] = x + y;
			p[3] = 255;
		}
	auto roi = makeRule("Offset", source, full, QRect(3, 2, 3, 2), true, 95, 85, 2);
	CHECK(roi);
	PixelFrame cropped = full;
	cropped.width = 4;
	cropped.height = 3;
	cropped.canvas_width = 8;
	cropped.canvas_height = 6;
	cropped.origin_x = 2;
	cropped.origin_y = 1;
	cropped.pixels.clear();
	for (int y = 1; y < 4; ++y)
		cropped.pixels.insert(cropped.pixels.end(), full.pixels.begin() + (y * 8 + 2) * 4,
				      full.pixels.begin() + (y * 8 + 6) * 4);
	CHECK(fresh(cropped, 100) && roi->score(cropped) == 1);
	CHECK(sample(cropped, QRect(0, 0, 1, 1), true).isEmpty());
	cropped.origin_x = 7;
	CHECK(!fresh(cropped, 100) && roi->score(cropped) < 0);
	auto otherRoi = makeRule("Adjacent", source, full, QRect(1, 1, 2, 2), true, 95, 85, 2);
	auto unionPlan = planCaptures({*roi, *otherRoi});
	CHECK(unionPlan && unionPlan->size() == 1 && (*unionPlan)[0].region == QRect(1, 1, 5, 3));
	PixelFrame searchFrame;
	searchFrame.width = 80;
	searchFrame.height = 60;
	searchFrame.identity = 31;
	searchFrame.sequence = 1;
	searchFrame.captured_ns = 100;
	searchFrame.pixels.resize(80 * 60 * 4, 0);
	Reference icon{uuid(), "Search icon", 8, 8, {}};
	for (int y = 0; y < 8; ++y)
		for (int x = 0; x < 8; ++x) {
			icon.rgba.append(char(80 + x * 23));
			icon.rgba.append(char(60 + y * 25));
			icon.rgba.append(char(90 + (x + y) * 11));
			icon.rgba.append(char(x == 0 ? 0 : 255));
		}
	auto locate = makeSearchRule("Moving", source, searchFrame, QRect(4, 5, 60, 45), icon, 95, 85, 2);
	CHECK(locate && locate->valid() && Rule::decode(locate->json()));
	Registry searchRegistry;
	CHECK(searchRegistry.add(*locate));
	if (searchAvailable()) {
		auto place = [&](int x0, int y0, int size) {
			std::fill(searchFrame.pixels.begin(), searchFrame.pixels.end(), 0);
			for (int y = 0; y < size; ++y)
				for (int x = 0; x < size; ++x) {
					auto *dst = searchFrame.pixels.data() + ((y + y0) * 80 + x + x0) * 4;
					const auto *src =
						icon.rgba.constData() + ((y * 8 / size) * 8 + x * 8 / size) * 4;
					if (uint8_t(src[3]))
						for (int c = 0; c < 3; ++c)
							dst[c] = uint8_t(src[c]);
					else
						dst[2] = 255;
				}
		};
		place(21, 17, 8);
		auto found = locate->evaluate(searchFrame);
		CHECK(found.score > .999 && found.box == QRect(21, 17, 8, 8));
		place(35, 25, 12);
		found = locate->evaluate(searchFrame);
		CHECK(found.score > .999 && found.box == QRect(35, 25, 12, 12));
		std::fill(searchFrame.pixels.begin(), searchFrame.pixels.end(), 0);
		CHECK(locate->evaluate(searchFrame).score < .85);
		CHECK(searchRegistry.armAll(*planCaptures(searchRegistry.rules())));
		place(21, 17, 8);
		searchRegistry.sample(searchFrame, source, 31, 100);
		++searchFrame.sequence;
		searchRegistry.sample(searchFrame, source, 31, 100);
		CHECK(searchRegistry.report()["watchers"].toArray()[0].toObject()["state"] == "matched");
		CHECK(searchRegistry.report()["watchers"].toArray()[0].toObject()["box"].toArray() ==
		      QJsonArray({21, 17, 8, 8}));
	} else
		CHECK(!planCaptures(searchRegistry.rules()));
	CHECK(!makeSearchRule("Too large", source, searchFrame, QRect(4, 5, 2, 2), icon, 95, 85, 2));
	Registry edits;
	CHECK(edits.add(*locate) && edits.add(*color));
	auto changed = *locate;
	changed.name = "Renamed search";
	changed.enter = 97;
	changed.leave = 80;
	changed.confirm = 4;
	changed.searchBase = QSize(16, 16);
	CHECK(edits.replace(changed) && edits.rules()[0].id == locate->id);
	CHECK(edits.rules()[0].target == locate->target && edits.rules()[0].mask == locate->mask);
	Registry roundtrip;
	CHECK(roundtrip.load(edits.serialize()) && roundtrip.rules()[0].searchBase == QSize(16, 16));
	const auto beforeEdit = edits.serialize();
	changed.name = color->name;
	CHECK(!edits.replace(changed) && edits.serialize() == beforeEdit);
	changed.name = "Renamed search";
	changed.searchBase = QSize(257, 16);
	CHECK(!edits.replace(changed) && edits.serialize() == beforeEdit);
	changed = edits.rules()[0];
	changed.id = uuid();
	CHECK(!edits.replace(changed) && edits.serialize() == beforeEdit);
	if (searchAvailable()) {
		CHECK(edits.armAll(*planCaptures(edits.rules())));
		CHECK(!edits.replace(edits.rules()[0]) && edits.armed());
		edits.disarm();
		auto scaled = edits.rules()[0];
		std::fill(searchFrame.pixels.begin(), searchFrame.pixels.end(), 0);
		for (int y = 0; y < 16; ++y)
			for (int x = 0; x < 16; ++x) {
				auto *dst = searchFrame.pixels.data() + ((y + 11) * 80 + x + 18) * 4;
				const auto *src = icon.rgba.constData() + ((y / 2) * 8 + x / 2) * 4;
				if (uint8_t(src[3]))
					for (int c = 0; c < 3; ++c)
						dst[c] = uint8_t(src[c]);
			}
		auto result = scaled.evaluate(searchFrame);
		CHECK(result.score > .999 && result.box == QRect(18, 11, 16, 16));
	}
	auto hsvRule = makeHsvRule("Colored indicator", source, searchFrame, QRect(4, 5, 60, 45),
				   QByteArray::fromHex("ff0010"), HsvSettings{20, 30, 40, 16}, 95, 85, 2);
	CHECK(hsvRule && hsvRule->valid() && Rule::decode(hsvRule->json()));
	Registry hsvRules;
	CHECK(hsvRules.add(*hsvRule));
	if (searchAvailable()) {
		std::fill(searchFrame.pixels.begin(), searchFrame.pixels.end(), 0);
		auto putRed = [&](int x0, int y0, int w, int h) {
			for (int y = y0; y < y0 + h; ++y)
				for (int x = x0; x < x0 + w; ++x) {
					auto *p = searchFrame.pixels.data() + (y * 80 + x) * 4;
					p[0] = 255;
					p[1] = 16;
					p[2] = 0;
					p[3] = 255; // across the hue wrap
				}
		};
		putRed(21, 17, 5, 4);
		putRed(40, 30, 2, 2);
		auto result = hsvRule->evaluate(searchFrame);
		CHECK(result.score == 1 && result.box == QRect(21, 17, 5, 4));
		std::fill(searchFrame.pixels.begin(), searchFrame.pixels.end(), 0);
		putRed(21, 17, 2, 3);
		putRed(40, 30, 2, 3);
		result = hsvRule->evaluate(searchFrame);
		CHECK(result.score == 6.0 / 16 && result.box == QRect(21, 17, 2, 3));
		CHECK(hsvRules.armAll(*planCaptures(hsvRules.rules())));
		++searchFrame.sequence;
		hsvRules.sample(searchFrame, source, 31, 100);
		++searchFrame.sequence;
		hsvRules.sample(searchFrame, source, 31, 100);
		CHECK(hsvRules.report()["watchers"].toArray()[0].toObject()["state"] == "lost");
		CHECK(hsvRules.report()["watchers"].toArray()[0].toObject()["mode"] == "color");
		putRed(21, 17, 5, 4);
		++searchFrame.sequence;
		hsvRules.sample(searchFrame, source, 31, 100);
		++searchFrame.sequence;
		hsvRules.sample(searchFrame, source, 31, 100);
		CHECK(hsvRules.report()["watchers"].toArray()[0].toObject()["box"].toArray() ==
		      QJsonArray({21, 17, 5, 4}));
		CHECK(hsvRules.report()["events"].toArray().size() == 1);
	} else
		CHECK(!planCaptures(hsvRules.rules()));
	auto malformedHsv = hsvRule->json();
	malformedHsv["hsv"] = QJsonArray({181, 30, 40, 16});
	CHECK(!Rule::decode(malformedHsv));
	auto shapes = *hsvRule;
	shapes.shape = ShapeKind::Rectangle;
	CHECK(shapes.valid() && Rule::decode(shapes.json()));
	auto invalidShape = shapes.json();
	invalidShape["shape"] = "unknown";
	CHECK(!Rule::decode(invalidShape));
	auto invalidFixed = *color;
	invalidFixed.shape = ShapeKind::Circle;
	CHECK(!invalidFixed.valid());
	if (searchAvailable()) {
		std::fill(searchFrame.pixels.begin(), searchFrame.pixels.end(), 0);
		for (int y = 8; y < 50; ++y)
			for (int x = 5; x < 62; ++x) {
				if ((x - 23) * (x - 23) + (y - 23) * (y - 23) <= 12 * 12 ||
				    (x >= 44 && x < 56 && y >= 33 && y < 43)) {
					auto *p = searchFrame.pixels.data() + (y * 80 + x) * 4;
					p[0] = 255;
					p[3] = 255;
				}
			}
		shapes.hsv->minArea = 80;
		auto rect = shapes.evaluate(searchFrame);
		CHECK(rect.score == 1 && rect.box == QRect(44, 33, 12, 10));
		shapes.shape = ShapeKind::Circle;
		auto circle = shapes.evaluate(searchFrame);
		CHECK(circle.score == 1 && circle.box == QRect(11, 11, 25, 25));
		shapes.shape = ShapeKind::Triangle;
		CHECK(shapes.evaluate(searchFrame).score == 0);
		std::fill(searchFrame.pixels.begin(), searchFrame.pixels.end(), 0);
		for (int y = 12; y < 36; ++y)
			for (int x = 25 - (y - 12) / 2; x <= 25 + (y - 12) / 2; ++x) {
				auto *p = searchFrame.pixels.data() + (y * 80 + x) * 4;
				p[0] = 255;
				p[3] = 255;
			}
		CHECK(shapes.evaluate(searchFrame).score == 1);
	}
	FeatureTemplate descriptorFixture{QSize(32, 32), QByteArray(minFeatures * featureStride, 0)};
	CHECK(descriptorFixture.valid());
	auto descriptorRule = makeFeatureRule("Descriptor fixture", source, searchFrame, QRect(4, 5, 60, 45),
					      descriptorFixture, 95, 85, 2);
	CHECK(descriptorRule && Rule::decode(descriptorRule->json()));
	auto malformedFeature = descriptorRule->json();
	malformedFeature["feature_size"] = QJsonArray({129, 32});
	CHECK(!Rule::decode(malformedFeature));
	if (!searchAvailable())
		CHECK(!planCaptures({*descriptorRule}));
	if (searchAvailable()) {
#ifdef SOMA_OPENCV
		PixelFrame featureFrame;
		featureFrame.width = 240;
		featureFrame.height = 192;
		featureFrame.identity = 45;
		featureFrame.sequence = 1;
		featureFrame.captured_ns = 100;
		featureFrame.pixels.resize(240 * 192 * 4);
		cv::Mat image(192, 240, CV_8UC4, featureFrame.pixels.data());
		image.setTo(cv::Scalar(0, 0, 0, 255));
		cv::Mat patch(80, 80, CV_8UC4, cv::Scalar(0, 0, 0, 255));
		cv::RNG rng(42);
		for (int i = 0; i < 90; ++i) {
			int x = rng.uniform(3, 76), y = rng.uniform(3, 76), v = rng.uniform(80, 256);
			cv::circle(patch, {x, y}, rng.uniform(1, 5), cv::Scalar(v, v, v, 255), -1);
		}
		patch.copyTo(image(cv::Rect(12, 14, 80, 80)));
		auto learned = learnFeatures(featureFrame, QRect(12, 14, 80, 80));
		CHECK(learned && learned->valid());
		auto featureRule =
			makeFeatureRule("Feature", source, featureFrame, QRect(0, 0, 240, 192), *learned, 95, 85, 2);
		CHECK(featureRule && Rule::decode(featureRule->json()));
		image.setTo(cv::Scalar(0, 0, 0, 255));
		patch.copyTo(image(cv::Rect(104, 72, 80, 80)));
		auto hit = featureRule->evaluate(featureFrame);
		CHECK(hit.score >= .95 && std::abs(hit.box.x() - 104) <= 3 && std::abs(hit.box.y() - 72) <= 3);
		FeatureFlow flow;
		CHECK(flow.seed(featureFrame, featureRule->region, hit));
		++featureFrame.sequence;
		featureFrame.captured_ns += 100000000;
		image.setTo(cv::Scalar(0, 0, 0, 255));
		patch.copyTo(image(cv::Rect(108, 75, 80, 80)));
		auto predicted = flow.advance(featureFrame, featureRule->region);
		CHECK(predicted && predicted->predicted && std::abs(predicted->box.x() - 108) <= 3 &&
		      std::abs(predicted->box.y() - 75) <= 3);
		++featureFrame.sequence;
		featureFrame.captured_ns += 100000000;
		image.setTo(cv::Scalar(0, 0, 0, 255));
		CHECK(!flow.advance(featureFrame, featureRule->region));
		featureRule->opticalFlow = true;
		CHECK(featureRule->valid() && Rule::decode(featureRule->json())->opticalFlow);
		Registry flowing;
		CHECK(flowing.add(*featureRule) && flowing.armAll(*planCaptures(flowing.rules())));
		Registry::Evaluations eval;
		eval[0] = *predicted;
		flowing.sample(featureFrame, source, 45, featureFrame.captured_ns, &eval);
		++featureFrame.sequence;
		flowing.sample(featureFrame, source, 45, featureFrame.captured_ns, &eval);
		CHECK(flowing.report()["watchers"].toArray()[0].toObject()["state"] == "unknown");
		eval[0] = hit;
		++featureFrame.sequence;
		flowing.sample(featureFrame, source, 45, featureFrame.captured_ns, &eval);
		++featureFrame.sequence;
		flowing.sample(featureFrame, source, 45, featureFrame.captured_ns, &eval);
		CHECK(flowing.report()["watchers"].toArray()[0].toObject()["state"] == "matched");
		eval[0] = *predicted;
		++featureFrame.sequence;
		flowing.sample(featureFrame, source, 45, featureFrame.captured_ns, &eval);
		CHECK(flowing.report()["watchers"].toArray()[0].toObject()["tracking"].toBool());
		CHECK(flowing.report()["events"].toArray().isEmpty());
		const std::vector<cv::Point2f> from{{0, 0}, {80, 0}, {80, 80}, {0, 80}},
			to{{50, 42}, {134, 38}, {140, 119}, {46, 125}};
		cv::warpPerspective(patch, image, cv::getPerspectiveTransform(from, to), image.size(), cv::INTER_LINEAR,
				    cv::BORDER_CONSTANT, cv::Scalar(0, 0, 0, 255));
		hit = featureRule->evaluate(featureFrame);
		CHECK(hit.score >= .75 && std::abs(hit.box.x() - 46) <= 12 && std::abs(hit.box.y() - 38) <= 12);
		rng.fill(image, cv::RNG::UNIFORM, 0, 255);
		CHECK(featureRule->evaluate(featureFrame).score == 0);
		image.setTo(cv::Scalar(0, 0, 0, 255));
		CHECK(featureRule->evaluate(featureFrame).score == 0);
		CHECK(!learnFeatures(featureFrame, QRect(0, 0, 80, 80)));
#endif
	}
	std::puts("visual watcher registry PASS");
}
