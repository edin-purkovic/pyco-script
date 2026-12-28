#pragma once
// benchmarks/entries/entries.h - the entries' C++ counterparts (entries.cpp) and the structs both sides know, which the
// runner's `the_entries_are_timed` calls and holds to entries.pyco.

#include <pyco-script/pyco_script.h>

namespace benchmarks
{
    // The script's `body` and `state`, as they lie in memory.
    struct body_t
    {
        pyco_script::matrix4_t place;
    };
    struct state_t
    {
        pyco_script::owned_t<pyco_script::string_t> name;
        pyco_script::owned_t<pyco_script::array_t<int32_t>> items;
        pyco_script::float32_t travelled;
    };

    void entry_nothing();
    int32_t entry_added(int32_t a, int32_t b);
    void entry_pushed(body_t &body, pyco_script::float32_t gain);
    // The text and one byte more in a block of its own, given back by the caller.
    char *entry_greeted(const char *name, uint32_t length);
    int32_t entry_measured(const char *name, uint32_t length);
    void entry_updated(state_t &state, pyco_script::float32_t gain);
    void entry_bounced(void (*back)());
} // namespace benchmarks

template <> struct pyco_script::script_type<benchmarks::body_t>
{
    static constexpr const char *NAME = "main.body";
    static bool has_layout(const layout_check_t &check)
    {
        return has_fields(check, {field("place", &benchmarks::body_t::place)});
    }
};
template <> struct pyco_script::script_type<benchmarks::state_t>
{
    static constexpr const char *NAME = "main.state";
    static bool has_layout(const layout_check_t &check)
    {
        return has_fields(check, {field("name", &benchmarks::state_t::name), field("items", &benchmarks::state_t::items), field("travelled", &benchmarks::state_t::travelled)});
    }
};
