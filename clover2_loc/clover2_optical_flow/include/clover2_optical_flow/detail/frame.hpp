#pragma once

// ROS2
#include <rclcpp/time.hpp>

// msgs
#include <sensor_msgs/msg/camera_info.hpp>
#include <sensor_msgs/msg/image.hpp>

// OpenCV
#include <opencv2/core.hpp>

// STL
#include <cstdint>
#include <optional>

namespace clover2_optical_flow::detail {

bool valid_frame_geometry(const sensor_msgs::msg::Image& image,
                          const sensor_msgs::msg::CameraInfo& info);

bool same_camera_geometry(const sensor_msgs::msg::CameraInfo& lhs,
                          const sensor_msgs::msg::CameraInfo& rhs);

class frame_reference {
public:
    void store(const cv::Mat& image, const rclcpp::Time& stamp);
    void reset();

    const cv::Mat& image() const { return m_image; }
    const rclcpp::Time& stamp() const { return m_stamp; }

    std::optional<std::uint32_t> integration_time_us(
        const rclcpp::Time& current, double max_interval) const;

private:
    cv::Mat m_image;
    rclcpp::Time m_stamp{0, 0, RCL_ROS_TIME};
};

}  // namespace clover2_optical_flow::detail
