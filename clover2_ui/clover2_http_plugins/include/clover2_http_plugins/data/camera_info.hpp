#pragma once

#include <builtin_interfaces/msg/time.hpp>
#include <nlohmann/json.hpp>
#include <sensor_msgs/msg/camera_info.hpp>
#include <sensor_msgs/msg/region_of_interest.hpp>
#include <std_msgs/msg/header.hpp>

namespace builtin_interfaces::msg {

NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE(Time, sec, nanosec)

}  // namespace builtin_interfaces::msg

namespace std_msgs::msg {

NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE(Header, stamp, frame_id)

}  // namespace std_msgs::msg

namespace sensor_msgs::msg {

NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE(RegionOfInterest, x_offset, y_offset, height,
                                   width, do_rectify)

NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE(CameraInfo, header, height, width,
                                   distortion_model, d, k, r, p, binning_x,
                                   binning_y, roi)

}  // namespace sensor_msgs::msg
