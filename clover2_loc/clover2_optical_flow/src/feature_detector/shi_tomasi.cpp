// clover2
#include <clover2_common/util/parameter.hpp>
#include <clover2_optical_flow/feature_detector/shi_tomasi.hpp>

// OpenCV
#include <opencv2/imgproc.hpp>

// STL
#include <cstddef>

namespace clover2_optical_flow::feature_detector {

shi_tomasi::config shi_tomasi::config::declare_parameters(
    base::required_interfaces interfaces) {
    auto declare = [&interfaces](const std::string& n, auto& v) {
        clover2_common::util::safe_declare_and_get(&interfaces,
                                                   "shi_tomasi." + n, v);
    };

    shi_tomasi::config cfg;
    declare("max_corners", cfg.max_corners);
    declare("quality_level", cfg.quality_level);
    declare("min_distance", cfg.min_distance);
    declare("block_size", cfg.block_size);

    return cfg;
}

void shi_tomasi::config::undeclare_parameters(
    base::required_interfaces interfaces) {
    auto undeclare = [&interfaces](const std::string& v) {
        interfaces.get_node_parameters_interface()->undeclare_parameter(
            "shi_tomasi." + v);
    };

    undeclare("max_corners");
    undeclare("quality_level");
    undeclare("min_distance");
    undeclare("block_size");
}

shi_tomasi::shi_tomasi(config cfg)
    : m_cfg(std::move(cfg)) {
    if (m_cfg.max_corners <= 0) {
        throw std::invalid_argument(
            "Feature detector max corners must be positive");
    }
}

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
