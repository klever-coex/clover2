#pragma once

// clover2
#include <clover2_camera_utils_msgs/action/calibrate_camera.hpp>
#include <clover2_camera_utils_msgs/srv/finish_calibration.hpp>
#include <clover2_camera_utils_msgs/srv/list_configs.hpp>
#include <action_msgs/srv/cancel_goal.hpp>
#include <sensor_msgs/srv/set_camera_info.hpp>

// ROS2
#include <rclcpp/create_client.hpp>
#include <rclcpp/rclcpp.hpp>
#include <rclcpp_action/create_client.hpp>
#include <rclcpp_action/rclcpp_action.hpp>

// STL
#include <algorithm>
#include <charconv>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <list>
#include <memory>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>

namespace clover2_camera_utils {

class calibration_client {
public:
    using calibrate_camera = clover2_camera_utils_msgs::action::CalibrateCamera;
    using finish_calibration =
        clover2_camera_utils_msgs::srv::FinishCalibration;
    using action_client = rclcpp_action::Client<calibrate_camera>;
    using goal_handle = action_client::GoalHandle;
    using feedback_type = calibrate_camera::Feedback;
    using goal_response_callback = std::function<void(goal_handle::SharedPtr)>;
    using feedback_callback = action_client::FeedbackCallback;
    using result_callback = action_client::ResultCallback;
    using finish_client = rclcpp::Client<finish_calibration>;
    using list_configs = clover2_camera_utils_msgs::srv::ListConfigs;
    using configs_client = rclcpp::Client<list_configs>;
    using cancel_calibration = action_msgs::srv::CancelGoal;
    using cancel_client = rclcpp::Client<cancel_calibration>;
    using set_camera_info = sensor_msgs::srv::SetCameraInfo;
    using apply_client = rclcpp::Client<set_camera_info>;
    class session {
    public:
        std::shared_ptr<const feedback_type> snapshot() const {
            std::lock_guard<std::mutex> lock(m_mutex);
            return m_feedback;
        }

        std::optional<goal_handle::WrappedResult> result() const {
            std::lock_guard<std::mutex> lock(m_mutex);
            return m_result;
        }

        bool has_goal_id() const {
            std::lock_guard<std::mutex> lock(m_mutex);
            return !m_goal_id.empty();
        }

        std::string goal_id() const {
            std::lock_guard<std::mutex> lock(m_mutex);
            if (m_goal_id.empty()) {
                throw std::runtime_error(
                    "Calibration goal ID is not available before goal "
                    "acceptance");
            }
            return m_goal_id;
        }

        std::string camera_namespace() const { return m_camera_namespace; }

        std::string calibration_method() const { return m_calibration_method; }

        finish_client::SharedFutureAndRequestId finish(
            finish_client::CallbackType callback) const {
            if (!callback) {
                throw std::invalid_argument(
                    "Finish callback must not be empty");
            }
            auto request = std::make_shared<finish_calibration::Request>();
            request->goal_id = goal_id();
            return m_finish_client->async_send_request(request,
                                                       std::move(callback));
        }

        bool finish_service_is_ready() const {
            return m_finish_client->service_is_ready();
        }

        bool has_successful_result() const {
            const auto wrapped = result();
            return wrapped &&
                   wrapped->code == rclcpp_action::ResultCode::SUCCEEDED &&
                   wrapped->result && wrapped->result->success;
        }

        bool apply_service_is_ready() const {
            return m_apply_client->service_is_ready();
        }

        apply_client::SharedFutureAndRequestId apply(
            apply_client::CallbackType callback) const {
            if (!callback) {
                throw std::invalid_argument("Apply callback must not be empty");
            }
            const auto wrapped = result();
            if (!wrapped ||
                wrapped->code != rclcpp_action::ResultCode::SUCCEEDED ||
                !wrapped->result || !wrapped->result->success) {
                throw std::logic_error(
                    "Session has no successful calibration result");
            }
            auto request = std::make_shared<set_camera_info::Request>();
            request->camera_info = wrapped->result->camera_info;
            return m_apply_client->async_send_request(request,
                                                      std::move(callback));
        }

        bool remove_pending_apply_request(std::int64_t request_id) const {
            return m_apply_client->remove_pending_request(request_id);
        }

        // Removes local response tracking; does not cancel server computation.
        bool remove_pending_finish_request(std::int64_t request_id) const {
            return m_finish_client->remove_pending_request(request_id);
        }

    private:
        friend class calibration_client;

        explicit session(
            rclcpp::Client<finish_calibration>::SharedPtr finish_client,
            apply_client::SharedPtr apply_client,
            std::string camera_namespace, std::string calibration_method)
            : m_finish_client(std::move(finish_client))
            , m_apply_client(std::move(apply_client))
            , m_camera_namespace(std::move(camera_namespace))
            , m_calibration_method(std::move(calibration_method)) {}

        void set_feedback(std::shared_ptr<const feedback_type> feedback) {
            std::lock_guard<std::mutex> lock(m_mutex);
            m_feedback = std::move(feedback);
        }

        void set_goal_id(std::string goal_id) {
            std::lock_guard<std::mutex> lock(m_mutex);
            m_goal_id = std::move(goal_id);
        }

        void set_result(const goal_handle::WrappedResult& result) {
            std::lock_guard<std::mutex> lock(m_mutex);
            m_result = result;
        }

        rclcpp::Client<finish_calibration>::SharedPtr m_finish_client;
        apply_client::SharedPtr m_apply_client;
        const std::string m_camera_namespace;
        const std::string m_calibration_method;
        mutable std::mutex m_mutex;
        std::string m_goal_id;
        std::shared_ptr<const feedback_type> m_feedback;
        std::optional<goal_handle::WrappedResult> m_result;
    };

    template <typename NodeT>
    explicit calibration_client(
        const NodeT& node, const std::string& base_path = "/camera_calibration",
        rclcpp::CallbackGroup::SharedPtr callback_group = nullptr)
        : m_node_base(node->get_node_base_interface())
        , m_node_graph(node->get_node_graph_interface())
        , m_node_services(node->get_node_services_interface())
        , m_callback_group(std::move(callback_group))
        , m_action_client(rclcpp_action::create_client<calibrate_camera>(
              node, make_name(base_path, "calibrate"), callback_group))
        , m_cancel_client(rclcpp::create_client<cancel_calibration>(
              node->get_node_base_interface(), node->get_node_graph_interface(),
              node->get_node_services_interface(),
              make_name(make_name(base_path, "calibrate"),
                        "_action/cancel_goal"),
              rclcpp::ServicesQoS(), m_callback_group))
        , m_finish_client(rclcpp::create_client<finish_calibration>(
              node->get_node_base_interface(), node->get_node_graph_interface(),
              node->get_node_services_interface(),
              make_name(base_path, "finish"), rclcpp::ServicesQoS(),
              m_callback_group))
        , m_configs_client(rclcpp::create_client<list_configs>(
              m_node_base, m_node_graph, m_node_services,
              make_name(base_path, "list_target_configs"), rclcpp::ServicesQoS(),
              m_callback_group)) {}

    configs_client::SharedPtr target_configs_client() const {
        return m_configs_client;
    }

    std::shared_ptr<session> start(
        const calibrate_camera::Goal& goal,
        goal_response_callback goal_response_callback = nullptr,
        feedback_callback feedback_callback = nullptr,
        result_callback result_callback = nullptr) {
        auto calibration_session =
            std::shared_ptr<session>(
                new session(
                    m_finish_client,
                    rclcpp::create_client<set_camera_info>(
                        m_node_base, m_node_graph, m_node_services,
                        goal.camera_namespace + "/set_camera_info",
                        rclcpp::ServicesQoS(), m_callback_group),
                    goal.camera_namespace, goal.calibration_method));
        {
            std::lock_guard<std::mutex> lock(m_sessions_mutex);
            m_sessions.push_back(calibration_session);
        }

        action_client::SendGoalOptions options;
        options.goal_response_callback =
            [this, calibration_session,
             goal_response_callback = std::move(goal_response_callback)](
                goal_handle::SharedPtr handle) {
                if (!handle) {
                    remove_session(calibration_session);
                } else {
                    calibration_session->set_goal_id(
                        rclcpp_action::to_string(handle->get_goal_id()));
                }
                if (goal_response_callback) {
                    goal_response_callback(std::move(handle));
                }
            };
        options.feedback_callback =
            [calibration_session,
             feedback_callback = std::move(feedback_callback)](
                goal_handle::SharedPtr goal_handle,
                const std::shared_ptr<const calibrate_camera::Feedback>
                    feedback) {
                calibration_session->set_feedback(feedback);
                if (feedback_callback) {
                    feedback_callback(std::move(goal_handle), feedback);
                }
            };
        options.result_callback =
            [this, calibration_session,
             result_callback = std::move(result_callback)](
                const goal_handle::WrappedResult& result) {
                calibration_session->set_result(result);
                complete_session(calibration_session);
                if (result_callback) {
                    result_callback(result);
                }
            };

        try {
            m_action_client->async_send_goal(goal, options);
        } catch (...) {
            remove_session(calibration_session);
            throw;
        }
        return calibration_session;
    }

    std::list<std::shared_ptr<session>> sessions() const {
        std::lock_guard<std::mutex> lock(m_sessions_mutex);
        auto result = m_sessions;
        result.insert(result.end(), m_completed_sessions.begin(),
                      m_completed_sessions.end());
        return result;
    }

    std::shared_ptr<session> find_session(const std::string& goal_id) const {
        std::lock_guard<std::mutex> lock(m_sessions_mutex);
        const auto matches = [&goal_id](const auto& candidate) {
            return candidate->has_goal_id() && candidate->goal_id() == goal_id;
        };
        const auto active =
            std::find_if(m_sessions.begin(), m_sessions.end(), matches);
        if (active != m_sessions.end()) {
            return *active;
        }
        const auto completed = std::find_if(
            m_completed_sessions.begin(), m_completed_sessions.end(), matches);
        if (completed != m_completed_sessions.end()) {
            return *completed;
        }
        return nullptr;
    }

    cancel_client::SharedFutureAndRequestId cancel(
        const std::shared_ptr<session>& calibration_session,
        cancel_client::CallbackType callback) const {
        if (!calibration_session) {
            throw std::invalid_argument("Calibration session must not be null");
        }
        if (!callback) {
            throw std::invalid_argument("Cancel callback must not be empty");
        }
        if (!cancel_service_is_ready()) {
            throw std::runtime_error("Calibration cancel service is not available");
        }

        auto request = std::make_shared<cancel_calibration::Request>();
        request->goal_info.goal_id.uuid =
            goal_uuid_from_string(calibration_session->goal_id());
        return m_cancel_client->async_send_request(request, std::move(callback));
    }

    bool cancel_service_is_ready() const {
        return m_cancel_client->service_is_ready();
    }

    bool remove_pending_cancel_request(std::int64_t request_id) const {
        return m_cancel_client->remove_pending_request(request_id);
    }

private:
    static rclcpp_action::GoalUUID goal_uuid_from_string(const std::string& id) {
        rclcpp_action::GoalUUID uuid{};
        std::string hex;
        hex.reserve(uuid.size() * 2);
        for (const char ch : id) {
            if (ch != '-') {
                hex.push_back(ch);
            }
        }
        if (hex.size() != uuid.size() * 2) {
            throw std::invalid_argument("Calibration goal ID is not a UUID");
        }

        for (std::size_t i = 0; i < uuid.size(); ++i) {
            unsigned int byte = 0;
            const auto* begin = hex.data() + i * 2;
            const auto [end, error] = std::from_chars(begin, begin + 2, byte, 16);
            if (error != std::errc{} || end != begin + 2 || byte > 0xff) {
                throw std::invalid_argument("Calibration goal ID is not a UUID");
            }
            uuid[i] = static_cast<uint8_t>(byte);
        }
        return uuid;
    }

    void complete_session(const std::shared_ptr<session>& target) {
        std::lock_guard<std::mutex> lock(m_sessions_mutex);
        const auto it = std::find(m_sessions.begin(), m_sessions.end(), target);
        if (it == m_sessions.end()) {
            return;
        }
        m_completed_sessions.splice(m_completed_sessions.end(), m_sessions, it);
        while (m_completed_sessions.size() > k_completed_sessions_limit) {
            m_completed_sessions.pop_front();
        }
    }

    void remove_session(const std::shared_ptr<session>& target) {
        std::lock_guard<std::mutex> lock(m_sessions_mutex);
        m_sessions.remove(target);
    }

    static std::string make_name(const std::string& base_path,
                                 const std::string& name) {
        if (base_path.empty() || base_path == "/") {
            return "/" + name;
        }
        return base_path + "/" + name;
    }

    rclcpp::node_interfaces::NodeBaseInterface::SharedPtr m_node_base;
    rclcpp::node_interfaces::NodeGraphInterface::SharedPtr m_node_graph;
    rclcpp::node_interfaces::NodeServicesInterface::SharedPtr m_node_services;
    rclcpp::CallbackGroup::SharedPtr m_callback_group;
    action_client::SharedPtr m_action_client;
    cancel_client::SharedPtr m_cancel_client;
    rclcpp::Client<finish_calibration>::SharedPtr m_finish_client;
    configs_client::SharedPtr m_configs_client;
    mutable std::mutex m_sessions_mutex;
    std::list<std::shared_ptr<session>> m_sessions;
    // Retain the most recently completed operations for subsequent lookups.
    static constexpr std::size_t k_completed_sessions_limit = 10;
    std::list<std::shared_ptr<session>> m_completed_sessions;
};

}  // namespace clover2_camera_utils
