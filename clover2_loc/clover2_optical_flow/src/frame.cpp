// clover2
#include <clover2_optical_flow/detail/frame.hpp>

// ROS2
#include <sensor_msgs/distortion_models.hpp>

// STL
#include <algorithm>
#include <cmath>
#include <limits>

namespace clover2_optical_flow::detail {

bool valid_frame_geometry(const sensor_msgs::msg::Image& image,
                          const sensor_msgs::msg::CameraInfo& info) {
    constexpr auto max_dimension = std::numeric_limits<int>::max();
    if (image.width == 0 || image.height == 0 || info.width == 0 ||
        info.height == 0 || image.width > max_dimension ||
        image.height > max_dimension || info.width > max_dimension ||
        info.height > max_dimension || image.header.frame_id.empty() ||
        image.header.frame_id != info.header.frame_id ||
        image.header.stamp != info.header.stamp || image.header.stamp.sec < 0 ||
        image.header.stamp.nanosec >= 1000000000U) {
        return false;
    }

    const auto finite = [](const auto& values) {
        return std::all_of(values.begin(), values.end(),
                           [](double value) { return std::isfinite(value); });
    };
    if (!finite(info.k) || !finite(info.d) || !finite(info.r) ||
        !finite(info.p) || info.k[0] <= 0.0 || info.k[4] <= 0.0) {
        return false;
    }

    // Both estimators use cv::undistortPoints, not the fisheye model.
    const auto& model = info.distortion_model;
    const auto count = info.d.size();
    if (!((model.empty() && count == 0) ||
          (model == sensor_msgs::distortion_models::PLUMB_BOB &&
           (count == 0 || count == 4 || count == 5)) ||
          (model == sensor_msgs::distortion_models::RATIONAL_POLYNOMIAL &&
           (count == 0 || count == 8)))) {
        return false;
    }

    const auto& roi = info.roi;
    const bool full_roi = roi.x_offset == 0 && roi.y_offset == 0 &&
                          roi.width == 0 && roi.height == 0;
    const auto width = full_roi ? info.width : roi.width;
    const auto height = full_roi ? info.height : roi.height;
    if (roi.x_offset > info.width || roi.y_offset > info.height ||
        width > info.width - roi.x_offset ||
        height > info.height - roi.y_offset) {
        return false;
    }

    // CameraInfo describes the unbinned calibration and sensor ROI. The
    // incoming raw image dimensions include both ROI and binning.
    return image.width == width / std::max(1U, info.binning_x) &&
           image.height == height / std::max(1U, info.binning_y);
}

bool same_camera_geometry(const sensor_msgs::msg::CameraInfo& lhs,
                          const sensor_msgs::msg::CameraInfo& rhs) {
    return lhs.header.frame_id == rhs.header.frame_id &&
           lhs.width == rhs.width && lhs.height == rhs.height &&
           lhs.distortion_model == rhs.distortion_model && lhs.k == rhs.k &&
           lhs.d == rhs.d && lhs.r == rhs.r && lhs.p == rhs.p &&
           lhs.binning_x == rhs.binning_x && lhs.binning_y == rhs.binning_y &&
           lhs.roi == rhs.roi;
}

void frame_reference::store(const cv::Mat& image, const rclcpp::Time& stamp) {
    // The current ROI may refer to a cv_bridge shared ROS image buffer.
    image.copyTo(m_image);
    m_stamp = stamp;
}

void frame_reference::reset() { m_image.release(); }

std::optional<std::uint32_t> frame_reference::integration_time_us(
    const rclcpp::Time& current, double max_interval) const {
    if (m_image.empty() || !std::isfinite(max_interval) ||
        current.get_clock_type() != m_stamp.get_clock_type()) {
        return std::nullopt;
    }

    const auto dt = current - m_stamp;
    const auto ns = dt.nanoseconds();
    if (ns <= 0 || dt.seconds() > max_interval) {
        return std::nullopt;
    }

    const auto us = ns / 1000 + (ns % 1000 >= 500);
    if (us == 0 || us > std::numeric_limits<std::uint32_t>::max()) {
        return std::nullopt;
    }
    return static_cast<std::uint32_t>(us);
}

}  // namespace clover2_optical_flow::detail
