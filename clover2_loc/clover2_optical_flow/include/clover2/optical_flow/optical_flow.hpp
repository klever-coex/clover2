#pragma once

#include <clover2_common/node.hpp>

#include <clover2/optical_flow/lk.hpp>
#include <geometry_msgs/msg/vector3_stamped.hpp>
#include <image_geometry/pinhole_camera_model.hpp>
#include <mavros_msgs/msg/optical_flow_rad.hpp>
#include <opencv2/core.hpp>
#include <rclcpp/rclcpp.hpp>
#include <sensor_msgs/msg/camera_info.hpp>
#include <sensor_msgs/msg/image.hpp>
#include <tf2_ros/buffer.h>
#include <tf2_ros/transform_listener.h>

#include <limits>
#include <memory>
#include <mutex>
#include <string>

namespace clover2::optical_flow {

class optical_flow : public clover2_common::node {
public:
    explicit optical_flow(
        const rclcpp::NodeOptions& options = rclcpp::NodeOptions());

private:
    void camera_info_callback(
        const sensor_msgs::msg::CameraInfo::ConstSharedPtr& msg);
    void flow_callback(const sensor_msgs::msg::Image::ConstSharedPtr& msg);
    void publish_debug(const sensor_msgs::msg::Image::ConstSharedPtr& source,
                       const cv::Mat& image, const lk_result& result,
                       const cv::Point2d& pixel_flow);
    void store_frame(const cv::Mat& image, const rclcpp::Time& stamp);
    geometry_msgs::msg::Vector3Stamped calc_flow_gyro(
        const std::string& frame_id, const rclcpp::Time& prev,
        const rclcpp::Time& curr);

    int m_roi_px{256};
    int m_max_corners{150};
    double m_max_interval{0.1};
    double m_fb_threshold{1.5};
    double m_ransac_threshold{1.5};
    double m_debug_scale{5.0};
    bool m_calc_flow_gyro{false};
    double m_flow_gyro_default{std::numeric_limits<double>::quiet_NaN()};
    std::string m_fcu_frame_id{"base_link"};
    std::string m_local_frame_id{"map"};

    std::mutex m_camera_info_mtx;
    image_geometry::PinholeCameraModel m_camera_model;
    cv::Size m_camera_size;

    rclcpp::Time m_prev_stamp;
    cv::Mat m_prev;

    std::unique_ptr<tf2_ros::Buffer> m_tf_buffer;
    std::unique_ptr<tf2_ros::TransformListener> m_tf_listener;

    rclcpp::Publisher<mavros_msgs::msg::OpticalFlowRad>::SharedPtr m_flow_pub;
    rclcpp::Publisher<sensor_msgs::msg::Image>::SharedPtr m_debug_pub;
    rclcpp::Subscription<sensor_msgs::msg::CameraInfo>::SharedPtr
        m_camera_info_sub;
    rclcpp::Subscription<sensor_msgs::msg::Image>::SharedPtr m_image_sub;
};

}  // namespace clover2::optical_flow
