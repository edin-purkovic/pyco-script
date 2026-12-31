// tests/bytecode/inlined_tests.cpp - a function's inlined calls (plans/008-speed 03 T3, T19) in a block built by hand:
// the row that counts them, the table of them and the runs of the rows that they left, as the builder writes them and
// the reader gives them; and each rule that the verifier holds them to, broken alone.

#include "cases.h"

#include <pyco-script/src/bytecode/block.h>

#include <stdio.h>
#include <string.h>

using namespace pyco_script;
using bytecode::instruction_t;
using bytecode::opcode_t;
using bytecode::rule_t;
using bytecode::type_t;

namespace
{
    constexpr uint32_t _LEAF = 0;   // leaf(int32) int32: `return r0 / r0`
    constexpr uint32_t _QUIET = 1;  // the same with no source
    constexpr uint32_t _MAIN = 2;   // main(int32) int32, whose rows are laid below
    constexpr uint32_t _MAIN_END = 15;
    constexpr uint32_t _SOURCE = 256;

    // One word changed in the block, and what the verifier then says.
    struct broken_t
    {
        const char *name;
        rule_t rule;
        uint32_t function;
        uint32_t offset;
        bool debug;
        void (*change)(bytecode::program_t *program);
    };

    instruction_t _row(opcode_t opcode, uint8_t a, uint8_t b, uint8_t c, uint32_t word)
    {
        return {.opcode = opcode, .a = a, .b = b, .c = c, .d = 0, .word = word};
    }

    source::range_t _at(uint32_t place)
    {
        return {.start = {place}, .end = {place + 4}};
    }

    bool _emitted(bytecode::builder_t *builder, const instruction_t &row, uint32_t place)
    {
        return bytecode::emit(builder, row, _at(place)) == bytecode::built_t::kept;
    }

    bool _begun(bytecode::builder_t *builder, const char *name, uint32_t place)
    {
        static const type_t INT32[] = {type_t::int32};
        return bytecode::begin_function(builder, core::text(name), _at(place), {.data = INT32, .count = 1}, {}, {.data = INT32, .count = 1}, 0) == bytecode::built_t::kept;
    }

    bool _ended(bytecode::builder_t *builder)
    {
        return bytecode::end_function(builder, 1, 0, 0, 0) == bytecode::built_t::kept;
    }

    // `main`'s code: 0 counts calls 1 and 2, `leaf` and a `leaf` in it; 2 is a row of 2, 3 of 1; 4 counts 3, of the
    // function with no source; 6 is a row of 3, and 7 the function's own; 8 counts 4, `leaf`, 10 is its row, and from
    // 11 on they are the function's own.
    bool _build(const allocator_t *allocator, bool debug, bytecode::program_t *program)
    {
        char text[_SOURCE];
        for (uint32_t index = 0; index < _SOURCE; index++)
        {
            text[index] = index % 16 == 15 ? '\n' : 'x';
        }
        source::registry_t registry = {.allocator = nullptr};
        uint32_t file = 0;
        bool kept = source::add_file(&registry, core::text("hand.pyco"), {.data = text, .length = _SOURCE}, 0, &file) == source::add_result_t::added;
        bytecode::builder_t builder = bytecode::make_builder(allocator, debug, &registry, 0, 0, 0);
        const instruction_t divide = _row(opcode_t::divide_int32, 0, 0, 0, 0);
        const instruction_t give = _row(opcode_t::return_value, 0, 1, 0, 0);
        kept = kept && _begun(&builder, "leaf", 1) && _emitted(&builder, divide, 17) && _emitted(&builder, give, 17) && _ended(&builder);
        kept = kept && _begun(&builder, "quiet", 33);
        if (kept)
        {
            bytecode::mark_no_source(&builder);
        }
        kept = kept && _emitted(&builder, divide, 49) && _emitted(&builder, give, 49) && _ended(&builder);
        kept = kept && _begun(&builder, "main", 65);
        kept = kept && bytecode::add_inlined(&builder, _LEAF, 0, _at(81), 0) == bytecode::built_t::kept && _emitted(&builder, _row(opcode_t::call_inlined, 1, 1, 0, 0), 81);
        // The second joins the row that stands, which then says its level, the deeper one's.
        kept = kept && bytecode::add_inlined(&builder, _LEAF, 1, _at(97), 0) == bytecode::built_t::kept && bytecode::counted_inlined(&builder, 0) == 2;
        bytecode::set_inlined(&builder, 2, false);
        kept = kept && _emitted(&builder, divide, 113);
        bytecode::set_inlined(&builder, 1, false);
        kept = kept && _emitted(&builder, divide, 114);
        bytecode::set_inlined(&builder, 0, false);
        kept = kept && bytecode::add_inlined(&builder, _QUIET, 0, _at(129), bytecode::here(&builder)) == bytecode::built_t::kept && _emitted(&builder, _row(opcode_t::call_inlined, 1, 1, 0, 2), 129);
        bytecode::set_inlined(&builder, 3, true);
        kept = kept && _emitted(&builder, divide, 145);
        bytecode::set_inlined(&builder, 0, false);
        kept = kept && _emitted(&builder, divide, 161);
        kept = kept && bytecode::add_inlined(&builder, _LEAF, 0, _at(177), bytecode::here(&builder)) == bytecode::built_t::kept && _emitted(&builder, _row(opcode_t::call_inlined, 1, 1, 0, 3), 177);
        bytecode::set_inlined(&builder, 4, false);
        kept = kept && _emitted(&builder, divide, 193);
        // No run ends at this one, so it says nothing of whose it is, and the next, which one may, does.
        bytecode::set_inlined(&builder, 0, false);
        kept = kept && _emitted(&builder, _row(opcode_t::wrapping_add_int32, 0, 0, 0, 0), 194) && _emitted(&builder, _row(opcode_t::move, 0, 0, 0, 0), 195);
        kept = kept && _emitted(&builder, divide, 196) && _emitted(&builder, give, 197) && _ended(&builder);
        kept = kept && bytecode::finish(&builder, program) == bytecode::built_t::kept;
        bytecode::destroy(&builder);
        source::destroy(&registry);
        return kept;
    }

    bytecode::_function_record_t *_record(bytecode::program_t *program, uint32_t function)
    {
        bytecode::_header_t *header = reinterpret_cast<bytecode::_header_t *>(program->block);
        return reinterpret_cast<bytecode::_function_record_t *>(program->block + header->sections[static_cast<uint32_t>(bytecode::_section_t::functions)].offset) + function;
    }

    template <typename T>
    T *_in(bytecode::program_t *program, bytecode::_section_t section)
    {
        const bytecode::_header_t *header = reinterpret_cast<const bytecode::_header_t *>(program->block);
        return reinterpret_cast<T *>(program->block + header->sections[static_cast<uint32_t>(section)].offset);
    }

    bytecode::inlined_call_t *_calls(bytecode::program_t *program)
    {
        return _in<bytecode::inlined_call_t>(program, bytecode::_section_t::inlined_calls);
    }

    bytecode::inlined_run_t *_runs(bytecode::program_t *program)
    {
        return _in<bytecode::inlined_run_t>(program, bytecode::_section_t::inlined_runs);
    }

    uint32_t *_code(bytecode::program_t *program)
    {
        return _in<uint32_t>(program, bytecode::_section_t::code) + _record(program, _MAIN)->code_first;
    }

    void _calls_begin_late(bytecode::program_t *program) { _record(program, _MAIN)->inlined_first = 1; }
    void _calls_left_over(bytecode::program_t *program) { _record(program, _MAIN)->inlined_count = 3; }
    void _runs_left_over(bytecode::program_t *program) { _record(program, _MAIN)->runs_count--; }
    void _no_such_callee(bytecode::program_t *program) { _calls(program)[0].callee = 3; }
    void _in_itself(bytecode::program_t *program) { _calls(program)[1].around = 2; }
    void _a_level_too_deep(bytecode::program_t *program) { _calls(program)[1].level = 3; }
    void _at_no_level(bytecode::program_t *program) { _calls(program)[0].level = 0; }
    void _placed_nowhere(bytecode::program_t *program) { _calls(program)[0].position = {}; }
    void _placed_without_debug_info(bytecode::program_t *program) { _calls(program)[0].range = {.start = {1}, .end = {2}}; }
    void _of_a_function_without_a_source(bytecode::program_t *program) { _record(program, _MAIN)->flags = bytecode::FUNCTION_NO_SOURCE; }
    void _counts_none(bytecode::program_t *program) { _code(program)[0] &= ~0xFF00u; }
    void _counts_too_many(bytecode::program_t *program) { _code(program)[8] += 0x100; }
    void _counts_another(bytecode::program_t *program) { _code(program)[5] = 1; }
    void _says_a_level_less(bytecode::program_t *program) { _code(program)[0] -= 0x10000; }
    void _counted_elsewhere(bytecode::program_t *program) { _calls(program)[1].offset = 4; }
    void _run_of_no_call(bytecode::program_t *program) { _runs(program)[0].call = 5; }
    void _run_of_the_same(bytecode::program_t *program) { _runs(program)[1].call = 2; }
    void _run_not_past_the_last(bytecode::program_t *program) { _runs(program)[1].offset = 2; }
    void _run_within_a_row(bytecode::program_t *program) { _runs(program)[0].offset = 1; }
    void _first_run_the_functions_own(bytecode::program_t *program) { _runs(program)[0].call = 0; }

    // The row at 6 is of the function with no source, whose entry is placed nowhere.
    void _a_quiet_row_placed(bytecode::program_t *program)
    {
        bytecode::debug_entry_t *entries = reinterpret_cast<bytecode::debug_entry_t *>(_in<uint8_t>(program, bytecode::_section_t::debug)) + _record(program, _MAIN)->debug_first;
        for (uint32_t entry = 0; entry < _record(program, _MAIN)->debug_count; entry++)
        {
            if (entries[entry].offset == 6)
            {
                entries[entry] = {.offset = 6, .range = entries[0].range, .position = entries[0].position};
            }
        }
    }

    const broken_t BROKEN[] = {
        {"a function's inlined calls begin late", rule_t::record_inlined, _MAIN, bytecode::NO_OFFSET, true, _calls_begin_late},
        {"one inlined call left over", rule_t::record_inlined, bytecode::NO_FUNCTION, bytecode::NO_OFFSET, true, _calls_left_over},
        {"one run left over", rule_t::record_inlined, bytecode::NO_FUNCTION, bytecode::NO_OFFSET, true, _runs_left_over},
        {"a callee past the last", rule_t::inlined_call, _MAIN, bytecode::NO_OFFSET, true, _no_such_callee},
        {"an inlined call in itself", rule_t::inlined_call, _MAIN, bytecode::NO_OFFSET, true, _in_itself},
        {"an inlined call two levels past the one around it", rule_t::inlined_call, _MAIN, bytecode::NO_OFFSET, true, _a_level_too_deep},
        {"an inlined call at the function's own level", rule_t::inlined_call, _MAIN, bytecode::NO_OFFSET, true, _at_no_level},
        {"an inlined call placed nowhere, with debug info", rule_t::inlined_call, _MAIN, bytecode::NO_OFFSET, true, _placed_nowhere},
        {"an inlined call placed, without debug info", rule_t::inlined_call, _MAIN, bytecode::NO_OFFSET, false, _placed_without_debug_info},
        {"inlined calls of a function with no source", rule_t::inlined_call, _MAIN, bytecode::NO_OFFSET, false, _of_a_function_without_a_source},
        {"a row that counts none", rule_t::inlined_count, _MAIN, 0, true, _counts_none},
        {"a row that counts past the last", rule_t::inlined_count, _MAIN, 8, true, _counts_too_many},
        {"a row that counts one again", rule_t::inlined_count, _MAIN, 4, true, _counts_another},
        {"a row that says the first one's level", rule_t::inlined_count, _MAIN, 0, true, _says_a_level_less},
        {"an inlined call counted by another row than it says", rule_t::inlined_count, _MAIN, 0, true, _counted_elsewhere},
        {"a run of no call of the function's", rule_t::inlined_run, _MAIN, 2, true, _run_of_no_call},
        {"two runs of one call", rule_t::inlined_run, _MAIN, 3, true, _run_of_the_same},
        {"two runs from one row", rule_t::inlined_run, _MAIN, 2, true, _run_not_past_the_last},
        {"a run from within a row", rule_t::inlined_run, _MAIN, 1, true, _run_within_a_row},
        {"a first run of the function's own", rule_t::inlined_run, _MAIN, 2, true, _first_run_the_functions_own},
        {"a row of a function with no source, placed", rule_t::function_source, _MAIN, 6, true, _a_quiet_row_placed},
    };
} // namespace

void inlined_calls_are_kept_as_they_were_built(test::context_t *context)
{
    for (uint32_t debug = 0; debug < 2; debug++)
    {
        bytecode::program_t program = {};
        PYCO_SCRIPT_REQUIRE(context, _build(context->allocator, debug == 1, &program));
        bytecode::rejection_t rejection = {};
        PYCO_SCRIPT_CHECK(context, bytecode::verify(context->allocator, &program, &rejection) == bytecode::verified_t::accepted);
        const bytecode::function_t main = bytecode::function(&program, _MAIN);
        PYCO_SCRIPT_CHECK(context, bytecode::function(&program, _LEAF).inlined.count == 0 && bytecode::function(&program, _LEAF).inlined_runs.count == 0);
        PYCO_SCRIPT_REQUIRE(context, main.code.count == _MAIN_END && main.inlined.count == 4);
        const uint32_t levels[4] = {1, 2, 1, 1};
        const uint32_t arounds[4] = {0, 1, 0, 0};
        const uint32_t offsets[4] = {0, 0, 4, 8};
        for (uint32_t call = 0; call < 4; call++)
        {
            const bytecode::inlined_call_t &row = main.inlined.data[call];
            PYCO_SCRIPT_CHECK(context, row.callee == (call == 2 ? _QUIET : _LEAF) && row.level == levels[call] && row.around == arounds[call] && row.offset == offsets[call]);
            PYCO_SCRIPT_CHECK(context, (row.position.line != 0) == (debug == 1) && (row.range.end._value != 0) == (debug == 1));
        }
        // Whose each row is, by its word.
        const uint32_t of[_MAIN_END] = {0, 0, 2, 1, 0, 0, 3, 0, 0, 0, 4, 4, 4, 0, 0};
        for (uint32_t offset = 0; offset < _MAIN_END; offset++)
        {
            PYCO_SCRIPT_CHECK_EQUAL(context, bytecode::inlined_at(main, offset), of[offset]);
        }
        core::string_builder_t out = {.bytes = {.allocator = context->allocator}};
        const bool told = bytecode::disassemble(&program, nullptr, &out);
        const core::string_view_t listing = core::view(&out);
        core::string_view_t head = core::text("  inlined 1: function 0, level 1, counted at 0\n  inlined 2: function 0 in 1, level 2, counted at 0\n");
        bool found = false;
        for (uint32_t at = 0; at + head.length <= listing.length && told && !found; at++)
        {
            found = memcmp(listing.data + at, head.data, head.length) == 0;
        }
        if (!found && debug == 0)
        {
            printf("%.*s", static_cast<int>(listing.length), listing.data);
        }
        PYCO_SCRIPT_CHECK(context, debug == 1 || found);
        core::destroy(&out.bytes);
        bytecode::destroy(&program);
    }
}

// A loop whose round goes past the `call_inlined` after its step (plans/008-speed 04 U3): accepted where every way to
// it has passed there, a jump table's among them, and refused where the row after the step is another, and where a
// branch or a table's entry comes into the loop past it.
void a_round_spends_what_every_way_has_passed(test::context_t *context)
{
    enum class way_t : uint32_t
    {
        whole = 0,
        another_row,
        into_the_loop,
        by_a_table,      // its entries each to the step
        by_a_table_past, // one of them past the count
    };
    struct loop_t
    {
        way_t way;
        const char *name;
        bool accepted;
        uint32_t offset; // the round's
    };
    const loop_t LOOPS[] = {{way_t::whole, "a loop whole", true, 0}, {way_t::another_row, "a row between the step and the count", false, 6}, {way_t::into_the_loop, "a way into the loop past the count", false, 8},
                            {way_t::by_a_table, "a jump table before the loop", true, 0}, {way_t::by_a_table_past, "a jump table into the loop past the count", false, 8}};
    for (const loop_t &loop : LOOPS)
    {
        bytecode::builder_t builder = bytecode::make_builder(context->allocator, false, nullptr, 0, 0, 0);
        const instruction_t more = _row(opcode_t::wrapping_add_int32, 0, 0, 0, 0);
        bool kept = _begun(&builder, "leaf", 1) && _emitted(&builder, more, 17) && _emitted(&builder, _row(opcode_t::return_value, 0, 1, 0, 0), 17) && _ended(&builder) && _begun(&builder, "looped", 33);
        kept = kept && _emitted(&builder, _row(opcode_t::load_immediate, 1, static_cast<uint8_t>(type_t::int32), 0, 0), 34);
        if (loop.way == way_t::into_the_loop)
        {
            kept = kept && _emitted(&builder, _row(opcode_t::branch_less_signed_short, 0, 0, 0, 3), 35); // from 4 to 7
        }
        if (loop.way == way_t::by_a_table || loop.way == way_t::by_a_table_past)
        {
            const int32_t entries[2] = {0, loop.way == way_t::by_a_table ? 0 : 3}; // from 4, to the step there and to 7
            uint32_t table = 0;
            kept = kept && bytecode::add_table(&builder, 1, {entries, 2}, 0, &table) && _emitted(&builder, _row(opcode_t::jump_table, 0, 0, 0, table), 35);
        }
        const uint32_t step = bytecode::here(&builder);
        kept = kept && _emitted(&builder, _row(opcode_t::step, 0, 0, 0, 0), 36);
        if (loop.way == way_t::another_row)
        {
            kept = kept && _emitted(&builder, more, 37);
        }
        kept = kept && bytecode::add_inlined(&builder, 0, 0, _at(38), bytecode::here(&builder)) == bytecode::built_t::kept && _emitted(&builder, _row(opcode_t::call_inlined, 1, 1, 0, 0), 38);
        if (loop.way != way_t::another_row)
        {
            kept = kept && _emitted(&builder, more, 39);
        }
        const uint32_t round = bytecode::here(&builder);
        kept = kept && _emitted(&builder, _row(opcode_t::round_less_int32_counted, 1, 0, 0, step - (round + 2)), 40) && _emitted(&builder, _row(opcode_t::return_value, 1, 1, 0, 0), 41);
        bytecode::program_t program = {};
        kept = kept && bytecode::end_function(&builder, 2, 0, 0, 0) == bytecode::built_t::kept && bytecode::finish(&builder, &program) == bytecode::built_t::kept;
        bytecode::destroy(&builder);
        PYCO_SCRIPT_REQUIRE(context, kept);
        bytecode::rejection_t rejection = {};
        const bytecode::verified_t verified = bytecode::verify(context->allocator, &program, &rejection);
        const bool right = loop.accepted ? verified == bytecode::verified_t::accepted : verified == bytecode::verified_t::rejected && rejection.rule == rule_t::round_counted && rejection.function == 1 && rejection.offset == loop.offset;
        if (!right)
        {
            const core::string_view_t said = bytecode::rule_name(rejection.rule);
            printf("%s: verdict %u, %.*s in function %u at %u\n", loop.name, static_cast<uint32_t>(verified), static_cast<int>(said.length), said.data, rejection.function, rejection.offset);
        }
        PYCO_SCRIPT_CHECK(context, right);
        bytecode::destroy(&program);
    }
}

void each_rule_of_inlined_calls_is_held(test::context_t *context)
{
    for (const broken_t &broken : BROKEN)
    {
        bytecode::program_t program = {};
        PYCO_SCRIPT_REQUIRE(context, _build(context->allocator, broken.debug, &program));
        broken.change(&program);
        bytecode::rejection_t rejection = {};
        const bytecode::verified_t verified = bytecode::verify(context->allocator, &program, &rejection);
        const bool right = verified == bytecode::verified_t::rejected && rejection.rule == broken.rule && rejection.function == broken.function && rejection.offset == broken.offset;
        if (!right)
        {
            const core::string_view_t said = bytecode::rule_name(rejection.rule);
            printf("%s: verdict %u, %.*s in function %u at %u\n", broken.name, static_cast<uint32_t>(verified), static_cast<int>(said.length), said.data, rejection.function, rejection.offset);
        }
        PYCO_SCRIPT_CHECK(context, right);
        bytecode::destroy(&program);
    }
}
