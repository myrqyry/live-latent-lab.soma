#pragma once
#include "visual-search.hpp"
#include <optional>
#ifdef SOMA_OPENCV
#include <opencv2/features2d.hpp>
#include <opencv2/calib3d.hpp>
#endif
namespace soma::visual {
constexpr int featureStride = 34, maxFeatures = 64, minFeatures = 8;
struct FeatureTemplate {
	QSize size;
	QByteArray bytes;
	bool valid() const
	{
		if (size.width() < 32 || size.height() < 32 || size.width() > 128 || size.height() > 128 ||
		    bytes.size() % featureStride || bytes.size() < minFeatures * featureStride ||
		    bytes.size() > maxFeatures * featureStride)
			return false;
		for (qsizetype i = 0; i < bytes.size(); i += featureStride)
			if (uint8_t(bytes[i]) >= size.width() || uint8_t(bytes[i + 1]) >= size.height())
				return false;
		return true;
	}
};
#ifdef SOMA_OPENCV
inline cv::Mat featureGray(const PixelFrame &f, QRect r)
{
	if (!r.isValid() || r.width() > maxSearchSide || r.height() > maxSearchSide || r.x() < 0 || r.y() < 0 ||
	    uint64_t(r.x()) < f.origin_x || uint64_t(r.y()) < f.origin_y ||
	    uint64_t(r.x()) + r.width() > uint64_t(f.origin_x) + f.width ||
	    uint64_t(r.y()) + r.height() > uint64_t(f.origin_y) + f.height || f.width > 3840 || f.height > 2160 ||
	    f.pixels.size() != size_t(f.width) * f.height * 4)
		return {};
	const cv::Mat rgba(int(f.height), int(f.width), CV_8UC4, const_cast<uint8_t *>(f.pixels.data()));
	cv::Mat gray;
	cv::cvtColor(rgba(cv::Rect(r.x() - f.origin_x, r.y() - f.origin_y, r.width(), r.height())), gray,
		     cv::COLOR_RGBA2GRAY);
	return gray;
}
inline cv::Ptr<cv::ORB> featureExtractor(int n)
{
	return cv::ORB::create(n, 1.2f, 4, 8, 0, 2, cv::ORB::HARRIS_SCORE, 15, 10);
}
inline double coverage(const std::vector<cv::Point2f> &points)
{
	if (points.size() < 3)
		return 0;
	std::vector<cv::Point2f> hull;
	cv::convexHull(points, hull);
	return cv::contourArea(hull);
}
#endif
inline std::optional<FeatureTemplate> learnFeatures(const PixelFrame &f, QRect region)
{
#ifdef SOMA_OPENCV
	if (region.width() < 32 || region.height() < 32 || region.width() > 128 || region.height() > 128)
		return {};
	try {
		auto gray = featureGray(f, region);
		if (gray.empty())
			return {};
		std::vector<cv::KeyPoint> points;
		cv::Mat descriptors;
		featureExtractor(maxFeatures)->detectAndCompute(gray, cv::noArray(), points, descriptors);
		if (points.size() < minFeatures || descriptors.cols != 32)
			return {};
		FeatureTemplate result{region.size(), {}};
		std::vector<cv::Point2f> positions;
		for (size_t i = 0; i < std::min(points.size(), size_t(maxFeatures)); ++i) {
			const int x = std::clamp(int(std::lround(points[i].pt.x)), 0, region.width() - 1),
				  y = std::clamp(int(std::lround(points[i].pt.y)), 0, region.height() - 1);
			result.bytes.append(char(x));
			result.bytes.append(char(y));
			result.bytes.append(reinterpret_cast<const char *>(descriptors.ptr(int(i))), 32);
			positions.emplace_back(float(x), float(y));
		}
		if (!result.valid() || coverage(positions) < region.width() * region.height() * .08)
			return {};
		return result;
	} catch (const cv::Exception &) {
		return {};
	}
#else
	(void)f;
	(void)region;
	return {};
#endif
}
inline Match findFeatures(const PixelFrame &frame, QRect region, const FeatureTemplate &ref)
{
#ifdef SOMA_OPENCV
	if (!ref.valid())
		return {};
	try {
		auto gray = featureGray(frame, region);
		if (gray.empty())
			return {};
		const int count = int(ref.bytes.size() / featureStride);
		cv::Mat descriptors(count, 32, CV_8U);
		std::vector<cv::Point2f> reference;
		for (int i = 0; i < count; ++i) {
			const auto *p = ref.bytes.constData() + i * featureStride;
			reference.emplace_back(uint8_t(p[0]), uint8_t(p[1]));
			std::copy_n(reinterpret_cast<const uint8_t *>(p + 2), 32, descriptors.ptr(i));
		}
		std::vector<cv::KeyPoint> scene;
		cv::Mat sceneDesc;
		featureExtractor(384)->detectAndCompute(gray, cv::noArray(), scene, sceneDesc);
		if (sceneDesc.rows < 2)
			return {0, {}};
		cv::BFMatcher matcher(cv::NORM_HAMMING);
		std::vector<std::vector<cv::DMatch>> forward;
		std::vector<cv::DMatch> reverse;
		matcher.knnMatch(descriptors, sceneDesc, forward, 2);
		matcher.match(sceneDesc, descriptors, reverse);
		std::vector<cv::Point2f> from, to;
		for (const auto &pair : forward) {
			if (pair.size() != 2)
				continue;
			const auto &a = pair[0], &b = pair[1];
			if (a.distance > 64 || a.distance >= .78 * b.distance ||
			    reverse[size_t(a.trainIdx)].trainIdx != a.queryIdx)
				continue;
			from.push_back(reference[size_t(a.queryIdx)]);
			to.push_back(scene[size_t(a.trainIdx)].pt);
		}
		if (from.size() < minFeatures)
			return {0, {}};
		cv::Mat inliers;
		const auto matrix = cv::findHomography(from, to, cv::RANSAC, 2.5, inliers, 512, .995);
		if (matrix.empty() || inliers.empty())
			return {0, {}};
		std::vector<cv::Point2f> good;
		for (size_t i = 0; i < from.size(); ++i)
			if (inliers.at<uint8_t>(int(i)))
				good.push_back(from[i]);
		const double baseArea = double(ref.size.width()) * ref.size.height();
		if (good.size() < minFeatures || good.size() * 2 < from.size() || coverage(good) < baseArea * .07)
			return {0, {}};
		std::vector<cv::Point2f> corners{{0, 0},
						 {float(ref.size.width()), 0},
						 {float(ref.size.width()), float(ref.size.height())},
						 {0, float(ref.size.height())}},
			projected;
		cv::perspectiveTransform(corners, projected, matrix);
		for (const auto &p : projected)
			if (!std::isfinite(p.x) || !std::isfinite(p.y) || p.x < -2 || p.y < -2 ||
			    p.x > region.width() + 2 || p.y > region.height() + 2)
				return {0, {}};
		if (!cv::isContourConvex(projected))
			return {0, {}};
		const double projectedArea = cv::contourArea(projected, true);
		if (projectedArea < baseArea * .2 || projectedArea > baseArea * 5)
			return {0, {}};
		// Guard against an extreme projective fit extrapolated from a small cluster.
		for (size_t i = 0; i < 4; ++i) {
			const auto a = projected[(i + 1) % 4] - projected[i], b = projected[(i + 3) % 4] - projected[i];
			const auto lengths = cv::norm(a) * cv::norm(b);
			if (lengths < 16 || std::abs(a.dot(b)) / lengths > .93)
				return {0, {}};
		}
		float minX = projected[0].x, maxX = minX, minY = projected[0].y, maxY = minY;
		for (const auto &p : projected) {
			minX = std::min(minX, p.x);
			maxX = std::max(maxX, p.x);
			minY = std::min(minY, p.y);
			maxY = std::max(maxY, p.y);
		}
		const int left = std::clamp(int(std::floor(minX)), 0, region.width() - 1),
			  top = std::clamp(int(std::floor(minY)), 0, region.height() - 1);
		const int right = std::clamp(int(std::ceil(maxX)), left + 1, region.width()),
			  bottom = std::clamp(int(std::ceil(maxY)), top + 1, region.height());
		return {std::min(1.0, double(good.size()) / 12),
			QRect(region.x() + left, region.y() + top, right - left, bottom - top)};
	} catch (const cv::Exception &) {
		return {};
	}
#else
	(void)frame;
	(void)region;
	(void)ref;
	return {};
#endif
}
} // namespace soma::visual
