#include <clover2_map/data/map_entry.hpp>

namespace clover2_map {

void map_entry::to_msg(clover2_pose_msgs::msg::MapEntry& msg) const {
    msg.file = file;
    msg.frame_id = frame_id;
    msg.dictionary = dictionary;
    msg.marker_count = marker_count;
    msg.valid = valid;
    msg.error = error;
}

map_entry map_entry::from_msg(const clover2_pose_msgs::msg::MapEntry& msg) {
    map_entry e;
    e.file = msg.file;
    e.frame_id = msg.frame_id;
    e.dictionary = msg.dictionary;
    e.marker_count = msg.marker_count;
    e.valid = msg.valid;
    e.error = msg.error;
    return e;
}

}  // namespace clover2_map
