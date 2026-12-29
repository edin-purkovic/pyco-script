#pragma once
// differential/offered_module.h - a drawn module in a comparison (drawn_module/drawn_module.h, plans/007-boundary
// 07-4): offered on a host of its own, as `interpret` and `run_alike` take one; each run of the program that calls it
// is told of apart, and what the runs were told is held alike.

#include "differential.h"

#include "drawn_module/drawn_module.h"

namespace pyco_script
{
    namespace differential
    {
        struct offered_module_t
        {
            compared_host_t hosted; // what `interpret` and `run_alike` are given
            drawn_module::offered_t offered;
            host::declarations_t declared; // what a program is compiled with
            const allocator_t *allocator;
            drawn_module::run_t runs[HOSTED_RUNS];
            uint32_t begun; // a bit for each run begun since the interpreter's
            drawn_module::run_t kept; // what one level's was told, where `keeps`
            bool keeps;
        };

        // The table's module offered, without what no program names where `named_alone`; false, with the host's words
        // in `refused`, when it refused a row. It stays where it is until it is destroyed, whatever this answers, and
        // `table` with it.
        [[nodiscard]] bool make_offered_module(const allocator_t *allocator, const drawn_module::table_t *table, bool named_alone, offered_module_t *made, core::string_builder_t *refused);
        void destroy(offered_module_t *made);
    } // namespace differential
} // namespace pyco_script
