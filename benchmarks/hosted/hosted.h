#pragma once
// benchmarks/hosted/hosted.h - the host of hosted.pyco (hosted.cpp), which the runner compiles every benchmark with, as
// tools/kernel_listing.cpp does, so a kernel's listing is what the runner runs.

namespace pyco_script
{
    struct host_t;
} // namespace pyco_script

namespace benchmarks
{
    // Made once, and never destroyed: `game` and its functions; null when it was refused.
    pyco_script::host_t *hosted_host();
} // namespace benchmarks
