// clover2
#include <clover2_common/util/parameter.hpp>
#include <clover2_optical_flow/feature_detector/grid_shi_tomasi.hpp>

// OpenCV
#include <opencv2/imgproc.hpp>

// STL
#include <atomic>
#include <cstddef>
#include <stdexcept>

namespace clover2_optical_flow::feature_detector {

grid_shi_tomasi::config grid_shi_tomasi::config::declare_parameters(
    base::required_interfaces interfaces) {
    auto declare = [&interfaces](const std::string& n, auto& v) {
        clover2_common::util::safe_declare_and_get(&interfaces,
                                                   "grid_shi_tomasi." + n, v);
    };

    grid_shi_tomasi::config cfg;
    declare("max_corners", cfg.max_corners);
    declare("quality_level", cfg.quality_level);
    declare("min_distance", cfg.min_distance);
    declare("block_size", cfg.block_size);
    declare("grid_size", cfg.grid_size);

    return cfg;
}

void grid_shi_tomasi::config::undeclare_parameters(
    base::required_interfaces interfaces) {
    auto undeclare = [&interfaces](const std::string& v) {
        interfaces.get_node_parameters_interface()->undeclare_parameter(
            "grid_shi_tomasi." + v);
    };

    undeclare("max_corners");
    undeclare("quality_level");
    undeclare("min_distance");
    undeclare("block_size");
    undeclare("grid_size");
}

grid_shi_tomasi::grid_shi_tomasi(config cfg)
    : m_cfg(std::move(cfg)) {
    if (m_cfg.grid_size <= 0) {
        throw std::invalid_argument(
            "Feature detector grid size must be positive");
    }

    if (m_cfg.max_corners <= 0) {
        throw std::invalid_argument(
            "Feature detector max corners must be positive");
    }
}

size_t grid_shi_tomasi::max_points() const {
    return static_cast<size_t>(m_cfg.max_corners);
}

void grid_shi_tomasi::detect(const cv::Mat& image,
                             std::vector<cv::Point2f>& points) {
    points.clear();

    if (image.empty() || m_cfg.max_corners <= 0 || m_cfg.grid_size <= 0) {
        return;
    }

    std::atomic_size_t write_index{0};

    const int cell_count = m_cfg.grid_size * m_cfg.grid_size;
    std::vector<std::vector<cv::Point2f>> cell_buffer(cell_count);
    points.resize(m_cfg.max_corners);

    cv::parallel_for_(cv::Range(0, cell_count), [&](const cv::Range& range) {
        for (int i = range.start; i < range.end; ++i) {
            const int quota = m_cfg.max_corners * (i + 1) / cell_count -
                              m_cfg.max_corners * i / cell_count;
            if (quota == 0) {
                continue;
            }

            const int row = i / m_cfg.grid_size;
            const int col = i % m_cfg.grid_size;

            const int x0 = col * image.cols / m_cfg.grid_size;
            const int x1 = (col + 1) * image.cols / m_cfg.grid_size;
            const int y0 = row * image.rows / m_cfg.grid_size;
            const int y1 = (row + 1) * image.rows / m_cfg.grid_size;

            if (x0 == x1 || y0 == y1) {
                continue;
            }

            auto& buf = cell_buffer[i];
            buf.reserve(quota);

            const cv::Rect cell(x0, y0, x1 - x0, y1 - y0);
            cv::goodFeaturesToTrack(image(cell),          //
                                    buf,                  //
                                    quota,                //
                                    m_cfg.quality_level,  //
                                    m_cfg.min_distance,   //
                                    cv::noArray(),        //
                                    m_cfg.block_size);

            for (const auto& point : buf) {
                const auto index =
                    write_index.fetch_add(1, std::memory_order_relaxed);
                points[index] = point + cv::Point2f(static_cast<float>(x0),
                                                    static_cast<float>(y0));
            }
        }
    });

    points.resize(write_index.load(std::memory_order_relaxed));
}

}  // namespace clover2_optical_flow::feature_detector
