#pragma once

// clover2
#include <clover2_common/node_interfaces/node_diagnostics_interface.hpp>

// STL
#include <chrono>
#include <cstddef>
#include <optional>

namespace clover2_optical_flow::diagnostics {

using clover2_common::node_interfaces::diagnostic_handle;
using status = diagnostic_updater::DiagnosticStatusWrapper;
using clock = std::chrono::steady_clock;

inline constexpr auto stale_timeout = std::chrono::seconds(1);

struct activity {
    std::optional<clock::time_point> last;
    clock::time_point since{clock::now()};
    std::size_t count{0};

    void tick(clock::time_point now = clock::now()) {
        last = now;
        ++count;
    }

    bool report(status& stat, clock::time_point now = clock::now()) {
        const double elapsed =
            std::chrono::duration<double>(now - since).count();
        stat.add("Frequency, Hz", elapsed > 0 ? count / elapsed : 0.0);
        stat.add("Samples", count);
        count = 0;
        since = now;

        if (!last) {
            stat.add("Age, sec", "never");
            return false;
        }

        stat.add("Age, sec",
                 std::chrono::duration<double>(now - *last).count());
        return now - *last < stale_timeout;
    }
};

}  // namespace clover2_optical_flow::diagnostics
