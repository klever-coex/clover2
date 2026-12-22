#pragma once

// clover2
#include <clover2_led/animation/base_animation.hpp>

// ROS2
#include <rclcpp/rclcpp.hpp>

// STL
#include <optional>
#include <string>

namespace clover2_led::startup_animation {

constexpr const char* k_animation_param = "startup_animation";

std::optional<animation::base_animation::Request> make_request(
    rclcpp::Node& node);

}  // namespace clover2_led::startup_animation
