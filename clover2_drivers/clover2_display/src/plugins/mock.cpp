#include <clover2_common/util/parameter.hpp>
#include <clover2_display/device/base_device.hpp>

#include <stdexcept>
#include <string>
#include <vector>

namespace clover2_display::device {

class mock : public base_device {
public:
    mock() = default;

protected:
    void on_initialize() override {
        auto parameters_interface =
            get_node_context()->get_node_parameters_interface();

        const auto read = [&parameters_interface, this](
                              const std::string& suffix, auto default_value) {
            const auto name = get_name() + "." + suffix;
            clover2_common::util::declare_parameter_if_not_declared(
                parameters_interface, name, default_value);

            rclcpp::Parameter value;
            parameters_interface->get_parameter(name, value);
            return value;
        };

        const auto width = read("width", 128).as_int();
        const auto height = read("height", 64).as_int();
        const auto max_fps = read("max_fps", 10.0).as_double();
        const auto encodings =
            read("supported_encodings", std::vector<std::string>{"mono8"})
                .as_string_array();

        if (width <= 0 || height <= 0) {
            throw std::runtime_error("mock: width and height must be positive");
        }

        if (max_fps <= 0.0) {
            throw std::runtime_error("mock: max_fps must be positive");
        }

        if (encodings.empty()) {
            throw std::runtime_error(
                "mock: supported_encodings must not be empty");
        }

        info().width = static_cast<uint32_t>(width);
        info().height = static_cast<uint32_t>(height);
        info().max_fps = max_fps;
        info().supported_encodings = encodings;

        RCLCPP_INFO(get_logger(),
                    "mock initialized: %ux%u, max_fps=%.1f, encodings=%zu",
                    info().width, info().height, info().max_fps,
                    info().supported_encodings.size());
    }

    void on_cleanup() override {}

    void write_raw_frame(
        const clover2_display::data::display_frame& /*frame*/) override {}
};

}  // namespace clover2_display::device

#include <pluginlib/class_list_macros.hpp>

PLUGINLIB_EXPORT_CLASS(clover2_display::device::mock,
                       clover2_display::device::base_device)
