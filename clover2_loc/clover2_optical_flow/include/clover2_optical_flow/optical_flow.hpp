#pragma once

// clover2
#include <clover2_camera_utils/camera_geometry.hpp>
#include <clover2_camera_utils/frame_reference.hpp>
#include <clover2_common/lifecycle_node.hpp>
#include <clover2_optical_flow/diagnostics/statistics.hpp>
#include <clover2_optical_flow/estimator/base.hpp>

// ROS2
#include <rclcpp/rclcpp.hpp>
#include <tf2_ros/buffer.h>
#include <tf2_ros/transform_listener.h>

// msgs
#include <geometry_msgs/msg/vector3_stamped.hpp>
#include <mavros_msgs/msg/optical_flow_rad.hpp>
#include <sensor_msgs/msg/camera_info.hpp>
#include <sensor_msgs/msg/image.hpp>
#include <std_msgs/msg/header.hpp>

// OpenCV
#include <opencv2/core.hpp>

// STL
#include <cstddef>
#include <cstdint>
#include <memory>
#include <mutex>
#include <optional>
#include <string>

namespace clover2_optical_flow {

class optical_flow : public clover2_common::lifecycle_node {
public:
    explicit optical_flow(
        const rclcpp::NodeOptions& options = rclcpp::NodeOptions());

private:
    using State = rclcpp_lifecycle::State;

    CallbackReturn on_configure(const State& state) override;
    CallbackReturn on_activate(const State& state) override;
    CallbackReturn on_deactivate(const State& state) override;
    CallbackReturn on_cleanup(const State& state) override;
    CallbackReturn on_shutdown(const State& state) override;
    CallbackReturn on_error(const State& state) override;

    void stop_processing();
    void release_resources();

    void camera_info_callback(
        const sensor_msgs::msg::CameraInfo::ConstSharedPtr& info);
    void flow_callback(const sensor_msgs::msg::Image::ConstSharedPtr& msg);
    void process_pair(const std_msgs::msg::Header& header, const cv::Mat& image,
                      const cv::Rect& roi);
    void publish_flow(const std_msgs::msg::Header& header,
                      const estimator::result& result,
                      std::uint32_t integration_time_us);
    void publish_debug(const std_msgs::msg::Header& header,
                       const cv::Mat& image, const estimator::result& result);
    geometry_msgs::msg::Vector3Stamped calc_flow_gyro(
        const std::string& frame_id, const rclcpp::Time& prev,
        const rclcpp::Time& curr);

    void diagnose_input(diagnostics::status& stat);
    void diagnose_output(diagnostics::status& stat);
    void reject_input(const char* reason);
    void reject_output(const char* reason);

    int m_roi_px{384};
    double m_max_interval{0.1};
    bool m_calc_flow_gyro{false};
    std::string m_fcu_frame_id{"base_link"};
    std::string m_local_frame_id{"map"};
    estimator::base::unique_ptr m_estimator;

    sensor_msgs::msg::CameraInfo::ConstSharedPtr m_camera_info;
    std::optional<clover2_camera_utils::camera_geometry> m_camera;
    clover2_camera_utils::frame_reference m_reference;

    std::unique_ptr<tf2_ros::Buffer> m_tf_buffer;
    std::unique_ptr<tf2_ros::TransformListener> m_tf_listener;

    rclcpp_lifecycle::LifecyclePublisher<
        mavros_msgs::msg::OpticalFlowRad>::SharedPtr m_flow_pub;
    rclcpp_lifecycle::LifecyclePublisher<sensor_msgs::msg::Image>::SharedPtr
        m_debug_pub;

    rclcpp::Subscription<sensor_msgs::msg::CameraInfo>::SharedPtr
        m_camera_info_sub;
    rclcpp::Subscription<sensor_msgs::msg::Image>::SharedPtr m_image_sub;

    struct input_stats {
        diagnostics::activity images;
        std::uint32_t width{0};
        std::uint32_t height{0};
        int roi{0};
        std::optional<std::string> model;
        bool invalid_calibration{false};
        const char* error{nullptr};
        size_t rejected{0};
    };

    struct output_stats {
        diagnostics::activity published;
        double quality{0.0};
        double quality_sum{0.0};
        double quality_min{1.0};
        size_t rejected{0};
        size_t interval_errors{0};
        size_t tf_errors{0};
        size_t gyro_errors{0};
        std::optional<bool> tf_ok;
        const char* error{nullptr};
    };

    std::mutex m_stats_mutex;
    input_stats m_input;
    output_stats m_output;
    diagnostics::diagnostic_handle m_input_diagnostics;
    diagnostics::diagnostic_handle m_output_diagnostics;
};

}  // namespace clover2_optical_flow
