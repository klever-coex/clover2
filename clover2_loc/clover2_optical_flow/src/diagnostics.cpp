#include <clover2_optical_flow/optical_flow.hpp>

#include <utility>

namespace clover2_optical_flow {

using diagnostics::status;

void optical_flow::reject_input(const char* reason) {
    m_reference.reset();
    std::lock_guard lock(m_stats_mutex);
    m_input.error = reason;
    m_input.roi = 0;
    ++m_input.rejected;
    m_output.error = reason;
}

void optical_flow::reject_output(const char* reason) {
    std::lock_guard lock(m_stats_mutex);
    m_output.error = reason;
    ++m_output.rejected;
}

void optical_flow::diagnose_input(status& stat) {
    std::lock_guard lock(m_stats_mutex);
    const bool recent = m_input.images.report(stat);
    stat.add("Width, px", m_input.width);
    stat.add("Height, px", m_input.height);
    stat.add("ROI, px", m_input.roi);
    stat.add("Distortion model", m_input.model.value_or("unknown"));
    stat.add("Rejected images", std::exchange(m_input.rejected, 0));
    stat.add("Calibration", m_input.invalid_calibration ? "invalid"
                            : m_input.model             ? "valid"
                                                        : "missing");

    if (!recent && m_input.images.last) {
        stat.summary(status::STALE, "Camera images stopped");
    } else if (m_input.invalid_calibration) {
        if (m_input.model) {
            stat.summary(
                status::WARN,
                "Invalid calibration update, using last valid calibration");
        } else {
            stat.summary(status::ERROR, "Invalid camera calibration");
        }
    } else if (!m_input.images.last) {
        stat.summary(status::WARN, "Waiting for camera images");
    } else if (m_input.error) {
        stat.summary(status::WARN, m_input.error);
    } else {
        stat.summary(status::OK, "Camera input ready");
    }
}

void optical_flow::diagnose_output(status& stat) {
    std::lock_guard lock(m_stats_mutex);
    const auto count = m_output.published.count;

    if (count) {
        stat.add("Mean quality",
                 std::exchange(m_output.quality_sum, 0.0) / count);
        stat.add("Min quality", std::exchange(m_output.quality_min, 1.0));
    }

    const bool recent = m_output.published.report(stat);
    stat.add("Rejected pairs", std::exchange(m_output.rejected, 0));
    stat.add("Invalid intervals", std::exchange(m_output.interval_errors, 0));
    stat.add("Required TF failures", std::exchange(m_output.tf_errors, 0));
    stat.add("Gyro TF failures", std::exchange(m_output.gyro_errors, 0));
    stat.add("Required TF ok", !m_output.tf_ok   ? "unknown"
                               : *m_output.tf_ok ? "true"
                                                 : "false");

    if (m_output.published.last) {
        stat.add("Last quality", m_output.quality);
    }

    if (m_output.error) {
        stat.add("Last failure", m_output.error);
    }

    if (m_output.tf_ok == false) {
        stat.summary(status::ERROR, "Required TF transform failed");
    } else if (!recent && m_output.published.last) {
        stat.summary(status::STALE, "Optical flow output stopped");
    } else if (m_output.error) {
        stat.summary(status::WARN, m_output.error);
    } else if (!m_output.published.last) {
        stat.summary(status::WARN, "Waiting for optical flow output");
    } else {
        stat.summary(status::OK, "Optical flow published");
    }
}

}  // namespace clover2_optical_flow
