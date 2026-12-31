#pragma once

// ROS2
#include <rclcpp/duration.hpp>
#include <rclcpp/time.hpp>

// OpenCV
#include <opencv2/core.hpp>

// STL
#include <optional>

namespace clover2_camera_utils {

class frame_reference {
public:
    void store(const cv::Mat& image, const rclcpp::Time& stamp);
    void reset();

    const cv::Mat& image() const { return m_image; }
    const rclcpp::Time& stamp() const { return m_stamp; }

    // Returns a positive interval only for timestamps on the same clock.
    std::optional<rclcpp::Duration> interval(const rclcpp::Time& current) const;

private:
    cv::Mat m_image;
    rclcpp::Time m_stamp{0, 0, RCL_ROS_TIME};
};

}  // namespace clover2_camera_utils
