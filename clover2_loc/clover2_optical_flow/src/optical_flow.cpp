// clover2
#include <clover2_optical_flow/diagnostics/flow_task.hpp>
#include <clover2_optical_flow/estimator/factory.hpp>
#include <clover2_optical_flow/optical_flow.hpp>

// libs
#include <cv_bridge/cv_bridge.hpp>
#include <image_transport/image_transport.hpp>
#include <sensor_msgs/image_encodings.hpp>

// TF2
#include <tf2/LinearMath/Quaternion.hpp>
#include <tf2/exceptions.h>
#include <tf2_geometry_msgs/tf2_geometry_msgs.hpp>

// STL
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <exception>
#include <string>

namespace {
constexpr static const double k_debug_scale = 5.0;
}

namespace clover2_optical_flow {

optical_flow::optical_flow(const rclcpp::NodeOptions& options)
    : clover2_common::node("optical_flow", options) {
    auto diagnostics = get_node_diagnostics_interface();
    diagnostics->add<diagnostics::flow_task>();
    diagnostics->get<diagnostics::flow_task>().set_clock(get_clock());

    declare_and_watch_parameter<int>(  //
        "roi", m_roi_px,               //
        [this](const rclcpp::Parameter& p) {
            std::lock_guard<std::mutex> guard(m_state_mtx);
            m_roi_px = p.as_int();
            m_reference.reset();
        });

    declare_and_watch_parameter<std::string>(
        "estimator", m_estimator_id,  //
        [this](const rclcpp::Parameter& p) {
            m_estimator_id = p.as_string();
            if (m_estimator) {
                reset_estimator();
            }
        });

    declare_and_watch_parameter<double>(  //
        "max_interval", m_max_interval,
        [this](const rclcpp::Parameter& p) {  //
            m_max_interval = p.as_double();
        });

    declare_and_watch_parameter<bool>(  //
        "calc_flow_gyro", m_calc_flow_gyro,
        [this](const rclcpp::Parameter& p) {  //
            m_calc_flow_gyro = p.as_bool();
        });

    declare_and_watch_parameter<std::string>(
        "tf.local_frame", m_local_frame_id,  //
        [this](const rclcpp::Parameter& p) {
            m_local_frame_id = p.as_string();
        });

    declare_and_watch_parameter<std::string>(
        "tf.robot_frame", m_fcu_frame_id,
        [this](const rclcpp::Parameter& p) {  //
            m_fcu_frame_id = p.as_string();
        });

    reset_estimator();

    m_tf_buffer = std::make_unique<tf2_ros::Buffer>(get_clock());
    m_tf_listener = std::make_unique<tf2_ros::TransformListener>(*m_tf_buffer);

    m_flow_pub = create_publisher<mavros_msgs::msg::OpticalFlowRad>(
        "mavros/px4flow/raw/send", rclcpp::SystemDefaultsQoS());
    m_debug_pub =
        create_publisher<sensor_msgs::msg::Image>("~/debug", rclcpp::QoS(1));

    const auto camera_qos = rclcpp::QoS(1).best_effort().durability_volatile();
    m_camera_sub = image_transport::create_camera_subscription(
        this, "~/input/image_raw",
        [this](
            const sensor_msgs::msg::Image::ConstSharedPtr& image,
            const sensor_msgs::msg::CameraInfo::ConstSharedPtr& camera_info) {
            flow_callback(image, camera_info);
        },
        "raw", camera_qos.get_rmw_qos_profile());

    RCLCPP_INFO(get_logger(), "Optical flow started");
}

void optical_flow::reset_estimator() {
    m_estimator = estimator::factory::instance().create(m_estimator_id, *this);
}

void optical_flow::flow_callback(
    const sensor_msgs::msg::Image::ConstSharedPtr& msg,
    const sensor_msgs::msg::CameraInfo::ConstSharedPtr& camera_info) {
    std::lock_guard<std::mutex> guard(m_state_mtx);
    if (!detail::valid_frame_geometry(*msg, *camera_info)) {
        m_reference.reset();
        RCLCPP_WARN_THROTTLE(get_logger(), *get_clock(), 2000,
                             "Invalid image or incompatible CameraInfo");
        return;
    }

    if (!m_camera_info ||
        !detail::same_camera_geometry(*m_camera_info, *camera_info)) {
        m_reference.reset();
        m_camera_model.fromCameraInfo(camera_info);
        m_camera_info = camera_info;
    }

    cv_bridge::CvImageConstPtr cv_image;
    try {
        cv_image = cv_bridge::toCvShare(msg, "mono8");
    } catch (const std::exception& e) {
        m_reference.reset();
        RCLCPP_ERROR_THROTTLE(get_logger(), *get_clock(), 1000,
                              "Cannot convert camera image: %s", e.what());
        return;
    }

    const cv::Mat& full_image = cv_image->image;
    if (full_image.empty() || full_image.type() != CV_8UC1 ||
        static_cast<std::uint32_t>(full_image.cols) != msg->width ||
        static_cast<std::uint32_t>(full_image.rows) != msg->height) {
        m_reference.reset();
        RCLCPP_WARN_THROTTLE(get_logger(), *get_clock(), 2000,
                             "Invalid converted camera image");
        return;
    }

    const int size =
        m_roi_px > 0 ? std::min({m_roi_px, full_image.rows, full_image.cols})
                     : std::min(full_image.rows, full_image.cols);
    const cv::Rect roi((full_image.cols - size) / 2,
                       (full_image.rows - size) / 2, size, size);
    const cv::Mat image = full_image(roi);
    const cv::Point2d roi_offset(roi.x, roi.y);
    const rclcpp::Time current_stamp(msg->header.stamp);

    if (m_reference.image().size() != image.size()) {
        m_reference.store(image, current_stamp);
        return;
    }
    const auto integration_time_us =
        m_reference.integration_time_us(current_stamp, m_max_interval);
    if (!integration_time_us) {
        m_reference.store(image, current_stamp);
        return;
    }

    try {
        const estimator::result result =
            m_estimator->estimate(m_reference.image(), image, roi_offset,
                                  m_camera_model.intrinsicMatrix(),
                                  m_camera_model.distortionCoeffs());
        publish_debug(msg, image, result,
                      result.value ? result.value->pixels : cv::Point2d());

        if (result.value) {
            const auto& flow = *result.value;
            geometry_msgs::msg::Vector3Stamped flow_camera;
            geometry_msgs::msg::Vector3Stamped flow_fcu;
            flow_camera.header = msg->header;
            flow_camera.vector.x = flow.normalized.y;
            flow_camera.vector.y = -flow.normalized.x;

            try {
                m_tf_buffer->transform(flow_camera, flow_fcu, m_fcu_frame_id,
                                       std::chrono::milliseconds(20));
            } catch (const tf2::TransformException& e) {
                get_node_diagnostics_interface()
                    ->get<diagnostics::flow_task>()
                    .update_required_tf(false);
                RCLCPP_WARN_THROTTLE(get_logger(), *get_clock(), 1000,
                                     "Cannot transform flow to FCU: %s",
                                     e.what());
                m_reference.store(image, current_stamp);
                return;
            }

            get_node_diagnostics_interface()
                ->get<diagnostics::flow_task>()
                .update_required_tf(true);

            if (std::isfinite(flow_fcu.vector.x) &&
                std::isfinite(flow_fcu.vector.y)) {
                mavros_msgs::msg::OpticalFlowRad flow_msg;
                flow_msg.header = msg->header;
                flow_msg.integration_time_us = *integration_time_us;
                flow_msg.time_delta_distance_us = 0;
                flow_msg.integrated_x = flow_fcu.vector.x;
                flow_msg.integrated_y = flow_fcu.vector.y;
                flow_msg.integrated_xgyro = NAN;
                flow_msg.integrated_ygyro = NAN;
                flow_msg.integrated_zgyro = NAN;
                flow_msg.distance = -1.0;
                flow_msg.temperature = 0;
                flow_msg.quality = static_cast<std::uint8_t>(
                    std::lround(std::clamp(result.quality, 0.0, 1.0) * 255.0));

                if (m_calc_flow_gyro) {
                    try {
                        auto flow_gyro_camera =
                            calc_flow_gyro(msg->header.frame_id,
                                           m_reference.stamp(), current_stamp);
                        geometry_msgs::msg::Vector3Stamped flow_gyro_fcu;
                        m_tf_buffer->transform(flow_gyro_camera, flow_gyro_fcu,
                                               m_fcu_frame_id);
                        flow_msg.integrated_xgyro = flow_gyro_fcu.vector.x;
                        flow_msg.integrated_ygyro = flow_gyro_fcu.vector.y;
                        flow_msg.integrated_zgyro = flow_gyro_fcu.vector.z;
                    } catch (const tf2::TransformException&) {
                        // Keep the configured defaults when gyro TF is
                        // unavailable.
                    }
                }

                m_flow_pub->publish(flow_msg);
                get_node_diagnostics_interface()
                    ->get<diagnostics::flow_task>()
                    .update_flow(msg->header.stamp, result.quality);
            }
        }
    } catch (const cv::Exception& e) {
        RCLCPP_WARN_THROTTLE(get_logger(), *get_clock(), 1000,
                             "Optical flow frame rejected: %s", e.what());
    }

    m_reference.store(image, current_stamp);
}

void optical_flow::publish_debug(
    const sensor_msgs::msg::Image::ConstSharedPtr& source, const cv::Mat& image,
    const estimator::result& result, const cv::Point2d& pixel_flow) {
    if (m_debug_pub->get_subscription_count() == 0) {
        return;
    }

    cv::Mat debug;
    cv::cvtColor(image, debug, cv::COLOR_GRAY2BGR);
    const cv::Point center(debug.cols / 2, debug.rows / 2);
    const cv::Point end(center.x + cvRound(pixel_flow.x * k_debug_scale),
                        center.y + cvRound(pixel_flow.y * k_debug_scale));
    const cv::Scalar color(0, 220, 255);
    cv::arrowedLine(debug, center, end, color, 2, cv::LINE_AA, 0, 0.2);

    const cv::String lines[] = {
        cv::format("Flow inliers/good/detected: %d/%d/%d",
                   static_cast<int>(result.inliers),
                   static_cast<int>(result.tracked),
                   static_cast<int>(result.detected)),
        cv::format("quality: %.3f", result.quality),
        cv::format("median flow: %.2f, %.2f px", pixel_flow.x, pixel_flow.y),
    };

    for (size_t i = 0; i < std::size(lines); ++i) {
        cv::putText(debug, lines[i], cv::Point(6, 18 + 20 * i),
                    cv::FONT_HERSHEY_SIMPLEX, 0.45, color, 1, cv::LINE_AA);
    }

    cv_bridge::CvImage output(source->header,
                              sensor_msgs::image_encodings::BGR8, debug);
    m_debug_pub->publish(*output.toImageMsg());
}

geometry_msgs::msg::Vector3Stamped optical_flow::calc_flow_gyro(
    const std::string& frame_id, const rclcpp::Time& prev,
    const rclcpp::Time& curr) {
    const auto prev_tf =
        m_tf_buffer->lookupTransform(frame_id, m_local_frame_id, prev);
    const auto curr_tf = m_tf_buffer->lookupTransform(
        frame_id, m_local_frame_id, curr, rclcpp::Duration::from_seconds(0.1));

    tf2::Quaternion prev_rot;
    tf2::Quaternion curr_rot;
    tf2::fromMsg(prev_tf.transform.rotation, prev_rot);
    tf2::fromMsg(curr_tf.transform.rotation, curr_rot);

    geometry_msgs::msg::Vector3Stamped flow;
    flow.header.frame_id = frame_id;
    flow.header.stamp = curr;

    const auto diff = ((curr_rot - prev_rot) * prev_rot.inverse()) * 2.0;
    flow.vector.x = -diff.x();
    flow.vector.y = -diff.y();
    flow.vector.z = -diff.z();
    return flow;
}

}  // namespace clover2_optical_flow

#include <rclcpp_components/register_node_macro.hpp>

RCLCPP_COMPONENTS_REGISTER_NODE(clover2_optical_flow::optical_flow)
