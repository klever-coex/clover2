// clover2
#include <clover2_common/util/parameter.hpp>
#include <clover2_optical_flow/detail/integration_time.hpp>
#include <clover2_optical_flow/estimator/factory.hpp>
#include <clover2_optical_flow/optical_flow.hpp>

// libs
#include <cv_bridge/cv_bridge.hpp>
#include <lifecycle_msgs/msg/state.hpp>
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
#include <functional>
#include <limits>
#include <stdexcept>
#include <string>

namespace {
constexpr double k_debug_scale = 5.0;

auto inactive_guard(const clover2_common::lifecycle_node& node) {
    return [&node](const rclcpp::Parameter& p) {
        if (node.get_current_state().id() ==
            lifecycle_msgs::msg::State::PRIMARY_STATE_ACTIVE) {
            throw std::invalid_argument(
                "Deactivate optical_flow before changing " + p.get_name());
        }
    };
}
}  // namespace

namespace clover2_optical_flow {

using clover2_camera_utils::camera_geometry;
using clover2_common::CallbackReturn;

optical_flow::optical_flow(const rclcpp::NodeOptions& options)
    : clover2_common::lifecycle_node("optical_flow", options) {
    const auto require_inactive = inactive_guard(*this);

    auto watcher = get_node_parameters_watcher_interface();
    watcher->declare_and_watch_parameter(
        "roi", rclcpp::ParameterValue(m_roi_px),
        [require_inactive](const rclcpp::Parameter& p) {
            require_inactive(p);

            if (p.as_int() == 1) {
                throw std::invalid_argument(
                    "roi must be non-positive or at least 2 pixels");
            }
        },
        clover2_common::util::integer_range(std::numeric_limits<int>::min(),
                                            std::numeric_limits<int>::max()));

    watcher->declare_and_watch_parameter(
        "max_interval", rclcpp::ParameterValue(m_max_interval),
        require_inactive,
        clover2_common::util::float_range(
            std::numeric_limits<double>::denorm_min(),
            std::numeric_limits<std::uint32_t>::max() / 1.0e6));

    declare_and_watch_parameter("calc_flow_gyro", m_calc_flow_gyro,
                                require_inactive);

    const auto validate_frame_id =
        [require_inactive](const rclcpp::Parameter& p) {
            require_inactive(p);
            const auto& frame = p.as_string();

            if (frame.empty() || frame.front() == '/') {
                throw std::invalid_argument(
                    "TF frame ID must be non-empty and cannot start with '/'");
            }
        };

    declare_and_watch_parameter("tf.local_frame", m_local_frame_id,
                                validate_frame_id);
    declare_and_watch_parameter("tf.robot_frame", m_fcu_frame_id,
                                validate_frame_id);
    declare_and_watch_parameter<std::string>(
        "estimator", "lk", [require_inactive](const rclcpp::Parameter& p) {
            require_inactive(p);

            if (!estimator::factory::instance().has(p.as_string())) {
                throw std::invalid_argument("Unknown estimator: " +
                                            p.as_string());
            }
        });
}

CallbackReturn optical_flow::on_configure(const State&) {
    try {
        m_tf_buffer = std::make_unique<tf2_ros::Buffer>(get_clock());
        m_tf_listener =
            std::make_unique<tf2_ros::TransformListener>(*m_tf_buffer);

        m_flow_pub = create_publisher<mavros_msgs::msg::OpticalFlowRad>(
            "mavros/px4flow/raw/send", rclcpp::SystemDefaultsQoS());
        m_debug_pub = create_publisher<sensor_msgs::msg::Image>("~/debug",
                                                                rclcpp::QoS(1));
    } catch (const std::exception& e) {
        RCLCPP_ERROR(get_logger(), "Cannot configure optical flow: %s",
                     e.what());
        release_resources();
        return CallbackReturn::FAILURE;
    }

    return CallbackReturn::SUCCESS;
}

CallbackReturn optical_flow::on_activate(const State&) {
    try {
        m_roi_px = static_cast<int>(get_parameter("roi").as_int());
        m_max_interval = get_parameter("max_interval").as_double();
        m_calc_flow_gyro = get_parameter("calc_flow_gyro").as_bool();
        m_local_frame_id = get_parameter("tf.local_frame").as_string();
        m_fcu_frame_id = get_parameter("tf.robot_frame").as_string();
        m_estimator = estimator::factory::instance().create(
            get_parameter("estimator").as_string(),
            {*this, inactive_guard(*this)});

        m_input = {};
        m_output = {};
        auto diagnostics = get_node_diagnostics_interface();
        m_input_diagnostics = diagnostics->add(
            "/vision/optical_flow/input", this, &optical_flow::diagnose_input);
        m_output_diagnostics =
            diagnostics->add("/vision/optical_flow/output", this,
                             &optical_flow::diagnose_output);

        m_flow_pub->on_activate();
        m_debug_pub->on_activate();

        // Lifecycle services and both inputs share the default mutually
        // exclusive callback group.
        const auto qos = rclcpp::QoS(1).best_effort().durability_volatile();
        m_camera_info_sub = create_subscription<sensor_msgs::msg::CameraInfo>(
            "~/input/camera_info", qos,
            std::bind(&optical_flow::camera_info_callback, this,
                      std::placeholders::_1));
        m_image_sub = create_subscription<sensor_msgs::msg::Image>(
            "~/input/image_raw", qos,
            std::bind(&optical_flow::flow_callback, this,
                      std::placeholders::_1));
    } catch (const std::exception& e) {
        RCLCPP_ERROR(get_logger(), "Cannot activate optical flow: %s",
                     e.what());
        stop_processing();
        return CallbackReturn::FAILURE;
    }

    return CallbackReturn::SUCCESS;
}

CallbackReturn optical_flow::on_deactivate(const State&) {
    stop_processing();
    return CallbackReturn::SUCCESS;
}

CallbackReturn optical_flow::on_cleanup(const State&) {
    release_resources();
    return CallbackReturn::SUCCESS;
}

CallbackReturn optical_flow::on_shutdown(const State&) {
    stop_processing();
    release_resources();
    return CallbackReturn::SUCCESS;
}

CallbackReturn optical_flow::on_error(const State&) {
    stop_processing();
    release_resources();
    return CallbackReturn::SUCCESS;
}

void optical_flow::stop_processing() {
    m_image_sub.reset();
    m_camera_info_sub.reset();

    if (m_flow_pub && m_flow_pub->is_activated()) {
        m_flow_pub->on_deactivate();
    }

    if (m_debug_pub && m_debug_pub->is_activated()) {
        m_debug_pub->on_deactivate();
    }

    m_input_diagnostics.reset();
    m_output_diagnostics.reset();
    m_estimator.reset();
    m_reference.reset();
    m_camera_info.reset();
    m_camera.reset();
}

void optical_flow::release_resources() {
    m_debug_pub.reset();
    m_flow_pub.reset();
    m_tf_listener.reset();
    m_tf_buffer.reset();
}

void optical_flow::camera_info_callback(
    const sensor_msgs::msg::CameraInfo::ConstSharedPtr& info) {
    if (m_camera_info &&
        camera_geometry::same_camera_geometry(*m_camera_info, *info)) {
        std::lock_guard lock(m_stats_mutex);
        m_input.invalid_calibration = false;
        return;
    }

    if (!camera_geometry::valid_camera_info(*info)) {
        RCLCPP_WARN_THROTTLE(get_logger(), *get_clock(), 2000,
                             "Invalid camera calibration");
        std::lock_guard lock(m_stats_mutex);
        m_input.invalid_calibration = true;
        return;
    }

    m_reference.reset();
    m_camera.emplace(*info);
    m_camera_info = info;

    std::lock_guard lock(m_stats_mutex);
    m_input.model = info->distortion_model;
    m_input.invalid_calibration = false;
}

void optical_flow::flow_callback(
    const sensor_msgs::msg::Image::ConstSharedPtr& msg) {
    {
        std::lock_guard lock(m_stats_mutex);
        m_input.images.tick();
        m_input.width = msg->width;
        m_input.height = msg->height;
    }

    if (!m_camera_info ||
        !camera_geometry::valid_frame_geometry(*msg, *m_camera_info)) {
        reject_input(!m_camera_info ? "Waiting for camera calibration"
                                    : "Image and calibration mismatch");
        RCLCPP_WARN_THROTTLE(get_logger(), *get_clock(), 2000,
                             "Missing or incompatible camera calibration");
        return;
    }

    cv_bridge::CvImageConstPtr cv_image;
    try {
        cv_image = cv_bridge::toCvShare(msg, "mono8");
    } catch (const std::exception& e) {
        reject_input("Image conversion failed");
        RCLCPP_ERROR_THROTTLE(get_logger(), *get_clock(), 1000,
                              "Cannot convert camera image: %s", e.what());
        return;
    }

    const cv::Mat& full_image = cv_image->image;

    if (full_image.empty() || full_image.type() != CV_8UC1 ||
        static_cast<std::uint32_t>(full_image.cols) != msg->width ||
        static_cast<std::uint32_t>(full_image.rows) != msg->height) {
        reject_input("Invalid converted image");
        RCLCPP_WARN_THROTTLE(get_logger(), *get_clock(), 2000,
                             "Invalid converted camera image");
        return;
    }

    const int size =
        m_roi_px > 0 ? std::min({m_roi_px, full_image.rows, full_image.cols})
                     : std::min(full_image.rows, full_image.cols);
    const cv::Rect roi((full_image.cols - size) / 2,
                       (full_image.rows - size) / 2, size, size);
    cv::Mat image;

    try {
        image = m_estimator->prepare_frame(full_image, roi, *m_camera);
    } catch (const cv::Exception& e) {
        reject_input("Frame preparation failed");
        RCLCPP_WARN_THROTTLE(get_logger(), *get_clock(), 1000,
                             "Cannot prepare optical flow frame: %s", e.what());
        return;
    }

    {
        std::lock_guard lock(m_stats_mutex);
        m_input.roi = size;
        m_input.error = nullptr;
    }

    process_pair(msg->header, image, roi);
    // Even a rejected pair ends with a valid frame for the next estimate.
    m_reference.store(image, msg->header.stamp);
}

void optical_flow::process_pair(const std_msgs::msg::Header& header,
                                const cv::Mat& image, const cv::Rect& roi) {
    if (m_reference.image().size() != image.size()) {
        std::lock_guard lock(m_stats_mutex);
        m_output.error = "Waiting for the second frame";
        return;
    }

    const auto integration_time_us = detail::integration_time_us(
        m_reference.interval(header.stamp), m_max_interval);

    if (!integration_time_us) {
        std::lock_guard lock(m_stats_mutex);
        ++m_output.interval_errors;
        ++m_output.rejected;
        m_output.error = "Invalid frame interval";
        return;
    }

    try {
        const estimator::result result =
            m_estimator->estimate(m_reference.image(), image, roi, *m_camera);
        publish_debug(header, image, result);
        publish_flow(header, result, *integration_time_us);
    } catch (const cv::Exception& e) {
        reject_output("OpenCV processing failed");
        RCLCPP_WARN_THROTTLE(get_logger(), *get_clock(), 1000,
                             "Optical flow frame rejected: %s", e.what());
    }
}

void optical_flow::publish_flow(const std_msgs::msg::Header& header,
                                const estimator::result& result,
                                std::uint32_t integration_time_us) {
    if (!result.value) {
        reject_output("Estimator returned no flow");
        return;
    }

    geometry_msgs::msg::Vector3Stamped flow_camera;
    flow_camera.header = header;
    flow_camera.vector.x = result.value->normalized.y;
    flow_camera.vector.y = -result.value->normalized.x;

    geometry_msgs::msg::Vector3Stamped flow_fcu;
    try {
        m_tf_buffer->transform(flow_camera, flow_fcu, m_fcu_frame_id,
                               std::chrono::milliseconds(20));
    } catch (const tf2::TransformException& e) {
        {
            std::lock_guard lock(m_stats_mutex);
            ++m_output.tf_errors;
            ++m_output.rejected;
            m_output.tf_ok = false;
            m_output.error = "Required TF transform failed";
        }

        RCLCPP_WARN_THROTTLE(get_logger(), *get_clock(), 1000,
                             "Cannot transform flow to FCU: %s", e.what());
        return;
    }

    if (!std::isfinite(flow_fcu.vector.x) ||
        !std::isfinite(flow_fcu.vector.y)) {
        std::lock_guard lock(m_stats_mutex);
        m_output.tf_ok = true;
        ++m_output.rejected;
        m_output.error = "Non-finite transformed flow";
        return;
    }

    const double quality = std::clamp(result.quality, 0.0, 1.0);
    mavros_msgs::msg::OpticalFlowRad flow_msg;
    flow_msg.header = header;
    flow_msg.integration_time_us = integration_time_us;
    flow_msg.time_delta_distance_us = 0;
    flow_msg.integrated_x = flow_fcu.vector.x;
    flow_msg.integrated_y = flow_fcu.vector.y;
    flow_msg.integrated_xgyro = NAN;
    flow_msg.integrated_ygyro = NAN;
    flow_msg.integrated_zgyro = NAN;
    flow_msg.distance = -1.0;
    flow_msg.temperature = 0;
    flow_msg.quality = static_cast<std::uint8_t>(std::lround(quality * 255.0));

    if (m_calc_flow_gyro) {
        try {
            const auto gyro_camera = calc_flow_gyro(
                header.frame_id, m_reference.stamp(), header.stamp);
            geometry_msgs::msg::Vector3Stamped gyro_fcu;
            m_tf_buffer->transform(gyro_camera, gyro_fcu, m_fcu_frame_id);
            flow_msg.integrated_xgyro = gyro_fcu.vector.x;
            flow_msg.integrated_ygyro = gyro_fcu.vector.y;
            flow_msg.integrated_zgyro = gyro_fcu.vector.z;
        } catch (const tf2::TransformException&) {
            std::lock_guard lock(m_stats_mutex);
            ++m_output.gyro_errors;
        }
    }

    m_flow_pub->publish(flow_msg);

    std::lock_guard lock(m_stats_mutex);
    m_output.published.tick();
    m_output.tf_ok = true;
    m_output.error = nullptr;
    m_output.quality = quality;
    m_output.quality_sum += quality;
    m_output.quality_min = std::min(m_output.quality_min, quality);
}

void optical_flow::publish_debug(const std_msgs::msg::Header& header,
                                 const cv::Mat& image,
                                 const estimator::result& result) {
    if (m_debug_pub->get_subscription_count() == 0) {
        return;
    }

    const auto pixel_flow = result.value ? result.value->pixels : cv::Point2d();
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

    const size_t first_line = result.detected ? 0 : 1;

    for (size_t i = first_line; i < std::size(lines); ++i) {
        cv::putText(debug, lines[i], cv::Point(6, 18 + 20 * (i - first_line)),
                    cv::FONT_HERSHEY_SIMPLEX, 0.45, color, 1, cv::LINE_AA);
    }

    cv_bridge::CvImage output(header, sensor_msgs::image_encodings::BGR8,
                              debug);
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
