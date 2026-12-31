// clover2
#include <clover2_common/util/parameter.hpp>
#include <clover2_optical_flow/detail/parameter.hpp>
#include <clover2_optical_flow/estimator/lk.hpp>
#include <clover2_optical_flow/feature_detector/factory.hpp>

// OpenCV
#include <opencv2/calib3d.hpp>
#include <opencv2/video/tracking.hpp>

// STL
#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <utility>

namespace clover2_optical_flow::estimator {

namespace {
const auto k_window_size = clover2_common::util::integer_range(3, 255);
const auto k_positive_threshold =
    clover2_common::util::float_range(std::numeric_limits<double>::denorm_min(),
                                      std::numeric_limits<double>::max());
}  // namespace

lk::config lk::config::declare_parameters(
    base::required_interfaces interfaces) {
    using detail::declare_and_watch_parameter;

    config cfg;
    declare_and_watch_parameter(interfaces, "lk.window_size", cfg.window_size,
                                {}, k_window_size);
    declare_and_watch_parameter(interfaces, "lk.fb_threshold", cfg.fb_threshold,
                                {}, k_positive_threshold);
    declare_and_watch_parameter(interfaces, "lk.ransac_threshold",
                                cfg.ransac_threshold, {}, k_positive_threshold);
    declare_and_watch_parameter(
        interfaces, "lk.feature_detector", cfg.feature_detector,
        [](const rclcpp::Parameter& p) {
            if (!feature_detector::factory::instance().has(p.as_string())) {
                throw std::invalid_argument("Unknown lk.feature_detector: " +
                                            p.as_string());
            }
        });

    return cfg;
}

lk::lk(base::required_interfaces interfaces, config cfg)
    : m_feature_detector(feature_detector::factory::instance().create(
          cfg.feature_detector, std::move(interfaces)))
    , m_cfg(std::move(cfg)) {
    if (!m_feature_detector) {
        throw std::invalid_argument("LK requires a feature detector");
    }

    const size_t capacity = m_feature_detector->max_points();
    m_points.reserve(capacity);
    m_fpoints.reserve(capacity);
    m_bpoints.reserve(capacity);
    m_fstatus.reserve(capacity);
    m_bstatus.reserve(capacity);
    m_p0.reserve(capacity);
    m_p1.reserve(capacity);
    m_inliers.reserve(capacity);
    m_fb_errors.reserve(capacity);
    m_corrected0.reserve(capacity);
    m_corrected1.reserve(capacity);
    m_pixel_deltas.reserve(capacity);
    m_corrected_deltas.reserve(capacity);
}

void lk::clear_tracking_state() {
    m_points.clear();
    m_fpoints.clear();
    m_bpoints.clear();
    m_fstatus.clear();
    m_bstatus.clear();
    m_p0.clear();
    m_p1.clear();
    m_inliers.clear();
    m_fb_errors.clear();
}

void lk::forward_backward_filter(const cv::Mat& first, const cv::Mat& second) {
    const auto window = cv::Size(m_cfg.window_size, m_cfg.window_size);
    const cv::TermCriteria criteria(
        cv::TermCriteria::COUNT | cv::TermCriteria::EPS, 30, 0.01);

    cv::calcOpticalFlowPyrLK(first, second, m_points, m_fpoints, m_fstatus,
                             cv::noArray(), window, 3, criteria, 0, 1e-4);
    cv::calcOpticalFlowPyrLK(second, first, m_fpoints, m_bpoints, m_bstatus,
                             cv::noArray(), window, 3, criteria, 0, 1e-4);

    for (size_t i = 0; i < m_points.size(); ++i) {
        const auto& tracked_point = m_fpoints[i];
        const bool inside =
            tracked_point.x >= 0 && tracked_point.x < second.cols &&
            tracked_point.y >= 0 && tracked_point.y < second.rows;

        if (!m_fstatus[i] || !m_bstatus[i] || !inside) {
            continue;
        }

        const double fb_error = cv::norm(m_bpoints[i] - m_points[i]);
        if (fb_error < m_cfg.fb_threshold) {
            m_p0.push_back(m_points[i]);
            m_p1.push_back(tracked_point);
            m_fb_errors.push_back(fb_error);
        }
    }
}

void lk::filter_homography(const cv::Point& offset,
                           const camera_geometry& camera) {
    camera.undistort_points(m_p0, m_corrected0, offset);
    camera.undistort_points(m_p1, m_corrected1, offset);

    if (m_p0.size() < 8) {
        m_inliers.assign(m_p0.size(), 1);
        return;
    }

    // A planar scene induces a homography in undistorted pixel coordinates.
    if (cv::findHomography(m_corrected0, m_corrected1, cv::RANSAC,
                           m_cfg.ransac_threshold, m_inliers)
            .empty()) {
        m_inliers.clear();
    }
}

flow lk::median_lk_flow(const camera_geometry& camera) {
    m_pixel_deltas.clear();
    m_corrected_deltas.clear();

    for (size_t i = 0; i < m_inliers.size(); ++i) {
        if (m_inliers[i]) {
            m_pixel_deltas.push_back(m_p1[i] - m_p0[i]);
            m_corrected_deltas.push_back(m_corrected1[i] - m_corrected0[i]);
        }
    }

    const auto median_delta = [this](std::vector<cv::Point2d>& deltas) {
        const auto x = [](const cv::Point2d& delta) { return delta.x; };
        const auto y = [](const cv::Point2d& delta) { return delta.y; };
        return cv::Point2d(median(deltas.begin(), deltas.end(), x),
                           median(deltas.begin(), deltas.end(), y));
    };

    return {camera.normalize_delta(median_delta(m_corrected_deltas)),
            median_delta(m_pixel_deltas)};
}

result lk::estimate(const cv::Mat& first, const cv::Mat& second,
                    const cv::Rect& roi, const camera_geometry& camera) {
    clear_tracking_state();

    result output;
    m_feature_detector->detect(first, m_points);
    output.detected = m_points.size();

    if (m_points.empty()) {
        return output;
    }

    forward_backward_filter(first, second);
    output.tracked = m_p0.size();

    if (m_p0.empty()) {
        return output;
    }

    filter_homography(roi.tl(), camera);
    output.inliers = std::count(m_inliers.begin(), m_inliers.end(), 1);

    if (output.inliers == 0) {
        return output;
    }

    const double median_fb = median(m_fb_errors.begin(), m_fb_errors.end(),
                                    [](double error) { return error; });
    const double q_points = std::min(1.0, output.inliers / 50.0);
    const double q_inliers =
        static_cast<double>(output.inliers) / output.detected;
    const double q_fb = std::exp(-median_fb);
    const double q_residual = std::exp(-median_fb / 0.5);

    output.quality = std::pow(q_points * q_inliers * q_fb * q_residual, 0.25);
    output.value = median_lk_flow(camera);
    return output;
}

}  // namespace clover2_optical_flow::estimator
