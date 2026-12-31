// clover2
#include <clover2_optical_flow/estimator/phase.hpp>

// OpenCV
#include <opencv2/imgproc.hpp>

namespace clover2_optical_flow::estimator {

phase::config phase::config::declare_parameters(base::required_interfaces) {
    return {};
}

phase::phase(base::required_interfaces, config) {}

cv::Mat phase::prepare_frame(const cv::Mat& raw, const cv::Rect& roi,
                             camera_geometry& camera) {
    camera.rectify_roi(raw, m_rectified, roi);
    return m_rectified;
}

result phase::estimate(const cv::Mat& first, const cv::Mat& second,
                       const cv::Rect& roi, const camera_geometry& camera) {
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

    const cv::Point2d center(roi.x + roi.width / 2.0, roi.y + roi.height / 2.0);
    output.value = flow{camera.normalize_rectified_shift(center, shift), shift};
    output.quality = response;

    return output;
}

}  // namespace clover2_optical_flow::estimator
