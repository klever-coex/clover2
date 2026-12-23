// clover2
#include <clover2_common/util/parameter.hpp>
#include <clover2_optical_flow/estimator/lk.hpp>
#include <clover2_optical_flow/feature_detector/factory.hpp>

// OpenCV
#include <opencv2/calib3d.hpp>
#include <opencv2/video/tracking.hpp>

// STL
#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <utility>

namespace clover2_optical_flow::estimator {

lk::config lk::config::declare_parameters(
    base::required_interfaces interfaces) {
    auto declare = [&interfaces](const std::string& n, auto& v) {
        clover2_common::util::safe_declare_and_get(&interfaces, "lk." + n, v);
    };

    lk::config cfg;
    declare("window_size", cfg.window_size);
    declare("fb_threshold", cfg.fb_threshold);
    declare("ransac_threshold", cfg.ransac_threshold);
    declare("feature_detector", cfg.feature_detector);

    return cfg;
}

void lk::config::undeclare_parameters(base::required_interfaces interfaces) {
    auto undeclare = [&interfaces](const std::string& v) {
        interfaces.get_node_parameters_interface()->  //
            undeclare_parameter("lk." + v);
    };

    undeclare("window_size");
    undeclare("fb_threshold");
    undeclare("ransac_threshold");
    undeclare("feature_detector");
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
    m_undistort_points.reserve(2 * capacity);
    m_normalized.reserve(2 * capacity);
    m_pixel_deltas.reserve(capacity);
    m_norm_deltas.reserve(capacity);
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

void lk::forward_backward_filter(const cv::Mat& first, const cv::Mat& second,
                                 const std::vector<cv::Point2f>& initial_points,
                                 std::vector<cv::Point2f>& first_points,
                                 std::vector<cv::Point2f>& second_points,
                                 std::vector<double>& fb_errors) {
    first_points.clear();
    second_points.clear();
    fb_errors.clear();

    const auto window = cv::Size(m_cfg.window_size, m_cfg.window_size);
    const cv::TermCriteria criteria(
        cv::TermCriteria::COUNT | cv::TermCriteria::EPS, 30, 0.01);

    cv::calcOpticalFlowPyrLK(first, second,   //
                             initial_points,  //
                             m_fpoints,       //
                             m_fstatus,       //
                             cv::noArray(),   //
                             window,          //
                             3, criteria, 0, 1e-4);
    cv::calcOpticalFlowPyrLK(second, first,  //
                             m_fpoints,      //
                             m_bpoints,      //
                             m_bstatus,      //
                             cv::noArray(),  //
                             window,         //
                             3, criteria, 0, 1e-4);

    for (size_t i = 0; i < initial_points.size(); ++i) {
        const auto& tracked_point = m_fpoints[i];
        const bool inside =
            tracked_point.x >= 0 && tracked_point.x < second.cols &&
            tracked_point.y >= 0 && tracked_point.y < second.rows;

        const double fb_error = cv::norm(m_bpoints[i] - initial_points[i]);
        if (m_fstatus[i] == 0 || m_bstatus[i] == 0 || !inside ||
            !(fb_error < m_cfg.fb_threshold)) {
            continue;
        }

        first_points.push_back(initial_points[i]);
        second_points.push_back(tracked_point);
        fb_errors.push_back(fb_error);
    }
}

void lk::track_lk(const cv::Mat& first, const cv::Mat& second, size_t& detected,
                  double& quality) {
    clear_tracking_state();

    m_feature_detector->detect(first, m_points);
    detected = m_points.size();
    if (m_points.empty()) {
        return;
    }

    forward_backward_filter(first, second,  //
                            m_points,       //
                            m_p0, m_p1,     //
                            m_fb_errors);

    if (m_p0.empty()) {
        return;
    }

    m_inliers.assign(m_p0.size(), true);
    if (m_p0.size() >= 8) {
        cv::findHomography(m_p0,                    //
                           m_p1,                    //
                           cv::RANSAC,              //
                           m_cfg.ransac_threshold,  //
                           m_ransac_mask);

        if (!m_ransac_mask.empty()) {
            for (size_t i = 0; i < m_inliers.size(); ++i) {
                m_inliers[i] = m_ransac_mask.at<unsigned char>(i) != 0;
            }
        }
    }

    const auto selected = static_cast<double>(
        std::count(m_inliers.begin(), m_inliers.end(), true));
    if (selected == 0) {
        return;
    }

    const double median_fb = median(m_fb_errors.begin(), m_fb_errors.end(),
                                    [](double error) { return error; });
    const double q_points = std::min(1.0, selected / 50.0);
    const double q_inliers = selected / detected;
    const double q_fb = std::exp(-median_fb);
    const double q_residual = std::exp(-median_fb / 0.5);

    quality = std::pow(q_points * q_inliers * q_fb * q_residual, 0.25);
}

std::optional<flow> lk::median_lk_flow(const cv::Point2d& roi_offset,
                                       cv::InputArray camera_matrix,
                                       cv::InputArray distortion) {
    m_undistort_points.clear();
    m_normalized.clear();

    size_t count = 0;
    for (size_t i = 0; i < m_inliers.size(); ++i) {
        if (!m_inliers[i]) {
            continue;
        }

        const cv::Point2d p0 = cv::Point2d(m_p0[i]) + roi_offset;
        const cv::Point2d p1 = cv::Point2d(m_p1[i]) + roi_offset;

        m_undistort_points.push_back(p0);
        m_undistort_points.push_back(p1);
        ++count;
    }

    if (count == 0) {
        return std::nullopt;
    }

    cv::undistortPoints(m_undistort_points, m_normalized, camera_matrix,
                        distortion);

    m_pixel_deltas.clear();
    m_norm_deltas.clear();

    for (size_t i = 0; i < count; ++i) {
        m_pixel_deltas.push_back(m_undistort_points[2 * i + 1] -
                                 m_undistort_points[2 * i]);
        m_norm_deltas.push_back(m_normalized[2 * i + 1] - m_normalized[2 * i]);
    }

    const auto delta_x = [](const cv::Point2d& delta) { return delta.x; };
    const auto delta_y = [](const cv::Point2d& delta) { return delta.y; };

    flow ret;
    ret.normalized.x =
        median(m_norm_deltas.begin(), m_norm_deltas.end(), delta_x);
    ret.normalized.y =
        median(m_norm_deltas.begin(), m_norm_deltas.end(), delta_y);
    ret.pixels.x =
        median(m_pixel_deltas.begin(), m_pixel_deltas.end(), delta_x);
    ret.pixels.y =
        median(m_pixel_deltas.begin(), m_pixel_deltas.end(), delta_y);

    return ret;
}

result lk::estimate(const cv::Mat& first, const cv::Mat& second,
                    const cv::Point2d& roi_offset, cv::InputArray camera_matrix,
                    cv::InputArray distortion) {
    double quality = 0.0;
    size_t detected = 0;

    track_lk(first, second, detected, quality);

    result output;

    output.detected = detected;
    output.tracked = m_p0.size();
    output.inliers = std::count(m_inliers.begin(), m_inliers.end(), true);
    output.quality = quality;
    output.value = median_lk_flow(roi_offset, camera_matrix, distortion);

    return output;
}

}  // namespace clover2_optical_flow::estimator
