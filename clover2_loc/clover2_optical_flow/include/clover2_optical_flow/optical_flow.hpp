#pragma once

// clover2
#include <clover2_common/node.hpp>
#include <clover2_optical_flow/detail/frame.hpp>
#include <clover2_optical_flow/estimator/base.hpp>

// ROS2
#include <rclcpp/rclcpp.hpp>
#include <tf2_ros/buffer.h>
#include <tf2_ros/transform_listener.h>

// msgs
#include <geometry_msgs/msg/vector3_stamped.hpp>
#include <image_geometry/pinhole_camera_model.hpp>
#include <image_transport/camera_subscriber.hpp>
#include <mavros_msgs/msg/optical_flow_rad.hpp>
#include <sensor_msgs/msg/camera_info.hpp>
#include <sensor_msgs/msg/image.hpp>

// OpenCV
#include <opencv2/core.hpp>

// STL
#include <memory>
#include <mutex>
#include <string>

namespace clover2_optical_flow {

class optical_flow : public clover2_common::node {
public:
    explicit optical_flow(
        const rclcpp::NodeOptions& options = rclcpp::NodeOptions());

private:
    void reset_estimator();
    void flow_callback(
        const sensor_msgs::msg::Image::ConstSharedPtr& msg,
        const sensor_msgs::msg::CameraInfo::ConstSharedPtr& camera_info);
    void publish_debug(const sensor_msgs::msg::Image::ConstSharedPtr& source,
                       const cv::Mat& image, const estimator::result& result,
                       const cv::Point2d& pixel_flow);
    geometry_msgs::msg::Vector3Stamped calc_flow_gyro(
        const std::string& frame_id, const rclcpp::Time& prev,
        const rclcpp::Time& curr);

    int m_roi_px{384};
    std::string m_estimator_id{"lk"};
    double m_max_interval{0.1};
    bool m_calc_flow_gyro{false};
    std::string m_fcu_frame_id{"base_link"};
    std::string m_local_frame_id{"map"};
    estimator::base::unique_ptr m_estimator;

    std::mutex m_state_mtx;
    sensor_msgs::msg::CameraInfo::ConstSharedPtr m_camera_info;
    image_geometry::PinholeCameraModel m_camera_model;
    detail::frame_reference m_reference;

    std::unique_ptr<tf2_ros::Buffer> m_tf_buffer;
    std::unique_ptr<tf2_ros::TransformListener> m_tf_listener;

    rclcpp::Publisher<mavros_msgs::msg::OpticalFlowRad>::SharedPtr m_flow_pub;
    rclcpp::Publisher<sensor_msgs::msg::Image>::SharedPtr m_debug_pub;
    image_transport::CameraSubscriber m_camera_sub;
};

}  // namespace clover2_optical_flow
