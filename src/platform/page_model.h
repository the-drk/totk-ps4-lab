// Original pure bookkeeping model. No mappings, fault handlers or guest bytes.
#pragma once
#include <array>
#include <cstddef>
#include <cstdint>

namespace totk_lab {
enum class PageState { reserved, inaccessible, read, read_write };
struct HostPagePlan {
    bool backing_required;
    bool permission_conflict;
    PageState uniform_state;
};

class PageModel {
public:
    static constexpr std::size_t guest_bytes = 4096;
    static constexpr std::size_t host_bytes = 16384;
    static constexpr std::size_t guest_pages = 16;

    PageModel() { states_.fill(PageState::reserved); }

    // A state transition is transactional: reject invalid ranges before mutation.
    bool transition(std::uint64_t offset, std::uint64_t bytes, PageState state) {
        if (bytes == 0 || offset % guest_bytes || bytes % guest_bytes) return false;
        constexpr std::uint64_t capacity = guest_pages * guest_bytes;
        if (offset >= capacity || bytes > capacity - offset) return false;
        const auto first = static_cast<std::size_t>(offset / guest_bytes);
        const auto count = static_cast<std::size_t>(bytes / guest_bytes);
        for (std::size_t i = first; i < first + count; ++i) states_[i] = state;
        return true;
    }

    bool plan(std::size_t index, HostPagePlan& output) const {
        constexpr std::size_t per_host = host_bytes / guest_bytes;
        if (index >= guest_pages / per_host) return false;
        const auto first = index * per_host;
        output = {false, false, states_[first]};
        for (std::size_t i = first; i < first + per_host; ++i) {
            output.backing_required |= states_[i] != PageState::reserved;
            output.permission_conflict |= states_[i] != states_[first];
        }
        // A conflict means no single hardware page permission represents the
        // guest states. Never silently widen access to make it fit.
        return true;
    }

private:
    std::array<PageState, guest_pages> states_;
};
}
