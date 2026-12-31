// clover2
#include <clover2_camera_utils/camera_geometry.hpp>

// ROS2
#include <image_geometry/pinhole_camera_model.hpp>

// OpenCV / gtest
#include <gtest/gtest.h>
#include <opencv2/calib3d.hpp>
#include <opencv2/imgproc.hpp>

// STL
#include <cmath>
#include <limits>
#include <vector>

namespace clover2_camera_utils {
namespace {

sensor_msgs::msg::CameraInfo calibration() {
    sensor_msgs::msg::CameraInfo info;
    info.header.frame_id = "camera_optical";
    info.width = 320;
    info.height = 240;
    info.k = {175, 0, 158, 0, 180, 121, 0, 0, 1};
    info.r = {1, 0, 0, 0, 1, 0, 0, 0, 1};
    info.p = {140, 0, 160, 0, 0, 155, 120, 0, 0, 0, 1, 0};
    info.distortion_model = "plumb_bob";
    info.d = {-0.21, 0.04, 0.001, -0.002, 0};
    return info;
}

sensor_msgs::msg::Image camera_image(const sensor_msgs::msg::CameraInfo& info) {
    sensor_msgs::msg::Image image;
    image.header = info.header;
    image.width = info.width;
    image.height = info.height;
    return image;
}

TEST(camera_geometry, detects_geometry_changes_without_resetting_on_timestamp) {
    const auto info = calibration();
    auto updated = info;
    ++updated.header.stamp.sec;
    EXPECT_TRUE(camera_geometry::same_camera_geometry(info, updated));

    updated.k[0] += 1.0;
    EXPECT_FALSE(camera_geometry::same_camera_geometry(info, updated));

    updated = info;
    updated.d[0] = 0.1;
    EXPECT_FALSE(camera_geometry::same_camera_geometry(info, updated));

    updated = info;
    updated.width = 800;
    EXPECT_FALSE(camera_geometry::same_camera_geometry(info, updated));

    updated = info;
    updated.binning_x = 2;
    EXPECT_FALSE(camera_geometry::same_camera_geometry(info, updated));

    updated = info;
    updated.roi.width = 160;
    updated.roi.height = 160;
    EXPECT_FALSE(camera_geometry::same_camera_geometry(info, updated));

    updated = info;
    updated.header.frame_id = "another_camera";
    EXPECT_FALSE(camera_geometry::same_camera_geometry(info, updated));
}

TEST(camera_geometry, validates_raw_resolution_with_binning_and_sensor_roi) {
    auto info = calibration();
    auto image = camera_image(info);
    EXPECT_TRUE(camera_geometry::valid_frame_geometry(image, info));

    info.binning_x = 2;
    info.binning_y = 2;
    image.width = 160;
    image.height = 120;
    EXPECT_TRUE(camera_geometry::valid_frame_geometry(image, info));

    info.roi.x_offset = 40;
    info.roi.y_offset = 20;
    info.roi.width = 240;
    info.roi.height = 200;
    image.width = 120;
    image.height = 100;
    EXPECT_TRUE(camera_geometry::valid_frame_geometry(image, info));

    image_geometry::PinholeCameraModel model;
    model.fromCameraInfo(info);
    const auto& k = model.intrinsicMatrix();
    EXPECT_DOUBLE_EQ(k(0, 0), 87.5);
    EXPECT_DOUBLE_EQ(k(1, 1), 90.0);
    EXPECT_DOUBLE_EQ(k(0, 2), 59.0);
    EXPECT_DOUBLE_EQ(k(1, 2), 50.5);

    ++image.width;
    EXPECT_FALSE(camera_geometry::valid_frame_geometry(image, info));
    --image.width;
    info.roi.x_offset = 200;
    EXPECT_FALSE(camera_geometry::valid_camera_info(info));
}

TEST(camera_geometry, rejects_invalid_calibration) {
    auto info = calibration();
    info.k[0] = 0.0;
    EXPECT_FALSE(camera_geometry::valid_camera_info(info));

    info = calibration();
    info.d[0] = std::numeric_limits<double>::quiet_NaN();
    EXPECT_FALSE(camera_geometry::valid_camera_info(info));

    info = calibration();
    info.distortion_model = "equidistant";
    info.d.resize(4);
    EXPECT_TRUE(camera_geometry::valid_camera_info(info));

    info.d.resize(5);
    EXPECT_FALSE(camera_geometry::valid_camera_info(info));

    info.distortion_model = "unknown";
    EXPECT_FALSE(camera_geometry::valid_camera_info(info));

    info = calibration();
    info.header.frame_id.clear();
    EXPECT_FALSE(camera_geometry::valid_camera_info(info));
}

TEST(camera_geometry, permits_independent_timestamps_but_checks_image_header) {
    auto info = calibration();
    auto image = camera_image(info);
    ++info.header.stamp.sec;
    EXPECT_TRUE(camera_geometry::valid_frame_geometry(image, info));

    image.header.frame_id = "another_camera";
    EXPECT_FALSE(camera_geometry::valid_frame_geometry(image, info));

    image.header.frame_id = info.header.frame_id;
    image.header.stamp.sec = -1;
    EXPECT_FALSE(camera_geometry::valid_frame_geometry(image, info));

    image.header.stamp.sec = 0;
    image.header.stamp.nanosec = 1000000000U;
    EXPECT_FALSE(camera_geometry::valid_frame_geometry(image, info));
}

TEST(camera_geometry, undistorts_roi_points_after_sensor_cropping_and_binning) {
    auto info = calibration();
    info.binning_x = info.binning_y = 2;
    info.roi.x_offset = 12;
    info.roi.y_offset = 8;
    info.roi.width = 280;
    info.roi.height = 224;
    info.distortion_model = "rational_polynomial";
    info.d = {-0.15, 0.04, 0.001, -0.002, 0.01, 0.02, 0.001, 0.003};
    const camera_geometry camera(info);
    const cv::Point offset(21, 13);
    const std::vector<cv::Point2d> points{{6, 14}, {63, 47}};
    std::vector<cv::Point2d> corrected;
    camera.undistort_points(points, corrected, offset);

    const std::vector<cv::Point2d> sensor_pixels{{66, 62}, {180, 128}};
    std::vector<cv::Point2d> expected;
    cv::undistortPoints(sensor_pixels, expected, cv::Matx33d(info.k.data()),
                        info.d);
    const auto shift = camera.normalize_delta(corrected[1] - corrected[0]);
    EXPECT_NEAR(cv::norm(shift - (expected[1] - expected[0])), 0.0, 1e-9);
}

TEST(camera_geometry, equidistant_with_zero_coefficients_is_still_fisheye) {
    auto info = calibration();
    info.distortion_model = "equidistant";
    info.d.assign(4, 0);
    const camera_geometry camera(info);
    const std::vector<cv::Point2d> points{{158, 121}, {245.5, 121}};
    std::vector<cv::Point2d> corrected;
    camera.undistort_points(points, corrected, {});

    const auto shift = camera.normalize_delta(corrected[1] - corrected[0]);
    EXPECT_NEAR(shift.x, std::tan(0.5), 1e-9);
    EXPECT_NEAR(shift.y, 0.0, 1e-9);
}

TEST(camera_geometry, rotates_rectified_shift_back_into_the_raw_optical_frame) {
    auto info = calibration();
    info.r = {0, -1, 0, 1, 0, 0, 0, 0, 1};
    const camera_geometry camera(info);
    const auto shift = camera.normalize_rectified_shift({160, 120}, {14, 31});
    EXPECT_NEAR(shift.x, 0.2, 1e-9);
    EXPECT_NEAR(shift.y, -0.1, 1e-9);
}

TEST(camera_geometry, rectifies_only_the_requested_output_region) {
    auto info = calibration();
    cv::Mat raw(info.height, info.width, CV_8UC1);
    cv::RNG(24).fill(raw, cv::RNG::UNIFORM, 0, 256);

    for (bool fisheye : {false, true}) {
        if (fisheye) {
            info.distortion_model = "equidistant";
            info.d = {0.13, 0.02, -0.09, 0.06};
        }

        camera_geometry camera(info);
        const cv::Matx33d k(info.k.data());
        const cv::Matx34d p(info.p.data());
        cv::Mat map1, map2;

        if (fisheye) {
            cv::fisheye::initUndistortRectifyMap(k, info.d, cv::Matx33d::eye(),
                                                 p, raw.size(), CV_16SC2, map1,
                                                 map2);
        } else {
            cv::initUndistortRectifyMap(k, info.d, cv::Matx33d::eye(), p,
                                        raw.size(), CV_16SC2, map1, map2);
        }

        cv::Mat actual, expected;

        for (const auto& roi :
             {cv::Rect(96, 56, 128, 128), cv::Rect(96, 56, 128, 128),
              cv::Rect(40, 25, 128, 128), cv::Rect(40, 25, 96, 96)}) {
            cv::bitwise_not(raw, raw);
            cv::remap(raw, expected, map1, map2, cv::INTER_LINEAR);
            camera.rectify_roi(raw, actual, roi);
            EXPECT_EQ(cv::norm(actual, expected(roi), cv::NORM_INF), 0);
        }
    }
}

}  // namespace
}  // namespace clover2_camera_utils
