#pragma once

// clover2
#include <clover2_pose_msgs/msg/map_entry.hpp>

// STL
#include <string>

namespace clover2_map {

// Metadata of a single map file under the maps directory.
struct map_entry {
    std::string file;
    std::string frame_id;
    std::string dictionary;
    int marker_count = 0;
    bool valid = false;
    std::string error;

    void to_msg(clover2_pose_msgs::msg::MapEntry& msg) const;
    static map_entry from_msg(const clover2_pose_msgs::msg::MapEntry& msg);
};

}  // namespace clover2_map
