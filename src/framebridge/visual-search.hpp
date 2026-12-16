#pragma once
#include "pixel-snapshot.hpp"
#include <QByteArray>
#include <QRect>
#include <QSize>
#include <QString>
#include <algorithm>
#include <cmath>
#ifdef SOMA_OPENCV
#include <opencv2/core.hpp>
#include <opencv2/imgproc.hpp>
#endif
namespace soma::visual {
constexpr int maxSearchSide = 256;
struct Match {
	double score = -1;
	QRect box;
	bool predicted = false;
};
inline constexpr bool searchAvailable()
{
#ifdef SOMA_OPENCV
	return true;
#else
	return false;
#endif
}
enum class ShapeKind { Any, Rectangle, Circle, Triangle };
inline QString shapeName(ShapeKind kind)
{
	switch (kind) {
	case ShapeKind::Any:
		return "any";
	case ShapeKind::Rectangle:
		return "rectangle";
	case ShapeKind::Circle:
		return "circle";
	case ShapeKind::Triangle:
		return "triangle";
	}
	return {};
}
#ifdef SOMA_OPENCV
inline bool classifyShape(const cv::Mat &component, ShapeKind kind)
{
	if (kind == ShapeKind::Any)
		return true;
	std::vector<std::vector<cv::Point>> contours;
	cv::findContours(component, contours, cv::RETR_EXTERNAL, cv::CHAIN_APPROX_SIMPLE);
	if (contours.size() != 1)
		return false;
	const auto &contour = contours.front();
	const double area = cv::contourArea(contour), perimeter = cv::arcLength(contour, true);
	if (area < 8 || perimeter <= 0)
		return false;
	// Reject thin outlines and heavily hollow shapes instead of judging
	// solely by their exterior contour.
	if (cv::countNonZero(component) < area * .8)
		return false;
	std::vector<cv::Point> polygon;
	cv::approxPolyDP(contour, polygon, perimeter * .025, true);
	if (!cv::isContourConvex(polygon))
		return false;
	if (kind == ShapeKind::Triangle)
		return polygon.size() == 3;
	if (kind == ShapeKind::Circle) {
		const auto box = cv::boundingRect(contour);
		const double ratio = double(std::min(box.width, box.height)) / std::max(box.width, box.height);
		return polygon.size() >= 6 && ratio >= .8 &&
		       4 * 3.141592653589793 * area / (perimeter * perimeter) >= .72;
	}
	if (kind != ShapeKind::Rectangle || polygon.size() != 4)
		return false;
	for (size_t i = 0; i < 4; ++i) {
		const auto a = polygon[(i + 3) % 4] - polygon[i], b = polygon[(i + 1) % 4] - polygon[i];
		const double length = cv::norm(a) * cv::norm(b);
		if (length <= 0 || std::abs(a.dot(b)) / length > .25)
			return false;
	}
	return true;
}
#endif
struct HsvSettings {
	int hue = 20, saturation = 64, value = 64, minArea = 16;
	bool valid(QRect region) const
	{
		return hue >= 0 && hue <= 180 && saturation >= 0 && saturation <= 255 && value >= 0 && value <= 255 &&
		       region.isValid() && region.width() <= maxSearchSide && region.height() <= maxSearchSide &&
		       minArea >= 1 && minArea <= region.width() * region.height();
	}
};
inline Match findHsv(const PixelFrame &frame, QRect region, const QByteArray &rgb, HsvSettings settings,
		     ShapeKind shape = ShapeKind::Any)
{
#ifdef SOMA_OPENCV
	if (!settings.valid(region) || rgb.size() != 3 || !region.isValid() || region.x() < 0 || region.y() < 0 ||
	    uint64_t(region.x()) < frame.origin_x || uint64_t(region.y()) < frame.origin_y ||
	    uint64_t(region.x()) + region.width() > uint64_t(frame.origin_x) + frame.width ||
	    uint64_t(region.y()) + region.height() > uint64_t(frame.origin_y) + frame.height ||
	    frame.pixels.size() != size_t(frame.width) * frame.height * 4)
		return {};
	try {
		const cv::Mat rgba(int(frame.height), int(frame.width), CV_8UC4,
				   const_cast<uint8_t *>(frame.pixels.data()));
		cv::Mat pixels, hsv, target;
		cv::cvtColor(rgba(cv::Rect(region.x() - frame.origin_x, region.y() - frame.origin_y, region.width(),
					   region.height())),
			     pixels, cv::COLOR_RGBA2RGB);
		cv::cvtColor(pixels, hsv, cv::COLOR_RGB2HSV);
		cv::cvtColor(cv::Mat(1, 1, CV_8UC3, const_cast<char *>(rgb.constData())), target, cv::COLOR_RGB2HSV);
		const auto c = target.at<cv::Vec3b>(0, 0);
		cv::Mat binary(hsv.rows, hsv.cols, CV_8UC1);
		for (int y = 0; y < hsv.rows; ++y) {
			const auto *row = hsv.ptr<cv::Vec3b>(y);
			auto *out = binary.ptr<uint8_t>(y);
			for (int x = 0; x < hsv.cols; ++x) {
				const int dh = std::abs(int(row[x][0]) - int(c[0]));
				out[x] = (2 * std::min(dh, 180 - dh) <= settings.hue &&
					  std::abs(int(row[x][1]) - int(c[1])) <= settings.saturation &&
					  std::abs(int(row[x][2]) - int(c[2])) <= settings.value)
						 ? 255
						 : 0;
			}
		}
		cv::Mat labels, stats, centroids;
		const int count =
			cv::connectedComponentsWithStats(binary, labels, stats, centroids, 8, CV_32S, cv::CCL_SAUF);
		int best = 0, area = 0;
		for (int i = 1; i < count; ++i) {
			const int size = stats.at<int>(i, cv::CC_STAT_AREA);
			if (size <= area)
				continue;
			if (shape != ShapeKind::Any) {
				if (size < 12)
					continue;
				const cv::Rect box(stats.at<int>(i, cv::CC_STAT_LEFT),
						   stats.at<int>(i, cv::CC_STAT_TOP),
						   stats.at<int>(i, cv::CC_STAT_WIDTH),
						   stats.at<int>(i, cv::CC_STAT_HEIGHT));
				cv::Mat component = labels(box) == i;
				if (!classifyShape(component, shape))
					continue;
			}
			best = i;
			area = size;
		}
		if (!best)
			return {0, {}};
		return {std::min(1.0, double(area) / settings.minArea),
			QRect(region.x() + stats.at<int>(best, cv::CC_STAT_LEFT),
			      region.y() + stats.at<int>(best, cv::CC_STAT_TOP), stats.at<int>(best, cv::CC_STAT_WIDTH),
			      stats.at<int>(best, cv::CC_STAT_HEIGHT))};
	} catch (const cv::Exception &) {
		return {};
	}
#else
	(void)frame;
	(void)region;
	(void)rgb;
	(void)settings;
	(void)shape;
	return {};
#endif
}
// Base template dimensions are the library's native sampled dimensions.
// Search four discrete scales, bounded by the selected logical ROI.
inline Match searchTemplate(const PixelFrame &frame, QRect region, QSize base, const QByteArray &rgb,
			    const QByteArray &mask, QSize nominal = {})
{
#ifdef SOMA_OPENCV
	if (base.width() < 2 || base.height() < 2 || base.width() > 32 || base.height() > 32 || !region.isValid() ||
	    region.width() > maxSearchSide || region.height() > maxSearchSide || region.x() < 0 || region.y() < 0 ||
	    uint64_t(region.x()) < frame.origin_x || uint64_t(region.y()) < frame.origin_y ||
	    uint64_t(region.x()) + region.width() > uint64_t(frame.origin_x) + frame.width ||
	    uint64_t(region.y()) + region.height() > uint64_t(frame.origin_y) + frame.height ||
	    frame.pixels.size() != size_t(frame.width) * frame.height * 4 ||
	    rgb.size() != base.width() * base.height() * 3 || mask.size() != base.width() * base.height())
		return {};
	if (nominal == QSize())
		nominal = base;
	if (nominal.width() < 2 || nominal.height() < 2 || nominal.width() > 128 || nominal.height() > 128 ||
	    nominal.width() > region.width() || nominal.height() > region.height())
		return {};
	try {
		const cv::Mat rgba(int(frame.height), int(frame.width), CV_8UC4,
				   const_cast<uint8_t *>(frame.pixels.data()));
		cv::Mat image;
		cv::cvtColor(rgba(cv::Rect(region.x() - frame.origin_x, region.y() - frame.origin_y, region.width(),
					   region.height())),
			     image, cv::COLOR_RGBA2RGB);
		const cv::Mat original(base.height(), base.width(), CV_8UC3, const_cast<char *>(rgb.constData()));
		const cv::Mat originalMask(base.height(), base.width(), CV_8UC1, const_cast<char *>(mask.constData()));
		Match best;
		// Keep base first to resolve exact ties deterministically.
		for (int percent : {100, 75, 125, 150}) {
			const int w = std::max(2, (nominal.width() * percent + 50) / 100);
			const int h = std::max(2, (nominal.height() * percent + 50) / 100);
			if (w > region.width() || h > region.height())
				continue;
			cv::Mat templ, alpha, errors;
			cv::resize(original, templ, {w, h}, 0, 0, cv::INTER_NEAREST);
			cv::resize(originalMask, alpha, {w, h}, 0, 0, cv::INTER_NEAREST);
			const int count = cv::countNonZero(alpha);
			if (!count)
				continue;
			cv::matchTemplate(image, templ, errors, cv::TM_SQDIFF, alpha);
			double error = 0;
			cv::Point at;
			cv::minMaxLoc(errors, &error, nullptr, &at, nullptr);
			if (!std::isfinite(error))
				continue;
			const double score =
				1 - std::sqrt(std::clamp(error / (double(count) * 3 * 255 * 255), 0.0, 1.0));
			if (score > best.score)
				best = {score, QRect(region.x() + at.x, region.y() + at.y, w, h)};
		}
		return best;
	} catch (const cv::Exception &) {
		return {};
	}
#else
	(void)frame;
	(void)region;
	(void)base;
	(void)rgb;
	(void)mask;
	(void)nominal;
	return {};
#endif
}
} // namespace soma::visual
