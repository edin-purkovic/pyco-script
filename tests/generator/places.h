#pragma once
// generator/places.h - the places family (plans/006-abstraction 05): how two of the language's forms meet. A drawn
// program takes a use of a place or a value, each from a list of its own (places.inc): a step, a write or an operand
// taken of a variable, a field, an element, a parameter, a loop's or a pattern's binding, a constant, a call's result.
// Each pair is one function, `u_<n>`, which gives 0 when the use gave what it should and left everything as it should,
// so a pair wrong at every level alike is still found. And the text of a type that holds itself, from each type on its
// way back to itself (AQ625).
//
// The census counts the pairs, a place by what a use is of it: both lists had been drawn, and 100,000 programs had not
// drawn ten of their meetings that were wrong (AQ610, AQ612 to AQ619).

#include <pyco-script/src/internal.h>

namespace pyco_script
{
    namespace generator
    {
        // The places and the values, places.inc's rows.
        enum class place_t : uint32_t
        {
#define PYCO_SCRIPT_PLACE(name, holds, other, text) name,
#include "places.inc"
#undef PYCO_SCRIPT_PLACE
            count,
        };

        // What a use is of its place.
        enum class use_t : uint32_t
        {
#define PYCO_SCRIPT_USE_KIND(name) name,
#include "places.inc"
#undef PYCO_SCRIPT_USE_KIND
            count,
        };

        constexpr uint32_t PLACE_COUNT = static_cast<uint32_t>(place_t::count);
        constexpr uint32_t USE_COUNT = static_cast<uint32_t>(use_t::count);

        core::string_view_t place_name(uint32_t place);
        core::string_view_t use_name(uint32_t use);

        // The rows of uses, each of one type, one of them of each kind or more; a row's kind; and whether a place can
        // take it: a write needs a place it may write, and a reference loop one a variable holds.
        uint32_t use_rows();
        use_t use_of(uint32_t row);
        bool use_fits(uint32_t row, uint32_t place);
        // Whether some row of a kind fits a place, so a census asks for the pair.
        bool pair_exists(uint32_t place, uint32_t use);

        // The function `u_<number>` of an int from 0 to 7, and what it needs, each declaration followed by a blank
        // line. False when the allocator refused.
        [[nodiscard]] bool write_pair(core::string_builder_t *out, uint32_t number, uint32_t place, uint32_t row);

        // A type that holds itself through one to three steps, an array or a map among them, and `at`, the step whose
        // type is written as text, or past the last the holder itself.
        enum class cycle_step_t : uint32_t
        {
            array = 0,
            map,
            optional,
            fixed,
            distinct,
            structure,
            enumeration,
            holder, // the type itself, no step
            count,
        };

        constexpr uint32_t CYCLE_STEPS_MOST = 3;
        constexpr uint32_t CYCLE_STEP_COUNT = static_cast<uint32_t>(cycle_step_t::count);

        struct cycle_t
        {
            cycle_step_t steps[CYCLE_STEPS_MOST];
            uint32_t count;
            uint32_t at;
            bool enumeration; // the holder an enum, whose payload holds it, or a struct
            bool constant;    // its value and its text made at compile time
        };

        core::string_view_t cycle_step_name(uint32_t step);
        // The step whose type a cycle writes as text.
        cycle_step_t written_step(const cycle_t &cycle);
        // Whether the language takes its steps: one a container, and no optional of an optional, whose text is one's.
        bool is_cycle(const cycle_t &cycle);
        // The function `u_<number>`, as write_pair's.
        [[nodiscard]] bool write_cycle(core::string_builder_t *out, uint32_t number, const cycle_t &cycle);
    } // namespace generator
} // namespace pyco_script
