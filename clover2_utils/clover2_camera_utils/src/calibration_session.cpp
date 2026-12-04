#include <clover2_camera_utils/calibration/sample/orientation.hpp>
#include <clover2_camera_utils/calibration_session.hpp>

#include <opencv2/imgproc.hpp>

#include <stdexcept>
#include <utility>

namespace clover2_camera_utils {
namespace {

constexpr size_t k_initial_estimate_sample_count = 15;

}  // namespace

calibration_session::calibration_session(
    data::sample_selector_config sample_selector_config,
    std::shared_ptr<const calibration::target::base> target,
    std::unique_ptr<calibration::algorithm::base> algorithm)
    : m_target(std::move(target))
    , m_algorithm(std::move(algorithm))
    , m_sample_selector(std::move(sample_selector_config)) {
    if (!m_target || !m_algorithm) {
        throw std::invalid_argument(
            "Calibration requires a target and algorithm");
    }
    m_sample_selector.set_tilt_selection_enabled(false);
}

calibration_session::image_processing_result calibration_session::process_image(
    const cv::Mat& image, const bool create_debug_image) {
    if (m_calibrating) {
        throw std::logic_error(
            "Cannot collect images during final calibration");
    }
    m_board_detected = false;
    m_sample_evaluated = false;
    m_sample_accepted = false;
    image_processing_result result;
    auto detection = m_target->detect(image);
    auto sample = std::move(detection.sample);
    result.board_detected = sample.has_value();
    m_board_detected = result.board_detected;

    if (create_debug_image || sample) {
        cv::Mat debug_image;
        cv::cvtColor(image, debug_image, cv::COLOR_GRAY2BGR);
        m_target->draw_debug(debug_image, detection.debug);
        result.debug_image = std::move(debug_image);
    }

    if (!sample) {
        return result;
    }

    std::optional<data::sample_selection_result> selection;
    if (!m_camera_estimate) {
        selection = m_sample_selector.try_add(std::move(*sample));
        m_sample_evaluated = true;
        m_sample_accepted = selection->accepted;
        if (selection->accepted && m_sample_selector.accepted_count() >=
                                       k_initial_estimate_sample_count) {
            // Retain a useful operator hint even if preparation throws.
            m_initialization_event =
                calibration_initialization_event::initial_estimate_failed;
            result.initialization_event = initialize_camera_estimate();
            m_initialization_event = result.initialization_event;
        }
    } else {
        selection = add_corrected_sample(*sample);
        m_sample_evaluated = selection.has_value();
        m_sample_accepted = selection && selection->accepted;
    }
    return result;
}

bool calibration_session::ready_to_calibrate() const {
    return m_algorithm && m_camera_estimate &&
           m_sample_selector.progress().data_sufficient;
}

size_t calibration_session::accepted_count() const noexcept {
    return m_sample_selector.accepted_count();
}

bool calibration_session::has_camera_estimate() const noexcept {
    return m_camera_estimate.has_value();
}

bool calibration_session::is_calibrating() const noexcept {
    return m_calibrating;
}

bool calibration_session::begin_calibration() {
    if (m_calibrating || !ready_to_calibrate()) {
        return false;
    }
    m_calibrating = true;
    return true;
}

calibration_session::calibrate_camera::Feedback calibration_session::feedback()
    const {
    using feedback_type = calibrate_camera::Feedback;
    const auto progress = m_sample_selector.progress();
    feedback_type result;
    result.phase = m_camera_estimate ? feedback_type::PHASE_CALIBRATION
                                     : feedback_type::PHASE_PRECALIBRATION;
    result.accepted_samples = static_cast<uint32_t>(accepted_count());
    result.minimum_samples = static_cast<uint32_t>(
        m_camera_estimate ? m_sample_selector.minimum_samples_for_completion()
                          : k_initial_estimate_sample_count);
    result.progress_x = static_cast<float>(progress.features.x);
    result.progress_y = static_cast<float>(progress.features.y);
    result.progress_size = static_cast<float>(progress.features.size);
    result.progress_tilt_x = static_cast<float>(progress.features.tilt_x);
    result.progress_tilt_y = static_cast<float>(progress.features.tilt_y);
    if (m_camera_estimate) {
        const auto& minimum = m_sample_selector.minimum_progress();
        result.minimum_progress_x = minimum.x;
        result.minimum_progress_y = minimum.y;
        result.minimum_progress_size = minimum.size;
        result.minimum_progress_tilt_x = minimum.tilt_x;
        result.minimum_progress_tilt_y = minimum.tilt_y;
    }
    result.data_sufficient = ready_to_calibrate();
    if (m_calibrating) {
        result.stage = feedback_type::CALIBRATING;
    } else if (!m_board_detected) {
        result.stage = feedback_type::WAITING_FOR_BOARD;
    } else if (m_sample_evaluated && result.data_sufficient) {
        result.stage = feedback_type::DATA_SUFFICIENT;
    } else if (m_sample_accepted) {
        result.stage = feedback_type::SAMPLE_ACCEPTED;
    } else {
        result.stage = feedback_type::BOARD_DETECTED;
    }

    if (result.phase == feedback_type::PHASE_PRECALIBRATION) {
        if (m_initialization_event) {
            result.hint =
                "The initial camera estimate is not ready. Collect "
                "additional diverse frames. ";
        } else if (!m_board_detected) {
            result.hint =
                "Show the configured calibration board to the camera. ";
        } else if (m_sample_accepted) {
            result.hint = "Calibration sample accepted. ";
        }
        result.hint +=
            "For precalibration, collect maximally diverse frames: "
            "move the board across the image, change its tilt and "
            "distance from the camera.";
    } else if (m_calibrating) {
        result.hint = "Computing camera calibration.";
    } else if (result.data_sufficient) {
        result.hint =
            "Calibration dataset is sufficient. Finish calibration or "
            "continue collecting diverse board poses.";
    } else {
        result.hint = m_board_detected
                          ? "Move the board across the image and vary its size "
                            "and tilt to improve dataset coverage."
                          : "Show the configured calibration board to the "
                            "camera; vary its position, tilt and distance to "
                            "improve dataset coverage.";
    }
    return result;
}

std::optional<calibration::algorithm::result>
calibration_session::run_calibration() const {
    if (!ready_to_calibrate()) {
        return std::nullopt;
    }
    return m_algorithm->calibrate(m_sample_selector.observations(),
                                  m_camera_estimate->camera_info);
}

std::optional<data::sample_selection_result>
calibration_session::add_corrected_sample(data::target_detection& detection) {
    const auto orientation = calculate_corrected_orientation(
        detection.calibration, *m_camera_estimate);
    if (!orientation) {
        return std::nullopt;
    }
    detection.selection.tilt_x = orientation->tilt_x;
    detection.selection.tilt_y = orientation->tilt_y;
    return m_sample_selector.try_add(std::move(detection));
}

calibration_session::calibration_initialization_event
calibration_session::initialize_camera_estimate() {
    auto estimate = m_algorithm->calibrate(m_sample_selector.observations());
    if (!estimate) {
        return calibration_initialization_event::initial_estimate_failed;
    }
    m_initialization_event =
        calibration_initialization_event::tilt_correction_failed;
    if (!correct_collected_sample_tilts(*estimate)) {
        return calibration_initialization_event::tilt_correction_failed;
    }
    m_camera_estimate = std::move(estimate);
    m_sample_selector.set_tilt_selection_enabled(true);
    return calibration_initialization_event::tilt_selection_enabled;
}

bool calibration_session::correct_collected_sample_tilts(
    const calibration::algorithm::result& estimate) {
    auto corrected_features = m_sample_selector.features();
    const auto& observations = m_sample_selector.observations();
    if (corrected_features.size() != observations.size()) {
        return false;
    }
    for (size_t index = 0; index < observations.size(); ++index) {
        const auto orientation =
            calculate_corrected_orientation(observations[index], estimate);
        if (!orientation) {
            return false;
        }
        corrected_features[index].tilt_x = orientation->tilt_x;
        corrected_features[index].tilt_y = orientation->tilt_y;
    }
    return m_sample_selector.replace_features(std::move(corrected_features));
}

std::optional<data::board_orientation>
calibration_session::calculate_corrected_orientation(
    const data::observation& observation,
    const calibration::algorithm::result& estimate) const {
    const auto undistorted_points = m_algorithm->undistort_points(
        observation.image_points, estimate.camera_info);
    if (!undistorted_points) {
        return std::nullopt;
    }
    return calibration::sample::orientation_calculator{}.compute(
        observation.object_points, *undistorted_points,
        m_target->full_object_points());
}

}  // namespace clover2_camera_utils
