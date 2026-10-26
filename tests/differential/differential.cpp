// differential/differential.cpp - bytecode held to the IR (differential.h).

#include "differential.h"

#include <string.h>

namespace pyco
{
    namespace differential
    {
        static bool _trap(core::string_builder_t *out, uint32_t trap, source::range_t range, uint32_t function)
        {
            return core::append(out, core::text("trap ")) && core::append_unsigned(out, trap) && core::append(out, core::text(" at ")) && core::append_unsigned(out, range.start._value) && core::append(out, core::text("-")) &&
                   core::append_unsigned(out, range.end._value) && core::append(out, core::text(" in function ")) && core::append_unsigned(out, function);
        }

        bool same(const interpreter::outcome_t *ir, const evaluator::outcome_t *bytecode, core::string_builder_t *difference)
        {
            bool alike = static_cast<uint32_t>(ir->trap) == static_cast<uint32_t>(bytecode->trap);
            if (alike && ir->trap != ir::trap_t::none)
            {
                alike = ir->range.start._value == bytecode->range.start._value && ir->range.end._value == bytecode->range.end._value && ir->function == bytecode->function;
            }
            if (!alike)
            {
                PYCO_UNUSED(core::append(difference, core::text("the IR's run ends ")) && _trap(difference, static_cast<uint32_t>(ir->trap), ir->range, ir->function) && core::append(difference, core::text(", bytecode's ")) &&
                            _trap(difference, static_cast<uint32_t>(bytecode->trap), bytecode->range, bytecode->function));
                return false;
            }
            if (ir->trap == ir::trap_t::none)
            {
                alike = ir->results.count == bytecode->results.count;
                for (uint32_t index = 0; alike && index < ir->results.count; index++)
                {
                    alike = ir->results.data[index] == bytecode->results.data[index] && codegen::type_of(ir->types.data[index]) == bytecode->types.data[index];
                }
                if (!alike)
                {
                    PYCO_UNUSED(core::append(difference, core::text("the results differ: the IR's")));
                    for (uint32_t index = 0; index < ir->results.count; index++)
                    {
                        PYCO_UNUSED(core::append(difference, core::text(" ")) && core::append_unsigned(difference, ir->results.data[index]));
                    }
                    PYCO_UNUSED(core::append(difference, core::text(", bytecode's")));
                    for (uint32_t index = 0; index < bytecode->results.count; index++)
                    {
                        PYCO_UNUSED(core::append(difference, core::text(" ")) && core::append_unsigned(difference, bytecode->results.data[index]));
                    }
                    return false;
                }
            }
            if (ir->steps != bytecode->steps || ir->deepest != bytecode->deepest)
            {
                PYCO_UNUSED(core::append(difference, core::text("the counts differ: the IR's ")) && core::append_unsigned(difference, ir->steps) && core::append(difference, core::text(" steps at depth ")) &&
                            core::append_unsigned(difference, ir->deepest) && core::append(difference, core::text(", bytecode's ")) && core::append_unsigned(difference, bytecode->steps) && core::append(difference, core::text(" at ")) &&
                            core::append_unsigned(difference, bytecode->deepest));
                return false;
            }
            return true;
        }

        static compared_t _generated(codegen::generated_t generated, core::string_builder_t *difference)
        {
            switch (generated)
            {
            case codegen::generated_t::generated:
                return compared_t::alike;
            case codegen::generated_t::refused:
                return compared_t::refused;
            case codegen::generated_t::limited:
                PYCO_UNUSED(core::append(difference, core::text("codegen met a limit")));
                return compared_t::limited;
            case codegen::generated_t::faulted:
                PYCO_UNUSED(core::append(difference, core::text(" (codegen's structural check)")));
                return compared_t::different;
            }
            return compared_t::different;
        }

        // An allocator over `parent` that sets every byte it hands out fresh, a block's and a grown block's new tail:
        // the k-th fill is `seed + k`, complemented when `complement` says. Two generations that allocate alike, one
        // on each, then differ at every byte either leaves unwritten, which R8's comparison finds.
        struct _filling_t
        {
            const allocator_t *parent;
            uint8_t seed;
            bool complement;
            uint32_t count;
            allocator_t view;
        };

        static uint8_t _next_fill(_filling_t *filling)
        {
            uint8_t fill = static_cast<uint8_t>(filling->seed + filling->count++);
            return filling->complement ? static_cast<uint8_t>(~fill) : fill;
        }

        static void *_filling_allocate(void *user_data, size_t size, size_t alignment)
        {
            _filling_t *filling = static_cast<_filling_t *>(user_data);
            void *block = core::allocate(filling->parent, size, alignment);
            if (block != nullptr)
            {
                memset(block, _next_fill(filling), size);
            }
            return block;
        }

        static void *_filling_reallocate(void *user_data, void *pointer, size_t old_size, size_t new_size, size_t alignment)
        {
            _filling_t *filling = static_cast<_filling_t *>(user_data);
            void *block = core::reallocate(filling->parent, pointer, old_size, new_size, alignment);
            if (block != nullptr && new_size > old_size)
            {
                memset(static_cast<uint8_t *>(block) + old_size, _next_fill(filling), new_size - old_size);
            }
            return block;
        }

        static void _filling_free(void *user_data, void *pointer, size_t size, size_t alignment)
        {
            core::free(static_cast<_filling_t *>(user_data)->parent, pointer, size, alignment);
        }

        static bool _same_block(const bytecode::program_t *one, const bytecode::program_t *other)
        {
            return one->size == other->size && memcmp(one->block, other->block, one->size) == 0;
        }

        compared_t generates_alike(const allocator_t *allocator, const ir::program_t *ir, const source::registry_t *registry, bytecode::program_t *program, core::string_builder_t *difference)
        {
            // Codegen's diagnostics are its limits', which `limited` says.
            diagnostics::list_t diagnostics = {.allocator = allocator};
            _filling_t first_fill = {.parent = allocator, .seed = 0x3C, .complement = false, .count = 0, .view = {}};
            _filling_t second_fill = {.parent = allocator, .seed = 0x3C, .complement = true, .count = 0, .view = {}};
            first_fill.view = {.allocate = _filling_allocate, .reallocate = _filling_reallocate, .free = _filling_free, .user_data = &first_fill};
            second_fill.view = {.allocate = _filling_allocate, .reallocate = _filling_reallocate, .free = _filling_free, .user_data = &second_fill};
            bytecode::program_t first = {};
            bytecode::program_t second = {};
            bytecode::program_t plain = {};
            compared_t compared = _generated(codegen::generate(&first_fill.view, ir, registry, &diagnostics, &first, difference, {.debug = true, .function_words_maximum = 0, .program_bytes_maximum = 0}), difference);
            if (compared == compared_t::alike)
            {
                compared = _generated(codegen::generate(&second_fill.view, ir, registry, &diagnostics, &second, difference, {.debug = true, .function_words_maximum = 0, .program_bytes_maximum = 0}), difference);
            }
            if (compared == compared_t::alike && !_same_block(&first, &second))
            {
                PYCO_UNUSED(core::append(difference, core::text("the same IR generated twice gives different bytes")));
                compared = compared_t::different;
            }
            // The caller's copy, on its own allocator, is the same bytes again.
            if (compared == compared_t::alike)
            {
                compared = _generated(codegen::generate(allocator, ir, registry, &diagnostics, program, difference, {.debug = true, .function_words_maximum = 0, .program_bytes_maximum = 0}), difference);
            }
            if (compared == compared_t::alike && !_same_block(program, &first))
            {
                PYCO_UNUSED(core::append(difference, core::text("the same IR generated on another allocator gives different bytes")));
                compared = compared_t::different;
            }
            if (compared == compared_t::alike)
            {
                compared = _generated(codegen::generate(allocator, ir, registry, &diagnostics, &plain, difference, {.debug = false, .function_words_maximum = 0, .program_bytes_maximum = 0}), difference);
            }
            for (uint32_t function = 0; compared == compared_t::alike && function < bytecode::function_count(program); function++)
            {
                bytecode::function_t with = bytecode::function(program, function);
                bytecode::function_t without = bytecode::function(&plain, function);
                if (with.code.count != without.code.count || memcmp(with.code.data, without.code.data, with.code.count * sizeof(uint32_t)) != 0 || with.frame_size != without.frame_size)
                {
                    PYCO_UNUSED(core::append(difference, core::text("debug info changes function ")) && core::append_unsigned(difference, function) && core::append(difference, core::text("'s code")));
                    compared = compared_t::different;
                }
            }
            if (compared != compared_t::alike)
            {
                bytecode::destroy(program);
                *program = {};
            }
            bytecode::destroy(&first);
            bytecode::destroy(&second);
            bytecode::destroy(&plain);
            diagnostics::destroy(&diagnostics);
            return compared;
        }

        compared_t run_alike(const allocator_t *allocator, const ir::program_t *ir, const source::registry_t *registry, uint32_t entry, const interpreter::limits_t &limits, const interpreter::outcome_t *expected,
                             bytecode::program_t *program, core::string_builder_t *difference)
        {
            compared_t compared = generates_alike(allocator, ir, registry, program, difference);
            if (compared == compared_t::alike)
            {
                evaluator::outcome_t outcome = {.allocator = allocator};
                evaluator::ran_t ran = evaluator::run(program, entry, {.data = nullptr, .count = 0}, {.recursion_limit = limits.recursion_limit, .step_budget = limits.step_budget}, &outcome);
                if (ran == evaluator::ran_t::refused)
                {
                    compared = compared_t::refused;
                }
                else if (ran == evaluator::ran_t::malformed)
                {
                    PYCO_UNUSED(core::append(difference, core::text("the evaluator found malformed bytecode")));
                    compared = compared_t::different;
                }
                else if (!same(expected, &outcome, difference))
                {
                    compared = compared_t::different;
                }
                evaluator::destroy(&outcome);
            }
            return compared;
        }

        bool named_alike(const bytecode::program_t *built, const bytecode::program_t *optimized, core::string_builder_t *difference)
        {
            uint32_t count = bytecode::function_count(built);
            if (bytecode::function_count(optimized) != count)
            {
                PYCO_UNUSED(core::append(difference, core::text("the optimized program has another number of functions")));
                return false;
            }
            for (uint32_t index = 0; index < count; index++)
            {
                core::string_view_t name = bytecode::function(built, index).name;
                uint32_t found_built = UINT32_MAX;
                uint32_t found_optimized = UINT32_MAX;
                bool in_built = bytecode::find(built, name, &found_built);
                bool in_optimized = bytecode::find(optimized, name, &found_optimized);
                if (!core::equal(bytecode::function(optimized, index).name, name) || in_built != in_optimized || found_built != found_optimized)
                {
                    PYCO_UNUSED(core::append(difference, core::text("function ")) && core::append_unsigned(difference, index) && core::append(difference, core::text(", `")) && core::append(difference, name) &&
                                core::append(difference, core::text("` at O0, is named or found otherwise optimized")));
                    return false;
                }
            }
            return true;
        }
    } // namespace differential
} // namespace pyco
