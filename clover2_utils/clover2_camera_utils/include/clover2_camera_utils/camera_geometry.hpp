#pragma once

// ROS2
#include <sensor_msgs/msg/camera_info.hpp>
#include <sensor_msgs/msg/image.hpp>

// OpenCV
#include <opencv2/core.hpp>

namespace clover2_camera_utils {

// One instance per calibration. Rectification maps are created on first use.
class camera_geometry {
public:
    explicit camera_geometry(const sensor_msgs::msg::CameraInfo& info);

    static bool valid_camera_info(const sensor_msgs::msg::CameraInfo& info);

    // The calibration has already passed valid_camera_info().
    static bool valid_frame_geometry(const sensor_msgs::msg::Image& image,
                                     const sensor_msgs::msg::CameraInfo& info);

    static bool same_camera_geometry(const sensor_msgs::msg::CameraInfo& lhs,
                                     const sensor_msgs::msg::CameraInfo& rhs);

    static bool supports_distortion(const sensor_msgs::msg::CameraInfo& info);

    // Input points are local to the raw ROI. Output pixels retain the raw
    // focal lengths so that reprojection thresholds stay in pixel units.
    void undistort_points(cv::InputArray points, cv::OutputArray corrected,
                          const cv::Point& roi_offset) const;

    cv::Point2d normalize_delta(const cv::Point2d& delta) const;

    // The ROI is in the rectified image. Sampling may need raw pixels outside
    // it.
    void rectify_roi(const cv::Mat& raw, cv::Mat& output, const cv::Rect& roi);

    cv::Point2d normalize_rectified_shift(const cv::Point2d& origin,
                                          const cv::Point2d& shift) const;

private:
    bool m_fisheye;
    cv::Matx33d m_k;
    cv::Mat m_d;
    cv::Matx33d m_rotation;
    cv::Matx33d m_projection;
    cv::Matx33d m_rectified_to_camera;
    cv::Rect m_cached_roi;
    cv::Mat m_map1;
    cv::Mat m_map2;
};

}  // namespace clover2_camera_utils
