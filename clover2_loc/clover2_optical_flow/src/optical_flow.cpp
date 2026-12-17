#include <clover2/optical_flow/diagnostics/flow_task.hpp>
#include <clover2/optical_flow/optical_flow.hpp>
#include <cv_bridge/cv_bridge.hpp>
#include <sensor_msgs/image_encodings.hpp>
#include <tf2/LinearMath/Quaternion.hpp>
#include <tf2/exceptions.h>
#include <tf2_geometry_msgs/tf2_geometry_msgs.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <string>

namespace clover2::optical_flow {

optical_flow::optical_flow(const rclcpp::NodeOptions& options)
    : clover2_common::node("optical_flow", options)
    , m_prev_stamp(0) {
    auto diagnostics = get_node_diagnostics_interface();
    diagnostics->add<diagnostics::flow_task>();
    diagnostics->get<diagnostics::flow_task>().set_clock(get_clock());

    declare_and_watch_parameter<int>(
        "roi", m_roi_px,
        [this](const rclcpp::Parameter& p) {
            m_roi_px = p.as_int();
            m_prev.release();
        },
        "Centered square ROI size in pixels; non-positive uses the largest "
        "square");
    declare_and_watch_parameter<int>(
        "max_corners", m_max_corners,
        [this](const rclcpp::Parameter& p) { m_max_corners = p.as_int(); },
        "Maximum number of Shi-Tomasi corners");
    declare_and_watch_parameter<double>(
        "max_interval", m_max_interval,
        [this](const rclcpp::Parameter& p) { m_max_interval = p.as_double(); },
        "Maximum interval between frames in seconds");
    declare_and_watch_parameter<double>(
        "fb_threshold", m_fb_threshold,
        [this](const rclcpp::Parameter& p) { m_fb_threshold = p.as_double(); },
        "Maximum forward/backward tracking error in pixels");
    declare_and_watch_parameter<double>(
        "ransac_threshold", m_ransac_threshold,
        [this](const rclcpp::Parameter& p) {
            m_ransac_threshold = p.as_double();
        },
        "Homography RANSAC reprojection threshold in pixels");
    declare_and_watch_parameter<double>(
        "debug_scale", m_debug_scale,
        [this](const rclcpp::Parameter& p) { m_debug_scale = p.as_double(); },
        "Scale of the flow arrow in the debug image");
    declare_and_watch_parameter<bool>(
        "calc_flow_gyro", m_calc_flow_gyro,
        [this](const rclcpp::Parameter& p) { m_calc_flow_gyro = p.as_bool(); },
        "Calculate flow gyro from TF transforms");
    declare_and_watch_parameter<double>(
        "flow_gyro_default", m_flow_gyro_default,
        [this](const rclcpp::Parameter& p) {
            m_flow_gyro_default = p.as_double();
        },
        "Default flow gyro value");

    m_roi_px = get_parameter("roi").as_int();
    m_max_corners = get_parameter("max_corners").as_int();
    m_max_interval = get_parameter("max_interval").as_double();
    m_fb_threshold = get_parameter("fb_threshold").as_double();
    m_ransac_threshold = get_parameter("ransac_threshold").as_double();
    m_debug_scale = get_parameter("debug_scale").as_double();
    m_calc_flow_gyro = get_parameter("calc_flow_gyro").as_bool();
    m_flow_gyro_default = get_parameter("flow_gyro_default").as_double();

    m_local_frame_id = declare_parameter<std::string>(
        "mavros.local_position.tf.frame_id", m_local_frame_id);
    m_fcu_frame_id = declare_parameter<std::string>(
        "mavros.local_position.tf.child_frame_id", m_fcu_frame_id);
    const auto flow_topic =
        declare_parameter<std::string>("flow_topic", "mavros/px4flow/raw/send");

    m_tf_buffer = std::make_unique<tf2_ros::Buffer>(get_clock());
    m_tf_listener = std::make_unique<tf2_ros::TransformListener>(*m_tf_buffer);

    m_flow_pub = create_publisher<mavros_msgs::msg::OpticalFlowRad>(
        flow_topic, rclcpp::SystemDefaultsQoS());
    m_debug_pub =
        create_publisher<sensor_msgs::msg::Image>("~/debug", rclcpp::QoS(1));

    const auto camera_qos = rclcpp::QoS(1).best_effort().durability_volatile();
    m_camera_info_sub = create_subscription<sensor_msgs::msg::CameraInfo>(
        "~/input/camera_info", camera_qos,
        std::bind(&optical_flow::camera_info_callback, this,
                  std::placeholders::_1));
    m_image_sub = create_subscription<sensor_msgs::msg::Image>(
        "~/input/image_raw", camera_qos,
        std::bind(&optical_flow::flow_callback, this, std::placeholders::_1));

    RCLCPP_INFO(get_logger(), "Lucas-Kanade optical flow started");
}

void optical_flow::camera_info_callback(
    const sensor_msgs::msg::CameraInfo::ConstSharedPtr& msg) {
    std::lock_guard<std::mutex> guard(m_camera_info_mtx);
    if (msg->width == 0 || msg->height == 0 || msg->k[0] <= 0 ||
        msg->k[4] <= 0) {
        RCLCPP_WARN_THROTTLE(get_logger(), *get_clock(), 2000,
                             "Invalid CameraInfo");
        return;
    }

    const cv::Size size(msg->width, msg->height);
    if (size != m_camera_size) {
        m_prev.release();
    }
    m_camera_size = size;
    m_camera_model.fromCameraInfo(msg);
}

void optical_flow::flow_callback(
    const sensor_msgs::msg::Image::ConstSharedPtr& msg) {
    std::lock_guard<std::mutex> camera_info_guard(m_camera_info_mtx);
    if (!m_camera_model.initialized()) {
        RCLCPP_WARN_THROTTLE(get_logger(), *get_clock(), 2000,
                             "Waiting for CameraInfo");
        return;
    }

    cv::Mat full_image;
    try {
        full_image = cv_bridge::toCvShare(msg, "mono8")->image;
    } catch (const cv_bridge::Exception& e) {
        RCLCPP_ERROR_THROTTLE(get_logger(), *get_clock(), 1000,
                              "Cannot convert camera image: %s", e.what());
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

    if (m_prev.empty() || m_prev.size() != image.size()) {
        store_frame(image, current_stamp);
        return;
    }
    const double dt = (current_stamp - m_prev_stamp).seconds();
    if (dt <= 0.0 || dt > m_max_interval) {
        store_frame(image, current_stamp);
        return;
    }

    try {
        const lk_result result = track_lk(m_prev, image, m_max_corners,
                                          m_fb_threshold, m_ransac_threshold);
        const auto flow = median_lk_flow(result, roi_offset,
                                         m_camera_model.fullIntrinsicMatrix(),
                                         m_camera_model.distortionCoeffs());
        publish_debug(msg, image, result, flow ? flow->pixels : cv::Point2d());

        if (flow) {
            geometry_msgs::msg::Vector3Stamped flow_camera;
            geometry_msgs::msg::Vector3Stamped flow_fcu;
            flow_camera.header = msg->header;
            flow_camera.vector.x = flow->normalized.y;
            flow_camera.vector.y = -flow->normalized.x;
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
                store_frame(image, current_stamp);
                return;
            }
            get_node_diagnostics_interface()
                ->get<diagnostics::flow_task>()
                .update_required_tf(true);

            if (std::isfinite(flow_fcu.vector.x) &&
                std::isfinite(flow_fcu.vector.y)) {
                mavros_msgs::msg::OpticalFlowRad flow_msg;
                flow_msg.header = msg->header;
                flow_msg.integration_time_us =
                    static_cast<std::uint32_t>(std::llround(dt * 1.0e6));
                flow_msg.time_delta_distance_us = 0;
                flow_msg.integrated_x = flow_fcu.vector.x;
                flow_msg.integrated_y = flow_fcu.vector.y;
                flow_msg.integrated_xgyro = m_flow_gyro_default;
                flow_msg.integrated_ygyro = m_flow_gyro_default;
                flow_msg.integrated_zgyro = m_flow_gyro_default;
                flow_msg.distance = -1.0;
                flow_msg.temperature = 0;
                flow_msg.quality = static_cast<std::uint8_t>(
                    std::lround(std::clamp(result.quality, 0.0, 1.0) * 255.0));

                if (m_calc_flow_gyro) {
                    try {
                        auto flow_gyro_camera = calc_flow_gyro(
                            msg->header.frame_id, m_prev_stamp, current_stamp);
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
                             "LK frame rejected: %s", e.what());
    }

    store_frame(image, current_stamp);
}

void optical_flow::publish_debug(
    const sensor_msgs::msg::Image::ConstSharedPtr& source, const cv::Mat& image,
    const lk_result& result, const cv::Point2d& pixel_flow) {
    if (m_debug_pub->get_subscription_count() == 0) {
        return;
    }

    cv::Mat debug;
    cv::cvtColor(image, debug, cv::COLOR_GRAY2BGR);
    const cv::Point center(debug.cols / 2, debug.rows / 2);
    const cv::Point end(center.x + cvRound(pixel_flow.x * m_debug_scale),
                        center.y + cvRound(pixel_flow.y * m_debug_scale));
    const cv::Scalar color(0, 220, 255);
    cv::arrowedLine(debug, center, end, color, 2, cv::LINE_AA, 0, 0.2);

    const auto inliers =
        std::count(result.inliers.begin(), result.inliers.end(), true);
    const cv::String lines[] = {
        cv::format("LK inliers/good/detected: %d/%d/%d",
                   static_cast<int>(inliers),
                   static_cast<int>(result.p0.size()),
                   static_cast<int>(result.detected)),
        cv::format("quality: %.3f", result.quality),
        cv::format("median flow: %.2f, %.2f px", pixel_flow.x, pixel_flow.y),
    };
    for (std::size_t i = 0; i < std::size(lines); ++i) {
        cv::putText(debug, lines[i], cv::Point(6, 18 + 20 * i),
                    cv::FONT_HERSHEY_SIMPLEX, 0.45, color, 1, cv::LINE_AA);
    }

    cv_bridge::CvImage output(source->header,
                              sensor_msgs::image_encodings::BGR8, debug);
    m_debug_pub->publish(*output.toImageMsg());
}

void optical_flow::store_frame(const cv::Mat& image,
                               const rclcpp::Time& stamp) {
    image.copyTo(m_prev);
    m_prev_stamp = stamp;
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

}  // namespace clover2::optical_flow

#include <rclcpp_components/register_node_macro.hpp>

RCLCPP_COMPONENTS_REGISTER_NODE(clover2::optical_flow::optical_flow)
