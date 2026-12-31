#pragma once

// clover2
#include <clover2_common/node_interfaces/node_parameters_watcher_interface.hpp>

// ROS2
#include <rclcpp/node_interfaces/node_interfaces.hpp>
#include <rclcpp/node_interfaces/node_parameters_interface.hpp>

// STL
#include <string>

namespace clover2_optical_flow::detail {

using ParameterCallback = clover2_common::node_interfaces::
    NodeParametersWatcherInterface::ParameterFunctorT;

struct parameter_interfaces {
    rclcpp::node_interfaces::NodeInterfaces<
        rclcpp::node_interfaces::NodeParametersInterface,
        clover2_common::node_interfaces::NodeParametersWatcherInterface>
        node;
    ParameterCallback require_inactive;
};

template <typename T>
void declare_and_watch_parameter(
    parameter_interfaces& interfaces, const std::string& name, T& value,
    ParameterCallback validate = {},
    const rcl_interfaces::msg::ParameterDescriptor& descriptor =
        rcl_interfaces::msg::ParameterDescriptor()) {
    const auto parameters = interfaces.node.get_node_parameters_interface();

    if (!parameters->has_parameter(name)) {
        const auto watcher =
            interfaces.node.get_node_parameters_watcher_interface();
        watcher->declare_and_watch_parameter(
            name, rclcpp::ParameterValue(value),
            [parameters, require_inactive = interfaces.require_inactive,
             validate](const rclcpp::Parameter& p) {
                if (!parameters->has_parameter(p.get_name())) {
                    return;
                }

                require_inactive(p);

                if (validate) {
                    validate(p);
                }
            },
            descriptor);
    }

    const auto parameter = parameters->get_parameter(name);

    if (validate) {
        validate(parameter);
    }

    value = parameter.get_value<T>();
}

}  // namespace clover2_optical_flow::detail
