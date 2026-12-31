// clover2
#include <clover2_camera_utils/camera_geometry.hpp>

// ROS2
#include <image_geometry/pinhole_camera_model.hpp>
#include <sensor_msgs/distortion_models.hpp>

// OpenCV
#include <opencv2/calib3d.hpp>
#include <opencv2/imgproc.hpp>

// STL
#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <utility>

namespace clover2_camera_utils {

bool camera_geometry::valid_camera_info(
    const sensor_msgs::msg::CameraInfo& info) {
    constexpr auto max_dimension = std::numeric_limits<int>::max();

    if (info.width == 0 || info.height == 0 || info.width > max_dimension ||
        info.height > max_dimension || info.header.frame_id.empty()) {
        return false;
    }

    const auto finite = [](const auto& values) {
        return std::all_of(values.begin(), values.end(),
                           [](double value) { return std::isfinite(value); });
    };

    if (!finite(info.k) || !finite(info.d) || !finite(info.r) ||
        !finite(info.p) || info.k[0] <= 0.0 || info.k[4] <= 0.0) {
        return false;
    }

    if (!supports_distortion(info)) {
        return false;
    }

    const auto& roi = info.roi;
    const bool full_roi = roi.x_offset == 0 && roi.y_offset == 0 &&
                          roi.width == 0 && roi.height == 0;
    const auto width = full_roi ? info.width : roi.width;
    const auto height = full_roi ? info.height : roi.height;

    return roi.x_offset <= info.width && roi.y_offset <= info.height &&
           width <= info.width - roi.x_offset &&
           height <= info.height - roi.y_offset &&
           width >= std::max(1U, info.binning_x) &&
           height >= std::max(1U, info.binning_y);
}

bool camera_geometry::valid_frame_geometry(
    const sensor_msgs::msg::Image& image,
    const sensor_msgs::msg::CameraInfo& info) {
    if (image.header.frame_id != info.header.frame_id ||
        image.header.stamp.sec < 0 ||
        image.header.stamp.nanosec >= 1000000000U) {
        return false;
    }

    const auto width = info.roi.width ? info.roi.width : info.width;
    const auto height = info.roi.height ? info.roi.height : info.height;

    // CameraInfo describes the unbinned calibration and sensor ROI. The
    // incoming raw image dimensions include both ROI and binning.
    return image.width == width / std::max(1U, info.binning_x) &&
           image.height == height / std::max(1U, info.binning_y);
}

bool camera_geometry::same_camera_geometry(
    const sensor_msgs::msg::CameraInfo& lhs,
    const sensor_msgs::msg::CameraInfo& rhs) {
    return lhs.header.frame_id == rhs.header.frame_id &&
           lhs.width == rhs.width && lhs.height == rhs.height &&
           lhs.distortion_model == rhs.distortion_model && lhs.k == rhs.k &&
           lhs.d == rhs.d && lhs.r == rhs.r && lhs.p == rhs.p &&
           lhs.binning_x == rhs.binning_x && lhs.binning_y == rhs.binning_y &&
           lhs.roi == rhs.roi;
}

bool camera_geometry::supports_distortion(
    const sensor_msgs::msg::CameraInfo& info) {
    const auto& model = info.distortion_model;
    const auto count = info.d.size();

    return (model.empty() && count == 0) ||
           (model == sensor_msgs::distortion_models::PLUMB_BOB &&
            (count == 0 || count == 4 || count == 5)) ||
           (model == sensor_msgs::distortion_models::RATIONAL_POLYNOMIAL &&
            (count == 0 || count == 8)) ||
           (model == sensor_msgs::distortion_models::EQUIDISTANT && count == 4);
}

camera_geometry::camera_geometry(const sensor_msgs::msg::CameraInfo& info)
    : m_fisheye(info.distortion_model ==
                sensor_msgs::distortion_models::EQUIDISTANT)
    , m_d(info.d, true) {
    if (!supports_distortion(info)) {
        throw std::invalid_argument(
            "Unsupported camera distortion model or coefficients");
    }

    // image_geometry applies sensor ROI and binning to both K and P.
    image_geometry::PinholeCameraModel model;
    model.fromCameraInfo(info);
    m_k = model.intrinsicMatrix();
    m_rotation = model.rotationMatrix();
    m_projection = model.projectionMatrix().get_minor<3, 3>(0, 0);

    // A monocular raw stream may only provide K and D.
    if (m_projection(0, 0) <= 0 || m_projection(1, 1) <= 0 ||
        m_projection(2, 2) == 0) {
        m_projection = m_k;
    }

    if (m_rotation == cv::Matx33d::zeros()) {
        m_rotation = cv::Matx33d::eye();
    }

    m_rectified_to_camera = m_rotation.t() * m_projection.inv();
}

void camera_geometry::undistort_points(cv::InputArray points,
                                       cv::OutputArray corrected,
                                       const cv::Point& roi_offset) const {
    auto k = m_k;
    k(0, 2) -= roi_offset.x;
    k(1, 2) -= roi_offset.y;
    // OpenCV's inverse distortion uses fx, fy, cx and cy only.
    k(0, 1) = 0.0;

    if (m_fisheye) {
        cv::fisheye::undistortPoints(points, corrected, k, m_d, cv::noArray(),
                                     k);
    } else {
        cv::undistortPoints(points, corrected, k, m_d, cv::noArray(), k);
    }
}

cv::Point2d camera_geometry::normalize_delta(const cv::Point2d& delta) const {
    return {delta.x / m_k(0, 0), delta.y / m_k(1, 1)};
}

void camera_geometry::rectify_roi(const cv::Mat& raw, cv::Mat& output,
                                  const cv::Rect& roi) {
    if (m_map1.empty() || roi != m_cached_roi) {
        auto projection = m_projection;
        projection(0, 2) -= roi.x;
        projection(1, 2) -= roi.y;

        cv::Mat map1, map2;

        if (m_fisheye) {
            cv::fisheye::initUndistortRectifyMap(m_k, m_d, m_rotation,
                                                 projection, roi.size(),
                                                 CV_16SC2, map1, map2);
        } else {
            cv::initUndistortRectifyMap(m_k, m_d, m_rotation, projection,
                                        roi.size(), CV_16SC2, map1, map2);
        }

        m_map1 = std::move(map1);
        m_map2 = std::move(map2);
        m_cached_roi = roi;
    }

    cv::remap(raw, output, m_map1, m_map2, cv::INTER_LINEAR);
}

cv::Point2d camera_geometry::normalize_rectified_shift(
    const cv::Point2d& origin, const cv::Point2d& shift) const {
    // Convert the rectified rays back to the original optical frame before TF.
    const auto ray = [this](const cv::Point2d& p) {
        const auto v = m_rectified_to_camera * cv::Vec3d(p.x, p.y, 1.0);
        return cv::Point2d(v[0] / v[2], v[1] / v[2]);
    };

    return ray(origin + shift) - ray(origin);
}

}  // namespace clover2_camera_utils
