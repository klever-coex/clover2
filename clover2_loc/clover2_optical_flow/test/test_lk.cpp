#include <clover2/optical_flow/lk.hpp>
#include <gtest/gtest.h>
#include <opencv2/imgproc.hpp>

#include <algorithm>
#include <cmath>

namespace clover2::optical_flow {
namespace {

TEST(lk, recovers_translation_and_normalized_flow) {
    cv::Mat first(128, 128, CV_8UC1);
    cv::RNG rng(7);
    rng.fill(first, cv::RNG::UNIFORM, 0, 256);
    cv::GaussianBlur(first, first, cv::Size(), 1.0);

    const cv::Mat transform = (cv::Mat_<double>(2, 3) << 1, 0, 4, 0, 1, 3);
    cv::Mat second;
    cv::warpAffine(first, second, transform, first.size(), cv::INTER_LINEAR,
                   cv::BORDER_REFLECT);

    const lk_result result = track_lk(first, second);
    ASSERT_GE(std::count(result.inliers.begin(), result.inliers.end(), true),
              8);
    EXPECT_GT(result.quality, 0.0);

    const cv::Mat camera_matrix =
        (cv::Mat_<double>(3, 3) << 100, 0, 64, 0, 100, 64, 0, 0, 1);
    const auto flow =
        median_lk_flow(result, cv::Point2d(), camera_matrix, cv::Mat());
    ASSERT_TRUE(flow);
    EXPECT_NEAR(flow->pixels.x, 4.0, 0.15);
    EXPECT_NEAR(flow->pixels.y, 3.0, 0.15);
    EXPECT_NEAR(flow->normalized.x, 0.04, 0.0015);
    EXPECT_NEAR(flow->normalized.y, 0.03, 0.0015);
}

}  // namespace
}  // namespace clover2::optical_flow
