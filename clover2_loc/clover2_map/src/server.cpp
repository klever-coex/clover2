// clover2
#include <clover2_map/server.hpp>

// ROS2
#include <rclcpp/logger.hpp>
#include <tf2/LinearMath/Transform.hpp>
#include <tf2_eigen/tf2_eigen.hpp>
#include <tf2_geometry_msgs/tf2_geometry_msgs.hpp>

// STL
#include <algorithm>
#include <chrono>
#include <filesystem>
#include <stdexcept>

namespace clover2_map {

server::server(const rclcpp::NodeOptions& options)
    : clover2_common::node("map_server", options)
    , m_storage(get_logger().get_child("storage")) {
    auto diagnostic_interface = get_node_diagnostics_interface();
    diagnostic_interface->add<diagnostics::map_server_task>();
    auto& task = diagnostic_interface->get<diagnostics::map_server_task>();
    task.set_file_getter([this]() { return m_storage.active_file(); });
    task.set_frame_id_getter([this]() { return m_storage.map().frame_id; });
    task.set_marker_count_getter(
        [this]() { return static_cast<int>(m_storage.map().markers.size()); });
    task.set_map_valid_getter([this]() { return m_storage.is_open(); });

    rclcpp::QoS qos_notification =
        rclcpp::QoS(rclcpp::KeepLast(1)).transient_local().reliable();
    m_map_update_pub = create_publisher<std_msgs::msg::Empty>("~/map_update",
                                                              qos_notification);
    m_tf_broadcaster = std::make_shared<tf2_ros::TransformBroadcaster>(this);

    auto map_group = get_node_base_interface()->get_default_callback_group();

    m_tf_timer = create_wall_timer(
        std::chrono::seconds(1), std::bind(&server::publish_tf_snapshot, this),
        map_group);

    declare_and_watch_parameter<std::string>(
        "maps_dir", "",
        [this](const rclcpp::Parameter& p) {
            m_storage.set_dir(p.as_string());
        },
        "Directory with map files. Empty derives it from the initial "
        "map file location.");

    declare_and_watch_parameter<std::string>(
        "map", "",
        [this](const rclcpp::Parameter& p) {
            const auto value = p.as_string();
            if (value.empty()) {
                if (m_storage.is_open()) {
                    throw std::runtime_error(
                        "Cannot unload the map at runtime");
                }
                return;  // start without a map
            }

            const auto path = m_storage.resolve(value);
            if (m_storage.is_active(path)) {
                return;
            }

            m_storage.open(path);
            update_map();
        },
        "Map file to load: path relative to maps_dir or absolute path "
        "inside it.");

    declare_and_watch_parameter<bool>(
        "send_tf", true,
        [this](const rclcpp::Parameter& p) { m_send_tf = p.as_bool(); },
        "Publish marker transforms as dynamic TF");

    m_map_service = create_service<clover2_pose_msgs::srv::GetMap>(
        "~/get_map",
        std::bind(&server::map_callback, this, std::placeholders::_1,
                  std::placeholders::_2),
        rclcpp::ServicesQoS(), map_group);

    m_modify_map_service = create_service<clover2_pose_msgs::srv::ModifyMap>(
        "~/modify_map",
        std::bind(&server::modify_map_callback, this, std::placeholders::_1,
                  std::placeholders::_2),
        rclcpp::ServicesQoS(), map_group);

    m_list_maps_service = create_service<clover2_pose_msgs::srv::ListMaps>(
        "~/list_maps",
        std::bind(&server::list_maps_callback, this, std::placeholders::_1,
                  std::placeholders::_2),
        rclcpp::ServicesQoS(), map_group);

    m_switch_map_service = create_service<clover2_pose_msgs::srv::SwitchMap>(
        "~/switch_map",
        std::bind(&server::switch_map_callback, this, std::placeholders::_1,
                  std::placeholders::_2),
        rclcpp::ServicesQoS(), map_group);

    if (m_storage.is_open()) {
        RCLCPP_INFO(get_logger(), "Using map '%s'",
                    m_storage.active_file().c_str());
        update_map();
    }
}

void server::map_callback(
    const clover2_pose_msgs::srv::GetMap::Request::SharedPtr /* request */,
    clover2_pose_msgs::srv::GetMap::Response::SharedPtr response) {
    if (!m_storage.is_open()) {
        response->map = clover2_pose_msgs::msg::MarkerMap();
        return;
    }

    m_storage.map().to_msg(response->map);
}

void server::modify_map_callback(
    const clover2_pose_msgs::srv::ModifyMap::Request::SharedPtr request,
    clover2_pose_msgs::srv::ModifyMap::Response::SharedPtr response) {
    if (!m_storage.is_open()) {
        response->success = false;
        response->error_message = "No map is loaded";
        return;
    }

    auto backup = m_storage.map();

    try {
        auto& m = m_storage.map();
        auto mk = clover2_map::marker::from_msg(request->marker);

        auto find_marker = [&m](int id) {
            return std::find_if(m.markers.begin(), m.markers.end(),
                                [id](const auto& x) { return x.first == id; });
        };

        using Request = clover2_pose_msgs::srv::ModifyMap::Request;

        switch (request->operation) {
            case Request::OPERATION_ADD: {
                if (find_marker(mk.id) != m.markers.end()) {
                    throw std::runtime_error("Marker " + std::to_string(mk.id) +
                                             " already exists");
                }

                if (mk.marker_frame_id.empty()) {
                    mk.marker_frame_id =
                        m.frame_id + "_aruco_" + std::to_string(mk.id);
                }

                m.add_marker(std::move(mk));
                break;
            }

            case Request::OPERATION_EDIT: {
                auto it = find_marker(mk.id);
                if (it == m.markers.end()) {
                    throw std::runtime_error("Marker " + std::to_string(mk.id) +
                                             " not found");
                }

                if (mk.marker_frame_id.empty()) {
                    mk.marker_frame_id =
                        m.frame_id + "_aruco_" + std::to_string(mk.id);
                }

                it->second = std::move(mk);
                break;
            }

            case Request::OPERATION_DELETE: {
                auto it = find_marker(mk.id);
                if (it == m.markers.end()) {
                    throw std::runtime_error("Marker " + std::to_string(mk.id) +
                                             " not found");
                }

                m.markers.erase(it);
                break;
            }

            default:
                throw std::runtime_error("Unknown operation: " +
                                         std::to_string(request->operation));
        }

        m_storage.save();
    } catch (const std::exception& e) {
        m_storage.map() = std::move(backup);

        response->success = false;
        response->error_message = e.what();

        RCLCPP_ERROR(get_logger(), "Modify map failed: %s", e.what());
        return;
    }

    response->success = true;
    update_map();
}

void server::list_maps_callback(
    const clover2_pose_msgs::srv::ListMaps::Request::SharedPtr /* request */,
    clover2_pose_msgs::srv::ListMaps::Response::SharedPtr response) {
    try {
        const auto entries = m_storage.scan();

        response->maps.reserve(entries.size());
        for (const auto& entry : entries) {
            clover2_pose_msgs::msg::MapEntry msg;
            entry.to_msg(msg);
            response->maps.push_back(std::move(msg));
        }

        response->active_file = m_storage.active_file();
        response->success = true;
    } catch (const std::exception& e) {
        response->success = false;
        response->error_message = e.what();

        RCLCPP_ERROR(get_logger(), "List maps failed: %s", e.what());
    }
}

void server::switch_map_callback(
    const clover2_pose_msgs::srv::SwitchMap::Request::SharedPtr request,
    clover2_pose_msgs::srv::SwitchMap::Response::SharedPtr response) {
    using Response = clover2_pose_msgs::srv::SwitchMap::Response;

    if (std::filesystem::path(request->file).is_absolute()) {
        response->result = Response::RESULT_FORBIDDEN_PATH;
        response->error_message = "Absolute paths are not allowed";
        return;
    }

    std::filesystem::path path;
    try {
        path = m_storage.resolve(request->file);
    } catch (const std::invalid_argument& e) {
        response->result = Response::RESULT_FORBIDDEN_PATH;
        response->error_message = e.what();
        return;
    }

    if (!std::filesystem::is_regular_file(path)) {
        response->result = Response::RESULT_MAP_DOES_NOT_EXIST;
        response->error_message = "Map " + request->file + " does not exist";
        return;
    }

    try {
        m_storage.open(path);
    } catch (const std::exception& e) {
        response->result = Response::RESULT_INVALID_MAP_DATA;
        response->error_message = e.what();

        RCLCPP_ERROR(get_logger(), "Switch map failed: %s", e.what());
        return;
    }

    const auto param_result =
        set_parameter(rclcpp::Parameter("map", path.string()));
    if (!param_result.successful) {
        RCLCPP_WARN(get_logger(),
                    "Failed to reflect the active map in the "
                    "'map' parameter: %s",
                    param_result.reason.c_str());
    }

    RCLCPP_INFO(get_logger(), "Switched to map '%s'",
                m_storage.active_file().c_str());

    response->result = Response::RESULT_SUCCESS;
    update_map();
}

void server::publish_tf_snapshot() {
    if (!m_send_tf || !m_storage.is_open()) {
        return;
    }

    const auto& m = m_storage.map();

    for (const auto& [id, mk] : m.markers) {
        if (!mk.pose) {
            continue;
        }

        geometry_msgs::msg::TransformStamped transform;

        transform.header.frame_id = m.frame_id;
        transform.header.stamp = get_clock()->now();
        transform.child_frame_id = mk.marker_frame_id;

        tf2::Transform t;
        tf2::fromMsg(tf2::toMsg(*mk.pose), t);
        tf2::toMsg(t, transform.transform);

        m_tf_broadcaster->sendTransform(transform);
    }
}

void server::update_map() {
    publish_tf_snapshot();
    m_map_update_pub->publish(std_msgs::msg::Empty());
}

}  // namespace clover2_map

#include "rclcpp_components/register_node_macro.hpp"

RCLCPP_COMPONENTS_REGISTER_NODE(clover2_map::server)
