// clover2
#include <clover2_common/util/parameter.hpp>
#include <clover2_optical_flow/detail/parameter.hpp>
#include <clover2_optical_flow/feature_detector/shi_tomasi.hpp>

// OpenCV
#include <opencv2/imgproc.hpp>

// STL
#include <cstddef>
#include <limits>
#include <string>
#include <utility>

namespace clover2_optical_flow::feature_detector {

shi_tomasi::config shi_tomasi::config::declare_parameters(
    base::required_interfaces interfaces) {
    using clover2_common::util::float_range;
    using clover2_common::util::integer_range;
    using detail::declare_and_watch_parameter;

    const auto prefix = std::string(name) + ".";
    config cfg;
    declare_and_watch_parameter(interfaces, prefix + "max_corners",
                                cfg.max_corners, {}, integer_range(1, 10000));
    declare_and_watch_parameter(
        interfaces, prefix + "quality_level", cfg.quality_level, {},
        float_range(std::numeric_limits<double>::denorm_min(), 1.0));
    declare_and_watch_parameter(interfaces, prefix + "min_distance",
                                cfg.min_distance, {},
                                float_range(0.0, 16384.0));
    declare_and_watch_parameter(interfaces, prefix + "block_size",
                                cfg.block_size, {}, integer_range(2, 255));
    return cfg;
}

shi_tomasi::shi_tomasi(config cfg)
    : m_cfg(std::move(cfg)) {}

size_t shi_tomasi::max_points() const {
    return static_cast<size_t>(m_cfg.max_corners);
}

void shi_tomasi::detect(const cv::Mat& image,
                        std::vector<cv::Point2f>& points) {
    points.clear();

    if (image.empty() || m_cfg.max_corners == 0) {
        return;
    }

    cv::goodFeaturesToTrack(image, points, m_cfg.max_corners,
                            m_cfg.quality_level, m_cfg.min_distance,
                            cv::noArray(), m_cfg.block_size);
}

}  // namespace clover2_optical_flow::feature_detector
