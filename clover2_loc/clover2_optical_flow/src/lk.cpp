#include <clover2/optical_flow/lk.hpp>
#include <opencv2/calib3d.hpp>
#include <opencv2/imgproc.hpp>
#include <opencv2/video/tracking.hpp>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <vector>

namespace clover2::optical_flow {
namespace {

double median(std::vector<double> values) {
    const auto middle = values.begin() + values.size() / 2;
    std::nth_element(values.begin(), middle, values.end());
    const double upper = *middle;
    if (values.size() % 2 != 0) {
        return upper;
    }
    return (*std::max_element(values.begin(), middle) + upper) / 2.0;
}

}  // namespace

lk_result track_lk(const cv::Mat& first, const cv::Mat& second, int max_corners,
                   double fb_threshold, double ransac_threshold) {
    lk_result result;
    std::vector<cv::Point2f> points;
    cv::goodFeaturesToTrack(first, points, max_corners, 0.01, 7.0,
                            cv::noArray(), 7);
    result.detected = points.size();
    if (points.empty()) {
        return result;
    }

    const cv::TermCriteria criteria(
        cv::TermCriteria::COUNT | cv::TermCriteria::EPS, 30, 0.01);
    std::vector<cv::Point2f> tracked;
    std::vector<cv::Point2f> back;
    std::vector<unsigned char> status;
    std::vector<unsigned char> back_status;
    cv::calcOpticalFlowPyrLK(first, second, points, tracked, status,
                             cv::noArray(), cv::Size(21, 21), 3, criteria, 0,
                             1e-4);
    cv::calcOpticalFlowPyrLK(second, first, tracked, back, back_status,
                             cv::noArray(), cv::Size(21, 21), 3, criteria, 0,
                             1e-4);

    std::vector<double> fb_errors;
    result.p0.reserve(points.size());
    result.p1.reserve(points.size());
    fb_errors.reserve(points.size());
    for (std::size_t i = 0; i < points.size(); ++i) {
        const auto& point = tracked[i];
        const bool inside = point.x >= 0 && point.x < second.cols &&
                            point.y >= 0 && point.y < second.rows;
        const double fb_error = cv::norm(back[i] - points[i]);
        if (status[i] == 0 || back_status[i] == 0 || !inside ||
            !(fb_error < fb_threshold)) {
            continue;
        }
        result.p0.push_back(points[i]);
        result.p1.push_back(point);
        fb_errors.push_back(fb_error);
    }
    if (result.p0.empty()) {
        return result;
    }

    result.inliers.assign(result.p0.size(), true);
    if (result.p0.size() >= 8) {
        cv::Mat mask;
        cv::findHomography(result.p0, result.p1, cv::RANSAC, ransac_threshold,
                           mask);
        if (!mask.empty()) {
            for (std::size_t i = 0; i < result.inliers.size(); ++i) {
                result.inliers[i] = mask.at<unsigned char>(i) != 0;
            }
        }
    }

    const auto selected = static_cast<double>(
        std::count(result.inliers.begin(), result.inliers.end(), true));
    if (selected == 0) {
        return result;
    }

    const double median_fb = median(fb_errors);
    const double q_points = std::min(1.0, selected / 50.0);
    const double q_inliers = selected / result.detected;
    const double q_fb = std::exp(-median_fb);
    const double q_residual = std::exp(-median_fb / 0.5);
    result.quality = std::pow(q_points * q_inliers * q_fb * q_residual, 0.25);
    return result;
}

std::optional<flow_estimate> median_lk_flow(const lk_result& result,
                                            const cv::Point2d& roi_offset,
                                            cv::InputArray camera_matrix,
                                            cv::InputArray distortion) {
    std::vector<cv::Point2d> points;
    std::vector<double> pixel_x;
    std::vector<double> pixel_y;
    points.reserve(2 * result.inliers.size());
    pixel_x.reserve(result.inliers.size());
    pixel_y.reserve(result.inliers.size());

    std::vector<cv::Point2d> source;
    for (std::size_t i = 0; i < result.inliers.size(); ++i) {
        if (!result.inliers[i]) {
            continue;
        }
        const cv::Point2d p0 = cv::Point2d(result.p0[i]) + roi_offset;
        const cv::Point2d p1 = cv::Point2d(result.p1[i]) + roi_offset;
        source.push_back(p0);
        points.push_back(p0);
        pixel_x.push_back(p1.x - p0.x);
        pixel_y.push_back(p1.y - p0.y);
    }
    if (source.empty()) {
        return std::nullopt;
    }

    const std::size_t count = source.size();
    for (std::size_t i = 0; i < result.inliers.size(); ++i) {
        if (result.inliers[i]) {
            points.push_back(cv::Point2d(result.p1[i]) + roi_offset);
        }
    }

    std::vector<cv::Point2d> normalized;
    if (distortion.empty()) {
        cv::undistortPoints(points, normalized, camera_matrix, cv::noArray());
    } else {
        cv::undistortPoints(points, normalized, camera_matrix, distortion);
    }

    std::vector<double> normalized_x;
    std::vector<double> normalized_y;
    normalized_x.reserve(count);
    normalized_y.reserve(count);
    for (std::size_t i = 0; i < count; ++i) {
        const cv::Point2d delta = normalized[count + i] - normalized[i];
        normalized_x.push_back(delta.x);
        normalized_y.push_back(delta.y);
    }

    return flow_estimate{
        {median(normalized_x), median(normalized_y)},
        {median(pixel_x), median(pixel_y)},
    };
}

}  // namespace clover2::optical_flow
