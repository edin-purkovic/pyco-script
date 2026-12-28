#pragma once
// differential/drawn_layouts.h - layouts drawn for a script's structs (plans/007-boundary 01 H5, H6, H11), each as a
// host may declare one of its own: its fields in their order with bytes of no field between them and after them, and
// aligned to 16 where its fields ask for less; or the very layout its fields' types give, declared. A program ends as
// it does with no layout given, and that is what the suites hold with these: the checker, the IR, codegen, the
// verifiers, the VM and the evaluator all read the layout given. A test's, through semantic::check_options_t's door.

#include <pyco-script/src/semantic/semantic.h>

namespace pyco_script
{
    namespace differential
    {
        struct layout_draw_t
        {
            uint64_t seed;
            core::array_t<bool> left; // each struct's, by its symbol: left to its fields' types when it was asked about
            uint32_t drawn;           // the structs given a layout of their own
            uint32_t raised;          // of those, the ones aligned to 16 whose fields ask for less
            uint32_t plain;           // the structs given the layout their fields' types give
        };

        // The giver of `draw`'s layouts, which stays as long as the check runs. A struct's is drawn from the seed and
        // its symbol. One that may have no text form, which no host's struct is and no program can name as a host's
        // (plans/007-boundary 01), keeps its own, as does one past a few thousand bytes.
        semantic::layout_giver_t drawn_layouts(layout_draw_t *draw);
        void destroy(layout_draw_t *draw);
    } // namespace differential
} // namespace pyco_script
