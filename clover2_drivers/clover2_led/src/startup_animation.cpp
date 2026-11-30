#include <clover2_led/startup_animation.hpp>

// clover2
#include <clover2_common/util/parameter.hpp>

// STL
#include <algorithm>
#include <string>

namespace clover2_led::startup_animation {
namespace {

constexpr double k_default_period = 2.0;
constexpr double k_default_brightness = 1.0;
constexpr double k_default_duration = 0.0;

}  // namespace

std::optional<animation::base_animation::Request> make_request(
    rclcpp::Node& node) {
    std::string animation_name;
    clover2_common::util::safe_declare_and_get(&node, k_animation_param,
                                               std::string{}, animation_name);

    if (animation_name.empty()) {
        return std::nullopt;
    }

    animation::base_animation::Request req;
    req.animation_name = animation_name;

    double period = k_default_period;
    clover2_common::util::safe_declare_and_get(
        &node, "startup_animation_period", k_default_period, period);
    req.period = static_cast<float>(std::max(period, 0.0));

    double brightness = k_default_brightness;
    clover2_common::util::safe_declare_and_get(
        &node, "startup_animation_brightness", k_default_brightness,
        brightness);
    req.brightness = static_cast<float>(std::clamp(brightness, 0.0, 1.0));

    double duration = k_default_duration;
    clover2_common::util::safe_declare_and_get(
        &node, "startup_animation_duration", k_default_duration, duration);
    req.duration = static_cast<float>(std::max(duration, 0.0));

    return req;
}

}  // namespace clover2_led::startup_animation
