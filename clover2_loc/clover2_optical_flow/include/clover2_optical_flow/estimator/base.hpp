#pragma once

// clover2
#include <clover2_common/node_context.hpp>

// OpenCV
#include <opencv2/core.hpp>

// STL
#include <cstddef>
#include <memory>
#include <optional>

namespace clover2_optical_flow::estimator {

struct flow {
    cv::Point2d normalized;
    cv::Point2d pixels;
};

struct result {
    std::optional<flow> value;
    size_t detected{0};
    size_t tracked{0};
    size_t inliers{0};
    double quality{0.0};
};

class base {
public:
    using required_interfaces = rclcpp::node_interfaces::NodeInterfaces<
        rclcpp::node_interfaces::NodeParametersInterface>;

    using unique_ptr = std::unique_ptr<base>;

    virtual ~base() = default;

    virtual result estimate(const cv::Mat& first, const cv::Mat& second,
                            const cv::Point2d& roi_offset,
                            cv::InputArray camera_matrix,
                            cv::InputArray distortion) = 0;
};

}  // namespace clover2_optical_flow::estimator
