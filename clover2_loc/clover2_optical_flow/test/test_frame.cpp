// clover2
#include <clover2_optical_flow/detail/frame.hpp>

// libs
#include <cv_bridge/cv_bridge.hpp>
#include <gtest/gtest.h>
#include <image_geometry/pinhole_camera_model.hpp>
#include <sensor_msgs/image_encodings.hpp>

// STL
#include <algorithm>
#include <limits>
#include <memory>

namespace clover2_optical_flow::detail {
namespace {

TEST(frame_reference, owns_previous_roi_from_shared_ros_image) {
    auto msg = std::make_shared<sensor_msgs::msg::Image>();
    msg->width = 6;
    msg->height = 4;
    msg->encoding = sensor_msgs::image_encodings::MONO8;
    msg->step = 8;
    msg->data.resize(msg->step * msg->height, 42);

    frame_reference reference;
    cv::Mat expected;
    {
        const auto shared = cv_bridge::toCvShare(msg, msg->encoding);
        ASSERT_EQ(shared->image.data, msg->data.data());
        const cv::Mat roi = shared->image(cv::Rect(1, 1, 3, 2));
        expected = roi.clone();
        reference.store(roi, rclcpp::Time(1, 0, RCL_ROS_TIME));

        std::fill(msg->data.begin(), msg->data.end(), 0);
    }
    msg.reset();

    ASSERT_EQ(reference.image().size(), expected.size());
    EXPECT_EQ(cv::norm(reference.image(), expected, cv::NORM_INF), 0.0);
}

TEST(frame_reference, rejects_unrepresentable_or_invalid_intervals) {
    frame_reference reference;
    const auto start = rclcpp::Time(1, 0, RCL_ROS_TIME);
    const auto after = [&start](std::int64_t ns) {
        return rclcpp::Time(start.nanoseconds() + ns, RCL_ROS_TIME);
    };

    EXPECT_FALSE(reference.integration_time_us(after(1000), 0.1));
    reference.store(cv::Mat::zeros(4, 4, CV_8UC1), start);

    EXPECT_FALSE(reference.integration_time_us(start, 0.1));
    EXPECT_FALSE(reference.integration_time_us(after(-1), 0.1));
    EXPECT_FALSE(reference.integration_time_us(after(499), 0.1));
    EXPECT_EQ(reference.integration_time_us(after(500), 0.1), 1U);
    EXPECT_EQ(reference.integration_time_us(after(100000000), 0.1), 100000U);
    EXPECT_FALSE(reference.integration_time_us(after(100000001), 0.1));
    EXPECT_FALSE(reference.integration_time_us(
        after(1000), std::numeric_limits<double>::quiet_NaN()));

    constexpr auto max_us = std::numeric_limits<std::uint32_t>::max();
    constexpr auto max_ns = static_cast<std::int64_t>(max_us) * 1000;
    EXPECT_EQ(reference.integration_time_us(after(max_ns + 499), 5000.0),
              max_us);
    EXPECT_FALSE(reference.integration_time_us(after(max_ns + 500), 5000.0));

    reference.store(cv::Mat::zeros(4, 4, CV_8UC1), after(100000000));
    EXPECT_EQ(reference.integration_time_us(after(120000000), 0.1), 20000U);
    reference.reset();
    EXPECT_FALSE(reference.integration_time_us(after(140000000), 0.1));
}

sensor_msgs::msg::CameraInfo camera_info() {
    sensor_msgs::msg::CameraInfo info;
    info.width = 640;
    info.height = 480;
    info.header.frame_id = "camera_optical";
    info.header.stamp.sec = 1;
    info.distortion_model = "plumb_bob";
    info.d.resize(5, 0.0);
    info.k = {300.0, 0.0, 320.0, 0.0, 300.0, 240.0, 0.0, 0.0, 1.0};
    info.r = {1.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 1.0};
    info.p = {300.0, 0.0, 320.0, 0.0, 0.0, 300.0,
              240.0, 0.0, 0.0,   0.0, 1.0, 0.0};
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
    const auto info = camera_info();
    auto updated = info;
    ++updated.header.stamp.sec;
    EXPECT_TRUE(same_camera_geometry(info, updated));

    updated.k[0] += 1.0;
    EXPECT_FALSE(same_camera_geometry(info, updated));

    updated = info;
    updated.d[0] = 0.1;
    EXPECT_FALSE(same_camera_geometry(info, updated));

    updated = info;
    updated.width = 800;
    EXPECT_FALSE(same_camera_geometry(info, updated));

    updated = info;
    updated.binning_x = 2;
    EXPECT_FALSE(same_camera_geometry(info, updated));

    updated = info;
    updated.roi.width = 320;
    updated.roi.height = 320;
    EXPECT_FALSE(same_camera_geometry(info, updated));

    updated = info;
    updated.header.frame_id = "another_camera";
    EXPECT_FALSE(same_camera_geometry(info, updated));
}

TEST(camera_geometry, validates_raw_resolution_with_binning_and_sensor_roi) {
    auto info = camera_info();
    auto image = camera_image(info);
    EXPECT_TRUE(valid_frame_geometry(image, info));

    info.binning_x = 2;
    info.binning_y = 2;
    image.width = 320;
    image.height = 240;
    EXPECT_TRUE(valid_frame_geometry(image, info));

    info.roi.x_offset = 40;
    info.roi.y_offset = 20;
    info.roi.width = 480;
    info.roi.height = 400;
    image.width = 240;
    image.height = 200;
    EXPECT_TRUE(valid_frame_geometry(image, info));

    image_geometry::PinholeCameraModel model;
    model.fromCameraInfo(info);
    const auto& k = model.intrinsicMatrix();
    EXPECT_DOUBLE_EQ(k(0, 0), 150.0);
    EXPECT_DOUBLE_EQ(k(1, 1), 150.0);
    EXPECT_DOUBLE_EQ(k(0, 2), 140.0);
    EXPECT_DOUBLE_EQ(k(1, 2), 110.0);

    ++image.width;
    EXPECT_FALSE(valid_frame_geometry(image, info));
    --image.width;
    info.roi.x_offset = 200;
    EXPECT_FALSE(valid_frame_geometry(image, info));
}

TEST(camera_geometry, rejects_invalid_or_unpaired_calibration) {
    auto info = camera_info();
    const auto image = camera_image(info);
    info.k[0] = 0.0;
    EXPECT_FALSE(valid_frame_geometry(image, info));

    info = camera_info();
    info.d[0] = std::numeric_limits<double>::quiet_NaN();
    EXPECT_FALSE(valid_frame_geometry(image, info));

    info = camera_info();
    info.distortion_model = "equidistant";
    info.d.resize(4);
    EXPECT_FALSE(valid_frame_geometry(image, info));

    info = camera_info();
    info.header.frame_id = "another_camera";
    EXPECT_FALSE(valid_frame_geometry(image, info));

    info = camera_info();
    ++info.header.stamp.sec;
    EXPECT_FALSE(valid_frame_geometry(image, info));
}

}  // namespace
}  // namespace clover2_optical_flow::detail
