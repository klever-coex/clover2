#pragma once

#include <clover2_camera_utils_msgs/action/calibrate_camera.hpp>
#include <clover2_camera_utils_msgs/srv/finish_calibration.hpp>
#include <clover2_http/plugins/utils/json_adl.hpp>
#include <clover2_http_plugins/data/camera_info.hpp>

#include <nlohmann/json.hpp>
#include <sensor_msgs/srv/set_camera_info.hpp>

#include <optional>
#include <string>

// Keep the adapter in the ROS type's namespace for argument-dependent lookup.
namespace clover2_camera_utils_msgs::action {

NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE(CalibrateCamera::Goal, camera_namespace,
                                   calibration_method, target_config_path)

NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE(CalibrateCamera::Feedback, goal_id, phase,
                                   accepted_samples, minimum_samples,
                                   progress_x, progress_y, progress_size,
                                   progress_tilt_x, progress_tilt_y,
                                   minimum_progress_x, minimum_progress_y,
                                   minimum_progress_size, minimum_progress_tilt_x,
                                   minimum_progress_tilt_y,
                                   data_sufficient, stage, hint)

NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE(CalibrateCamera::Result, success,
                                   camera_info, rms_reprojection_error,
                                   used_observations, message)

}  // namespace clover2_camera_utils_msgs::action

namespace sensor_msgs::srv {

NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE(SetCameraInfo::Response, success,
                                   status_message)

}  // namespace sensor_msgs::srv

namespace clover2_camera_utils_msgs::srv {

NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE(FinishCalibration::Response, accepted,
                                   message)

}  // namespace clover2_camera_utils_msgs::srv

namespace clover2_http_plugins::data {

struct calibration_accepted {
    std::string goal_id;
};

NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE(calibration_accepted, goal_id)

struct calibration_cancelled {
    bool accepted;
    std::string message;
};

NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE(calibration_cancelled, accepted, message)

struct calibration_status {
    std::string goal_id;
    std::string camera_namespace;
    std::string calibration_method;
    std::string state = "active";
    std::optional<clover2_camera_utils_msgs::action::CalibrateCamera::Feedback>
        feedback;
    std::optional<clover2_camera_utils_msgs::action::CalibrateCamera::Result>
        result;
};

NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE(calibration_status, goal_id,
                                   camera_namespace, calibration_method, state,
                                   feedback, result)

}  // namespace clover2_http_plugins::data
