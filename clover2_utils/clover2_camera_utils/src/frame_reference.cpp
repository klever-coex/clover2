// clover2
#include <clover2_camera_utils/frame_reference.hpp>

namespace clover2_camera_utils {

void frame_reference::store(const cv::Mat& image, const rclcpp::Time& stamp) {
    // The current ROI may refer to a cv_bridge shared ROS image buffer.
    image.copyTo(m_image);
    m_stamp = stamp;
}

void frame_reference::reset() { m_image.release(); }

std::optional<rclcpp::Duration> frame_reference::interval(
    const rclcpp::Time& current) const {
    if (m_image.empty() ||
        current.get_clock_type() != m_stamp.get_clock_type() ||
        current <= m_stamp) {
        return std::nullopt;
    }

    return current - m_stamp;
}

}  // namespace clover2_camera_utils
