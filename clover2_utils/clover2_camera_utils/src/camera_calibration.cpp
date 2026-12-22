#include <clover2_camera_utils/camera_calibration.hpp>
#include <clover2_camera_utils/util/config_catalog.hpp>

#include <ament_index_cpp/get_package_share_directory.hpp>
#include <cv_bridge/cv_bridge.hpp>
#include <rclcpp_components/register_node_macro.hpp>
#include <sensor_msgs/image_encodings.hpp>
#include <sensor_msgs/msg/camera_info.hpp>
#include <sensor_msgs/srv/set_camera_info.hpp>

#include <algorithm>
#include <exception>
#include <functional>
#include <optional>
#include <utility>
#include <vector>

namespace clover2_camera_utils {
namespace {

constexpr const char* k_image_topic_name = "image_raw";
constexpr const char* k_set_camera_info_service_name = "set_camera_info";
constexpr const char* k_target_config_dir = "target_config_dir";
const std::vector<std::string> k_target_config_extensions = {".json"};

std::string format_calibration_description(
    const clover2_camera_utils_msgs::action::CalibrateCamera::Result& result) {
    std::ostringstream description;
    description << std::setprecision(17) << "Calibration calculated from "
                << result.used_observations
                << " observations: rms_reprojection_error="
                << result.rms_reprojection_error
                << " px, image=" << result.camera_info.width << "x"
                << result.camera_info.height << ", distortion_model='"
                << result.camera_info.distortion_model << "', K=[";
    for (size_t row = 0; row < 3; ++row) {
        if (row != 0) {
            description << "; ";
        }
        for (size_t column = 0; column < 3; ++column) {
            if (column != 0) {
                description << ", ";
            }
            description << result.camera_info.k[row * 3 + column];
        }
    }
    description << "], D=[";
    for (size_t index = 0; index < result.camera_info.d.size(); ++index) {
        if (index != 0) {
            description << ", ";
        }
        description << result.camera_info.d[index];
    }
    description << "]";
    return description.str();
}
}  // namespace

camera_calibration::camera_calibration(const rclcpp::NodeOptions& options)
    : clover2_common::node("camera_calibration", options) {
    declare_and_watch_parameter<std::string>(
        k_target_config_dir,
        ament_index_cpp::get_package_share_directory("clover2_camera_utils") +
            "/config/boards",
        [](const rclcpp::Parameter& parameter) {
            // Construction validates the root without scanning its contents.
            (void)util::config_catalog(parameter.as_string());
        },
        "Directory containing calibration target profiles");
    data::sample_selector_config::declare_parameters(
        m_sample_selector_config, *get_node_parameters_watcher_interface());
    m_session_callback_group =
        create_callback_group(rclcpp::CallbackGroupType::MutuallyExclusive);

    using std::placeholders::_1;
    using std::placeholders::_2;
    m_action_server = rclcpp_action::create_server<calibrate_camera>(
        this, "~/calibrate",
        std::bind(&camera_calibration::handle_goal, this, _1, _2),
        std::bind(&camera_calibration::handle_cancel, this, _1),
        std::bind(&camera_calibration::handle_accepted, this, _1),
        rcl_action_server_get_default_options(), m_session_callback_group);
    m_finish_calibration_service = create_service<finish_calibration>(
        "~/finish",
        std::bind(&camera_calibration::handle_finish_calibration, this, _1, _2),
        rclcpp::ServicesQoS(), m_session_callback_group);
    m_list_configs_service = create_service<list_configs>(
        "~/list_target_configs",
        std::bind(&camera_calibration::handle_list_target_configs, this, _1, _2));

    RCLCPP_INFO(get_logger(), "Camera calibration Action server is ready");
}

camera_calibration::~camera_calibration() {
    m_sessions.clear();
    m_action_server.reset();
    data::sample_selector_config::undeclare_parameters(
        *get_node_parameters_watcher_interface());
}

void camera_calibration::handle_list_target_configs(
    list_configs::Request::SharedPtr,
    list_configs::Response::SharedPtr response) {
    try {
        const util::config_catalog catalog(
            get_parameter(k_target_config_dir).as_string(),
            k_target_config_extensions);
        response->paths = catalog.list(
            [logger = get_logger()](const std::filesystem::path& path) {
                try {
                    calibration::target::factory::instance().create(path);
                    return true;
                } catch (const std::exception& error) {
                    RCLCPP_WARN(logger, "Skipping calibration config '%s': %s",
                                path.c_str(), error.what());
                    return false;
                }
            });
        response->success = true;
    } catch (const std::exception& error) {
        RCLCPP_WARN(get_logger(), "Failed to list configs for '%s': %s",
                    k_target_config_dir, error.what());
        response->success = false;
        response->message = "Could not scan the configured directory";
    }
}

rclcpp_action::GoalResponse camera_calibration::handle_goal(
    const rclcpp_action::GoalUUID&,
    const std::shared_ptr<const calibrate_camera::Goal>) {
    // Application errors are returned in the result of the accepted goal.
    return rclcpp_action::GoalResponse::ACCEPT_AND_EXECUTE;
}

rclcpp_action::CancelResponse camera_calibration::handle_cancel(
    const std::shared_ptr<goal_handle> goal_handle) {
    const auto goal_id = rclcpp_action::to_string(goal_handle->get_goal_id());
    const auto session_it = m_sessions.find(goal_id);
    if (session_it == m_sessions.end() ||
        session_it->second.m_action_goal_handle != goal_handle ||
        session_it->second.is_calibrating()) {
        return rclcpp_action::CancelResponse::REJECT;
    }
    // Cancellation is finalized when the next image is processed.
    return rclcpp_action::CancelResponse::ACCEPT;
}

void camera_calibration::handle_accepted(
    const std::shared_ptr<goal_handle> goal_handle) {
    const auto goal_id = rclcpp_action::to_string(goal_handle->get_goal_id());
    const auto goal = goal_handle->get_goal();
    const auto image_topic = goal->camera_namespace + "/" + k_image_topic_name;
    auto topic_id = goal_id;
    std::erase(topic_id, '-');
    const auto debug_topic =
        "~/output" + goal->camera_namespace + "/id_" + topic_id + "/debug";
    const auto set_camera_info_service =
        goal->camera_namespace + "/" + k_set_camera_info_service_name;

    std::string rejection_reason;
    if (!is_valid_goal(*goal, rejection_reason)) {
        auto result = std::make_shared<calibrate_camera::Result>();
        result->success = false;
        result->message = rejection_reason;
        goal_handle->abort(result);
        return;
    }

    try {
        const util::config_catalog catalog(
            get_parameter(k_target_config_dir).as_string(),
            k_target_config_extensions);
        auto target = calibration::target::factory::instance().create(
            catalog.resolve(goal->target_config_path));
        auto algorithm = calibration::algorithm::factory::instance().create(
            goal->calibration_method);
        auto [session_it, unused] =
            m_sessions.try_emplace(goal_id, m_sample_selector_config,
                                   std::move(target), std::move(algorithm));
        auto& calibration_session = session_it->second;
        calibration_session.m_action_goal_handle = goal_handle;
        calibration_session.m_debug_publisher =
            create_publisher<sensor_msgs::msg::Image>(
                debug_topic, rclcpp::SystemDefaultsQoS());
        calibration_session.m_set_camera_info_client =
            create_client<set_camera_info>(set_camera_info_service,
                                           rclcpp::ServicesQoS(),
                                           m_session_callback_group);

        rclcpp::SubscriptionOptions subscription_options;
        const auto image_qos = rclcpp::SensorDataQoS().keep_last(1);
        subscription_options.callback_group = m_session_callback_group;
        calibration_session.m_image_subscription =
            create_subscription<sensor_msgs::msg::Image>(
                image_topic, image_qos,
                [this, goal_id](
                    const sensor_msgs::msg::Image::ConstSharedPtr message) {
                    image_callback(goal_id, message);
                },
                subscription_options);
    } catch (const std::exception& error) {
        cleanup_session(goal_id);
        auto result = std::make_shared<calibrate_camera::Result>();
        result->success = false;
        result->message =
            std::string("Failed to prepare calibration session: ") +
            error.what();
        RCLCPP_WARN(get_logger(), "%s", result->message.c_str());
        goal_handle->abort(result);
        return;
    }

    publish_feedback(goal_id);
    RCLCPP_INFO(get_logger(),
                "Calibration session started for image topic '%s'; calculated "
                "parameters will be sent to '%s' when available",
                image_topic.c_str(), set_camera_info_service.c_str());
}

void camera_calibration::image_callback(
    const std::string& goal_id,
    const sensor_msgs::msg::Image::ConstSharedPtr message) {
    const auto session_it = m_sessions.find(goal_id);
    if (session_it == m_sessions.end()) {
        return;
    }
    auto& calibration_session = session_it->second;
    if (calibration_session.is_calibrating()) {
        return;
    }
    if (calibration_session.m_action_goal_handle->is_canceling()) {
        cancel_session(goal_id, calibration_session.m_action_goal_handle);
        return;
    }

    calibration_session::image_processing_result processing_result;
    try {
        const auto input =
            cv_bridge::toCvShare(message, sensor_msgs::image_encodings::MONO8);
        const bool publish_debug =
            calibration_session.m_debug_publisher &&
            calibration_session.m_debug_publisher->get_subscription_count() > 0;
        processing_result =
            calibration_session.process_image(input->image, publish_debug);

        if (publish_debug && processing_result.debug_image) {
            cv_bridge::CvImage output;
            output.header = message->header;
            output.encoding = sensor_msgs::image_encodings::BGR8;
            output.image = std::move(*processing_result.debug_image);
            calibration_session.m_debug_publisher->publish(
                *output.toImageMsg());
        }
        if (processing_result.initialization_event) {
            switch (*processing_result.initialization_event) {
                case calibration_session::calibration_initialization_event::
                    initial_estimate_failed:
                    RCLCPP_WARN(get_logger(),
                                "Could not estimate camera parameters from %zu "
                                "selected "
                                "samples; collecting more diverse board poses",
                                calibration_session.accepted_count());
                    break;
                case calibration_session::calibration_initialization_event::
                    tilt_correction_failed:
                    RCLCPP_WARN(get_logger(),
                                "Could not calculate undistorted board tilt; "
                                "collecting "
                                "more diverse board poses");
                    break;
                case calibration_session::calibration_initialization_event::
                    tilt_selection_enabled:
                    RCLCPP_INFO(
                        get_logger(),
                        "Initial camera estimate succeeded after %zu selected "
                        "samples; enabling tilt selection",
                        calibration_session.accepted_count());
                    break;
            }
        }
    } catch (const std::exception& error) {
        RCLCPP_WARN_THROTTLE(get_logger(), *get_clock(), 5000,
                             "Failed to process calibration image: %s",
                             error.what());
    }

    publish_feedback(goal_id);
}

void camera_calibration::handle_finish_calibration(
    const finish_calibration::Request::SharedPtr request,
    const finish_calibration::Response::SharedPtr response) {
    const auto& goal_id = request->goal_id;
    const auto session_it = m_sessions.find(goal_id);
    if (session_it == m_sessions.end()) {
        response->accepted = false;
        response->message =
            "No calibration session found for the specified goal UUID";
        return;
    }
    auto& calibration_session = session_it->second;
    response->accepted = false;
    if (calibration_session.m_action_goal_handle->is_canceling()) {
        response->message = "Calibration session is being canceled";
        return;
    }

    try {
        if (calibration_session.is_calibrating()) {
            response->message = "Calibration is already running";
            return;
        }
        if (!calibration_session.has_camera_estimate()) {
            response->message = "Initial camera estimate is not ready";
            return;
        }
        if (!calibration_session.begin_calibration()) {
            response->message = "Calibration dataset is not sufficient";
            return;
        }

        calibration_session.m_image_subscription.reset();
        calibration_session.m_debug_publisher.reset();

        // This response acknowledges the request, not calculation success.
        // The synchronous callback returns it only after execution completes.
        response->accepted = true;
        response->message = "Calibration started";
        publish_feedback(goal_id);
        execute_calibration(goal_id, calibration_session.m_action_goal_handle,
                            calibration_session);
    } catch (const std::exception& error) {
        response->message = std::string("Calibration failed: ") + error.what();
        abort_session(goal_id, response->message);
    } catch (...) {
        response->message = "Calibration failed with an unknown exception";
        abort_session(goal_id, response->message);
    }
}

void camera_calibration::execute_calibration(
    const std::string& goal_id, std::shared_ptr<goal_handle> goal_handle,
    calibration_session& calibration_session) {
    const auto calibration_result = calibration_session.run_calibration();
    if (!calibration_result) {
        abort_session(goal_id, "Camera calibration failed");
        return;
    }

    auto result = std::make_shared<calibrate_camera::Result>();
    result->success = true;
    result->camera_info = calibration_result->camera_info;
    result->rms_reprojection_error = calibration_result->rms_reprojection_error;
    result->used_observations =
        static_cast<uint32_t>(calibration_session.accepted_count());
    const auto set_camera_info_client =
        calibration_session.m_set_camera_info_client;
    if (!set_camera_info_client ||
        !set_camera_info_client->service_is_ready()) {
        result->message =
            "Calibration succeeded, but the camera set_camera_info service is "
            "unavailable. The calculated parameters are available below and "
            "can be applied when the service becomes available.";
    }

    RCLCPP_INFO(get_logger(), "%s",
                format_calibration_description(*result).c_str());

    cleanup_session(goal_id);
    try {
        goal_handle->succeed(result);
    } catch (const std::runtime_error& error) {
        RCLCPP_DEBUG(get_logger(),
                     "Skipping success result for an inactive goal: %s",
                     error.what());
        return;
    }

    send_camera_info(set_camera_info_client, result->camera_info);
}

void camera_calibration::send_camera_info(
    const rclcpp::Client<set_camera_info>::SharedPtr& client,
    const sensor_msgs::msg::CameraInfo& camera_info) const {
    if (!client || !client->service_is_ready()) {
        RCLCPP_WARN(
            get_logger(),
            "Camera set_camera_info service is not available; calculated "
            "parameters are available in the action result");
        return;
    }

    auto set_camera_info_request = std::make_shared<set_camera_info::Request>();
    set_camera_info_request->camera_info = camera_info;
    const auto logger = get_logger();
    try {
        client->async_send_request(
            set_camera_info_request,
            [logger,
             client](rclcpp::Client<set_camera_info>::SharedFuture future) {
                (void)client;
                try {
                    const auto response = future.get();
                    if (!response->success) {
                        RCLCPP_WARN(
                            logger,
                            "Camera set_camera_info rejected calculated "
                            "calibration: %s",
                            response->status_message.empty()
                                ? "no reason provided"
                                : response->status_message.c_str());
                    }
                } catch (const std::exception& error) {
                    RCLCPP_WARN(logger,
                                "Camera set_camera_info failed for calculated "
                                "calibration: %s",
                                error.what());
                }
            });
    } catch (const std::runtime_error& error) {
        RCLCPP_WARN(logger,
                    "Could not send calculated calibration to camera "
                    "set_camera_info service: %s",
                    error.what());
    }
}

bool camera_calibration::is_valid_goal(const calibrate_camera::Goal& goal,
                                       std::string& rejection_reason) const {
    if (goal.camera_namespace.empty() || goal.camera_namespace.front() != '/') {
        rejection_reason = "camera_namespace must be an absolute ROS namespace";
        return false;
    }
    if (!calibration::algorithm::factory::instance().contains(
            goal.calibration_method)) {
        rejection_reason =
            "unsupported calibration_method '" + goal.calibration_method + "'";
        return false;
    }
    if (goal.target_config_path.empty()) {
        rejection_reason = "target_config_path must not be empty";
        return false;
    }
    return true;
}

void camera_calibration::publish_feedback(const std::string& goal_id) const {
    const auto session_it = m_sessions.find(goal_id);
    if (session_it == m_sessions.end()) {
        return;
    }
    const auto& calibration_session = session_it->second;

    auto feedback = std::make_shared<calibrate_camera::Feedback>(
        calibration_session.feedback());
    feedback->goal_id = goal_id;
    try {
        calibration_session.m_action_goal_handle->publish_feedback(feedback);
    } catch (const std::runtime_error& error) {
        RCLCPP_DEBUG(get_logger(), "Skipping feedback for an inactive goal: %s",
                     error.what());
    }
}

void camera_calibration::cancel_session(
    const std::string& goal_id, std::shared_ptr<goal_handle> goal_handle) {
    const auto session_it = m_sessions.find(goal_id);
    if (session_it == m_sessions.end() ||
        session_it->second.m_action_goal_handle != goal_handle) {
        return;
    }
    cleanup_session(goal_id);

    auto result = std::make_shared<calibrate_camera::Result>();
    result->success = false;
    result->message = "Calibration canceled";
    try {
        goal_handle->canceled(result);
        RCLCPP_INFO(get_logger(), "Calibration session canceled");
    } catch (const std::runtime_error& error) {
        RCLCPP_DEBUG(get_logger(),
                     "Skipping canceled result for an inactive goal: %s",
                     error.what());
    }
}

void camera_calibration::abort_session(const std::string& goal_id,
                                       const std::string& reason) {
    const auto session_it = m_sessions.find(goal_id);
    if (session_it == m_sessions.end()) {
        return;
    }
    const auto goal_handle = session_it->second.m_action_goal_handle;
    cleanup_session(goal_id);

    auto result = std::make_shared<calibrate_camera::Result>();
    result->success = false;
    result->message = reason;
    try {
        goal_handle->abort(result);
        RCLCPP_WARN(get_logger(), "Calibration session aborted: %s",
                    reason.c_str());
    } catch (const std::runtime_error& error) {
        RCLCPP_DEBUG(get_logger(),
                     "Skipping aborted result for an inactive goal: %s",
                     error.what());
    }
}

void camera_calibration::cleanup_session(const std::string& goal_id) {
    m_sessions.erase(goal_id);
}

}  // namespace clover2_camera_utils

RCLCPP_COMPONENTS_REGISTER_NODE(clover2_camera_utils::camera_calibration)
