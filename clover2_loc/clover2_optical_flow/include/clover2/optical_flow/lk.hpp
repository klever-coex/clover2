#pragma once

#include <opencv2/core.hpp>

#include <cstddef>
#include <optional>
#include <vector>

namespace clover2::optical_flow {

struct lk_result {
    std::vector<cv::Point2f> p0;
    std::vector<cv::Point2f> p1;
    std::vector<bool> inliers;
    std::size_t detected{0};
    double quality{0.0};
};

struct flow_estimate {
    cv::Point2d normalized;
    cv::Point2d pixels;
};

lk_result track_lk(const cv::Mat& first, const cv::Mat& second,
                   int max_corners = 150, double fb_threshold = 1.5,
                   double ransac_threshold = 1.5);

std::optional<flow_estimate> median_lk_flow(const lk_result& result,
                                            const cv::Point2d& roi_offset,
                                            cv::InputArray camera_matrix,
                                            cv::InputArray distortion);

}  // namespace clover2::optical_flow
