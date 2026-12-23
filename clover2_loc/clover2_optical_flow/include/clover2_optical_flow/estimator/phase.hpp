#pragma once

// clover2
#include <clover2_optical_flow/estimator/base.hpp>

// OpenCV
#include <opencv2/core.hpp>

// STL
#include <vector>

namespace clover2_optical_flow::estimator {

class phase final : public base {
public:
    static constexpr const char* name = "phase";

    struct config {
        static config declare_parameters(base::required_interfaces interfaces);
        static void undeclare_parameters(base::required_interfaces interfaces);
    };

    explicit phase(base::required_interfaces interfaces, config cfg);

    result estimate(const cv::Mat& first, const cv::Mat& second,
                    const cv::Point2d& roi_offset, cv::InputArray camera_matrix,
                    cv::InputArray distortion) override;

private:
    cv::Mat m_first;
    cv::Mat m_second;
    cv::Mat m_hann;
    std::vector<cv::Point2d> m_points;
    std::vector<cv::Point2d> m_undistorted;
};

}  // namespace clover2_optical_flow::estimator
