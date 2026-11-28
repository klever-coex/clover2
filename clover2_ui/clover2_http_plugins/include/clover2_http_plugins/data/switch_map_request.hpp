#pragma once

// JSON
#include <nlohmann/json.hpp>

// STL
#include <string>

namespace clover2_http_plugins::data {

struct switch_map_request {
    std::string file;
};

NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE(switch_map_request, file)

}  // namespace clover2_http_plugins::data
