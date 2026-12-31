// clover2
#include <clover2_common/node.hpp>
#include <clover2_optical_flow/estimator/factory.hpp>
#include <clover2_optical_flow/feature_detector/grid_shi_tomasi.hpp>

// OpenCV / gtest / ROS
#include <gtest/gtest.h>
#include <opencv2/calib3d.hpp>
#include <opencv2/imgproc.hpp>
#include <rclcpp/rclcpp.hpp>

// STL
#include <bitset>
#include <string>
#include <vector>

namespace clover2_optical_flow {
namespace {

sensor_msgs::msg::CameraInfo calibration() {
    sensor_msgs::msg::CameraInfo info;
    info.width = info.height = 128;
    info.k = {100, 0, 64, 0, 100, 64, 0, 0, 1};
    return info;
}

TEST(lk, recovers_translation_and_normalized_flow_through_interface) {
    cv::Mat first(128, 128, CV_8UC1);
    cv::RNG rng(7);
    rng.fill(first, cv::RNG::UNIFORM, 0, 256);
    cv::GaussianBlur(first, first, cv::Size(), 1.0);

    const cv::Mat transform = (cv::Mat_<double>(2, 3) << 1, 0, 4, 0, 1, 3);
    cv::Mat second;
    cv::warpAffine(first, second, transform, first.size(), cv::INTER_LINEAR,
                   cv::BORDER_REFLECT);

    clover2_common::node node("lk_estimator_test");
    estimator::base::unique_ptr estimator =
        estimator::factory::instance().create(
            "lk", {node, [](const rclcpp::Parameter&) {}});
    clover2_camera_utils::camera_geometry camera(calibration());
    const cv::Rect roi({}, first.size());

    for (int iteration = 0; iteration < 2; ++iteration) {
        SCOPED_TRACE(iteration);
        const estimator::result result =
            estimator->estimate(first, second, roi, camera);

        ASSERT_GE(result.inliers, 8);
        EXPECT_GT(result.quality, 0.0);
        ASSERT_TRUE(result.value);
        EXPECT_NEAR(result.value->pixels.x, 4.0, 0.15);
        EXPECT_NEAR(result.value->pixels.y, 3.0, 0.15);
        EXPECT_NEAR(result.value->normalized.x, 0.04, 0.0015);
        EXPECT_NEAR(result.value->normalized.y, 0.03, 0.0015);
    }

    const cv::Mat blank = cv::Mat::zeros(first.size(), first.type());
    const estimator::result empty =
        estimator->estimate(blank, blank, roi, camera);
    EXPECT_EQ(empty.inliers, 0);
    EXPECT_DOUBLE_EQ(empty.quality, 0.0);
    EXPECT_FALSE(empty.value);
}

TEST(phase_correlation, recovers_translation_through_factory) {
    cv::Mat first(128, 128, CV_8UC1);
    cv::RNG rng(7);
    rng.fill(first, cv::RNG::UNIFORM, 0, 256);
    cv::GaussianBlur(first, first, cv::Size(), 1.0);

    const cv::Mat transform = (cv::Mat_<double>(2, 3) << 1, 0, 4, 0, 1, 3);
    cv::Mat second;
    cv::warpAffine(first, second, transform, first.size(), cv::INTER_LINEAR,
                   cv::BORDER_REFLECT);

    clover2_common::node node("phase_estimator_test");
    estimator::base::unique_ptr estimator =
        estimator::factory::instance().create(
            "phase", {node, [](const rclcpp::Parameter&) {}});
    clover2_camera_utils::camera_geometry camera(calibration());
    const cv::Rect roi({}, first.size());

    const auto prepared = estimator->prepare_frame(first, roi, camera).clone();
    const auto current = estimator->prepare_frame(second, roi, camera);
    const estimator::result result =
        estimator->estimate(prepared, current, roi, camera);

    ASSERT_TRUE(result.value);
    EXPECT_NEAR(result.value->pixels.x, 4.0, 0.15);
    EXPECT_NEAR(result.value->pixels.y, 3.0, 0.15);
    EXPECT_NEAR(result.value->normalized.x, 0.04, 0.0015);
    EXPECT_NEAR(result.value->normalized.y, 0.03, 0.0015);
    EXPECT_GT(result.quality, 0.0);
}

TEST(estimators, recover_plane_translation_with_equidistant_lens) {
    auto info = calibration();
    info.width = 352;
    info.height = 288;
    info.k = {180, 0, 174, 0, 180, 142, 0, 0, 1};
    info.distortion_model = "equidistant";
    info.d = {0.04, 0.01, 0, 0};
    info.p = {150, 0, 176, 0, 0, 135, 144, 0, 0, 0, 1, 0};
    clover2_camera_utils::camera_geometry camera(info);
    const cv::Rect roi(48, 16, 256, 256);

    // Render two raw views of a fronto-parallel textured plane. In the ideal
    // camera the motion is constant, whereas raw pixel shifts vary across it.
    cv::Mat plane(640, 640, CV_8UC1);
    cv::RNG(42).fill(plane, cv::RNG::UNIFORM, 0, 256);
    cv::GaussianBlur(plane, plane, cv::Size(), 1.3);
    std::vector<cv::Point2f> pixels;

    for (unsigned y = 0; y < info.height; ++y) {
        for (unsigned x = 0; x < info.width; ++x) {
            pixels.emplace_back(x, y);
        }
    }

    std::vector<cv::Point2f> rays;
    cv::fisheye::undistortPoints(pixels, rays, cv::Matx33d(info.k.data()),
                                 info.d);
    cv::Mat map = cv::Mat(rays).reshape(2, info.height);
    map.convertTo(map, CV_32F, 180, 320);
    cv::Mat first, second;
    cv::remap(plane, first, map, cv::noArray(), cv::INTER_LINEAR);
    map -= cv::Scalar(12, -8);
    cv::remap(plane, second, map, cv::noArray(), cv::INTER_LINEAR);

    rclcpp::NodeOptions options;
    options.append_parameter_override("lk.ransac_threshold", 0.85);
    clover2_common::node node("fisheye_estimator_test", options);

    for (const std::string name : {"lk", "phase"}) {
        SCOPED_TRACE(name);
        auto estimator = estimator::factory::instance().create(
            name, {node, [](const rclcpp::Parameter&) {}});
        const auto previous =
            estimator->prepare_frame(first, roi, camera).clone();
        const auto current = estimator->prepare_frame(second, roi, camera);
        const auto result = estimator->estimate(previous, current, roi, camera);

        ASSERT_TRUE(result.value);
        EXPECT_NEAR(result.value->normalized.x, 12.0 / 180, 0.002);
        EXPECT_NEAR(result.value->normalized.y, -8.0 / 180, 0.002);

        if (name == "lk") {
            ASSERT_GT(result.tracked, 50);
            EXPECT_GT(result.inliers, result.tracked * 0.85);
        } else {
            EXPECT_NEAR(result.value->pixels.x, 10.0, 0.25);
            EXPECT_NEAR(result.value->pixels.y, -6.0, 0.25);
        }
    }
}

TEST(feature_detector, grid_covers_all_cells) {
    cv::Mat image(128, 128, CV_8UC1);
    cv::RNG rng(7);
    rng.fill(image, cv::RNG::UNIFORM, 0, 256);
    cv::GaussianBlur(image, image, cv::Size(), 1.0);

    constexpr feature_detector::grid_shi_tomasi::config config{};
    constexpr int grid_size = config.grid_size;
    feature_detector::grid_shi_tomasi detector(config);
    std::vector<cv::Point2f> points;
    detector.detect(image, points);

    ASSERT_FALSE(points.empty());
    ASSERT_LE(points.size(), detector.max_points());
    std::bitset<grid_size * grid_size> occupied;
    for (const auto& point : points) {
        ASSERT_GE(point.x, 0);
        ASSERT_GE(point.y, 0);
        ASSERT_LT(point.x, image.cols);
        ASSERT_LT(point.y, image.rows);
        const int col = static_cast<int>(point.x) * grid_size / image.cols;
        const int row = static_cast<int>(point.y) * grid_size / image.rows;
        occupied.set(row * grid_size + col);
    }
    EXPECT_TRUE(occupied.all());
}

TEST(feature_detector, grid_handles_remainder_empty_input_and_repeated_calls) {
    cv::Mat image(256, 256, CV_8UC1);
    cv::RNG rng(7);
    rng.fill(image, cv::RNG::UNIFORM, 0, 256);
    cv::GaussianBlur(image, image, cv::Size(), 1.0);

    feature_detector::grid_shi_tomasi detector(
        feature_detector::grid_shi_tomasi::config{});
    std::vector<cv::Point2f> points;
    detector.detect(image, points);
    ASSERT_EQ(points.size(), 150);

    detector.detect(image, points);
    EXPECT_EQ(points.size(), 150);

    detector.detect(cv::Mat(), points);
    EXPECT_TRUE(points.empty());

    feature_detector::grid_shi_tomasi::config config;
    config.max_corners = 5;
    feature_detector::grid_shi_tomasi small_detector(config);
    small_detector.detect(image, points);
    EXPECT_EQ(points.size(), config.max_corners);
}

}  // namespace
}  // namespace clover2_optical_flow

int main(int argc, char** argv) {
    rclcpp::init(argc, argv);
    ::testing::InitGoogleTest(&argc, argv);
    const int result = RUN_ALL_TESTS();
    rclcpp::shutdown();
    return result;
}
