// clover2
#include <clover2_camera_utils/frame_reference.hpp>

// libs
#include <cv_bridge/cv_bridge.hpp>
#include <gtest/gtest.h>
#include <sensor_msgs/image_encodings.hpp>

// STL
#include <algorithm>
#include <cstdint>
#include <memory>

namespace clover2_camera_utils {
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

TEST(frame_reference,
     requires_a_stored_frame_and_a_later_stamp_on_the_same_clock) {
    frame_reference reference;
    const auto start = rclcpp::Time(1, 0, RCL_ROS_TIME);
    const auto later = rclcpp::Time(1, 499, RCL_ROS_TIME);
    EXPECT_FALSE(reference.interval(later));

    reference.store(cv::Mat::zeros(4, 4, CV_8UC1), start);

    EXPECT_FALSE(reference.interval(start));
    EXPECT_FALSE(reference.interval(rclcpp::Time(0, 999999999, RCL_ROS_TIME)));
    EXPECT_FALSE(reference.interval(rclcpp::Time(1, 499, RCL_SYSTEM_TIME)));

    const auto interval = reference.interval(later);
    ASSERT_TRUE(interval);
    EXPECT_EQ(interval->nanoseconds(), 499);

    reference.reset();
    EXPECT_FALSE(reference.interval(later));
}

TEST(frame_reference, uses_the_latest_stamp_without_limiting_the_interval) {
    frame_reference reference;
    const auto image = cv::Mat::zeros(4, 4, CV_8UC1);
    reference.store(image, rclcpp::Time(1, 0, RCL_ROS_TIME));
    reference.store(image, rclcpp::Time(2, 0, RCL_ROS_TIME));

    const auto interval =
        reference.interval(rclcpp::Time(5002, 0, RCL_ROS_TIME));
    ASSERT_TRUE(interval);
    EXPECT_EQ(interval->nanoseconds(), 5000000000000LL);
}

}  // namespace
}  // namespace clover2_camera_utils
