#include <clover2_map/diagnostics/map_server_task.hpp>

// ROS2
#include <diagnostic_msgs/msg/diagnostic_status.hpp>

// STL
#include <string>

namespace clover2_map::diagnostics {

map_server_task::map_server_task(const std::string& name)
    : diagnostic_updater::DiagnosticTask(name) {}

void map_server_task::run(diagnostic_updater::DiagnosticStatusWrapper& stat) {
    const bool map_valid = m_map_valid_getter ? m_map_valid_getter() : false;

    if (!map_valid) {
        stat.summary(diagnostic_msgs::msg::DiagnosticStatus::ERROR,
                     "Map not loaded");

        stat.add("Map frame", "unknown");
        stat.add("Map file", "unknown");
        stat.add("Marker count", "0");
        return;
    }

    const int marker_count = m_marker_count_getter ? m_marker_count_getter() : 0;

    if (marker_count == 0) {
        stat.summary(diagnostic_msgs::msg::DiagnosticStatus::WARN,
                     "Map loaded but empty");
    } else {
        stat.summary(diagnostic_msgs::msg::DiagnosticStatus::OK, "Map loaded");
    }

    stat.add("Map frame", m_frame_id_getter ? m_frame_id_getter() : "unknown");
    stat.add("Map file", m_file_getter ? m_file_getter() : "unknown");
    stat.add("Marker count", std::to_string(marker_count));
}

}  // namespace clover2_map::diagnostics
