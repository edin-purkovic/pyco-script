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

        static bool _vm_trap(core::string_builder_t *out, uint32_t trap, source::range_t range, uint32_t function, uint32_t offset)
        {
            return _trap(out, trap, range, function) && core::append(out, core::text(" offset ")) && core::append_unsigned(out, offset);
        }

        bool same(const evaluator::outcome_t *bytecode, vm::ran_t ran, const vm::context_t *context, const uint64_t *results, core::string_builder_t *difference)
        {
            bool trapped = ran == vm::ran_t::trapped;
            bool alike = trapped == (bytecode->trap != bytecode::trap_t::none);
            if (alike && trapped)
            {
                alike = context->trap == bytecode->trap && context->trap_function == bytecode->function && context->trap_offset == bytecode->offset && context->trap_range.start._value == bytecode->range.start._value &&
                        context->trap_range.end._value == bytecode->range.end._value;
            }
            if (!alike)
            {
                bytecode::trap_t vm_trap = trapped ? context->trap : bytecode::trap_t::none;
                PYCO_UNUSED(core::append(difference, core::text("the evaluator's run ends ")) && _vm_trap(difference, static_cast<uint32_t>(bytecode->trap), bytecode->range, bytecode->function, bytecode->offset) &&
                            core::append(difference, core::text(", the VM's ")) && _vm_trap(difference, static_cast<uint32_t>(vm_trap), context->trap_range, context->trap_function, context->trap_offset));
                return false;
            }
            if (!trapped)
            {
                for (uint32_t index = 0; alike && index < bytecode->results.count; index++)
                {
                    alike = bytecode->results.data[index] == results[index];
                }
                if (!alike)
                {
                    PYCO_UNUSED(core::append(difference, core::text("the results differ: the evaluator's")));
                    for (uint32_t index = 0; index < bytecode->results.count; index++)
                    {
                        PYCO_UNUSED(core::append(difference, core::text(" ")) && core::append_unsigned(difference, bytecode->results.data[index]));
                    }
                    PYCO_UNUSED(core::append(difference, core::text(", the VM's")));
                    for (uint32_t index = 0; index < bytecode->results.count; index++)
                    {
                        PYCO_UNUSED(core::append(difference, core::text(" ")) && core::append_unsigned(difference, results[index]));
                    }
                    return false;
                }
            }
            if (bytecode->steps != context->steps || bytecode->deepest != context->deepest)
            {
                PYCO_UNUSED(core::append(difference, core::text("the counts differ: the evaluator's ")) && core::append_unsigned(difference, bytecode->steps) && core::append(difference, core::text(" steps at depth ")) &&
                            core::append_unsigned(difference, bytecode->deepest) && core::append(difference, core::text(", the VM's ")) && core::append_unsigned(difference, context->steps) &&
                            core::append(difference, core::text(" at ")) && core::append_unsigned(difference, context->deepest));
                return false;
            }
            return true;
        }

        compared_t vm_alike(const allocator_t *allocator, const bytecode::verified_program_t *program, uint32_t entry, core::view_t<const uint64_t> arguments, const evaluator::limits_t &limits, const evaluator::outcome_t *expected,
                            core::string_builder_t *difference)
        {
            if (limits.recursion_limit == 0 || limits.step_budget == 0)
            {
                PYCO_UNUSED(core::append(difference, core::text("a limit of 0, which the VM reads as its default")));
                return compared_t::different;
            }
            compared_t compared = compared_t::alike;
            core::array_t<uint64_t> results = {.allocator = allocator};
            if (!core::resize(&results, expected->results.count + 1))
            {
                return compared_t::refused;
            }
            for (uint32_t mode = 0; mode < 2 && compared == compared_t::alike; mode++)
            {
                vm::context_t context = {};
                vm::options_t options = {.allocator = allocator, .recursion_limit = limits.recursion_limit, .step_budget = limits.step_budget, .register_capacity = mode == 1 ? 1u : 0u, .relocate_at_every_call = mode == 1};
                if (!vm::create(options, &context))
                {
                    compared = compared_t::refused;
                    break;
                }
                vm::ran_t ran = vm::run(&context, program, entry, arguments, results.data);
                if (ran == vm::ran_t::trapped && context.trap == bytecode::trap_t::out_of_memory)
                {
                    compared = compared_t::refused;
                }
                else if (!same(expected, ran, &context, results.data, difference))
                {
                    PYCO_UNUSED(core::append(difference, mode == 1 ? core::text(" (moving the stacks at every call)") : core::text("")));
                    compared = compared_t::different;
                }
                vm::destroy(&context);
            }
            core::destroy(&results);
            return compared;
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

        compared_t generates_alike(const allocator_t *allocator, const ir::program_t *ir, const source::registry_t *registry, bytecode::verified_program_t *program, core::string_builder_t *difference)
        {
            // Codegen's diagnostics are its limits', which `limited` says.
            diagnostics::list_t diagnostics = {.allocator = allocator};
            _filling_t first_fill = {.parent = allocator, .seed = 0x3C, .complement = false, .count = 0, .view = {}};
            _filling_t second_fill = {.parent = allocator, .seed = 0x3C, .complement = true, .count = 0, .view = {}};
            first_fill.view = {.allocate = _filling_allocate, .reallocate = _filling_reallocate, .free = _filling_free, .user_data = &first_fill};
            second_fill.view = {.allocate = _filling_allocate, .reallocate = _filling_reallocate, .free = _filling_free, .user_data = &second_fill};
            bytecode::verified_program_t first = {};
            bytecode::verified_program_t second = {};
            bytecode::verified_program_t plain = {};
            compared_t compared = _generated(codegen::generate(&first_fill.view, ir, registry, &diagnostics, &first, difference, {.debug = true, .function_words_maximum = 0, .program_bytes_maximum = 0}), difference);
            if (compared == compared_t::alike)
            {
                compared = _generated(codegen::generate(&second_fill.view, ir, registry, &diagnostics, &second, difference, {.debug = true, .function_words_maximum = 0, .program_bytes_maximum = 0}), difference);
            }
            if (compared == compared_t::alike && !_same_block(bytecode::program(&first), bytecode::program(&second)))
            {
                PYCO_UNUSED(core::append(difference, core::text("the same IR generated twice gives different bytes")));
                compared = compared_t::different;
            }
            // The caller's copy, on its own allocator, is the same bytes again.
            if (compared == compared_t::alike)
            {
                compared = _generated(codegen::generate(allocator, ir, registry, &diagnostics, program, difference, {.debug = true, .function_words_maximum = 0, .program_bytes_maximum = 0}), difference);
            }
            if (compared == compared_t::alike && !_same_block(bytecode::program(program), bytecode::program(&first)))
            {
                PYCO_UNUSED(core::append(difference, core::text("the same IR generated on another allocator gives different bytes")));
                compared = compared_t::different;
            }
            if (compared == compared_t::alike)
            {
                compared = _generated(codegen::generate(allocator, ir, registry, &diagnostics, &plain, difference, {.debug = false, .function_words_maximum = 0, .program_bytes_maximum = 0}), difference);
            }
            for (uint32_t function = 0; compared == compared_t::alike && function < bytecode::function_count(bytecode::program(program)); function++)
            {
                bytecode::function_t with = bytecode::function(bytecode::program(program), function);
                bytecode::function_t without = bytecode::function(bytecode::program(&plain), function);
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
                             bytecode::verified_program_t *program, core::string_builder_t *difference)
        {
            compared_t compared = generates_alike(allocator, ir, registry, program, difference);
            if (compared == compared_t::alike)
            {
                evaluator::outcome_t outcome = {.allocator = allocator};
                // A verified program, so the evaluator trusts it (09 R8): an assumption broken is the verifier's gap.
                evaluator::ran_t ran = evaluator::run(bytecode::program(program), entry, {.data = nullptr, .count = 0}, {.recursion_limit = limits.recursion_limit, .step_budget = limits.step_budget}, &outcome, evaluator::mode_t::trusting);
                if (ran == evaluator::ran_t::refused)
                {
                    compared = compared_t::refused;
                }
                else if (ran != evaluator::ran_t::ran)
                {
                    core::string_view_t broken = evaluator::assumption_name(outcome.broken);
                    PYCO_UNUSED(core::append(difference, core::text("the evaluator found a gap of the verifier's: ")) && core::append(difference, broken));
                    compared = compared_t::different;
                }
                else if (!same(expected, &outcome, difference))
                {
                    compared = compared_t::different;
                }
                else
                {
                    compared = vm_alike(allocator, program, entry, {.data = nullptr, .count = 0}, {.recursion_limit = limits.recursion_limit, .step_budget = limits.step_budget}, &outcome, difference);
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
