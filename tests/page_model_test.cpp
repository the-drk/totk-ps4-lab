#include "platform/page_model.h"
#include <cstdint>
#include <cstdio>
#include <limits>

using namespace totk_lab;

int main() {
    int failures = 0;
    auto check = [&](bool ok, const char* name) {
        std::printf("%s %s\n", ok ? "PASS" : "FAIL", name);
        failures += !ok;
    };
    PageModel model;
    HostPagePlan plan{};
    check(model.plan(0, plan) && !plan.backing_required && !plan.permission_conflict,
          "initial reservation has no backing");
    check(model.transition(0, 4096, PageState::read_write), "commit one guest page");
    check(model.plan(0, plan) && plan.backing_required && plan.permission_conflict,
          "single 4K commit cannot widen neighboring reserved pages");
    check(model.transition(0, 16384, PageState::read_write), "commit entire host page");
    check(model.plan(0, plan) && !plan.permission_conflict && plan.uniform_state == PageState::read_write,
          "uniform host permission representable");
    check(model.transition(4096, 4096, PageState::read), "protect one guest page");
    check(model.plan(0, plan) && plan.permission_conflict, "mixed RW and read requires software handling");
    check(!model.transition(1, 4096, PageState::reserved), "reject unaligned offset");
    check(!model.transition(0, 1, PageState::reserved), "reject unaligned length");
    check(!model.transition(0, 0, PageState::reserved), "reject empty transition");
    check(!model.transition(65536 - 4096, 8192, PageState::reserved), "reject boundary crossing");
    check(!model.transition(4096, std::numeric_limits<std::uint64_t>::max() - 4095,
                            PageState::reserved), "reject integer-wrap range");
    check(model.plan(0, plan) && plan.permission_conflict, "invalid operations preserve state");
    check(!model.plan(4, plan), "reject invalid host index");
    check(model.transition(0, 16384, PageState::reserved), "decommit whole host page bookkeeping");
    check(model.plan(0, plan) && !plan.backing_required, "decommit removes backing requirement");
    // Exhaust all 4^4 state combinations in a host page.
    bool exhaustive = true;
    for (unsigned bits = 0; bits < 256; ++bits) {
        bool backing = false, conflict = false;
        const unsigned first = bits & 3;
        for (unsigned i = 0; i < 4; ++i) {
            unsigned value = (bits >> (i * 2)) & 3;
            model.transition(i * 4096, 4096, static_cast<PageState>(value));
            backing |= value != 0;
            conflict |= value != first;
        }
        exhaustive &= model.plan(0, plan) && plan.backing_required == backing
                      && plan.permission_conflict == conflict;
    }
    check(exhaustive, "all 256 host-page permission combinations");
    return failures != 0;
}
