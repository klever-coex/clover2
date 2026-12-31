#pragma once

// clover2
#include <clover2_optical_flow/detail/parameter.hpp>

// OpenCV
#include <opencv2/core.hpp>

// STL
#include <cstddef>
#include <memory>
#include <vector>

namespace clover2_optical_flow::feature_detector {

class base {
public:
    using required_interfaces = detail::parameter_interfaces;

    using unique_ptr = std::unique_ptr<base>;

    virtual ~base() = default;

    virtual size_t max_points() const = 0;
    virtual void detect(const cv::Mat& image,
                        std::vector<cv::Point2f>& points) = 0;
};

}  // namespace clover2_optical_flow::feature_detector
