#pragma once

// clover2
#include <clover2_optical_flow/estimator/base.hpp>
#include <clover2_optical_flow/feature_detector/base.hpp>

// STL
#include <algorithm>
#include <cstddef>
#include <iterator>
#include <string>
#include <vector>

namespace clover2_optical_flow::estimator {

class lk final : public base {
public:
    static constexpr const char* name = "lk";

    struct config {
        int window_size{21};
        double fb_threshold{1.5};
        double ransac_threshold{1.5};
        std::string feature_detector{"grid_shi_tomasi"};

        static config declare_parameters(base::required_interfaces interfaces);
    };

    explicit lk(base::required_interfaces interfaces, config cfg);

    result estimate(const cv::Mat& first, const cv::Mat& second,
                    const cv::Rect& roi,
                    const camera_geometry& camera) override;

private:
    template <typename IteratorT, typename ProjectionT>
    double median(IteratorT first, IteratorT last, ProjectionT projection) {
        const auto size = std::distance(first, last);
        const auto middle = first + size / 2;

        const auto less = [&projection](const auto& lhs, const auto& rhs) {
            return projection(lhs) < projection(rhs);
        };
        std::nth_element(first, middle, last, less);

        const double upper = projection(*middle);
        if (size % 2 != 0) {
            return upper;
        }

        const auto lower = std::max_element(first, middle, less);
        return (projection(*lower) + upper) / 2.0;
    }

    void clear_tracking_state();
    void forward_backward_filter(const cv::Mat& first, const cv::Mat& second);
    void filter_homography(const cv::Point& offset,
                           const camera_geometry& camera);
    flow median_lk_flow(const camera_geometry& camera);

    feature_detector::base::unique_ptr m_feature_detector;
    config m_cfg;

    std::vector<cv::Point2f> m_points;
    std::vector<cv::Point2f> m_fpoints;
    std::vector<cv::Point2f> m_bpoints;
    std::vector<unsigned char> m_fstatus;
    std::vector<unsigned char> m_bstatus;
    std::vector<cv::Point2f> m_p0;
    std::vector<cv::Point2f> m_p1;
    std::vector<unsigned char> m_inliers;
    std::vector<double> m_fb_errors;

    std::vector<cv::Point2f> m_corrected0;
    std::vector<cv::Point2f> m_corrected1;
    std::vector<cv::Point2d> m_pixel_deltas;
    std::vector<cv::Point2d> m_corrected_deltas;
};

}  // namespace clover2_optical_flow::estimator
