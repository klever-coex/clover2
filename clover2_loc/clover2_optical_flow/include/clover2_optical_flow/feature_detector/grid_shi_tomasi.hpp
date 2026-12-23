#pragma once

// clover2
#include <clover2_optical_flow/feature_detector/base.hpp>

namespace clover2_optical_flow::feature_detector {

class grid_shi_tomasi final : public base {
public:
    static constexpr const char* name = "grid_shi_tomasi";

    struct config {
        int max_corners{150};
        double quality_level{0.01};
        double min_distance{7.0};
        int block_size{7};
        int grid_size{8};

        static config declare_parameters(base::required_interfaces interfaces);
        static void undeclare_parameters(base::required_interfaces interfaces);
    };

    explicit grid_shi_tomasi(config cfg);

    size_t max_points() const override;
    void detect(const cv::Mat& image,
                std::vector<cv::Point2f>& points) override;

private:
    config m_cfg;
};

}  // namespace clover2_optical_flow::feature_detector
