#pragma once

// clover2
#include <clover2_common/node_context.hpp>
#include <clover2_map/data/map.hpp>
#include <clover2_map/data/map_entry.hpp>
#include <clover2_map/diagnostics/map_client_task.hpp>

// ROS2
#include <rclcpp/create_client.hpp>
#include <rclcpp/create_subscription.hpp>
#include <rclcpp/rclcpp.hpp>

// ROS2 msgs
#include <clover2_pose_msgs/msg/marker_map.hpp>
#include <clover2_pose_msgs/srv/get_map.hpp>
#include <clover2_pose_msgs/srv/list_maps.hpp>
#include <clover2_pose_msgs/srv/modify_map.hpp>
#include <clover2_pose_msgs/srv/switch_map.hpp>

#include <std_msgs/msg/empty.hpp>

// STL
#include <functional>
#include <mutex>
#include <string>

namespace clover2_map {

class client : public std::enable_shared_from_this<client> {
public:
    using modify_callback =
        std::function<void(bool success, std::string error_message)>;

    using list_maps_callback =
        std::function<void(bool success, std::string error_message,
                           std::vector<map_entry> maps,
                           std::string active_file)>;

    using switch_map_callback =
        std::function<void(uint8_t result, std::string error_message)>;

    client(
        std::shared_ptr<rclcpp::node_interfaces::NodeBaseInterface> node_base,
        std::shared_ptr<rclcpp::node_interfaces::NodeGraphInterface> node_graph,
        std::shared_ptr<rclcpp::node_interfaces::NodeParametersInterface>
            node_parameters,
        std::shared_ptr<rclcpp::node_interfaces::NodeTopicsInterface>
            node_topics,
        std::shared_ptr<rclcpp::node_interfaces::NodeServicesInterface>
            node_services,
        std::shared_ptr<rclcpp::node_interfaces::NodeLoggingInterface>
            node_logging,
        std::shared_ptr<
            clover2_common::node_interfaces::NodeDiagnosticsInterface>
            node_diagnostics,
        rclcpp::CallbackGroup::SharedPtr cb_group = nullptr,
        std::string map_node_name = "")
        : m_logger(node_logging->get_logger().get_child("map_client"))
        , m_diagnostics(std::move(node_diagnostics))
        , m_map_valid(false) {
        const std::string prefix =
            map_node_name.empty() ? "~/" : (map_node_name + "/");

        rclcpp::SubscriptionOptions options;
        options.callback_group = cb_group;

        m_diagnostics->add<diagnostics::map_client_task>();

        m_diagnostics
            ->get<diagnostics::map_client_task>()  //
            .set_file_getter([this]() { return get_file(); });
        m_diagnostics
            ->get<diagnostics::map_client_task>()  //
            .set_frame_id_getter([this]() { return get_map_id(); });
        m_diagnostics
            ->get<diagnostics::map_client_task>()  //
            .set_marker_count_getter([this]() { return get_count(); });
        m_diagnostics
            ->get<diagnostics::map_client_task>()  //
            .set_map_valid_getter([this]() { return valid(); });

        m_map_update_sub = rclcpp::create_subscription<std_msgs::msg::Empty>(
            node_parameters, node_topics, prefix + "map_update",
            rclcpp::QoS(1).transient_local().reliable(),
            std::bind(&client::map_update_callback, this,
                      std::placeholders::_1),
            options);

        m_get_map_client =
            rclcpp::create_client<clover2_pose_msgs::srv::GetMap>(
                node_base, node_graph, node_services, prefix + "get_map",
                rclcpp::ServicesQoS(), cb_group);

        m_modify_map_client =
            rclcpp::create_client<clover2_pose_msgs::srv::ModifyMap>(
                node_base, node_graph, node_services, prefix + "modify_map",
                rclcpp::ServicesQoS(), cb_group);

        m_list_maps_client =
            rclcpp::create_client<clover2_pose_msgs::srv::ListMaps>(
                node_base, node_graph, node_services, prefix + "list_maps",
                rclcpp::ServicesQoS(), cb_group);

        m_switch_map_client =
            rclcpp::create_client<clover2_pose_msgs::srv::SwitchMap>(
                node_base, node_graph, node_services, prefix + "switch_map",
                rclcpp::ServicesQoS(), cb_group);

        update_map();
    }

    template <typename NodeT>
    explicit client(const NodeT& node,
                    rclcpp::CallbackGroup::SharedPtr cb_group = nullptr,
                    std::string map_node_name = "")
        : client(node->get_node_base_interface(),
                 node->get_node_graph_interface(),
                 node->get_node_parameters_interface(),
                 node->get_node_topics_interface(),
                 node->get_node_services_interface(),
                 node->get_node_logging_interface(),
                 node->get_node_diagnostics_interface(), cb_group,
                 std::move(map_node_name)) {}

    ~client() {
        m_map_update_sub.reset();
        m_get_map_client.reset();

        m_diagnostics->remove<diagnostics::map_client_task>();
    }

    bool valid() const { return m_map_valid; }

    map snapshot() const {
        std::lock_guard<std::recursive_mutex> guard(m_map_mtx);
        return m_map;
    }

    const map& get_map() const { return m_map; }

    std::string get_file() const { return m_map.file; }

    std::string get_map_id() const { return m_map.frame_id; }

    std::string get_dictionary() const { return m_map.dictionary; }

    int get_count() const { return static_cast<int>(m_map.markers.size()); }

    bool has_marker(int id) const {
        return m_map.markers.find(id) != m_map.markers.end();
    }

    const clover2_map::marker& get_marker(int id) const {
        return m_map.markers.at(id);
    }

    void refresh() { update_map(); }

    void modify_marker(uint8_t operation, const clover2_map::marker& mk,
                       modify_callback callback = {}) {
        if (!m_modify_map_client->service_is_ready()) {
            if (callback) {
                callback(false, "modify_map service is not available");
            } else {
                RCLCPP_ERROR(m_logger, "modify_map service is not available");
            }

            return;
        }

        auto request =
            std::make_shared<clover2_pose_msgs::srv::ModifyMap::Request>();
        request->operation = operation;
        mk.to_msg(request->marker);

        m_modify_map_client->async_send_request(
            request,
            [self = shared_from_this(), callback = std::move(callback)](
                rclcpp::Client<clover2_pose_msgs::srv::ModifyMap>::SharedFuture
                    future) {
                if (!future.valid()) {
                    if (callback) {
                        callback(false, "Invalid future");
                    } else {
                        RCLCPP_ERROR(self->m_logger, "Fail to modify map");
                    }
                    return;
                }

                try {
                    auto resp = future.get();
                    if (callback) {
                        callback(resp->success, resp->error_message);
                    } else if (!resp->success) {
                        RCLCPP_ERROR(self->m_logger, "Fail to modify map: %s",
                                     resp->error_message.c_str());
                    }
                } catch (const std::exception& e) {
                    if (callback) {
                        callback(false, e.what());
                    } else {
                        RCLCPP_ERROR(self->m_logger, "Fail to modify map: %s",
                                     e.what());
                    }
                }
            });
    }

    void list_maps(list_maps_callback callback) {
        if (!m_list_maps_client->service_is_ready()) {
            callback(false, "list_maps service is not available", {}, {});
            return;
        }

        auto request =
            std::make_shared<clover2_pose_msgs::srv::ListMaps::Request>();
        m_list_maps_client->async_send_request(
            request,
            [callback = std::move(callback)](
                rclcpp::Client<clover2_pose_msgs::srv::ListMaps>::SharedFuture
                    future) {
                if (!future.valid()) {
                    callback(false, "Invalid future", {}, {});
                    return;
                }

                try {
                    auto resp = future.get();
                    std::vector<map_entry> maps;
                    maps.reserve(resp->maps.size());
                    for (const auto& msg : resp->maps) {
                        maps.push_back(map_entry::from_msg(msg));
                    }
                    callback(resp->success, resp->error_message,
                             std::move(maps), resp->active_file);
                } catch (const std::exception& e) {
                    callback(false, e.what(), {}, {});
                }
            });
    }

    void switch_map(const std::string& file, switch_map_callback callback) {
        if (!m_switch_map_client->service_is_ready()) {
            callback(clover2_pose_msgs::srv::SwitchMap::Response::
                         RESULT_UNDEFINED_FAILURE,
                     "switch_map service is not available");
            return;
        }

        auto request =
            std::make_shared<clover2_pose_msgs::srv::SwitchMap::Request>();
        request->file = file;
        m_switch_map_client->async_send_request(
            request,
            [callback = std::move(callback)](
                rclcpp::Client<clover2_pose_msgs::srv::SwitchMap>::
                    SharedFuture future) {
                if (!future.valid()) {
                    callback(clover2_pose_msgs::srv::SwitchMap::Response::
                                 RESULT_UNDEFINED_FAILURE,
                             "Invalid future");
                    return;
                }

                try {
                    auto resp = future.get();
                    callback(resp->result, resp->error_message);
                } catch (const std::exception& e) {
                    callback(clover2_pose_msgs::srv::SwitchMap::Response::
                                 RESULT_UNDEFINED_FAILURE,
                             e.what());
                }
            });
    }

private:
    void map_update_callback(const std_msgs::msg::Empty::SharedPtr /* msg */) {
        update_map();
    }

    void update_cached_map(const clover2_pose_msgs::msg::MarkerMap& msg) {
        std::lock_guard<std::recursive_mutex> guard(m_map_mtx);

        m_map = clover2_map::map::from_msg(msg);
        m_map_valid = true;
    }

    void update_map() {
        if (!m_get_map_client->service_is_ready()) {
            RCLCPP_WARN(m_logger, "%s service is not available",
                        m_get_map_client->get_service_name());
            return;
        }

        auto map_request =
            std::make_shared<clover2_pose_msgs::srv::GetMap::Request>();
        m_get_map_client->async_send_request(
            map_request,
            [this](rclcpp::Client<clover2_pose_msgs::srv::GetMap>::SharedFuture
                       future) {
                try {
                    if (!future.valid()) {
                        RCLCPP_ERROR(m_logger, "Fail to get map");
                        return;
                    }

                    auto resp = future.get();
                    RCLCPP_INFO(m_logger,
                                "Update map from %s to %s with %zu markers",
                                get_file().c_str(), resp->map.file.c_str(),
                                resp->map.markers.size());

                    update_cached_map(resp->map);
                } catch (const std::exception& e) {
                    RCLCPP_ERROR(m_logger, "Fail to get map: %s", e.what());
                }
            });
    }

    rclcpp::Logger m_logger;
    rclcpp::Subscription<std_msgs::msg::Empty>::SharedPtr m_map_update_sub;
    rclcpp::Client<clover2_pose_msgs::srv::GetMap>::SharedPtr m_get_map_client;
    rclcpp::Client<clover2_pose_msgs::srv::ModifyMap>::SharedPtr
        m_modify_map_client;
    rclcpp::Client<clover2_pose_msgs::srv::ListMaps>::SharedPtr
        m_list_maps_client;
    rclcpp::Client<clover2_pose_msgs::srv::SwitchMap>::SharedPtr
        m_switch_map_client;
    clover2_common::node_interfaces::NodeDiagnosticsInterface::SharedPtr
        m_diagnostics;

    mutable std::recursive_mutex m_map_mtx;

    bool m_map_valid;
    clover2_map::map m_map;
};

}  // namespace clover2_map
