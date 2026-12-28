#pragma once
// benchmarks/hosted/hosted.h - the host of hosted.pyco (hosted.cpp), which the runner compiles every benchmark with, as
// tools/kernel_listing.cpp does, so a kernel's listing is what the runner runs; and entries.pyco's, whose `bounced`
// calls out to it and is entered again.

#include <pyco-script/pyco_script.h>

namespace benchmarks
{
    // Made once, and never destroyed: `game` and its functions; null when it was refused.
    pyco_script::host_t *hosted_host();
    // The entry that `game.bounce` starts, and how often it has.
    void set_bounced(pyco_script::entry_t<void()> entry);
    uint64_t bounces();
} // namespace benchmarks
