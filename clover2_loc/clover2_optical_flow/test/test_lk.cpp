// clover2
#include <clover2_optical_flow/estimator/factory.hpp>
#include <clover2_optical_flow/feature_detector/grid_shi_tomasi.hpp>

// OpenCV / gtest / ROS
#include <gtest/gtest.h>
#include <opencv2/imgproc.hpp>
#include <rclcpp/rclcpp.hpp>

// STL
#include <algorithm>
#include <array>
#include <memory>

namespace clover2_optical_flow {
namespace {

TEST(lk, recovers_translation_and_normalized_flow_through_interface) {
    cv::Mat first(128, 128, CV_8UC1);
    cv::RNG rng(7);
    rng.fill(first, cv::RNG::UNIFORM, 0, 256);
    cv::GaussianBlur(first, first, cv::Size(), 1.0);

    const cv::Mat transform = (cv::Mat_<double>(2, 3) << 1, 0, 4, 0, 1, 3);
    cv::Mat second;
    cv::warpAffine(first, second, transform, first.size(), cv::INTER_LINEAR,
                   cv::BORDER_REFLECT);

    rclcpp::Node node("lk_estimator_test");
    estimator::base::unique_ptr estimator =
        estimator::factory::instance().create("lk", node);
    const cv::Mat camera_matrix =
        (cv::Mat_<double>(3, 3) << 100, 0, 64, 0, 100, 64, 0, 0, 1);
    for (int iteration = 0; iteration < 2; ++iteration) {
        SCOPED_TRACE(iteration);
        const estimator::result result = estimator->estimate(
            first, second, cv::Point2d(), camera_matrix, cv::Mat());

        ASSERT_GE(result.inliers, 8);
        EXPECT_GT(result.quality, 0.0);
        ASSERT_TRUE(result.value);
        EXPECT_NEAR(result.value->pixels.x, 4.0, 0.15);
        EXPECT_NEAR(result.value->pixels.y, 3.0, 0.15);
        EXPECT_NEAR(result.value->normalized.x, 0.04, 0.0015);
        EXPECT_NEAR(result.value->normalized.y, 0.03, 0.0015);
    }

    const cv::Mat blank = cv::Mat::zeros(first.size(), first.type());
    const estimator::result empty = estimator->estimate(
        blank, blank, cv::Point2d(), camera_matrix, cv::Mat());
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

    rclcpp::Node node("phase_estimator_test");
    estimator::base::unique_ptr estimator =
        estimator::factory::instance().create("phase", node);
    const cv::Mat camera_matrix =
        (cv::Mat_<double>(3, 3) << 100, 0, 64, 0, 100, 64, 0, 0, 1);
    const estimator::result result = estimator->estimate(
        first, second, cv::Point2d(), camera_matrix, cv::Mat());

    ASSERT_TRUE(result.value);
    EXPECT_NEAR(result.value->pixels.x, 4.0, 0.15);
    EXPECT_NEAR(result.value->pixels.y, 3.0, 0.15);
    EXPECT_NEAR(result.value->normalized.x, 0.04, 0.0015);
    EXPECT_NEAR(result.value->normalized.y, 0.03, 0.0015);
    EXPECT_GT(result.quality, 0.0);
}

TEST(feature_detector, grid_covers_all_cells) {
    cv::Mat image(128, 128, CV_8UC1);
    cv::RNG rng(7);
    rng.fill(image, cv::RNG::UNIFORM, 0, 256);
    cv::GaussianBlur(image, image, cv::Size(), 1.0);

    feature_detector::base::unique_ptr detector =
        std::make_unique<feature_detector::grid_shi_tomasi>(
            feature_detector::grid_shi_tomasi::config{});
    std::vector<cv::Point2f> points;
    detector->detect(image, points);

    ASSERT_FALSE(points.empty());
    ASSERT_LE(points.size(), detector->max_points());
    std::array<bool, 36> occupied{};
    for (const auto& point : points) {
        ASSERT_GE(point.x, 0);
        ASSERT_GE(point.y, 0);
        ASSERT_LT(point.x, image.cols);
        ASSERT_LT(point.y, image.rows);
        const int col = static_cast<int>(point.x) * 6 / image.cols;
        const int row = static_cast<int>(point.y) * 6 / image.rows;
        occupied[row * 6 + col] = true;
    }
    EXPECT_EQ(std::count(occupied.begin(), occupied.end(), true), 36);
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
