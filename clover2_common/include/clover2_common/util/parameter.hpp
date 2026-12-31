#pragma once

// clover2
#include <clover2_common/node_interfaces/node_parameters_watcher_interface.hpp>

// ROS2
#include <rclcpp/node_interfaces/get_node_parameters_interface.hpp>
#include <rclcpp/parameter_map.hpp>
#include <rclcpp/rclcpp.hpp>

namespace clover2_common::util {

using ParameterDescriptor = rcl_interfaces::msg::ParameterDescriptor;
using ParameterFunctorT = clover2_common::node_interfaces::
    NodeParametersWatcherInterface::ParameterFunctorT;

template <typename NodeT, typename ParameterT>
void declare_parameter_if_not_declared(
    NodeT node, const std::string& parameter_name,
    const ParameterT& default_value,
    const ParameterDescriptor& parameter_descriptor = ParameterDescriptor()) {
    auto value = rclcpp::ParameterValue(default_value);

    auto param_iface =
        rclcpp::node_interfaces::get_node_parameters_interface(node);

    if (!param_iface->has_parameter(parameter_name)) {
        param_iface->declare_parameter(parameter_name, value,
                                       parameter_descriptor);
    }
}

template <typename NodeT, typename ParameterT>
void safe_declare_and_get(
    NodeT node, const std::string& parameter_name,
    const ParameterT& default_value, ParameterT& read_value,
    const ParameterDescriptor& parameter_descriptor = ParameterDescriptor()) {
    declare_parameter_if_not_declared(node, parameter_name, default_value,
                                      parameter_descriptor);

    auto param_iface =
        rclcpp::node_interfaces::get_node_parameters_interface(node);
    auto pv = param_iface->get_parameter(parameter_name).get_parameter_value();
    read_value = pv.template get<ParameterT>();
}

template <typename NodeT, typename ParameterT>
void safe_declare_and_get(
    NodeT node, const std::string& parameter_name, ParameterT& read_value,
    const ParameterDescriptor& parameter_descriptor = ParameterDescriptor()) {
    safe_declare_and_get(node, parameter_name, read_value, read_value,
                         parameter_descriptor);
}

template <typename ParameterT, typename NodeParametersWatcherT>
void declare_and_watch_parameter(NodeParametersWatcherT& parameters_watcher,
                                 const std::string& name,
                                 const ParameterT& default_value,
                                 ParameterFunctorT cb,
                                 const std::string& description = "",
                                 const std::string& additional_constraints = "",
                                 bool read_only = false,
                                 bool ignore_override = false) {
    auto untyped_value = rclcpp::ParameterValue(default_value);

    auto descriptor = rcl_interfaces::msg::ParameterDescriptor();
    descriptor.name = name;
    descriptor.description = description;
    descriptor.additional_constraints = additional_constraints;
    descriptor.read_only = read_only;

    parameters_watcher->declare_and_watch_parameter(
        name, untyped_value, cb, descriptor, ignore_override);
}

template <typename ParameterT, typename NodeParametersWatcherT>
void declare_and_watch_parameter(
    NodeParametersWatcherT& parameters_watcher, const std::string& name,
    const ParameterT& default_value, ParameterFunctorT cb,
    const rcl_interfaces::msg::ParameterDescriptor& descriptor =
        rcl_interfaces::msg::ParameterDescriptor(),
    bool ignore_override = false) {
    parameters_watcher.declare_and_watch_parameter(
        name, rclcpp::ParameterValue(default_value), cb, descriptor,
        ignore_override);
}

inline rcl_interfaces::msg::ParameterDescriptor integer_range(
    std::int64_t min, std::int64_t max) {
    rcl_interfaces::msg::ParameterDescriptor descriptor;
    auto& range = descriptor.integer_range.emplace_back();
    range.from_value = min;
    range.to_value = max;
    return descriptor;
}

inline rcl_interfaces::msg::ParameterDescriptor float_range(double min,
                                                            double max) {
    rcl_interfaces::msg::ParameterDescriptor descriptor;
    auto& range = descriptor.floating_point_range.emplace_back();
    range.from_value = min;
    range.to_value = max;
    return descriptor;
}

}  // namespace clover2_common::util
