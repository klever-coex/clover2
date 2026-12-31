// clover2
#include <clover2_optical_flow/detail/parameter.hpp>
#include <clover2_optical_flow/estimator/factory.hpp>
#include <clover2_optical_flow/feature_detector/factory.hpp>
#include <clover2_optical_flow/optical_flow.hpp>

// libs
#include <cv_bridge/cv_bridge.hpp>
#include <gtest/gtest.h>
#include <lifecycle_msgs/msg/state.hpp>
#include <opencv2/imgproc.hpp>

// STL
#include <chrono>
#include <limits>
#include <memory>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

namespace clover2_optical_flow {
namespace {

using namespace std::chrono_literals;
using State = lifecycle_msgs::msg::State;

rclcpp::NodeOptions manual_options() {
    rclcpp::NodeOptions options;
    options.append_parameter_override("autostart", false);
    return options;
}

template <typename Predicate>
bool spin_until(rclcpp::executors::SingleThreadedExecutor& executor,
                Predicate predicate, std::chrono::milliseconds timeout) {
    const auto deadline = std::chrono::steady_clock::now() + timeout;

    do {
        executor.spin_some();

        if (predicate()) {
            return true;
        }

        std::this_thread::sleep_for(5ms);
    } while (std::chrono::steady_clock::now() < deadline);

    return false;
}

TEST(lifecycle, autostart_activates_once) {
    auto node = std::make_shared<optical_flow>();
    rclcpp::executors::SingleThreadedExecutor executor;
    executor.add_node(node->get_node_base_interface());
    EXPECT_EQ(node->get_current_state().id(),
              State::PRIMARY_STATE_UNCONFIGURED);
    EXPECT_FALSE(node->has_parameter("lk.window_size"));

    ASSERT_TRUE(spin_until(
        executor,
        [&] {
            return node->get_current_state().id() ==
                   State::PRIMARY_STATE_ACTIVE;
        },
        2s));

    EXPECT_TRUE(node->has_parameter("lk.window_size"));
    ASSERT_EQ(node->deactivate().id(), State::PRIMARY_STATE_INACTIVE);
    executor.spin_some();
    EXPECT_EQ(node->get_current_state().id(), State::PRIMARY_STATE_INACTIVE);
}

TEST(lifecycle, shutdown_releases_resources_from_every_primary_state) {
    for (const auto state :
         {State::PRIMARY_STATE_UNCONFIGURED, State::PRIMARY_STATE_INACTIVE,
          State::PRIMARY_STATE_ACTIVE}) {
        SCOPED_TRACE(state);
        optical_flow node(manual_options());

        if (state != State::PRIMARY_STATE_UNCONFIGURED) {
            ASSERT_EQ(node.configure().id(), State::PRIMARY_STATE_INACTIVE);
        }

        if (state == State::PRIMARY_STATE_ACTIVE) {
            ASSERT_EQ(node.activate().id(), State::PRIMARY_STATE_ACTIVE);
            EXPECT_THROW((void)node.get_node_diagnostics_interface()->add(
                             "/vision/optical_flow/output", [](auto&) {}),
                         std::invalid_argument);
        }

        ASSERT_EQ(node.shutdown().id(), State::PRIMARY_STATE_FINALIZED);
        EXPECT_NO_THROW((void)node.get_node_diagnostics_interface()->add(
            "/vision/optical_flow/output", [](auto&) {}));
    }
}

TEST(parameters, declares_only_selected_algorithms_and_reuses_settings) {
    auto options = manual_options();
    options.append_parameter_override("estimator", "phase");
    options.append_parameter_override("lk.window_size", 25);
    options.append_parameter_override("shi_tomasi.max_corners", 42);
    optical_flow node(options);

    ASSERT_EQ(node.configure().id(), State::PRIMARY_STATE_INACTIVE);
    ASSERT_EQ(node.activate().id(), State::PRIMARY_STATE_ACTIVE);
    EXPECT_FALSE(node.has_parameter("lk.window_size"));
    EXPECT_FALSE(node.has_parameter("grid_shi_tomasi.grid_size"));
    EXPECT_FALSE(node.has_parameter("shi_tomasi.max_corners"));

    ASSERT_EQ(node.deactivate().id(), State::PRIMARY_STATE_INACTIVE);
    ASSERT_TRUE(
        node.set_parameter(rclcpp::Parameter("estimator", "lk")).successful);
    EXPECT_FALSE(node.has_parameter("lk.window_size"));
    ASSERT_EQ(node.activate().id(), State::PRIMARY_STATE_ACTIVE);
    EXPECT_EQ(node.get_parameter("lk.window_size").as_int(), 25);
    EXPECT_TRUE(node.has_parameter("grid_shi_tomasi.grid_size"));
    EXPECT_FALSE(node.has_parameter("shi_tomasi.max_corners"));

    ASSERT_EQ(node.deactivate().id(), State::PRIMARY_STATE_INACTIVE);
    ASSERT_TRUE(node.set_parameter(
                        rclcpp::Parameter("lk.feature_detector", "shi_tomasi"))
                    .successful);
    ASSERT_EQ(node.activate().id(), State::PRIMARY_STATE_ACTIVE);
    EXPECT_EQ(node.get_parameter("shi_tomasi.max_corners").as_int(), 42);

    ASSERT_EQ(node.deactivate().id(), State::PRIMARY_STATE_INACTIVE);
    ASSERT_TRUE(node.set_parameters_atomically(
                        {rclcpp::Parameter("shi_tomasi.max_corners", 37),
                         rclcpp::Parameter("estimator", "phase")})
                    .successful);
    ASSERT_EQ(node.activate().id(), State::PRIMARY_STATE_ACTIVE);
    EXPECT_FALSE(
        node.set_parameter(rclcpp::Parameter("shi_tomasi.max_corners", 10))
            .successful);

    ASSERT_EQ(node.deactivate().id(), State::PRIMARY_STATE_INACTIVE);
    ASSERT_EQ(node.cleanup().id(), State::PRIMARY_STATE_UNCONFIGURED);
    ASSERT_TRUE(
        node.set_parameter(rclcpp::Parameter("estimator", "lk")).successful);
    ASSERT_EQ(node.configure().id(), State::PRIMARY_STATE_INACTIVE);
    ASSERT_EQ(node.activate().id(), State::PRIMARY_STATE_ACTIVE);
    EXPECT_EQ(node.get_parameter("shi_tomasi.max_corners").as_int(), 37);
}

TEST(parameters, active_rejects_only_optical_flow_changes) {
    optical_flow node(manual_options());
    ASSERT_EQ(node.configure().id(), State::PRIMARY_STATE_INACTIVE);
    ASSERT_EQ(node.activate().id(), State::PRIMARY_STATE_ACTIVE);

    for (const auto& p :
         {rclcpp::Parameter("roi", 128), rclcpp::Parameter("max_interval", 0.2),
          rclcpp::Parameter("calc_flow_gyro", true),
          rclcpp::Parameter("tf.local_frame", "odom"),
          rclcpp::Parameter("tf.robot_frame", "camera"),
          rclcpp::Parameter("estimator", "phase"),
          rclcpp::Parameter("lk.feature_detector", "shi_tomasi"),
          rclcpp::Parameter("lk.window_size", 31),
          rclcpp::Parameter("grid_shi_tomasi.grid_size", 4)}) {
        SCOPED_TRACE(p.get_name());
        const auto result = node.set_parameter(p);
        EXPECT_FALSE(result.successful);
        EXPECT_NE(result.reason.find("Deactivate"), std::string::npos);
    }

    EXPECT_FALSE(
        node.set_parameters_atomically({rclcpp::Parameter("use_sim_time", true),
                                        rclcpp::Parameter("roi", 128)})
            .successful);
    EXPECT_FALSE(node.get_parameter("use_sim_time").as_bool());
    EXPECT_TRUE(
        node.set_parameter(rclcpp::Parameter("use_sim_time", true)).successful);
    EXPECT_EQ(node.get_parameter("roi").as_int(), 384);
}

TEST(parameters, rejects_invalid_atomic_changes) {
    optical_flow node(manual_options());
    ASSERT_EQ(node.configure().id(), State::PRIMARY_STATE_INACTIVE);
    ASSERT_EQ(node.activate().id(), State::PRIMARY_STATE_ACTIVE);
    ASSERT_EQ(node.deactivate().id(), State::PRIMARY_STATE_INACTIVE);

    const auto invalid = node.set_parameters_atomically(
        {rclcpp::Parameter("estimator", "phase"), rclcpp::Parameter("roi", 128),
         rclcpp::Parameter("grid_shi_tomasi.grid_size", 0)});
    EXPECT_FALSE(invalid.successful);
    EXPECT_EQ(node.get_parameter("estimator").as_string(), "lk");
    EXPECT_EQ(node.get_parameter("roi").as_int(), 384);
    EXPECT_EQ(node.get_parameter("grid_shi_tomasi.grid_size").as_int(), 8);

    for (const auto& parameter :
         {rclcpp::Parameter("estimator", "unknown"),
          rclcpp::Parameter("lk.feature_detector", "unknown"),
          rclcpp::Parameter("roi", 1),
          rclcpp::Parameter("roi", std::int64_t{1} << 32),
          rclcpp::Parameter("tf.robot_frame", "/base_link"),
          rclcpp::Parameter("max_interval", 0.0),
          rclcpp::Parameter("max_interval", 4295.0),
          rclcpp::Parameter("lk.window_size", 0),
          rclcpp::Parameter("lk.window_size", std::int64_t{1} << 32),
          rclcpp::Parameter("lk.fb_threshold", 0.0),
          rclcpp::Parameter("lk.ransac_threshold", -0.1),
          rclcpp::Parameter("grid_shi_tomasi.quality_level", 0.0)}) {
        EXPECT_FALSE(node.set_parameter(parameter).successful)
            << parameter.get_name();
    }
}

TEST(parameters, roi_and_max_interval_expose_ros_ranges) {
    optical_flow node(manual_options());
    const auto roi = node.describe_parameter("roi").integer_range.at(0);
    EXPECT_EQ(roi.from_value, std::numeric_limits<int>::min());
    EXPECT_EQ(roi.to_value, std::numeric_limits<int>::max());

    for (const int value : {-1, 0, 2}) {
        EXPECT_TRUE(
            node.set_parameter(rclcpp::Parameter("roi", value)).successful);
    }

    const auto interval =
        node.describe_parameter("max_interval").floating_point_range.at(0);
    EXPECT_GT(interval.from_value, 0.0);
    EXPECT_DOUBLE_EQ(interval.to_value, 4294.967295);
    EXPECT_TRUE(
        node.set_parameter(rclcpp::Parameter("max_interval", interval.to_value))
            .successful);
}

TEST(parameters, detectors_apply_ros_overrides_and_enforce_ranges) {
    for (const std::string name : {"shi_tomasi", "grid_shi_tomasi"}) {
        SCOPED_TRACE(name);
        auto options = manual_options();
        options.append_parameter_override(name + ".max_corners", 37);
        optical_flow node(options);
        detail::parameter_interfaces interfaces{
            node, [](const rclcpp::Parameter&) {}};

        auto detector =
            feature_detector::factory::instance().create(name, interfaces);
        EXPECT_EQ(detector->max_points(), 37u);

        for (const auto& parameter :
             {rclcpp::Parameter(name + ".max_corners", 0),
              rclcpp::Parameter(name + ".quality_level", 1.1),
              rclcpp::Parameter(name + ".min_distance", -1.0),
              rclcpp::Parameter(name + ".block_size", 1)}) {
            EXPECT_FALSE(node.set_parameter(parameter).successful)
                << parameter.get_name();
        }

        ASSERT_TRUE(
            node.set_parameter(rclcpp::Parameter(name + ".max_corners", 42))
                .successful);
        detector =
            feature_detector::factory::instance().create(name, interfaces);
        EXPECT_EQ(detector->max_points(), 42u);
    }
}

class test_detector : public feature_detector::base {
public:
    static constexpr const char* name = "test_detector";

    struct config {
        std::string mode{"fast"};

        static config declare_parameters(required_interfaces interfaces) {
            config cfg;
            detail::declare_and_watch_parameter(
                interfaces, "test_detector.mode", cfg.mode,
                [](const rclcpp::Parameter& parameter) {
                    if (parameter.as_string() != "fast" &&
                        parameter.as_string() != "accurate") {
                        throw std::invalid_argument(
                            "Invalid test_detector.mode");
                    }
                });
            return cfg;
        }
    };

    explicit test_detector(config) {}

    size_t max_points() const override { return 10; }

    void detect(const cv::Mat&, std::vector<cv::Point2f>& points) override {
        points.clear();
    }
};

TEST(parameters, detector_validator_rejects_the_whole_transaction) {
    feature_detector::factory::instance().add<test_detector>();
    rclcpp::NodeOptions options;
    options.parameter_overrides(
        {rclcpp::Parameter("autostart", false),
         rclcpp::Parameter("lk.feature_detector", "test_detector")});
    optical_flow node(options);
    ASSERT_EQ(node.configure().id(), State::PRIMARY_STATE_INACTIVE);
    ASSERT_EQ(node.activate().id(), State::PRIMARY_STATE_ACTIVE);
    ASSERT_EQ(node.deactivate().id(), State::PRIMARY_STATE_INACTIVE);

    const auto result = node.set_parameters_atomically(
        {rclcpp::Parameter("lk.window_size", 31),
         rclcpp::Parameter("test_detector.mode", "unknown")});
    EXPECT_FALSE(result.successful);
    EXPECT_EQ(result.reason, "Invalid test_detector.mode");
    EXPECT_EQ(node.get_parameter("lk.window_size").as_int(), 21);
    EXPECT_EQ(node.get_parameter("test_detector.mode").as_string(), "fast");
    EXPECT_TRUE(
        node.set_parameter(rclcpp::Parameter("test_detector.mode", "accurate"))
            .successful);
    EXPECT_EQ(node.get_parameter("test_detector.mode").as_string(), "accurate");

    ASSERT_EQ(node.activate().id(), State::PRIMARY_STATE_ACTIVE);
    EXPECT_FALSE(
        node.set_parameter(rclcpp::Parameter("test_detector.mode", "fast"))
            .successful);
    ASSERT_EQ(node.deactivate().id(), State::PRIMARY_STATE_INACTIVE);
    EXPECT_FALSE(
        node.set_parameter(rclcpp::Parameter("test_detector.mode", "unknown"))
            .successful);
}

TEST(parameters, watches_custom_parameter_without_algorithm_prefix) {
    int validations = 0;
    optical_flow node(manual_options());
    detail::parameter_interfaces interfaces{node,
                                            [](const rclcpp::Parameter&) {}};
    auto validate = [&validations](const rclcpp::Parameter& p) {
        ++validations;

        if (p.as_int() < 0) {
            throw std::invalid_argument("Negative value");
        }
    };

    for (int i = 0; i < 3; ++i) {
        int value = 42;
        detail::declare_and_watch_parameter(interfaces, "custom_threshold",
                                            value, validate);
        EXPECT_EQ(value, 42);
    }

    validations = 0;
    EXPECT_FALSE(node.set_parameter(rclcpp::Parameter("custom_threshold", -1))
                     .successful);
    EXPECT_EQ(validations, 1);
    EXPECT_EQ(node.get_parameter("custom_threshold").as_int(), 42);
}

// A new estimator owns its config and needs no changes in optical_flow.
class test_estimator : public estimator::base {
public:
    static constexpr const char* name = "test_estimator";
    static inline int builds = 0;
    static inline int alive = 0;
    static inline double quality = 0.0;

    struct config {
        double quality{0.5};

        static config declare_parameters(required_interfaces interfaces) {
            config cfg;
            detail::declare_and_watch_parameter(
                interfaces, "test_estimator.quality", cfg.quality);
            return cfg;
        }
    };

    test_estimator(required_interfaces, config cfg) {
        ++builds;
        ++alive;
        quality = cfg.quality;
    }

    ~test_estimator() override { --alive; }

    estimator::result estimate(const cv::Mat&, const cv::Mat&, const cv::Rect&,
                               const camera_geometry&) override {
        return {};
    }
};

TEST(parameters, constructs_estimator_only_on_activation) {
    estimator::factory::instance().add<test_estimator>();
    test_estimator::builds = 0;
    optical_flow node(manual_options());
    ASSERT_TRUE(
        node.set_parameter(rclcpp::Parameter("estimator", "test_estimator"))
            .successful);
    ASSERT_EQ(node.configure().id(), State::PRIMARY_STATE_INACTIVE);
    EXPECT_FALSE(node.has_parameter("test_estimator.quality"));
    EXPECT_EQ(test_estimator::builds, 0);

    ASSERT_EQ(node.activate().id(), State::PRIMARY_STATE_ACTIVE);
    EXPECT_EQ(test_estimator::alive, 1);
    EXPECT_DOUBLE_EQ(test_estimator::quality, 0.5);
    EXPECT_FALSE(
        node.set_parameter(rclcpp::Parameter("test_estimator.quality", 0.8))
            .successful);
    ASSERT_EQ(node.deactivate().id(), State::PRIMARY_STATE_INACTIVE);
    EXPECT_EQ(test_estimator::alive, 0);

    ASSERT_TRUE(
        node.set_parameter(rclcpp::Parameter("test_estimator.quality", 0.7))
            .successful);
    ASSERT_TRUE(
        node.set_parameter(rclcpp::Parameter("test_estimator.quality", 0.9))
            .successful);
    EXPECT_EQ(test_estimator::builds, 1);
    ASSERT_EQ(node.activate().id(), State::PRIMARY_STATE_ACTIVE);
    EXPECT_EQ(test_estimator::builds, 2);
    EXPECT_DOUBLE_EQ(test_estimator::quality, 0.9);
    ASSERT_EQ(node.shutdown().id(), State::PRIMARY_STATE_FINALIZED);
    EXPECT_EQ(test_estimator::alive, 0);
}

TEST(parameters, failed_activation_stays_inactive_and_recovers) {
    auto options = manual_options();
    options.append_parameter_override("lk.feature_detector", "unknown");
    optical_flow node(options);
    ASSERT_EQ(node.configure().id(), State::PRIMARY_STATE_INACTIVE);

    clover2_common::CallbackReturn result;
    ASSERT_EQ(node.activate(result).id(), State::PRIMARY_STATE_INACTIVE);
    EXPECT_EQ(result, clover2_common::CallbackReturn::FAILURE);
    EXPECT_NO_THROW((void)node.get_node_diagnostics_interface()->add(
        "/vision/optical_flow/input", [](auto&) {}));

    ASSERT_TRUE(node.set_parameter(
                        rclcpp::Parameter("lk.feature_detector", "shi_tomasi"))
                    .successful);
    ASSERT_EQ(node.activate().id(), State::PRIMARY_STATE_ACTIVE);
    EXPECT_TRUE(node.has_parameter("shi_tomasi.max_corners"));
    EXPECT_THROW((void)node.get_node_diagnostics_interface()->add(
                     "/vision/optical_flow/input", [](auto&) {}),
                 std::invalid_argument);
}

TEST(lifecycle, independent_camera_inputs_and_reconfiguration) {
    rclcpp::NodeOptions options;
    options.use_intra_process_comms(true);
    options.arguments({"--ros-args", "-r", "__ns:=/flow_parameter_test"});
    options.parameter_overrides(
        {rclcpp::Parameter("autostart", false), rclcpp::Parameter("roi", 128),
         rclcpp::Parameter("tf.robot_frame", "camera_optical"),
         rclcpp::Parameter("lk.feature_detector", "shi_tomasi"),
         rclcpp::Parameter("shi_tomasi.max_corners", 4)});
    auto flow_node = std::make_shared<optical_flow>(options);
    auto source = std::make_shared<rclcpp::Node>(
        "flow_parameter_source",
        rclcpp::NodeOptions().use_intra_process_comms(true));
    auto image_pub = source->create_publisher<sensor_msgs::msg::Image>(
        "/flow_parameter_test/optical_flow/input/image_raw", 1);
    auto info_pub = source->create_publisher<sensor_msgs::msg::CameraInfo>(
        "/flow_parameter_test/optical_flow/input/camera_info", 1);
    std::vector<mavros_msgs::msg::OpticalFlowRad> received;
    auto sub = source->create_subscription<mavros_msgs::msg::OpticalFlowRad>(
        "/flow_parameter_test/mavros/px4flow/raw/send", 10,
        [&received](mavros_msgs::msg::OpticalFlowRad::ConstSharedPtr msg) {
            received.push_back(*msg);
        });

    rclcpp::executors::SingleThreadedExecutor executor;
    executor.add_node(flow_node->get_node_base_interface());
    executor.add_node(source);
    const auto connected = [&] {
        return image_pub->get_subscription_count() > 0 &&
               info_pub->get_subscription_count() > 0 &&
               sub->get_publisher_count() > 0;
    };

    executor.spin_some();
    ASSERT_EQ(flow_node->get_current_state().id(),
              State::PRIMARY_STATE_UNCONFIGURED);
    ASSERT_EQ(flow_node->configure().id(), State::PRIMARY_STATE_INACTIVE);
    EXPECT_FALSE(flow_node->has_parameter("shi_tomasi.max_corners"));
    ASSERT_EQ(flow_node->activate().id(), State::PRIMARY_STATE_ACTIVE);
    ASSERT_TRUE(spin_until(executor, connected, 3s));
    EXPECT_FALSE(flow_node->has_parameter("grid_shi_tomasi.grid_size"));

    cv::Mat image(128, 128, CV_8UC1);
    cv::RNG rng(7);
    rng.fill(image, cv::RNG::UNIFORM, 0, 256);
    cv::GaussianBlur(image, image, cv::Size(), 1.0);
    sensor_msgs::msg::CameraInfo info;
    info.width = info.height = 128;
    info.header.frame_id = "camera_optical";
    info.distortion_model = "plumb_bob";
    info.d.resize(5, 0.0);
    info.k = {100.0, 0.0, 64.0, 0.0, 100.0, 64.0, 0.0, 0.0, 1.0};
    info.r = {1.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 1.0};
    info.p = {100.0, 0.0, 64.0, 0.0, 0.0, 100.0, 64.0, 0.0, 0.0, 0.0, 1.0, 0.0};
    std::int64_t stamp_ns = 1000000000;
    const auto publish_image = [&] {
        auto header = info.header;
        header.stamp = rclcpp::Time(stamp_ns, RCL_ROS_TIME);
        stamp_ns += 20000000;
        image_pub->publish(
            *cv_bridge::CvImage(header, "mono8", image).toImageMsg());
        return spin_until(executor, [&] { return !received.empty(); }, 100ms);
    };

    const auto publish_info = [&] {
        info_pub->publish(info);
        executor.spin_all(50ms);
    };

    EXPECT_FALSE(publish_image());
    EXPECT_FALSE(publish_image());
    publish_info();
    EXPECT_FALSE(publish_image());
    ASSERT_TRUE(publish_image());
    EXPECT_EQ(received.back().integration_time_us, 20000U);
    const auto low_quality = received.back().quality;
    EXPECT_LT(low_quality, 180);
    received.clear();

    // An invalid update must not replace the last valid calibration.
    const auto focal_length = info.k[0];
    info.k[0] = 0.0;
    publish_info();
    ASSERT_TRUE(publish_image());
    received.clear();

    // A change of calibration starts a new pair even at the same resolution.
    info.k[0] = focal_length + 1.0;
    publish_info();
    EXPECT_FALSE(publish_image());
    ASSERT_TRUE(publish_image());
    received.clear();

    ASSERT_EQ(flow_node->deactivate().id(), State::PRIMARY_STATE_INACTIVE);
    ASSERT_TRUE(spin_until(
        executor,
        [&] {
            return image_pub->get_subscription_count() == 0 &&
                   info_pub->get_subscription_count() == 0;
        },
        3s));
    EXPECT_FALSE(publish_image());

    ASSERT_TRUE(flow_node
                    ->set_parameters_atomically(
                        {rclcpp::Parameter("shi_tomasi.max_corners", 100),
                         rclcpp::Parameter("lk.window_size", 31)})
                    .successful);
    EXPECT_FALSE(flow_node
                     ->set_parameters_atomically(
                         {rclcpp::Parameter("shi_tomasi.max_corners", 4),
                          rclcpp::Parameter("lk.window_size", 0)})
                     .successful);
    ASSERT_EQ(flow_node->activate().id(), State::PRIMARY_STATE_ACTIVE);
    ASSERT_TRUE(spin_until(executor, connected, 3s));
    EXPECT_FALSE(publish_image());
    EXPECT_FALSE(publish_image());
    publish_info();
    EXPECT_FALSE(publish_image());
    ASSERT_TRUE(publish_image());
    EXPECT_GT(received.back().quality, low_quality + 40);

    ASSERT_EQ(flow_node->deactivate().id(), State::PRIMARY_STATE_INACTIVE);
    ASSERT_TRUE(
        flow_node->set_parameter(rclcpp::Parameter("estimator", "phase"))
            .successful);
    ASSERT_EQ(flow_node->activate().id(), State::PRIMARY_STATE_ACTIVE);
    ASSERT_TRUE(spin_until(executor, connected, 3s));
    received.clear();
    info.distortion_model = "equidistant";
    info.d = {0.08, 0.02, -0.01, 0};
    publish_info();
    EXPECT_FALSE(publish_image());
    ASSERT_TRUE(publish_image());
    EXPECT_NEAR(received.back().integrated_x, 0.0, 1e-4);
    EXPECT_NEAR(received.back().integrated_y, 0.0, 1e-4);
    received.clear();

    // Changing the projection invalidates maps and the already rectified
    // reference.
    info.p[0] = 85;
    publish_info();
    EXPECT_FALSE(publish_image());
    ++info.header.stamp.sec;
    publish_info();
    ASSERT_TRUE(publish_image());
    EXPECT_EQ(received.back().integration_time_us, 20000U);
    EXPECT_NEAR(received.back().integrated_x, 0.0, 1e-4);
    EXPECT_NEAR(received.back().integrated_y, 0.0, 1e-4);

    ASSERT_EQ(flow_node->deactivate().id(), State::PRIMARY_STATE_INACTIVE);
    ASSERT_EQ(flow_node->cleanup().id(), State::PRIMARY_STATE_UNCONFIGURED);
    EXPECT_TRUE(spin_until(
        executor, [&] { return sub->get_publisher_count() == 0; }, 3s));
}

}  // namespace
}  // namespace clover2_optical_flow
