#include <clover2_optical_flow/optical_flow.hpp>

#include <cv_bridge/cv_bridge.hpp>
#include <diagnostic_msgs/msg/diagnostic_array.hpp>
#include <gtest/gtest.h>
#include <lifecycle_msgs/msg/state.hpp>

#include <chrono>
#include <map>
#include <string>
#include <thread>

namespace clover2_optical_flow {
namespace {

using namespace std::chrono_literals;
using status = diagnostic_msgs::msg::DiagnosticStatus;
using array = diagnostic_msgs::msg::DiagnosticArray;
using state = lifecycle_msgs::msg::State;

std::string value(const status& stat, const std::string& key) {
    for (const auto& item : stat.values) {
        if (item.key == key) {
            return item.value;
        }
    }

    return {};
}

class flow_diagnostics : public testing::Test {
protected:
    void SetUp() override {
        rclcpp::NodeOptions options;
        options.use_intra_process_comms(true);
        options.parameter_overrides({
            rclcpp::Parameter("autostart", false),
            rclcpp::Parameter("diagnostic_updater.period", 60.0),
            rclcpp::Parameter("tf.robot_frame", "camera"),
        });
        flow = std::make_shared<optical_flow>(options);
        source =
            std::make_shared<rclcpp::Node>("flow_diagnostic_test", options);
        subscription = source->create_subscription<array>(
            "/diagnostics", 20, [this](array::ConstSharedPtr msg) {
                for (const auto& item : msg->status) {
                    const auto pos = item.name.rfind('/');

                    if (pos != std::string::npos) {
                        report[item.name.substr(pos + 1)] = item;
                    }
                }
            });
        images = source->create_publisher<sensor_msgs::msg::Image>(
            "/optical_flow/input/image_raw", 1);
        calibration = source->create_publisher<sensor_msgs::msg::CameraInfo>(
            "/optical_flow/input/camera_info", 1);
        executor.add_node(source);
        executor.add_node(flow->get_node_base_interface());
        ASSERT_EQ(flow->configure().id(), state::PRIMARY_STATE_INACTIVE);
        ASSERT_EQ(flow->activate().id(), state::PRIMARY_STATE_ACTIVE);
        info.width = info.height = 128;
        info.header.frame_id = "camera";
        info.distortion_model = "plumb_bob";
        info.d.resize(5);
        info.k = {100, 0, 64, 0, 100, 64, 0, 0, 1};
        cv::RNG(42).fill(image, cv::RNG::UNIFORM, 0, 256);
    }

    void update() {
        // Drain startup notifications before requesting a complete report.
        executor.spin_all(100ms);
        report.clear();
        flow->get_node_diagnostics_interface()->force_update();
        executor.spin_all(100ms);
        ASSERT_EQ(report.count("lifecycle_state"), 1u);
    }

    void send_info() {
        calibration->publish(info);
        executor.spin_all(100ms);
    }

    void send_image() {
        stamp += 20000000;
        info.header.stamp = rclcpp::Time(stamp, RCL_ROS_TIME);
        images->publish(
            *cv_bridge::CvImage(info.header, "mono8", image).toImageMsg());
        executor.spin_all(100ms);
    }

    std::map<std::string, status> report;
    rclcpp::executors::SingleThreadedExecutor executor;
    std::shared_ptr<optical_flow> flow;
    rclcpp::Node::SharedPtr source;
    rclcpp::Subscription<array>::SharedPtr subscription;
    rclcpp::Publisher<sensor_msgs::msg::Image>::SharedPtr images;
    rclcpp::Publisher<sensor_msgs::msg::CameraInfo>::SharedPtr calibration;
    sensor_msgs::msg::CameraInfo info;
    cv::Mat image{cv::Size(128, 128), CV_8UC1};
    std::int64_t stamp{1000000000};
};

TEST_F(flow_diagnostics, reports_input_output_and_stale_data) {
    update();
    ASSERT_EQ(report.size(), 3u);
    EXPECT_EQ(report.at("input").level, status::WARN);
    EXPECT_EQ(report.at("output").level, status::WARN);

    send_image();
    update();
    EXPECT_EQ(value(report.at("input"), "Calibration"), "missing");
    EXPECT_EQ(value(report.at("input"), "Rejected images"), "1");

    send_info();
    send_image();
    send_image();
    update();
    EXPECT_EQ(report.at("input").level, status::OK);
    EXPECT_EQ(value(report.at("input"), "Rejected images"), "0");
    EXPECT_EQ(report.at("output").level, status::OK);
    EXPECT_EQ(value(report.at("output"), "Samples"), "1");
    EXPECT_FALSE(value(report.at("output"), "Mean quality").empty());

    update();
    EXPECT_EQ(value(report.at("output"), "Samples"), "0");
    EXPECT_TRUE(value(report.at("output"), "Mean quality").empty());
    EXPECT_FALSE(value(report.at("output"), "Last quality").empty());

    std::this_thread::sleep_for(diagnostics::stale_timeout + 20ms);
    update();

    EXPECT_EQ(report.at("input").level, status::STALE);
    EXPECT_EQ(report.at("output").level, status::STALE);

    info.k[0] = 0;
    send_info();
    send_image();
    update();
    EXPECT_EQ(report.at("input").level, status::WARN);
    EXPECT_EQ(report.at("output").level, status::OK);

    stamp += 1000000000;
    send_image();
    update();
    EXPECT_EQ(value(report.at("output"), "Invalid intervals"), "1");
    EXPECT_EQ(report.at("output").level, status::WARN);

    image.setTo(0);
    send_image();
    send_image();
    update();
    EXPECT_EQ(report.at("output").message, "Estimator returned no flow");
    EXPECT_EQ(report.at("output").level, status::WARN);
}

TEST_F(flow_diagnostics, resumes_with_the_frame_after_a_gap) {
    send_info();
    send_image();
    stamp += 1000000000;
    send_image();
    send_image();
    update();

    const auto& output = report.at("output");
    EXPECT_EQ(output.level, status::OK);
    EXPECT_EQ(value(output, "Invalid intervals"), "1");
    EXPECT_EQ(value(output, "Rejected pairs"), "1");
    EXPECT_EQ(value(output, "Samples"), "1");
}

TEST_F(flow_diagnostics, rolls_back_registrations_after_partial_activation) {
    ASSERT_EQ(flow->deactivate().id(), state::PRIMARY_STATE_INACTIVE);
    auto blocker = flow->get_node_diagnostics_interface()->add(
        "/vision/optical_flow/output",
        [](auto& stat) { stat.summary(status::OK, "Reserved"); });
    clover2_common::CallbackReturn result;
    ASSERT_EQ(flow->activate(result).id(), state::PRIMARY_STATE_INACTIVE);
    EXPECT_EQ(result, clover2_common::CallbackReturn::FAILURE);
    update();
    ASSERT_EQ(report.size(), 2u);
    EXPECT_EQ(report.at("output").message, "Reserved");

    blocker.reset();
    ASSERT_EQ(flow->activate().id(), state::PRIMARY_STATE_ACTIVE);
    update();
    EXPECT_EQ(report.size(), 3u);
    EXPECT_EQ(report.at("output").level, status::WARN);
}

TEST_F(flow_diagnostics, phase_replaces_lk_and_reports_missing_tf) {
    ASSERT_EQ(flow->deactivate().id(), state::PRIMARY_STATE_INACTIVE);
    update();
    EXPECT_EQ(report.size(), 1u);
    ASSERT_TRUE(flow->set_parameter(rclcpp::Parameter("estimator", "phase"))
                    .successful);
    ASSERT_TRUE(
        flow->set_parameter(rclcpp::Parameter("tf.robot_frame", "missing"))
            .successful);
    ASSERT_EQ(flow->activate().id(), state::PRIMARY_STATE_ACTIVE);
    send_info();
    send_image();
    send_image();
    update();
    ASSERT_EQ(report.size(), 3u);
    EXPECT_EQ(report.at("input").level, status::OK);
    EXPECT_EQ(report.at("output").level, status::ERROR);
    EXPECT_EQ(value(report.at("output"), "Required TF failures"), "1");
    EXPECT_EQ(value(report.at("output"), "Samples"), "0");
}

}  // namespace
}  // namespace clover2_optical_flow
