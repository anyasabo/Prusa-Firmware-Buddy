#pragma once
// Test stub for src/transfers/monitor.hpp: no transfer runs.

#include <cstddef>
#include <cstdint>
#include <optional>

namespace transfers {
struct TransferId {
    uint32_t value;
    uint32_t to_uint32_t() const { return value; }
    bool operator==(const TransferId &) const = default;
};

class Monitor {
public:
    struct DownloadProgress {
        size_t get_valid_size() const { return 0; }
    };
    struct Status {
        TransferId id;
        DownloadProgress download_progress;
        uint32_t time_transferring() const { return 0; }
        float progress_estimate() const { return 0; }
    };
    std::optional<Status> status(bool) const { return std::nullopt; }
    static Monitor instance;
};

inline Monitor Monitor::instance;
} // namespace transfers
