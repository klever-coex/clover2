#pragma once

// ROS2
#include <rclcpp/duration.hpp>

// STL
#include <cmath>
#include <cstdint>
#include <limits>
#include <optional>

namespace clover2_optical_flow::detail {

inline std::optional<std::uint32_t> integration_time_us(
    const std::optional<rclcpp::Duration>& interval, double max_interval) {
    if (!interval || !std::isfinite(max_interval) ||
        interval->seconds() > max_interval) {
        return std::nullopt;
    }

    // Round to the nearest microsecond before checking the MAVLink field.
    const auto ns = interval->nanoseconds();
    const auto us = ns / 1000 + (ns % 1000 >= 500);

    if (us <= 0 || us > std::numeric_limits<std::uint32_t>::max()) {
        return std::nullopt;
    }

    return static_cast<std::uint32_t>(us);
}

}  // namespace clover2_optical_flow::detail
