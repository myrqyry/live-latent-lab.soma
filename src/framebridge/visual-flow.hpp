#pragma once
#include "visual-features.hpp"
#ifdef SOMA_OPENCV
#include <opencv2/video/tracking.hpp>
#endif
namespace soma::visual {
// Short-lived translation estimate seeded only by a verified detection.
// It can update the display box but cannot confirm recognition events.
class FeatureFlow {
public:
	uint64_t sequence() const { return sequence_; }
	bool seed(const PixelFrame &frame, QRect region, const Match &match)
	{
		*this = FeatureFlow{};
#ifdef SOMA_OPENCV
		if (match.predicted || match.score < 0 || !match.box.isValid() || !region.contains(match.box))
			return false;
		try {
			auto gray = featureGray(frame, region);
			if (gray.empty())
				return false;
			cv::Mat mask(gray.size(), CV_8U, cv::Scalar(0));
			const auto box = match.box.translated(-region.topLeft());
			mask(cv::Rect(box.x(), box.y(), box.width(), box.height())).setTo(255);
			cv::goodFeaturesToTrack(gray, points_, 48, .01, 4, mask, 3);
			if (points_.size() < 8) {
				points_.clear();
				return false;
			}
			gray_ = std::move(gray);
			box_ = match.box;
			score_ = match.score;
			identity_ = frame.identity;
			sequence_ = frame.sequence;
			timestamp_ = frame.captured_ns;
			region_ = region;
			return true;
		} catch (const cv::Exception &) {
			*this = FeatureFlow{};
			return false;
		}
#else
		(void)frame;
		(void)region;
		(void)match;
		return false;
#endif
	}
	std::optional<Match> advance(const PixelFrame &frame, QRect region)
	{
#ifdef SOMA_OPENCV
		if (gray_.empty() || points_.size() < 8 || steps_ >= 2 || identity_ != frame.identity ||
		    region != region_ || frame.sequence <= sequence_ || frame.captured_ns <= timestamp_ ||
		    frame.captured_ns - timestamp_ > 400000000ULL)
			return {};
		try {
			auto next = featureGray(frame, region);
			if (next.empty() || next.size() != gray_.size())
				return {};
			std::vector<cv::Point2f> moved, back;
			std::vector<uint8_t> ok, returned;
			std::vector<float> error, backError;
			cv::calcOpticalFlowPyrLK(gray_, next, points_, moved, ok, error, {15, 15}, 2);
			cv::calcOpticalFlowPyrLK(next, gray_, moved, back, returned, backError, {15, 15}, 2);
			std::vector<float> dx, dy;
			std::vector<size_t> valid;
			for (size_t i = 0; i < points_.size(); ++i) {
				if (!ok[i] || !returned[i] || !std::isfinite(error[i]) || error[i] > 20 ||
				    cv::norm(back[i] - points_[i]) > 1.5 || moved[i].x < 0 || moved[i].y < 0 ||
				    moved[i].x >= next.cols || moved[i].y >= next.rows)
					continue;
				const auto delta = moved[i] - points_[i];
				if (!std::isfinite(delta.x) || !std::isfinite(delta.y))
					continue;
				dx.push_back(delta.x);
				dy.push_back(delta.y);
				valid.push_back(i);
			}
			if (valid.size() < 8 || valid.size() * 5 < points_.size() * 3)
				return {};
			auto median = [](std::vector<float> v) {
				auto mid = v.begin() + v.size() / 2;
				std::nth_element(v.begin(), mid, v.end());
				return *mid;
			};
			const float x = median(dx), y = median(dy);
			if (std::hypot(x, y) > 24)
				return {};
			std::vector<cv::Point2f> kept;
			for (auto i : valid)
				if (cv::norm(moved[i] - points_[i] - cv::Point2f(x, y)) <= 2.5)
					kept.push_back(moved[i]);
			if (kept.size() < 8 || kept.size() * 5 < points_.size() * 3)
				return {};
			auto box = box_.translated(int(std::lround(x)), int(std::lround(y)));
			if (!region.contains(box))
				return {};
			gray_ = std::move(next);
			points_ = std::move(kept);
			box_ = box;
			sequence_ = frame.sequence;
			timestamp_ = frame.captured_ns;
			++steps_;
			return Match{score_, box_, true};
		} catch (const cv::Exception &) {
			return {};
		}
#else
		(void)frame;
		(void)region;
		return {};
#endif
	}

private:
	uint64_t sequence_ = 0;
#ifdef SOMA_OPENCV
	cv::Mat gray_;
	std::vector<cv::Point2f> points_;
	QRect box_, region_;
	double score_ = 0;
	uint64_t identity_ = 0, timestamp_ = 0;
	unsigned steps_ = 0;
#endif
};
} // namespace soma::visual
