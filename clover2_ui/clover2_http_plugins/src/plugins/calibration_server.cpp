#include <clover2_camera_utils/calibration_client.hpp>
#include <clover2_common/util/parameter.hpp>
#include <clover2_http/plugin.hpp>
#include <clover2_http_plugins/data/calibration.hpp>

#include <rclcpp/create_timer.hpp>

#include <chrono>
#include <cinttypes>
#include <cmath>
#include <exception>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <utility>
#include <vector>

namespace clover2_http_plugins {

namespace http = clover2_http::http;
using calibration_client = clover2_camera_utils::calibration_client;
using calibration_goal = calibration_client::calibrate_camera::Goal;
using finish_response = calibration_client::finish_calibration::Response;
using cancel_response = calibration_client::cancel_calibration::Response;
using cancel_http_response = data::calibration_cancelled;
using apply_response = sensor_msgs::srv::SetCameraInfo::Response;
using apply_client = calibration_client::apply_client;
using data::calibration_accepted;
using data::calibration_status;

namespace {

// Shared state for an HTTP response waiting on an asynchronous ROS service.
template <typename Response>
struct pending_service_reply {
    using deferred_reply = http::endpoint::deferred_reply<Response>;

    explicit pending_service_reply(deferred_reply response)
        : reply(std::move(response)) {}

    // Call while holding mutex so timeout and service response can only reply
    // once.
    std::optional<deferred_reply> take_reply() {
        if (!reply) {
            return std::nullopt;
        }
        if (timer) {
            timer->cancel();
        }
        auto response = std::move(reply);
        reply.reset();
        return response;
    }

    std::mutex mutex;
    std::optional<deferred_reply> reply;
    rclcpp::TimerBase::SharedPtr timer;
    std::optional<std::int64_t> request_id;
};

using pending_finish = pending_service_reply<finish_response>;
using pending_cancel =
    pending_service_reply<cancel_http_response>;
using pending_apply = pending_service_reply<apply_response>;
using config_paths = std::vector<std::string>;
using pending_configs = pending_service_reply<config_paths>;

}  // namespace

class calibration_server : public clover2_http::plugin<calibration_server> {
public:
    static constexpr std::string_view k_name = "calibration_server";
    static constexpr int k_version = 1;

protected:
    void on_initialize() override;
    // std::vector<std::string> capabilities() const override;

private:
    void handle_configs(http::core::request_context ctx,
                        http::endpoint::deferred_reply<config_paths> reply);

    static calibration_status to_status(
        const calibration_client::session& session);

    void handle_sessions(
        http::core::request_context ctx,
        http::endpoint::deferred_reply<std::vector<calibration_status>> reply);

    void handle_finish(http::core::request_context ctx,
                       http::endpoint::deferred_reply<finish_response> reply);

    void handle_cancel(http::core::request_context ctx,
                       http::endpoint::deferred_reply<cancel_http_response> reply);

    void handle_apply(http::core::request_context ctx,
                      http::endpoint::deferred_reply<apply_response> reply);

    void handle_status(
        http::core::request_context ctx,
        http::endpoint::deferred_reply<calibration_status> reply);

    void handle_start(
        http::core::request_context ctx, calibration_goal request,
        http::endpoint::deferred_reply<calibration_accepted> reply);

    std::shared_ptr<clover2_camera_utils::calibration_client>
        m_calibration_client;
    rclcpp::CallbackGroup::SharedPtr m_calibration_group;
    std::chrono::nanoseconds m_finish_timeout{std::chrono::seconds(20)};
};

void calibration_server::on_initialize() {
    m_calibration_group =
        m_node_context->get_node_base_interface()->create_callback_group(
            rclcpp::CallbackGroupType::MutuallyExclusive);

    auto parameters = m_node_context->get_node_parameters_interface();
    clover2_common::util::declare_parameter_if_not_declared(
        parameters, "calibration_server.finish_timeout_sec", 20.0);

    rclcpp::Parameter timeout_parameter;
    parameters->get_parameter("calibration_server.finish_timeout_sec",
                              timeout_parameter);
    const double timeout = timeout_parameter.as_double();
    const double max_timeout =
        std::chrono::duration<double>(std::chrono::nanoseconds::max()).count();
    if (!std::isfinite(timeout) || timeout <= 0.0 || timeout >= max_timeout) {
        throw std::invalid_argument(
            "finish_timeout_sec must be positive and finite");
    }

    m_finish_timeout = std::chrono::duration_cast<std::chrono::nanoseconds>(
        std::chrono::duration<double>(timeout));
    if (m_finish_timeout.count() == 0) {
        throw std::invalid_argument("finish_timeout_sec is too small");
    }

    clover2_common::util::declare_parameter_if_not_declared(
        parameters, "calibration_server.calibration_node",
        "/camera_calibration");

    rclcpp::Parameter calibration_node_param;
    parameters->get_parameter("calibration_server.calibration_node",
                              calibration_node_param);
    std::string calibration_node = calibration_node_param.as_string();
    if (!calibration_node.empty() && calibration_node.front() != '/') {
        calibration_node.insert(calibration_node.begin(), '/');
    }

    m_calibration_client =
        std::make_shared<clover2_camera_utils::calibration_client>(
            m_node_context, calibration_node, m_calibration_group);

    m_server->get<config_paths>(
        "/api/camera/calibration/configs",
        std::bind(&calibration_server::handle_configs, this,
                  std::placeholders::_1, std::placeholders::_2));

    m_server->post<calibration_goal, calibration_accepted>(
        "/api/camera/calibration/sessions",
        std::bind(&calibration_server::handle_start, this,
                  std::placeholders::_1, std::placeholders::_2,
                  std::placeholders::_3));

    m_server->get<calibration_status>(
        "/api/camera/calibration/sessions/{id}",
        std::bind(&calibration_server::handle_status, this,
                  std::placeholders::_1, std::placeholders::_2));

    m_server->get<std::vector<calibration_status>>(
        "/api/camera/calibration/sessions",
        std::bind(&calibration_server::handle_sessions, this,
                  std::placeholders::_1, std::placeholders::_2));

    m_server->post<void, finish_response>(
        "/api/camera/calibration/sessions/{id}/finish",
        std::bind(&calibration_server::handle_finish, this,
                  std::placeholders::_1, std::placeholders::_2));

    m_server->post<void, cancel_http_response>(
        "/api/camera/calibration/sessions/{id}/cancel",
        std::bind(&calibration_server::handle_cancel, this,
                  std::placeholders::_1, std::placeholders::_2));

    m_server->post<void, apply_response>(
        "/api/camera/calibration/sessions/{id}/apply",
        std::bind(&calibration_server::handle_apply, this,
                  std::placeholders::_1, std::placeholders::_2));
}

void calibration_server::handle_configs(
    http::core::request_context /*ctx*/,
    http::endpoint::deferred_reply<config_paths> reply) {
    const auto client = m_calibration_client->target_configs_client();
    if (!client->service_is_ready()) {
        reply.error_json(503, "Calibration config service is not available");
        return;
    }

    auto pending = std::make_shared<pending_configs>(reply);
    pending->timer = rclcpp::create_wall_timer(
        std::chrono::seconds(5),
        [weak = std::weak_ptr<pending_configs>(pending),
         weak_client = std::weak_ptr<calibration_client::configs_client>(client)]() {
            if (auto state = weak.lock()) {
                std::lock_guard lock(state->mutex);
                if (auto response = state->take_reply()) {
                    if (const auto config_client = weak_client.lock();
                        config_client && state->request_id) {
                        config_client->remove_pending_request(*state->request_id);
                    }
                    response->error_json(504, "Timed out loading calibration configs");
                }
            }
        }, m_calibration_group, m_node_context->get_node_base_interface().get(),
        m_node_context->get_node_timers_interface().get(), false);

    std::lock_guard lock(pending->mutex);
    try {
        const auto request = client->async_send_request(
            std::make_shared<calibration_client::list_configs::Request>(),
            [pending](calibration_client::configs_client::SharedFuture future) {
                std::lock_guard callback_lock(pending->mutex);
                if (auto response = pending->take_reply()) {
                    try {
                        const auto configs = future.get();
                        if (configs->success) {
                            (*response)(configs->paths, 200);
                        } else {
                            response->error_json(500, configs->message);
                        }
                    } catch (const std::exception&) {
                        response->error_json(500, "Failed to receive calibration configs");
                    }
                }
            });
        pending->request_id = request.request_id;
        pending->timer->reset();
    } catch (const std::exception& error) {
        if (pending->request_id) {
            client->remove_pending_request(*pending->request_id);
        }
        RCLCPP_ERROR(get_logger(), "Failed to request calibration configs: %s",
                     error.what());
        if (auto response = pending->take_reply()) {
            response->error_json(500, "Failed to request calibration configs");
        }
    }
}

void calibration_server::handle_cancel(
    http::core::request_context ctx,
    http::endpoint::deferred_reply<cancel_http_response> reply) {
    if (!m_calibration_client) {
        reply.error_json(500, "Calibration client is not initialized");
        return;
    }
    const auto session = m_calibration_client->find_session(
        ctx.param<std::string>("id"));
    if (!session) {
        reply.error_json(404, "Calibration session not found");
        return;
    }
    if (session->result()) {
        reply.error_json(409, "Calibration session has already completed");
        return;
    }
    if (!m_calibration_client->cancel_service_is_ready()) {
        reply.error_json(503, "Calibration cancel service is not available");
        return;
    }

    auto pending = std::make_shared<pending_cancel>(reply);
    pending->timer = rclcpp::create_wall_timer(
        m_finish_timeout,
        [weak = std::weak_ptr<pending_cancel>(pending), client = m_calibration_client]() {
            if (auto state = weak.lock()) {
                std::lock_guard<std::mutex> lock(state->mutex);
                if (auto response = state->take_reply()) {
                    if (state->request_id) {
                        client->remove_pending_cancel_request(*state->request_id);
                    }
                    response->error_json(504, "Timed out waiting for calibration cancellation response");
                }
            }
        }, m_calibration_group, m_node_context->get_node_base_interface().get(),
        m_node_context->get_node_timers_interface().get(), false);

    std::lock_guard<std::mutex> lock(pending->mutex);
    try {
        const auto request = m_calibration_client->cancel(
            session, [pending](calibration_client::cancel_client::SharedFuture future) {
                std::lock_guard<std::mutex> callback_lock(pending->mutex);
                auto http_reply = pending->take_reply();
                if (!http_reply) return;
                try {
                    const auto response = future.get();
                    const bool accepted = response->return_code == cancel_response::ERROR_NONE &&
                                          !response->goals_canceling.empty();
                    (*http_reply)(cancel_http_response{
                                      accepted,
                                      accepted ? "Calibration cancellation accepted"
                                               : "Calibration goal can no longer be canceled"},
                                  accepted ? 202 : 409);
                } catch (const std::exception&) {
                    http_reply->error_json(500, "Failed to receive calibration cancellation response");
                }
            });
        pending->request_id = request.request_id;
        pending->timer->reset();
    } catch (const std::exception& error) {
        RCLCPP_ERROR(get_logger(), "Failed to cancel calibration: %s", error.what());
        if (auto http_reply = pending->take_reply()) {
            http_reply->error_json(500, "Failed to send calibration cancellation request");
        }
    }
}

void calibration_server::handle_apply(
    http::core::request_context ctx,
    http::endpoint::deferred_reply<apply_response> reply) {
    const auto id = ctx.param<std::string>("id");
    const auto logger = get_logger();
    if (!m_calibration_client) {
        reply.error_json(500, "Calibration client is not initialized");
        return;
    }
    const auto session = m_calibration_client->find_session(id);
    if (!session) {
        reply.error_json(404, "Calibration session not found");
        return;
    }
    if (!session->has_successful_result()) {
        reply.error_json(409, "Session has no successful calibration result");
        return;
    }
    if (!session->apply_service_is_ready()) {
        reply.error_json(503,
                         "Camera set_camera_info service is not available");
        return;
    }

    auto pending = std::make_shared<pending_apply>(reply);
    pending->timer = rclcpp::create_wall_timer(
        m_finish_timeout,
        [weak = std::weak_ptr<pending_apply>(pending), session, logger, id]() {
            if (auto state = weak.lock()) {
                std::lock_guard<std::mutex> lock(state->mutex);
                auto response = state->take_reply();
                if (!response) return;
                if (state->request_id) {
                    session->remove_pending_apply_request(*state->request_id);
                }
                RCLCPP_WARN(logger, "Apply timed out: session=%s", id.c_str());
                response->error_json(504,
                                     "Timed out waiting for camera response");
            }
        },
        m_calibration_group, m_node_context->get_node_base_interface().get(),
        m_node_context->get_node_timers_interface().get(), false);

    std::lock_guard<std::mutex> lock(pending->mutex);
    try {
        const auto sent = session->apply(
            [pending, session, logger, id](apply_client::SharedFuture future) {
                (void)session;  // Keep the session and its ROS client alive.
                std::lock_guard<std::mutex> callback_lock(pending->mutex);
                auto http_reply = pending->take_reply();
                if (!http_reply) return;
                try {
                    const auto service_response = future.get();
                    const auto status = service_response->success ? 200 : 409;
                    (*http_reply)(*service_response, status);
                } catch (const std::exception& error) {
                    RCLCPP_ERROR(logger, "Apply receive failed: session=%s error=%s",
                                 id.c_str(), error.what());
                    http_reply->error_json(500,
                                           "Failed to receive camera response");
                }
            });
        pending->request_id = sent.request_id;
        pending->timer->reset();
    } catch (const std::exception& error) {
        if (pending->request_id) {
            session->remove_pending_apply_request(*pending->request_id);
        }
        RCLCPP_ERROR(
            logger,
            "Apply send failed: session=%s request_id=%" PRId64
            " error=%s http_status=500",
            id.c_str(), pending->request_id.value_or(-1), error.what());
        if (auto response = pending->take_reply()) {
            response->error_json(
                500, "Failed to send camera set_camera_info request");
        }
    }
}

void calibration_server::handle_finish(
    http::core::request_context ctx,
    http::endpoint::deferred_reply<finish_response> reply) {
    if (!m_calibration_client) {
        reply.error_json(500, "Calibration client is not initialized");
        return;
    }
    const auto session =
        m_calibration_client->find_session(ctx.param<std::string>("id"));
    if (!session) {
        reply.error_json(404, "Calibration session not found");
        return;
    }
    if (session->result()) {
        reply.error_json(409, "Calibration session has already completed");
        return;
    }
    if (!session->finish_service_is_ready()) {
        reply.error_json(503, "Calibration finish service is not available");
        return;
    }

    auto pending = std::make_shared<pending_finish>(reply);
    pending->timer = rclcpp::create_wall_timer(
        m_finish_timeout,
        [weak = std::weak_ptr<pending_finish>(pending), session]() {
            if (auto state = weak.lock()) {
                std::lock_guard<std::mutex> lock(state->mutex);
                if (auto response = state->take_reply()) {
                    if (state->request_id) {
                        session->remove_pending_finish_request(
                            *state->request_id);
                    }
                    response->error_json(
                        504,
                        "Timed out waiting for calibration finish response; "
                        "check session status before retrying");
                }
            }
        },
        m_calibration_group, m_node_context->get_node_base_interface().get(),
        m_node_context->get_node_timers_interface().get(), false);

    std::lock_guard<std::mutex> lock(pending->mutex);
    try {
        const auto request = session->finish(
            [pending](calibration_client::finish_client::SharedFuture future) {
                std::lock_guard<std::mutex> lock(pending->mutex);
                auto http_reply = pending->take_reply();
                if (!http_reply) {
                    return;
                }
                try {
                    const auto service_response = future.get();
                    (*http_reply)(*service_response,
                                  service_response->accepted ? 202 : 409);
                } catch (const std::exception&) {
                    http_reply->error_json(
                        500, "Failed to receive calibration finish response");
                }
            });
        pending->request_id = request.request_id;
        pending->timer->reset();
    } catch (const std::exception& error) {
        if (pending->request_id) {
            session->remove_pending_finish_request(*pending->request_id);
        }
        RCLCPP_ERROR(get_logger(), "Failed to finish calibration: %s",
                     error.what());
        if (auto response = pending->take_reply()) {
            response->error_json(500,
                                 "Failed to send calibration finish request");
        }
    }
}

void calibration_server::handle_status(
    http::core::request_context ctx,
    http::endpoint::deferred_reply<calibration_status> reply) {
    if (!m_calibration_client) {
        reply.error_json(500, "Calibration client is not initialized");
        return;
    }

    const auto id = ctx.param<std::string>("id");
    const auto session = m_calibration_client->find_session(id);
    if (!session) {
        reply.error_json(404, "Calibration session not found");
        return;
    }

    reply(to_status(*session), 200);
}

void calibration_server::handle_sessions(
    http::core::request_context /*ctx*/,
    http::endpoint::deferred_reply<std::vector<calibration_status>> reply) {
    if (!m_calibration_client) {
        reply.error_json(500, "Calibration client is not initialized");
        return;
    }

    const auto sessions = m_calibration_client->sessions();
    std::vector<calibration_status> response;
    response.reserve(sessions.size());
    for (const auto& session : sessions) {
        if (!session->has_goal_id()) {
            continue;
        }
        response.push_back(to_status(*session));
    }
    reply(response, 200);
}

calibration_status calibration_server::to_status(
    const calibration_client::session& session) {
    calibration_status response;
    response.goal_id = session.goal_id();
    response.camera_namespace = session.camera_namespace();
    response.calibration_method = session.calibration_method();
    const auto result = session.result();
    if (const auto feedback = session.snapshot()) {
        response.feedback = *feedback;
    }
    if (result) {
        if (result->result) {
            response.result = *result->result;
        }
        switch (result->code) {
            case rclcpp_action::ResultCode::SUCCEEDED:
                response.state = result->result && result->result->success
                                     ? "succeeded"
                                     : "failed";
                break;
            case rclcpp_action::ResultCode::ABORTED:
                response.state = "failed";
                break;
            case rclcpp_action::ResultCode::CANCELED:
                response.state = "canceled";
                break;
            default:
                response.state = "unknown";
                break;
        }
    }
    return response;
}

void calibration_server::handle_start(
    http::core::request_context /*ctx*/, calibration_goal request,
    http::endpoint::deferred_reply<calibration_accepted> reply) {
    if (!m_calibration_client) {
        reply.error_json(500, "Calibration client is not initialized");
        return;
    }

    auto timer = std::make_shared<rclcpp::TimerBase::SharedPtr>();

    *timer = rclcpp::create_wall_timer(
        std::chrono::seconds(5),
        [reply,
         weak_timer = std::weak_ptr<rclcpp::TimerBase::SharedPtr>(timer)]() {
            if (auto timer_holder = weak_timer.lock()) {
                (*timer_holder)->cancel();

                reply.error_json(
                    504, "Timed out waiting for calibration goal acceptance");
            }
        },
        m_calibration_group, m_node_context->get_node_base_interface().get(),
        m_node_context->get_node_timers_interface().get(), false);
    (*timer)->reset();

    try {
        m_calibration_client->start(
            request,
            [reply, timer](calibration_client::goal_handle::SharedPtr handle) {
                (*timer)->cancel();

                if (!handle) {
                    reply.error_json(409, "Calibration goal was rejected");
                    return;
                }

                calibration_accepted response;
                response.goal_id =
                    rclcpp_action::to_string(handle->get_goal_id());

                reply(response, 202);
            });
    } catch (const std::exception& error) {
        (*timer)->cancel();

        RCLCPP_ERROR(get_logger(), "Failed to send calibration goal: %s",
                     error.what());

        reply.error_json(500, "Failed to send calibration goal");
    }
}

}  // namespace clover2_http_plugins

#include <pluginlib/class_list_macros.hpp>

PLUGINLIB_EXPORT_CLASS(clover2_http_plugins::calibration_server,
                       clover2_http::base_plugin)
