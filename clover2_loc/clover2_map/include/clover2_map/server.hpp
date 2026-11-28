#pragma once

// clover2
#include <clover2_common/node.hpp>
#include <clover2_map/diagnostics/map_server_task.hpp>
#include <clover2_map/io/storage.hpp>

// ROS2
#include <clover2_pose_msgs/msg/marker_map.hpp>
#include <clover2_pose_msgs/srv/get_map.hpp>
#include <clover2_pose_msgs/srv/list_maps.hpp>
#include <clover2_pose_msgs/srv/modify_map.hpp>
#include <clover2_pose_msgs/srv/switch_map.hpp>

#include <rclcpp/rclcpp.hpp>
#include <std_msgs/msg/empty.hpp>
#include <tf2_ros/transform_broadcaster.hpp>

// STL
#include <memory>

namespace clover2_map {

class server : public clover2_common::node {
public:
    using SharedPtr = std::shared_ptr<server>;

    explicit server(const rclcpp::NodeOptions& options = rclcpp::NodeOptions());

private:
    void map_callback(
        const clover2_pose_msgs::srv::GetMap::Request::SharedPtr request,
        clover2_pose_msgs::srv::GetMap::Response::SharedPtr response);

    void modify_map_callback(
        const clover2_pose_msgs::srv::ModifyMap::Request::SharedPtr request,
        clover2_pose_msgs::srv::ModifyMap::Response::SharedPtr response);

    void list_maps_callback(
        const clover2_pose_msgs::srv::ListMaps::Request::SharedPtr request,
        clover2_pose_msgs::srv::ListMaps::Response::SharedPtr response);

    void switch_map_callback(
        const clover2_pose_msgs::srv::SwitchMap::Request::SharedPtr request,
        clover2_pose_msgs::srv::SwitchMap::Response::SharedPtr response);

    void publish_tf_snapshot();

    void update_map();

    io::storage m_storage;

    bool m_send_tf{true};
    std::shared_ptr<tf2_ros::TransformBroadcaster> m_tf_broadcaster;
    rclcpp::TimerBase::SharedPtr m_tf_timer;

    rclcpp::Service<clover2_pose_msgs::srv::GetMap>::SharedPtr m_map_service;
    rclcpp::Service<clover2_pose_msgs::srv::ModifyMap>::SharedPtr
        m_modify_map_service;
    rclcpp::Service<clover2_pose_msgs::srv::ListMaps>::SharedPtr
        m_list_maps_service;
    rclcpp::Service<clover2_pose_msgs::srv::SwitchMap>::SharedPtr
        m_switch_map_service;
    rclcpp::Publisher<std_msgs::msg::Empty>::SharedPtr m_map_update_pub;
};

}  // namespace clover2_map
