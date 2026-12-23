// clover2
#include <clover2_optical_flow/estimator/phase.hpp>

// OpenCV
#include <opencv2/calib3d.hpp>
#include <opencv2/imgproc.hpp>

namespace clover2_optical_flow::estimator {

phase::config phase::config::declare_parameters(base::required_interfaces) {
    return {};
}

void phase::config::undeclare_parameters(base::required_interfaces) {}

phase::phase(base::required_interfaces, config) {
    m_points.resize(2);
    m_undistorted.resize(2);
}

result phase::estimate(const cv::Mat& first, const cv::Mat& second,
                       const cv::Point2d& roi_offset,
                       cv::InputArray camera_matrix,
                       cv::InputArray distortion) {
    result output;

    if (first.empty() || second.empty() || first.size() != second.size()) {
        return output;
    }

    first.convertTo(m_first, CV_32F);
    second.convertTo(m_second, CV_32F);

    if (m_hann.empty() || m_hann.size() != m_first.size()) {
        cv::createHanningWindow(m_hann, m_first.size(), CV_32F);
    }

    double response = 0.0;
    const cv::Point2d shift =
        cv::phaseCorrelate(m_first, m_second, m_hann, &response);

    const cv::Point2d center =
        roi_offset + cv::Point2d(first.cols / 2.0, first.rows / 2.0);
    m_points[0] = center;
    m_points[1] = center + shift;

    cv::undistortPoints(m_points, m_undistorted, camera_matrix, distortion);

    output.value = flow{m_undistorted[1] - m_undistorted[0], shift};
    output.detected = 1;
    output.tracked = 1;
    output.inliers = 1;
    output.quality = response;

    return output;
}

}  // namespace clover2_optical_flow::estimator
