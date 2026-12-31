#pragma once

// clover2
#include <clover2_optical_flow/estimator/base.hpp>

// OpenCV
#include <opencv2/core.hpp>

namespace clover2_optical_flow::estimator {

class phase final : public base {
public:
    static constexpr const char* name = "phase";

    struct config {
        static config declare_parameters(base::required_interfaces interfaces);
    };

    explicit phase(base::required_interfaces interfaces, config cfg);

    cv::Mat prepare_frame(const cv::Mat& raw, const cv::Rect& roi,
                          camera_geometry& camera) override;

    result estimate(const cv::Mat& first, const cv::Mat& second,
                    const cv::Rect& roi,
                    const camera_geometry& camera) override;

private:
    cv::Mat m_rectified;
    cv::Mat m_first;
    cv::Mat m_second;
    cv::Mat m_hann;
};

}  // namespace clover2_optical_flow::estimator
