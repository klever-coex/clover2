#pragma once

// clover2
#include <clover2_camera_utils/camera_geometry.hpp>
#include <clover2_optical_flow/detail/parameter.hpp>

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
    using camera_geometry = clover2_camera_utils::camera_geometry;
    using required_interfaces = detail::parameter_interfaces;

    using unique_ptr = std::unique_ptr<base>;

    virtual ~base() = default;

    virtual cv::Mat prepare_frame(const cv::Mat& raw, const cv::Rect& roi,
                                  camera_geometry&) {
        return raw(roi);
    }

    virtual result estimate(const cv::Mat& first, const cv::Mat& second,
                            const cv::Rect& roi,
                            const camera_geometry& camera) = 0;
};

}  // namespace clover2_optical_flow::estimator
