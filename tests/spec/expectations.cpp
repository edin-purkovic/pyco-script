// spec/expectations.cpp - each example compiled as far as the compiler goes and compared with its tags (plans/003 03
// R3, R7, R8, and 04): the reach, which is the codes the built phases' tables hold; the exact comparison within it, by
// code, severity and whole range; what lies beyond it, held to the tags it meets; the run's tags, judged on the VM
// (plans/003 09), the IR interpreter's run from 06 (R10) and the evaluator's held to it; and V16's verdict, with the
// manifest's entry.

#include "spec.h"

#include "differential/differential.h"
#include "test_host/test_host.h"

#include <pyco-script/src/api/api.h>
#include <pyco-script/src/compile_time/compile_time.h>
#include <pyco-script/src/vm/vm.h>

namespace pyco_script
{
    namespace spec
    {
        using code_t = diagnostics::code_t;

        // ---- the reach --------------------------------------------------------------------------------------------

        // The codes the lexer reports (plans/003 01).
        static bool _lexer_reports(code_t code)
        {
            uint32_t value = static_cast<uint32_t>(code);
            bool first_ones = value >= static_cast<uint32_t>(code_t::e0101) && value <= static_cast<uint32_t>(code_t::e0118) && code != code_t::e0106;
            return first_ones || code == code_t::e0120 || code == code_t::e9901 || code == code_t::e9906;
        }

        // The codes the parser reports (plans/003 02 R9, amended by R12, R16 and R17).
        static bool _parser_reports(code_t code)
        {
            switch (code)
            {
            case code_t::e0106:
            case code_t::e0119:
            case code_t::e0121:
            case code_t::e0122:
            case code_t::e0123:
            case code_t::e0124:
            case code_t::e0125:
            case code_t::e0311:
            case code_t::e0312:
            case code_t::e0313:
            case code_t::e0314:
            case code_t::e0410:
            case code_t::e0411:
            case code_t::e0412:
            case code_t::e0414:
            case code_t::e0415:
            case code_t::e0417:
            case code_t::e0513:
            case code_t::e0516:
            case code_t::e0517:
            case code_t::e0518:
            case code_t::e0519:
            case code_t::e0520:
            case code_t::e0523:
            case code_t::e0612:
            case code_t::e0707:
            case code_t::e1701:
            case code_t::e1707:
            case code_t::e1710:
            case code_t::e1714:
            case code_t::e1903:
            case code_t::e1904:
            case code_t::e1910:
            case code_t::e9907:
                return true;
            default:
                return false;
            }
        }

        static bool _within(code_t code, code_t first, code_t last)
        {
            uint32_t value = static_cast<uint32_t>(code);
            return value >= static_cast<uint32_t>(first) && value <= static_cast<uint32_t>(last);
        }

        // The codes the checker reports where every place they arise is checked (plans/003 04 K1): at 05's end, every
        // code of chapters 02-05 and 17 that M3 reports, its warnings included, 20's two and E9902 (05 R7); from
        // 005/01-1, 06's codes for structs, E1709 for a private struct in a public face, and the limits E9914 and E9915
        // (AQ63); from 005/01-2, E9918 (R21); from 005/02-1, 06's codes for methods and `this`, and E1708; from
        // 005/02-2, 16's E1601 and E1602; from 005/03-1, 07's codes for enums without payloads, `match` and `is`, and
        // E9919 (E0709 and E0711, which only a payload gives, are 03-2's); from 005/04-1, 08's E0801 to E0807 (E0808,
        // which a result's `try` gives too, is 04-2's); from 005/04-2, E0712 for alternatives (R15); from 005/05-1,
        // 10's E1001 and E1006 and the limit E9920 (R17, R18), E1005 being 06's (R8); from 005/05-1b, E1802 (R24),
        // which only a constant's slice reaches while a compile-time call is unsupported; from 005/05-2, 10's E1002 and
        // E1003 and the limit E9921 (R7, R26), E1004 waiting for a function's value (M4's function_values); from
        // 005/06-1, 09's E0903, E0907, E0910, E0911 and E0912 and 10's E1005; from 005/06-2, E0908 (R13); from
        // 005/06-2b, the fixed arrays' E0901, E0902 and E0913 (R2, R8, R34); from 005/06-3, the reference loops' E0909,
        // E0915 (AQ210) and E1101 (R4); from 005/07-1, the maps' E0904 to E0906; from 005/07-2, R20's E0916; from
        // 005/07-3, the spans' E1102, E1103, E1405 and E1406 (R11); from 005/08-1, 15's E1501 to E1504 (R3, R5); from
        // 006/01-2, 12's E1201 and E1202 and 10's E1004 (plans/006-abstraction 01 R9, R11); from 006/01-2b, 12's E1203
        // (R25); from 006/02, 13's E1301 to E1303 and 23's E2312 (02 R8, R9), E1301 at a conversion of a type whose
        // methods are a script's until the built-in types' methods are built (R16); from 006/02-2, the limit E9922
        // (R15); from 006/03-1, 14's E1401 to E1404, E1408 and E1409, and the limits E9923 and E9924 (03 R7, R12);
        // from 006/03-2, E1407 for a generic type's method (R8); from 006/04-1, E9903 for a module constant's run's
        // steps and depth (04 R4, R7), as its folds' memory before; from 006/04-3, 09's E0917 (AQ504).
        static bool _checker_reports(code_t code)
        {
            if (_within(code, code_t::e0201, code_t::e0213) || _within(code, code_t::e0301, code_t::e0310) || _within(code, code_t::e0315, code_t::e0318) || _within(code, code_t::e0401, code_t::e0409) ||
                _within(code, code_t::e0501, code_t::e0512) || _within(code, code_t::e1702, code_t::e1706) || _within(code, code_t::e1711, code_t::e1713))
            {
                return true;
            }
            switch (code)
            {
            case code_t::w0201:
            case code_t::w0202:
            case code_t::w0203:
            case code_t::w0401:
            case code_t::w0402:
            case code_t::w0501:
            case code_t::w1701:
            case code_t::w1702:
            case code_t::e0413:
            case code_t::e0416:
            case code_t::e0418:
            case code_t::e0419:
            case code_t::e0420:
            case code_t::e0514:
            case code_t::e0515:
            case code_t::e0521:
            case code_t::e0522:
            case code_t::e1715:
            case code_t::e2001:
            case code_t::e2002:
            case code_t::e1901:
            case code_t::e1902:
            case code_t::e1905:
            case code_t::e1906:
            case code_t::e1907:
            case code_t::e1908:
            case code_t::e1909:
            case code_t::e2003:
            case code_t::e2004:
            case code_t::e2005:
            case code_t::e2006:
            case code_t::e2007:
            case code_t::e9902:
            case code_t::e0601:
            case code_t::e0603:
            case code_t::e0604:
            case code_t::e0605:
            case code_t::e0606:
            case code_t::e0607:
            case code_t::e0608:
            case code_t::e0609:
            case code_t::e0610:
            case code_t::e0611:
            case code_t::e0613:
            case code_t::e0614:
            case code_t::e0615:
            case code_t::e1601:
            case code_t::e1602:
            case code_t::e1708:
            case code_t::e1709:
            case code_t::e9914:
            case code_t::e9915:
            case code_t::e9918:
            case code_t::e0701:
            case code_t::e0702:
            case code_t::e0703:
            case code_t::e0704:
            case code_t::e0705:
            case code_t::e0706:
            case code_t::e0708:
            case code_t::e0709:
            case code_t::e0710:
            case code_t::e0711:
            case code_t::e0712:
            case code_t::w0701:
            case code_t::e9919:
            case code_t::e0801:
            case code_t::e0802:
            case code_t::e0803:
            case code_t::e0804:
            case code_t::e0805:
            case code_t::e0806:
            case code_t::e0807:
            case code_t::e0808:
            case code_t::e0809:
            case code_t::e0810:
            case code_t::e0811:
            case code_t::e1001:
            case code_t::e1006:
            case code_t::e1801:
            case code_t::e1802:
            case code_t::e1803:
            case code_t::e9903:
            case code_t::e1002:
            case code_t::e1003:
            case code_t::e9921:
            case code_t::e0901:
            case code_t::e0902:
            case code_t::e0913:
            case code_t::e0914:
            case code_t::e0903:
            case code_t::e0904:
            case code_t::e0905:
            case code_t::e0906:
            case code_t::e0907:
            case code_t::e0908:
            case code_t::e0909:
            case code_t::e0915:
            case code_t::e0916:
            case code_t::e0917:
            case code_t::e1101:
            case code_t::e1102:
            case code_t::e1103:
            case code_t::e1405:
            case code_t::e1406:
            case code_t::e0910:
            case code_t::e0911:
            case code_t::e0912:
            case code_t::e1005:
            case code_t::e1501:
            case code_t::e1502:
            case code_t::e1503:
            case code_t::e1504:
            case code_t::e1004:
            case code_t::e1201:
            case code_t::e1202:
            case code_t::e1203:
            case code_t::e1301:
            case code_t::e1302:
            case code_t::e1303:
            case code_t::e2312:
            case code_t::e9922:
            case code_t::e1401:
            case code_t::e1402:
            case code_t::e1403:
            case code_t::e1404:
            case code_t::e1407:
            case code_t::e1408:
            case code_t::e1409:
            case code_t::e9923:
            case code_t::e9924:
                return true;
            default:
                return false;
            }
        }

        bool reports(phase_t phase, code_t code)
        {
            switch (phase)
            {
            case phase_t::lexer:
                return _lexer_reports(code);
            case phase_t::parser:
                return _parser_reports(code);
            case phase_t::checker:
                return _checker_reports(code);
            case phase_t::none:
            case phase_t::run:
                return false;
            }
            return false;
        }

        phase_t phase_of(code_t code)
        {
            return reports(phase_t::lexer, code) ? phase_t::lexer : reports(phase_t::parser, code) ? phase_t::parser
                                                                                                   : phase_t::checker;
        }

        bool built(phase_t phase)
        {
            return phase == phase_t::lexer || phase == phase_t::parser || phase == phase_t::checker || phase == phase_t::run;
        }

        bool reached(code_t code)
        {
            return reports(phase_t::lexer, code) || reports(phase_t::parser, code) || reports(phase_t::checker, code);
        }

        // ---- compiling ----------------------------------------------------------------------------------------------

        // The example's files as the resolver's source (17): a directory lists the files directly in it, and the
        // runner's test host declares `test` (README "The runner's test host").
        struct _example_source_t
        {
            const specification_t *specification;
            const example_t *example;
        };

        static bool _list(void *user_data, core::string_view_t directory, core::array_t<core::string_view_t> *paths)
        {
            const _example_source_t *source = static_cast<const _example_source_t *>(user_data);
            for (uint32_t index = 0; index < source->example->file_count; index++)
            {
                core::string_view_t path = source->specification->files.data[source->example->first_file + index].path;
                uint32_t start = 0;
                if (directory.length > 0)
                {
                    if (path.length <= directory.length || !core::starts_with(path, directory) || path.data[directory.length] != '/')
                    {
                        continue;
                    }
                    start = directory.length + 1;
                }
                uint32_t slash = 0;
                bool direct = !core::find(core::slice(path, start, path.length), core::text("/"), &slash);
                if (direct && core::ends_with(path, core::text(".pyco")) && !core::push(paths, path))
                {
                    return false;
                }
            }
            return true;
        }

        static bool _read(void *user_data, core::string_view_t path, core::string_view_t *text)
        {
            const _example_source_t *source = static_cast<const _example_source_t *>(user_data);
            for (uint32_t index = 0; index < source->example->file_count; index++)
            {
                const example_file_t &file = source->specification->files.data[source->example->first_file + index];
                if (core::equal(file.path, path))
                {
                    *text = file.text;
                    return true;
                }
            }
            return false;
        }

        // 07's R10: the program's IR generated into bytecode, twice to the same bytes (R8) and once without debug info
        // to the same code (R7), and its entry run by the evaluator, ending as the IR interpreter's run on that IR did.
        // A difference, a limit met (no compiled example meets one), or codegen's own fault, is `internal`'s text. The
        // bytecode is `program`, which the caller destroys. False when an allocator refused.
        static bool _run_bytecode(compiled_t *compiled, const interpreter::outcome_t *expected, const char *prefix, bytecode::verified_program_t *program, core::view_t<const ir::function_t> plain = {})
        {
            interpreter::limits_t limits = {.recursion_limit = RUNNER_RECURSION_LIMIT, .step_budget = RUNNER_STEP_BUDGET};
            core::string_builder_t difference = {.bytes = {.allocator = compiled->allocator}};
            differential::compared_t compared = differential::run_alike(compiled->allocator, &compiled->ir, &compiled->registry, static_cast<uint32_t>(compiled->ir.entry), limits, expected, program, &difference, nullptr, plain, &compiled->host.hosted);
            bool kept = compared != differential::compared_t::refused;
            if (compared == differential::compared_t::different || compared == differential::compared_t::limited)
            {
                kept = core::append(&compiled->internal, core::text(prefix)) && core::append(&compiled->internal, core::view(&difference));
            }
            else if (compared == differential::compared_t::capped)
            {
                // No example holds strings or arrays near the run's cap (N16), so one that meets it is internal.
                kept = core::append(&compiled->internal, core::text(prefix)) && core::append(&compiled->internal, core::text("a run passed the run's cap of RUN_BYTES_MOST"));
            }
            core::destroy(&difference.bytes);
            return kept;
        }

        // The IR interpreted, its host's functions the test host's; what codegen has to say of a program that calls
        // them, which is generated first, is `internal`'s. False when an allocator refused.
        static bool _interpret(compiled_t *compiled, const interpreter::limits_t &limits, interpreter::outcome_t *outcome, interpreter::ran_t *ran, core::view_t<const ir::function_t> plain = {})
        {
            core::string_builder_t difference = {.bytes = {.allocator = compiled->allocator}};
            differential::compared_t compared = differential::interpret(compiled->allocator, &compiled->ir, &compiled->registry, static_cast<uint32_t>(compiled->ir.entry), limits, &compiled->host.hosted, outcome, ran, &difference, plain);
            bool kept = compared != differential::compared_t::refused;
            if (kept && compared != differential::compared_t::alike)
            {
                kept = core::append(&compiled->internal, core::text("the program's bytecode, by which it calls its host: ")) && core::append(&compiled->internal, core::view(&difference));
            }
            core::destroy(&difference.bytes);
            return kept;
        }

        // V5, as R10 amends V16: the program run at O0 is checked against bytecode's capabilities, optimized in place,
        // the verifier after each pass, and run again, and the two runs must end alike, after as many steps and at the
        // same depth, with the optimized program using no capability the built one does not (R8). Anything else is
        // `internal`'s text. False when an allocator refused, in a pass and the verifier as anywhere else (D8): a
        // refusal is never `internal`.
        static bool _run_optimized(compiled_t *compiled)
        {
            compiled->host.hosted.keep(compiled->host.hosted.user); // what the example told the test host at O0 (AQ768)
            ir::capabilities_t built = {};
            ir::capabilities_t optimized = {};
            if (!ir::check_capabilities(&compiled->ir, ir::CAPABILITIES_BYTECODE, &built))
            {
                return false;
            }
            if (built.lacking != 0)
            {
                return core::append(&compiled->internal, core::text("bytecode lacks a capability the program uses: ")) && core::append(&compiled->internal, ir::capability_name(built.lacking));
            }
            // Each function copied first, as built, as the compiler does (AQ286).
            if (!core::resize(&compiled->plain, compiled->ir.functions.count))
            {
                return false;
            }
            for (uint32_t function = 0; function < compiled->ir.functions.count; function++)
            {
                if (!ir::copy_function(&compiled->plain.data[function], &compiled->ir.functions.data[function], compiled->allocator))
                {
                    return false;
                }
                compiled->plain_count++;
                ir::verified_t verified = ir::optimize(&compiled->ir, function, &compiled->internal);
                if (verified != ir::verified_t::held)
                {
                    return verified == ir::verified_t::violated;
                }
            }
            if (!ir::check_capabilities(&compiled->ir, ir::CAPABILITIES_BYTECODE, &optimized))
            {
                return false;
            }
            if ((optimized.used & ~built.used) != 0)
            {
                return core::append(&compiled->internal, core::text("the optimized program uses a capability the built one does not"));
            }
            interpreter::limits_t limits = {.recursion_limit = RUNNER_RECURSION_LIMIT, .step_budget = RUNNER_STEP_BUDGET};
            const core::view_t<const ir::function_t> plain = {.data = compiled->plain.data, .count = compiled->plain_count};
            interpreter::ran_t ran = interpreter::ran_t::refused;
            if (!_interpret(compiled, limits, &compiled->optimized, &ran, plain))
            {
                return false;
            }
            if (compiled->internal.bytes.count > 0)
            {
                return true;
            }
            if (ran == interpreter::ran_t::refused)
            {
                return false;
            }
            if (ran == interpreter::ran_t::unbuilt)
            {
                return core::append(&compiled->internal, core::text("the optimized run reached a function that was not built"));
            }
            if (ran == interpreter::ran_t::capped)
            {
                // AQ198: as the VM's run at its cap, an example the interpreter's cap ends fails, never passing
                // unjudged.
                return core::append(&compiled->internal, core::text("the optimized run passed the interpreter's cap of RUN_BYTES_MOST"));
            }
            core::string_builder_t difference = {.bytes = {.allocator = compiled->allocator}};
            bool kept = interpreter::same(&compiled->outcome, &compiled->optimized, &difference) ||
                        (core::append(&compiled->internal, core::text("the optimized run differs from O0's: ")) && core::append(&compiled->internal, core::view(&difference)));
            core::destroy(&difference.bytes);
            if (!kept || compiled->internal.bytes.count > 0)
            {
                return kept;
            }
            // AQ10: the optimized program's bytecode names its functions as O0's does.
            bytecode::verified_program_t program = {};
            kept = _run_bytecode(compiled, &compiled->optimized, "the optimized program's bytecode: ", &program, plain);
            core::string_builder_t named = {.bytes = {.allocator = compiled->allocator}};
            if (kept && compiled->internal.bytes.count == 0 && !compiled->host.hosted.as_kept(compiled->host.hosted.user, &named))
            {
                kept = core::append(&compiled->internal, core::text("the optimized program: ")) && core::append(&compiled->internal, core::view(&named));
                core::clear(&named.bytes);
            }
            if (kept && compiled->internal.bytes.count == 0 && !differential::named_alike(bytecode::program(&compiled->bytecode), bytecode::program(&program), &named))
            {
                kept = core::append(&compiled->internal, core::text("the optimized program's bytecode: ")) && core::append(&compiled->internal, core::view(&named));
            }
            core::destroy(&named.bytes);
            bytecode::destroy(&program);
            return kept;
        }

        // The entry's bytecode at O0 on the VM as a host runs it, under the runner's limits: the run the tags are
        // judged by. The differential has held it to the evaluator's, and that to the interpreter's. A struct
        // parameter or result of the entry is an area of the runner's, zeroed, its address the argument, and the
        // results are kept in the interpreter's order, a struct's scalars inline (01-3, R10). False when an allocator
        // refused, the VM's room for a frame included.
        static bool _run_vm(compiled_t *compiled)
        {
            const bytecode::program_t *program = bytecode::program(&compiled->bytecode);
            uint32_t entry = static_cast<uint32_t>(compiled->ir.entry);
            const bytecode::function_t function = bytecode::function(program, entry);
            test_host::begin(&compiled->held);
            context_t context = {.allocator = compiled->allocator, .machine = {}, .program = nullptr, .rendered = {.bytes = {.allocator = compiled->allocator}}, .user_data = &compiled->held};
            vm::context_t &machine = context.machine;
            if (!vm::create({.allocator = compiled->allocator, .recursion_limit = RUNNER_RECURSION_LIMIT, .step_budget = RUNNER_STEP_BUDGET, .register_capacity = 0, .relocate_at_every_call = false, .map_seed = compiled->map_seed},
                            &machine))
            {
                return false;
            }
            core::array_t<uint64_t> arguments = {.allocator = compiled->allocator};
            core::array_t<uint64_t> raw = {.allocator = compiled->allocator};
            core::array_t<differential::place_t> places = {.allocator = compiled->allocator};
            core::array_t<uint32_t> area_first = {.allocator = compiled->allocator};
            core::array_t<uint32_t> area_record = {.allocator = compiled->allocator};
            uint64_t size = 0;
            bool kept = differential::entry_arguments(program, entry, &arguments) && core::resize(&raw, function.results.count + 1);
            for (uint32_t slot = 0; kept && slot < function.slots.count; slot++)
            {
                if (function.slots.data[slot].kind != bytecode::slot_kind_t::memory)
                {
                    size = bytecode::place_aligned(size);
                    kept = size <= UINT32_MAX && core::push(&area_first, static_cast<uint32_t>(size)) && core::push(&area_record, function.slots.data[slot].record);
                    size += bytecode::record_layout(&compiled->bytecode, function.slots.data[slot].record).size;
                }
            }
            size = bytecode::place_aligned(size == 0 ? 1 : size);
            kept = kept && size <= UINT32_MAX && core::resize(&places, static_cast<uint32_t>(size / sizeof(differential::place_t)));
            uint8_t *areas = reinterpret_cast<uint8_t *>(places.data);
            if (kept)
            {
                memset(areas, 0, static_cast<size_t>(size));
                for (uint32_t index = 0, address = 0; index < function.parameters.count; index++)
                {
                    if (function.parameters.data[index] == bytecode::type_t::address)
                    {
                        arguments.data[index] = reinterpret_cast<uint64_t>(areas + area_first.data[address++]);
                    }
                }
            }
            bool started = kept;
            // N16: the run's strings from a capped tracker of its own, which the run, its areas released, leaves empty.
            core::tracking_allocator_t run = {.parent = compiled->allocator, .limit_bytes = differential::RUN_BYTES_MOST};
            vm::ran_t ran = kept ? vm::run(&machine, &compiled->bytecode, entry, {.data = arguments.data, .count = arguments.count}, raw.data, core::allocator_of(&run)) : vm::ran_t::returned;
            // An `out_of_memory` from the cap or a refusal is the judge's, not the example's (AQ161's rule, as the
            // differential keeps it); one with neither is the language's own, past an array's most (09), which an
            // example may expect (005/06-2c).
            kept = kept && !(ran == vm::ran_t::trapped && machine.trap == bytecode::trap_t::out_of_memory && (core::past_limit(&run) > 0 || core::refused_count(&run) > 0));
            compiled->vm_trap = ran == vm::ran_t::trapped ? machine.trap : bytecode::trap_t::none;
            compiled->vm_host_trap = machine.host_trap;
            compiled->vm_range = ran == vm::ran_t::trapped ? vm::trap_place(&machine).range : machine.trap_range; // reported where it has a source (006/01 R24)
            // Its message, copied out before the context's next run frees it (005/05 R28).
            compiled->vm_has_message = ran == vm::ran_t::trapped && machine.has_message;
            kept = kept && (!compiled->vm_has_message || core::resize(&compiled->vm_message, machine.message_length));
            if (kept && compiled->vm_has_message && machine.message_length > 0)
            {
                memcpy(compiled->vm_message.data, machine.message, machine.message_length);
            }
            // The results as the interpreter lists them: each declared result in order, a struct's scalars from its
            // area (the struct results' areas follow the struct parameters'), then the write-backs.
            core::clear(&compiled->vm_results);
            core::clear(&compiled->vm_text);
            core::clear(&compiled->vm_elements);
            uint32_t parameters = 0;
            for (uint32_t slot = 0; slot < function.slots.count; slot++)
            {
                parameters += function.slots.data[slot].kind == bytecode::slot_kind_t::parameter ? 1 : 0;
            }
            for (uint32_t index = 0, scalar = 0, result = 0; kept && ran != vm::ran_t::trapped && index < compiled->outcome.types.count; index++)
            {
                kept = ir::is_structure(compiled->outcome.types.data[index])
                           ? parameters + result < area_first.count && differential::record_leaves(&compiled->bytecode, area_record.data[parameters + result], areas + area_first.data[parameters + result], &compiled->vm_results, &compiled->vm_text, &compiled->vm_elements)
                           : scalar < function.results.count && core::push(&compiled->vm_results, raw.data[scalar]);
                result += ir::is_structure(compiled->outcome.types.data[index]) ? 1 : 0;
                scalar += ir::is_structure(compiled->outcome.types.data[index]) ? 0 : 1;
            }
            // The areas' strings are the runner's once the run ends, returned or trapped (005/05 R3).
            for (uint32_t area = 0; started && area < area_first.count; area++)
            {
                vm::release_area(&machine, area_record.data[area], areas + area_first.data[area]);
            }
            if (started && (core::live_count(&run) != 0 || core::error_count(&run) != 0))
            {
                kept = core::append(&compiled->internal, core::text("the VM's run left a string of its allocator's, or misused it"));
            }
            core::destroy(&run);
            core::destroy(&arguments);
            core::destroy(&raw);
            core::destroy(&places);
            core::destroy(&area_first);
            core::destroy(&area_record);
            vm::destroy(&machine);
            return kept;
        }

        bool rerun_vm(compiled_t *compiled, uint64_t map_seed)
        {
            compiled->map_seed = map_seed;
            core::clear(&compiled->vm_message);
            return _run_vm(compiled);
        }

        // The compiled program's IR, each function verified, then its entry run under the runner's limits, at O0 and
        // optimized. A verifier's violation, or IR the interpreter can't run, is `internal`'s text. False when an
        // allocator refused.
        static bool _run(compiled_t *compiled)
        {
            if (compiled->model.status != semantic::status_t::compiled || diagnostics::has_errors(&compiled->diagnostics))
            {
                return true;
            }
            ir::verified_t constants = ir::verify_program(&compiled->ir, &compiled->internal);
            if (constants != ir::verified_t::held)
            {
                return constants == ir::verified_t::violated;
            }
            for (uint32_t function = 0; function < compiled->ir.functions.count; function++)
            {
                ir::verified_t verified = ir::verify(&compiled->ir, function, &compiled->internal);
                if (verified != ir::verified_t::held)
                {
                    return verified == ir::verified_t::violated;
                }
            }
            if (compiled->ir.entry < 0)
            {
                return true;
            }
            interpreter::limits_t limits = {.recursion_limit = RUNNER_RECURSION_LIMIT, .step_budget = RUNNER_STEP_BUDGET};
            interpreter::ran_t ran = interpreter::ran_t::refused;
            if (!_interpret(compiled, limits, &compiled->outcome, &ran))
            {
                return false;
            }
            if (compiled->internal.bytes.count > 0)
            {
                return true;
            }
            if (ran == interpreter::ran_t::refused)
            {
                return false;
            }
            if (ran == interpreter::ran_t::unbuilt)
            {
                return core::append(&compiled->internal, core::text("the run reached a function that was not built"));
            }
            if (ran == interpreter::ran_t::capped)
            {
                // AQ198: as the VM's run at its cap, an example the interpreter's cap ends fails, never passing
                // unjudged.
                return core::append(&compiled->internal, core::text("the run passed the interpreter's cap of RUN_BYTES_MOST"));
            }
            compiled->ran = true;
            if (!_run_bytecode(compiled, &compiled->outcome, "the program's bytecode at O0: ", &compiled->bytecode) || (compiled->internal.bytes.count == 0 && !_run_vm(compiled)))
            {
                return false;
            }
            return compiled->internal.bytes.count > 0 || _run_optimized(compiled);
        }

        bool compile(const specification_t *specification, uint32_t example, compiled_t *compiled)
        {
            const allocator_t *allocator = compiled->allocator;
            compiled->registry = {.allocator = allocator};
            compiled->interner = {.allocator = allocator};
            compiled->diagnostics = {.allocator = allocator};
            compiled->program = {.allocator = allocator};
            compiled->model = {.allocator = allocator};
            compiled->example_files = {.allocator = allocator};
            compiled->reported = {.allocator = allocator};
            compiled->unsupported = {};
            compiled->ir = {.allocator = allocator, .functions = {.allocator = allocator}, .types = {.allocator = allocator}, .modes = {.allocator = allocator}, .module_paths = {.allocator = allocator}, ._by_symbol = {.allocator = allocator}, .entry = -1};
            compiled->ran = false;
            compiled->outcome = {.allocator = allocator};
            compiled->vm_results = {.allocator = allocator};
            compiled->vm_text = {.allocator = allocator};
            compiled->vm_elements = {.allocator = allocator};
            compiled->vm_trap = bytecode::trap_t::none;
            compiled->vm_range = {};
            compiled->vm_message = {.allocator = allocator};
            compiled->vm_has_message = false;
            compiled->vm_host_trap = 0;
            differential::make_tested_host(&compiled->host);
            compiled->held = {};
            compiled->optimized = {.allocator = allocator};
            compiled->bytecode = {};
            compiled->plain = {.allocator = allocator};
            compiled->plain_count = 0;
            compiled->internal = {.bytes = {.allocator = allocator}};
            const example_t &shown = specification->examples.data[example];
            _example_source_t files = {.specification = specification, .example = &shown};
            semantic::resolver_source_t source = {.user_data = &files, .list = _list, .read = _read, .host = test_host::declarations()};
            // The root's file is main.pyco, the text before the first file marker (README "Programs of several files").
            bool kept = semantic::resolve(source, specification->files.data[shown.first_file].path, &compiled->registry, &compiled->interner, &compiled->diagnostics, &compiled->program);
            // A constant's run, as every driver of the check gives one (plans/006-abstraction 04 R18).
            compile_time::state_t running = compile_time::state(allocator, &compiled->program, &compiled->registry, 0, {.anew_every_growth = false, .equal_after_growth = true, .member_signatures_maximum = 0, .fault_at_growth = 0}, compile_time::TEST_STEPS);
            kept = kept && semantic::check(&compiled->program, &compiled->registry, &compiled->interner, &compiled->diagnostics, &compiled->model, {.expected = {test_host::MAIN, 2}, .runner = compile_time::runner(&running), .layouts = compiled->layouts});
            compile_time::destroy(&running);
            // E9908 is the builder's, reported before the list is finished. A build that faulted is the example's
            // internal failure, never a refusal (AQ469), and nothing of it runs.
            if (kept && compiled->model.status == semantic::status_t::compiled && !diagnostics::has_errors(&compiled->diagnostics))
            {
                ir::built_t constructed = ir::build_program(&compiled->model, &compiled->program, &compiled->registry, &compiled->diagnostics, &compiled->ir);
                kept = constructed != ir::built_t::refused && (constructed != ir::built_t::faulted || core::append(&compiled->internal, core::text("the IR builder faulted: a gap the checker left (AQ469)")));
            }
            kept = kept && diagnostics::finish(&compiled->diagnostics, &compiled->registry);
            kept = kept && (compiled->internal.bytes.count > 0 || _run(compiled));
            if (kept && compiled->model.status == semantic::status_t::unsupported)
            {
                compiled->unsupported = semantic::feature_name(compiled->model.feature);
            }
            for (uint32_t file = 0; kept && file < source::file_count(&compiled->registry); file++)
            {
                uint32_t found = UINT32_MAX;
                for (uint32_t index = 0; index < shown.file_count && found == UINT32_MAX; index++)
                {
                    found = core::equal(source::file(&compiled->registry, file).path, specification->files.data[shown.first_file + index].path) ? shown.first_file + index : UINT32_MAX;
                }
                kept = found != UINT32_MAX && core::push(&compiled->example_files, found);
            }
            for (uint32_t index = 0; kept && index < diagnostics::count(&compiled->diagnostics); index++)
            {
                diagnostics::diagnostic_t shown_diagnostic = diagnostics::diagnostic(&compiled->diagnostics, index);
                source::position_t start = source::position(&compiled->registry, shown_diagnostic.range.start);
                source::position_t end = source::position(&compiled->registry, shown_diagnostic.range.end);
                reported_t reported = {
                    .file = core::at(&compiled->example_files, start.file),
                    .start = start.offset,
                    .end = end.offset,
                    .code = shown_diagnostic.code,
                    .severity = shown_diagnostic.severity,
                };
                kept = core::push(&compiled->reported, reported);
            }
            return kept;
        }

        bool append_results(core::string_builder_t *out, const compiled_t *compiled, const interpreter::outcome_t *outcome)
        {
            return append_results(out, compiled, core::view(&outcome->results), core::view(&outcome->types), core::view(&outcome->text), core::view(&outcome->elements));
        }

        // A scalar's bits in 03's text form.
        static bool _append_scalar(core::string_builder_t *out, uint64_t bits, ir::type_t type)
        {
            if (ir::same(type, ir::TYPE_BOOL))
            {
                return core::append(out, core::text(bits ? "true" : "false"));
            }
            if (ir::same(type, ir::TYPE_FLOAT32))
            {
                return core::append_float(out, core::float32_of(static_cast<uint32_t>(bits)));
            }
            if (ir::same(type, ir::TYPE_FLOAT64))
            {
                return core::append_float(out, core::float64_of(bits));
            }
            if (ir::is_signed(type))
            {
                return core::append_integer(out, static_cast<int64_t>(bits));
            }
            return core::append_unsigned(out, bits);
        }

        // A struct type's name as 10 writes it: its module's path first when the module is not the root.
        static bool _append_structure_name(core::string_builder_t *out, const compiled_t *compiled, ir::type_t type)
        {
            const semantic::symbol_row_t &row = semantic::symbol(&compiled->model, ir::structure(&compiled->ir, type).symbol);
            bool written = row.module == 0 || (core::append(out, compiled->program.modules.data[row.module].path) && core::append(out, core::text(".")));
            return written && core::append(out, core::text_of(&compiled->interner, row.name));
        }

        // A distinct type's value in 16's form, `meters(220.0)`: its name and an opening parenthesis for it and for
        // each distinct base under it, down to its representation, whose form follows; `*opened` the parentheses to
        // close.
        static bool _open_distinct(core::string_builder_t *out, const compiled_t *compiled, semantic::type_t type, uint32_t *opened)
        {
            const semantic::type_table_t *types = &compiled->model.types;
            bool written = true;
            *opened = 0;
            while (written && semantic::is_distinct(types, type))
            {
                const semantic::symbol_row_t &row = semantic::symbol(&compiled->model, {semantic::distinct_symbol(types, type)});
                written = (row.module == 0 || (core::append(out, compiled->program.modules.data[row.module].path) && core::append(out, core::text(".")))) &&
                          core::append(out, core::text_of(&compiled->interner, row.name)) && core::append(out, core::text("("));
                (*opened)++;
                type = semantic::distinct_base(types, type);
            }
            return written;
        }

        // A scalar of the declared type `type`: an enum's case in 07's form, `priority.high`, with its module's path
        // when it is not the root's (005/03 R1), a distinct enum's under its parentheses; a handle's bits in hex under
        // its name, `test.object(0x0000000000000002)` (20); any other in 03's form.
        static bool _append_declared(core::string_builder_t *out, const compiled_t *compiled, semantic::type_t type, uint64_t bits, ir::type_t lowered)
        {
            const semantic::type_table_t *types = &compiled->model.types;
            semantic::type_t base = semantic::representation(types, type);
            if (semantic::is_handle(types, base))
            {
                const semantic::symbol_row_t &handle = semantic::symbol(&compiled->model, {semantic::handle_symbol(types, base)});
                return core::append(out, compiled->program.modules.data[handle.module].path) && core::append(out, core::text(".")) && core::append(out, core::text_of(&compiled->interner, handle.name)) && core::append(out, core::text("(0x")) &&
                       core::append_unsigned(out, bits, {.base = 16, .width = 16, .zero_pad = true}) && core::append(out, core::text(")"));
            }
            if (!semantic::is_enumeration(types, base))
            {
                return _append_scalar(out, bits, lowered);
            }
            semantic::symbol_t enumeration = {semantic::enumeration_symbol(types, base)};
            const semantic::symbol_row_t &row = semantic::symbol(&compiled->model, enumeration);
            for (uint32_t index = 0; index < row.field_count; index++)
            {
                const semantic::symbol_row_t &member = semantic::symbol(&compiled->model, {enumeration._value + 1 + index});
                if (semantic::constant(&compiled->model, member.value).bits == bits)
                {
                    return (row.module == 0 || (core::append(out, compiled->program.modules.data[row.module].path) && core::append(out, core::text(".")))) &&
                           core::append(out, core::text_of(&compiled->interner, row.name)) && core::append(out, core::text(".")) && core::append(out, core::text_of(&compiled->interner, member.name));
                }
            }
            // A value no case has, which no verified program makes: its integer, so a difference shows.
            return core::append(out, core::text_of(&compiled->interner, row.name)) && core::append(out, core::text("(")) && _append_scalar(out, bits, lowered) && core::append(out, core::text(")"));
        }

        static bool _close(core::string_builder_t *out, uint32_t opened)
        {
            bool written = true;
            for (uint32_t index = 0; index < opened && written; index++)
            {
                written = core::append(out, core::text(")"));
            }
            return written;
        }

        // A result's payload's field `index`'s declared type (005/04 R4): a success value, or the error.
        static semantic::type_t _result_field(const compiled_t *compiled, const ir::structure_t &payload, uint32_t index)
        {
            const semantic::type_table_t *types = &compiled->model.types;
            if (payload.which == semantic::RESULT_FAILED)
            {
                return semantic::result_error(types, payload.checker_type);
            }
            semantic::type_t success = semantic::result_success(types, payload.checker_type);
            return semantic::kind_of(types, success) == semantic::type_kind_t::results ? semantic::result_at(types, success, index) : success;
        }

        // A string in its quoted form, as an expectation writes it (README "Examples"): `\\`, `\"`, `\n`, `\t`, `\r`
        // and `\0` escaped, any other control character `\xNN`, every other byte as it is.
        static bool _append_quoted(core::string_builder_t *out, core::view_t<const uint8_t> text, uint64_t leaf)
        {
            uint32_t first = static_cast<uint32_t>(leaf >> 32);
            uint32_t length = static_cast<uint32_t>(leaf);
            if (uint64_t{first} + length > text.count)
            {
                return false; // a leaf past the text, which no run gives
            }
            bool written = core::append_byte(out, '"');
            for (uint32_t index = 0; index < length && written; index++)
            {
                uint8_t byte = text.data[first + index];
                const char *escape = byte == '\\' ? "\\\\" : byte == '"' ? "\\\"" : byte == '\n' ? "\\n" : byte == '\t' ? "\\t" : byte == '\r' ? "\\r" : byte == 0 ? "\\0" : nullptr;
                if (escape != nullptr)
                {
                    written = core::append(out, core::text(escape));
                }
                else if (byte < 0x20 || byte == 0x7F)
                {
                    written = core::append(out, core::text("\\x")) && core::append_unsigned(out, byte, {.base = 16, .width = 2, .zero_pad = true});
                }
                else
                {
                    written = core::append_byte(out, static_cast<char>(byte));
                }
            }
            return written && core::append_byte(out, '"');
        }

        // A struct's scalars from `cursor->at` on in 10's form, `point { .x = 1, .y = 2 }`, a field of a struct its
        // own; an enum with payloads in 07's, `shape.circle(2.0)` or `shape.empty`, its tag's case alone, its payload's
        // values positional, every other case's leaves zero and passed over (005/03 R9); an optional in 10's, `none` or
        // its value's text, `some(...)` around a value that is an optional itself, and a result as `ok(42)`, `ok(1, 2)`
        // or `failed(parse_error.empty)` (005/04 R4): on a stack of the struct and its next field, whatever the
        // nesting's depth. An array in 10's form, `[1, 2]` or `[]int{}` (005/06), is a frame of the same stack: its
        // leaf its elements' first in `elements` above their count, each element's leaves there, its element's leaf
        // count apart, read through a cursor of its own, so no array or record nested in one calls back into this
        // writer (AQ231).
        static bool _append_structure(core::string_builder_t *out, const compiled_t *compiled, ir::type_t type, core::view_t<const uint64_t> results, core::view_t<const uint8_t> text, core::view_t<const uint64_t> elements,
                                      uint32_t *leaf)
        {
            struct open_t
            {
                ir::type_t type;
                uint32_t next;
                uint32_t opened; // a distinct struct field's parentheses, closed after it
                bool payload;    // a case's payload, positional, its enum's later cases' leaves `skipped` after it
                uint32_t skipped; // its leaves passed over once it ends: a payload's later cases', an optional's presence
                uint32_t cursor;  // the cursor it reads its leaves through: the results', or an array element's
                uint32_t first;   // an array's: its first element's leaf in `elements`, its length, and the cursors
                uint32_t length;  // below its elements'
                uint32_t below;
            };
            // Where a frame's leaves are read: the results at `cursor->at`, or an array's element at its leaves in
            // `elements`.
            struct cursor_t
            {
                core::view_t<const uint64_t> leaves;
                uint32_t at;
            };
            core::array_t<open_t> open = {.allocator = compiled->allocator};
            core::array_t<cursor_t> cursors = {.allocator = compiled->allocator};
            bool written = core::push(&cursors, {.leaves = results, .at = *leaf}) && core::push(&open, {.type = type, .next = 0, .opened = 0, .payload = false, .skipped = 0, .cursor = 0});
            while (written && open.count > 0)
            {
                open_t &top = open.data[open.count - 1];
                const ir::structure_t &row = ir::structure(&compiled->ir, top.type);
                uint32_t here = top.cursor;
                cursor_t *cursor = &cursors.data[here];
                if (row.kind == ir::structure_kind_t::string)
                {
                    // Its one leaf, then what it ends passes over, as an optional's presence (AQ131: added before, so
                    // `some("hello")` read its presence as its word).
                    uint32_t opened = top.opened;
                    written = cursor->at < cursor->leaves.count && _append_quoted(out, text, cursor->leaves.data[cursor->at++]) && _close(out, opened);
                    cursor->at += top.skipped;
                    open.count--;
                    continue;
                }
                if (row.kind == ir::structure_kind_t::array)
                {
                    ir::type_t element = compiled->ir.fields.data[row.first_field];
                    semantic::type_t declared = semantic::array_element(&compiled->model.types, row.checker_type);
                    uint32_t stride = ir::is_structure(element) ? ir::leaf_count(&compiled->ir, element) : 1;
                    if (top.next == 0 && top.below == 0)
                    {
                        // Its one leaf, then what it ends passes over, as a string's; its elements after.
                        if (cursor->at >= cursor->leaves.count)
                        {
                            written = false;
                            break;
                        }
                        uint64_t bits = cursor->leaves.data[cursor->at++];
                        cursor->at += top.skipped;
                        top.first = static_cast<uint32_t>(bits >> 32);
                        top.length = static_cast<uint32_t>(bits);
                        top.below = cursors.count;
                        if (uint64_t{top.first} + uint64_t{top.length} * stride > elements.count)
                        {
                            written = false; // elements past the list, which no run gives
                            break;
                        }
                        if (top.length == 0)
                        {
                            // The empty array with its type, `[]int{}` (10, R12; AQ169).
                            uint32_t opened = top.opened;
                            open.count--;
                            written = semantic::append_written_type(out, &compiled->model, &compiled->program, row.checker_type) && core::append(out, core::text("{}")) && _close(out, opened);
                            continue;
                        }
                        written = core::append_byte(out, '[');
                    }
                    // The element before, if any, has ended: its cursor goes.
                    cursors.count = top.below;
                    if (top.next == top.length)
                    {
                        uint32_t opened = top.opened;
                        open.count--;
                        written = written && core::append_byte(out, ']') && _close(out, opened);
                        continue;
                    }
                    uint32_t at = top.first + top.next * stride;
                    written = written && (top.next == 0 || core::append(out, core::text(", ")));
                    top.next++;
                    uint32_t opened = 0;
                    written = written && _open_distinct(out, compiled, declared, &opened);
                    if (written && ir::is_structure(element))
                    {
                        uint32_t made = cursors.count;
                        written = core::push(&cursors, {.leaves = elements, .at = at}) && core::push(&open, {.type = element, .next = 0, .opened = opened, .payload = false, .skipped = 0, .cursor = made});
                    }
                    else if (written)
                    {
                        written = _append_declared(out, compiled, declared, elements.data[at], element) && _close(out, opened);
                    }
                    continue;
                }
                if (row.kind == ir::structure_kind_t::map)
                {
                    // A map in 10's form (005/07), `["ana": 4, "cy": 1]`, read as an array of its entries, each its
                    // key's leaves then its value's; the empty map with its type, `[string: int]{}`. Its `next` counts
                    // twice an entry: its key, then `: ` and its value.
                    ir::type_t key = ir::map_key(&compiled->ir, top.type);
                    ir::type_t value = ir::map_value(&compiled->ir, top.type);
                    semantic::type_t declared_key = semantic::map_key(&compiled->model.types, row.checker_type);
                    semantic::type_t declared_value = semantic::map_value(&compiled->model.types, row.checker_type);
                    uint32_t key_leaves = ir::is_structure(key) ? ir::leaf_count(&compiled->ir, key) : 1;
                    uint32_t stride = key_leaves + (ir::is_structure(value) ? ir::leaf_count(&compiled->ir, value) : 1);
                    if (top.next == 0 && top.below == 0)
                    {
                        if (cursor->at >= cursor->leaves.count)
                        {
                            written = false;
                            break;
                        }
                        uint64_t bits = cursor->leaves.data[cursor->at++];
                        cursor->at += top.skipped;
                        top.first = static_cast<uint32_t>(bits >> 32);
                        top.length = static_cast<uint32_t>(bits);
                        top.below = cursors.count;
                        if (uint64_t{top.first} + uint64_t{top.length} * stride > elements.count)
                        {
                            written = false; // elements past the list, which no run gives
                            break;
                        }
                        if (top.length == 0)
                        {
                            uint32_t opened = top.opened;
                            open.count--;
                            written = semantic::append_written_type(out, &compiled->model, &compiled->program, row.checker_type) && core::append(out, core::text("{}")) && _close(out, opened);
                            continue;
                        }
                        written = core::append_byte(out, '[');
                    }
                    // The part before, if any, has ended: its cursor goes.
                    cursors.count = top.below;
                    if (top.next == 2 * top.length)
                    {
                        uint32_t opened = top.opened;
                        open.count--;
                        written = written && core::append_byte(out, ']') && _close(out, opened);
                        continue;
                    }
                    bool is_key = top.next % 2 == 0;
                    uint32_t at = top.first + (top.next / 2) * stride + (is_key ? 0 : key_leaves);
                    written = written && (is_key ? top.next == 0 || core::append(out, core::text(", ")) : core::append(out, core::text(": ")));
                    top.next++;
                    ir::type_t part = is_key ? key : value;
                    semantic::type_t declared = is_key ? declared_key : declared_value;
                    uint32_t opened = 0;
                    written = written && _open_distinct(out, compiled, declared, &opened);
                    if (written && ir::is_structure(part))
                    {
                        uint32_t made = cursors.count;
                        written = core::push(&cursors, {.leaves = elements, .at = at}) && core::push(&open, {.type = part, .next = 0, .opened = opened, .payload = false, .skipped = 0, .cursor = made});
                    }
                    else if (written)
                    {
                        written = _append_declared(out, compiled, declared, elements.data[at], part) && _close(out, opened);
                    }
                    continue;
                }
                if (row.kind == ir::structure_kind_t::vector || row.kind == ir::structure_kind_t::quaternion || row.kind == ir::structure_kind_t::matrix)
                {
                    // A vector in 10's form, `vec3(1.0, 2.0, 3.0)` (005/08 Q11): its name as 15 writes it, then its
                    // components' leaves in order, then what it ends passes over. A `quat` likewise, and a matrix its
                    // columns, each a vector's form (08-2).
                    written = top.next > 0 || (semantic::append_written_type(out, &compiled->model, &compiled->program, row.checker_type) && core::append_byte(out, '('));
                    if (written && top.next == row.field_count)
                    {
                        uint32_t opened = top.opened;
                        cursor->at += top.skipped;
                        open.count--;
                        written = core::append_byte(out, ')') && _close(out, opened);
                        continue;
                    }
                    ir::type_t component = compiled->ir.fields.data[row.first_field + top.next];
                    written = written && (top.next == 0 || core::append(out, core::text(", ")));
                    top.next++;
                    if (ir::is_structure(component))
                    {
                        uint32_t column_cursor = top.cursor; // `top` may move as the stack grows
                        written = written && core::push(&open, {.type = component, .next = 0, .opened = 0, .payload = false, .skipped = 0, .cursor = column_cursor});
                        continue;
                    }
                    written = written && cursor->at < cursor->leaves.count && _append_scalar(out, cursor->leaves.data[cursor->at++], component);
                    continue;
                }
                if (row.kind == ir::structure_kind_t::fixed)
                {
                    // A fixed array in 10's form, `[0, 7]`, its elements' leaves in order, or its empty form `[0]int{}`
                    // (005/06 R12), then what it ends passes over.
                    ir::type_t element = compiled->ir.fields.data[row.first_field];
                    semantic::type_t declared = semantic::fixed_element(&compiled->model.types, row.checker_type);
                    if (top.next == row.length || row.length == 0)
                    {
                        bool empty = row.length == 0;
                        uint32_t opened = top.opened;
                        cursor->at += top.skipped;
                        open.count--;
                        written = (empty ? semantic::append_written_type(out, &compiled->model, &compiled->program, row.checker_type) && core::append(out, core::text("{}")) : core::append_byte(out, ']')) && _close(out, opened);
                        continue;
                    }
                    written = core::append(out, top.next == 0 ? core::text("[") : core::text(", "));
                    top.next++;
                    uint32_t opened = 0;
                    written = written && _open_distinct(out, compiled, declared, &opened);
                    if (written && ir::is_structure(element))
                    {
                        written = core::push(&open, {.type = element, .next = 0, .opened = opened, .payload = false, .skipped = 0, .cursor = here});
                    }
                    else if (written)
                    {
                        written = cursor->at < cursor->leaves.count && _append_declared(out, compiled, declared, cursor->leaves.data[cursor->at++], element) && _close(out, opened);
                    }
                    continue;
                }
                if (top.next == 0 && row.kind == ir::structure_kind_t::optional)
                {
                    // Its presence after its value's leaves.
                    uint64_t present = cursor->at + row.leaves - 1 < cursor->leaves.count ? cursor->leaves.data[cursor->at + row.leaves - 1] : 2;
                    if (present > 1)
                    {
                        written = false; // a presence neither 0 nor 1, which no verified program makes
                        break;
                    }
                    uint32_t opened = top.opened;
                    uint32_t skipped = top.skipped;
                    if (present == 0)
                    {
                        cursor->at += row.leaves + skipped;
                        written = core::append(out, core::text("none")) && _close(out, opened);
                        open.count--;
                        continue;
                    }
                    ir::type_t value = ir::optional_value(&compiled->ir, top.type);
                    semantic::type_t declared = semantic::optional_value(&compiled->model.types, row.checker_type);
                    bool nested = ir::is_optional(&compiled->ir, value);
                    // `some(` closed with the value, beside its distinct types' own parentheses, which _open_distinct
                    // counts afresh (AQ121: its count replaced this one, so `some(4` was written unclosed).
                    written = !nested || core::append(out, core::text("some("));
                    uint32_t distincts = 0;
                    written = written && _open_distinct(out, compiled, declared, &distincts);
                    opened += (nested ? 1 : 0) + distincts;
                    if (written && ir::is_structure(value))
                    {
                        top = {.type = value, .next = 0, .opened = opened, .payload = false, .skipped = skipped + 1, .cursor = here};
                        continue;
                    }
                    written = written && _append_declared(out, compiled, declared, cursor->leaves.data[cursor->at++], value) && _close(out, opened);
                    cursor->at += 1 + skipped;
                    open.count--;
                    continue;
                }
                if (top.next == 0 && !top.payload && row.kind == ir::structure_kind_t::enumeration)
                {
                    uint64_t tag = cursor->at < cursor->leaves.count ? cursor->leaves.data[cursor->at++] : UINT64_MAX;
                    if (tag + 1 >= row.field_count)
                    {
                        written = false; // a tag of no case, which no verified program makes
                        break;
                    }
                    if (ir::is_result(&compiled->ir, top.type))
                    {
                        written = core::append(out, tag == semantic::RESULT_OK ? core::text("ok") : core::text("failed")); // its cases are its kind's (R1)
                    }
                    else
                    {
                        const semantic::symbol_row_t &enumeration = semantic::symbol(&compiled->model, row.symbol);
                        const semantic::symbol_row_t &member = semantic::symbol(&compiled->model, {row.symbol._value + 1 + static_cast<uint32_t>(tag)});
                        written = (enumeration.module == 0 || (core::append(out, compiled->program.modules.data[enumeration.module].path) && core::append(out, core::text(".")))) &&
                                  core::append(out, core::text_of(&compiled->interner, enumeration.name)) && core::append(out, core::text(".")) && core::append(out, core::text_of(&compiled->interner, member.name));
                    }
                    uint32_t skipped = 0;
                    for (uint32_t index = 1; index < row.field_count; index++)
                    {
                        uint32_t count = ir::leaf_count(&compiled->ir, compiled->ir.fields.data[row.first_field + index]);
                        cursor->at += index - 1 < tag ? count : 0;
                        skipped += index - 1 > tag ? count : 0;
                    }
                    ir::type_t payload = compiled->ir.fields.data[row.first_field + 1 + static_cast<uint32_t>(tag)];
                    uint32_t opened = top.opened;
                    if (ir::structure(&compiled->ir, payload).field_count == 0)
                    {
                        cursor->at += skipped;
                        written = written && _close(out, opened);
                        open.count--;
                        continue;
                    }
                    written = written && core::append(out, core::text("("));
                    top = {.type = payload, .next = 0, .opened = opened, .payload = true, .skipped = skipped, .cursor = here};
                    continue;
                }
                if (top.next == 0 && !top.payload)
                {
                    written = _append_structure_name(out, compiled, top.type) && core::append(out, core::text(" {"));
                }
                if (written && top.next == row.field_count)
                {
                    cursor->at += top.skipped;
                    written = core::append(out, top.payload ? core::text(")") : (row.field_count == 0 ? core::text("}") : core::text(" }"))) && _close(out, top.opened);
                    open.count--;
                    continue;
                }
                // A payload's fields are its case's, after every case (005/03 R1), or a result's, which has no symbols
                // (005/04 R4); a struct's follow its own symbol.
                ir::type_t held = compiled->ir.fields.data[row.first_field + top.next];
                semantic::type_t declared = semantic::TYPE_NONE;
                if (top.payload)
                {
                    written = written && (top.next == 0 || core::append(out, core::text(", ")));
                    declared = row.checker_type._value != 0 ? _result_field(compiled, row, top.next) : semantic::symbol(&compiled->model, {semantic::symbol(&compiled->model, row.symbol).first_field + top.next}).type;
                }
                else
                {
                    const semantic::symbol_row_t &field = semantic::symbol(&compiled->model, {row.symbol._value + 1 + top.next});
                    declared = field.type;
                    written = written && core::append(out, top.next == 0 ? core::text(" .") : core::text(", .")) && core::append(out, core::text_of(&compiled->interner, field.name)) && core::append(out, core::text(" = "));
                }
                top.next++;
                uint32_t opened = 0;
                written = written && _open_distinct(out, compiled, declared, &opened);
                if (written && ir::is_structure(held))
                {
                    written = core::push(&open, {.type = held, .next = 0, .opened = opened, .payload = false, .skipped = 0, .cursor = here});
                }
                else if (written)
                {
                    written = cursor->at < cursor->leaves.count && _append_declared(out, compiled, declared, cursor->leaves.data[cursor->at++], held) && _close(out, opened);
                }
            }
            *leaf = cursors.count > 0 ? cursors.data[0].at : *leaf;
            core::destroy(&open);
            core::destroy(&cursors);
            return written;
        }

        // The entry's declared result `index`, which names a distinct type the IR's types, its representations, do not
        // (005/02 R6): none when the entry's signature does not say.
        static semantic::type_t _declared_result(const compiled_t *compiled, uint32_t index)
        {
            const semantic::type_table_t *types = &compiled->model.types;
            if (compiled->model.entry._value == 0)
            {
                return semantic::TYPE_NONE;
            }
            semantic::type_t result = semantic::result_type(types, semantic::symbol(&compiled->model, compiled->model.entry).type);
            if (semantic::kind_of(types, result) != semantic::type_kind_t::results)
            {
                return index == 0 ? result : semantic::TYPE_NONE;
            }
            return index < semantic::result_count(types, result) ? semantic::result_at(types, result, index) : semantic::TYPE_NONE;
        }

        bool append_results(core::string_builder_t *out, const compiled_t *compiled, core::view_t<const uint64_t> results, core::view_t<const ir::type_t> types, core::view_t<const uint8_t> text,
                            core::view_t<const uint64_t> elements)
        {
            bool written = true;
            uint32_t leaf = 0;
            for (uint32_t index = 0; index < types.count && written; index++)
            {
                ir::type_t type = types.data[index];
                uint32_t opened = 0;
                written = (index == 0 || core::append(out, core::text(", "))) && _open_distinct(out, compiled, _declared_result(compiled, index), &opened);
                if (written && ir::is_structure(type))
                {
                    written = _append_structure(out, compiled, type, results, text, elements, &leaf);
                }
                else if (written)
                {
                    written = leaf < results.count && _append_declared(out, compiled, _declared_result(compiled, index), results.data[leaf++], type);
                }
                written = written && _close(out, opened);
            }
            return written;
        }

        void destroy(compiled_t *compiled)
        {
            core::destroy(&compiled->internal.bytes);
            core::destroy(&compiled->vm_results);
            core::destroy(&compiled->vm_text);
            core::destroy(&compiled->vm_elements);
            core::destroy(&compiled->vm_message);
            differential::destroy(&compiled->host);
            test_host::destroy(&compiled->held);
            bytecode::destroy(&compiled->bytecode);
            for (uint32_t function = 0; function < compiled->plain_count; function++)
            {
                ir::_destroy_body(&compiled->plain.data[function]);
            }
            core::destroy(&compiled->plain);
            compiled->plain_count = 0;
            interpreter::destroy(&compiled->optimized);
            interpreter::destroy(&compiled->outcome);
            ir::destroy(&compiled->ir);
            core::destroy(&compiled->reported);
            core::destroy(&compiled->example_files);
            semantic::destroy(&compiled->model);
            semantic::destroy(&compiled->program);
            diagnostics::destroy(&compiled->diagnostics);
            core::destroy(&compiled->interner);
            source::destroy(&compiled->registry);
        }

        // ---- comparing ----------------------------------------------------------------------------------------------

        static bool _is_diagnostic(tag_kind_t kind)
        {
            return kind == tag_kind_t::error || kind == tag_kind_t::warning;
        }

        static void _waits_for(comparison_t *comparison, phase_t phase)
        {
            if (comparison->waits_for == phase_t::none || static_cast<uint32_t>(phase) < static_cast<uint32_t>(comparison->waits_for))
            {
                comparison->waits_for = phase;
            }
        }

        bool compare(const specification_t *specification, uint32_t example, core::view_t<const reported_t> reported, bool unsupported, comparison_t *comparison)
        {
            core::clear(&comparison->mismatches);
            comparison->waits_for = phase_t::none;
            const example_t &shown = specification->examples.data[example];
            core::array_t<bool> matched = {.allocator = comparison->mismatches.allocator};
            bool kept = core::resize(&matched, shown.tag_count);
            for (uint32_t index = 0; index < reported.count && kept; index++)
            {
                const reported_t &diagnostic = reported.data[index];
                tag_kind_t kind = diagnostic.severity == diagnostics::severity_t::error ? tag_kind_t::error : tag_kind_t::warning;
                bool found = false;
                for (uint32_t tag = 0; tag < shown.tag_count && !found; tag++)
                {
                    const tag_t &expected = specification->tags.data[shown.first_tag + tag];
                    found = !matched.data[tag] && expected.kind == kind && expected.code == diagnostic.code && expected.file == diagnostic.file && expected.start == diagnostic.start && expected.end == diagnostic.end;
                    matched.data[tag] = matched.data[tag] || found;
                }
                if (!found)
                {
                    kept = core::push(&comparison->mismatches, mismatch_t{.kind = reached(diagnostic.code) ? mismatch_kind_t::untagged : mismatch_kind_t::unreached, .index = index});
                }
            }
            for (uint32_t tag = 0; tag < shown.tag_count && kept; tag++)
            {
                const tag_t &expected = specification->tags.data[shown.first_tag + tag];
                if (!_is_diagnostic(expected.kind))
                {
                    continue; // the run's (compare_run)
                }
                if (!reached(expected.code))
                {
                    // Met or not, beyond the reach it is not yet exact.
                    _waits_for(comparison, phase_of(expected.code));
                }
                else if (matched.data[tag])
                {
                    continue;
                }
                else if (unsupported && phase_of(expected.code) == phase_t::checker)
                {
                    _waits_for(comparison, phase_t::checker);
                }
                else
                {
                    kept = core::push(&comparison->mismatches, mismatch_t{.kind = mismatch_kind_t::unreported, .index = shown.first_tag + tag});
                }
            }
            core::destroy(&matched);
            return kept;
        }

        // The line, from 1, of byte `offset` of a text.
        static uint32_t _line_in(core::string_view_t text, uint32_t offset)
        {
            uint32_t line = 1;
            for (uint32_t at = 0; at < offset && at < text.length; at++)
            {
                line += text.data[at] == '\n' ? 1 : 0;
            }
            return line;
        }

        // Whether the judged run, the VM's, wrote the line `at` of its log, as a tag quotes it.
        static bool _logged(const compiled_t *compiled, uint32_t at, core::string_view_t quoted, bool *met)
        {
            *met = false;
            if (at >= compiled->held.lines.count)
            {
                return true;
            }
            core::string_view_t line = test_host::line(&compiled->held, at);
            core::string_builder_t written = {.bytes = {.allocator = compiled->allocator}};
            bool kept = _append_quoted(&written, {.data = reinterpret_cast<const uint8_t *>(line.data), .count = line.length}, uint64_t{line.length});
            *met = kept && core::equal(core::view(&written), quoted);
            core::destroy(&written.bytes);
            return kept;
        }

        // Whether the judged run, the VM's, meets a value, trap or emitted tag.
        static bool _meets(const specification_t *specification, const compiled_t *compiled, const tag_t &expected, bool *met)
        {
            if (expected.kind == tag_kind_t::emitted)
            {
                *met = core::equal(core::view(&compiled->held.emitted), expected.text);
                return true;
            }
            bool trapped = compiled->vm_trap != bytecode::trap_t::none;
            if (expected.kind == tag_kind_t::value)
            {
                if (trapped)
                {
                    *met = false;
                    return true;
                }
                core::string_builder_t written = {.bytes = {.allocator = compiled->allocator}};
                bool kept = append_results(&written, compiled, core::view(&compiled->vm_results), core::view(&compiled->outcome.types), core::view(&compiled->vm_text), core::view(&compiled->vm_elements));
                *met = kept && core::equal(core::view(&written), expected.text);
                core::destroy(&written.bytes);
                return kept;
            }
            // A trap of the tag's name at an operation on its line (README "Examples"), the host's own by the name it
            // has there.
            core::string_view_t name = compiled->vm_trap == bytecode::trap_t::host_trap ? bytecode::host_trap(bytecode::program(&compiled->bytecode), compiled->vm_host_trap).whole : bytecode::trap_name(compiled->vm_trap);
            if (!trapped || !core::equal(name, expected.text))
            {
                *met = false;
                return true;
            }
            source::position_t position = source::position(&compiled->registry, compiled->vm_range.start);
            uint32_t file = position.file < compiled->example_files.count ? compiled->example_files.data[position.file] : UINT32_MAX;
            *met = file == expected.file && position.line == _line_in(specification->files.data[expected.file].text, expected.at);
            // Its message as the tag writes it, quoted, or none when the tag has none (005/05 R28).
            if (*met && (expected.message.length > 0) != compiled->vm_has_message)
            {
                *met = false;
            }
            else if (*met && compiled->vm_has_message)
            {
                core::string_builder_t written = {.bytes = {.allocator = compiled->allocator}};
                bool kept = _append_quoted(&written, {.data = compiled->vm_message.data, .count = compiled->vm_message.count}, uint64_t{compiled->vm_message.count});
                *met = kept && core::equal(core::view(&written), expected.message);
                core::destroy(&written.bytes);
                return kept;
            }
            return true;
        }

        bool compare_run(const specification_t *specification, uint32_t example, const compiled_t *compiled, comparison_t *comparison)
        {
            const example_t &shown = specification->examples.data[example];
            bool kept = true;
            if (compiled->internal.bytes.count > 0)
            {
                return core::push(&comparison->mismatches, mismatch_t{.kind = mismatch_kind_t::internal, .index = 0});
            }
            uint32_t lines = 0; // of the log, met or not
            bool emits = false; // a tag lists what `main` emits
            for (uint32_t tag = 0; tag < shown.tag_count && kept; tag++)
            {
                const tag_t &expected = specification->tags.data[shown.first_tag + tag];
                if (_is_diagnostic(expected.kind))
                {
                    continue;
                }
                emits = emits || expected.kind == tag_kind_t::emitted;
                if (!compiled->ran)
                {
                    // A compilation that did not end `compiled`: its diagnostics say why, or `unsupported` lists it.
                    continue;
                }
                bool met = false;
                kept = expected.kind == tag_kind_t::log ? _logged(compiled, lines++, expected.text, &met) : _meets(specification, compiled, expected, &met);
                if (kept && !met)
                {
                    kept = core::push(&comparison->mismatches, mismatch_t{.kind = mismatch_kind_t::unmet, .index = shown.first_tag + tag});
                }
            }
            if (kept && lines < compiled->held.lines.count)
            {
                kept = core::push(&comparison->mismatches, mismatch_t{.kind = mismatch_kind_t::unlogged, .index = lines});
            }
            if (kept && !emits && compiled->held.emitted.bytes.count > 0)
            {
                kept = core::push(&comparison->mismatches, mismatch_t{.kind = mismatch_kind_t::unemitted, .index = 0});
            }
            return kept;
        }

        void destroy(comparison_t *comparison)
        {
            core::destroy(&comparison->mismatches);
        }

        // ---- the verdict --------------------------------------------------------------------------------------------

        verdict_t verdict(bool read, bool accounted, const comparison_t *comparison, core::string_view_t unsupported, const manifest_entry_t *entry)
        {
            // A failure is a failure whether or not the example is listed, so the manifest hides nothing; and nothing
            // pending turns one into a pass (R3). An error left unreported is named whatever the comparison found.
            if (!read)
            {
                return verdict_t::failed;
            }
            if (!accounted)
            {
                return verdict_t::unaccounted;
            }
            if (comparison->mismatches.count)
            {
                return verdict_t::failed;
            }
            if (unsupported.length)
            {
                return !entry ? verdict_t::unlisted : core::equal(entry->feature, unsupported) ? verdict_t::listed
                                                                                               : verdict_t::other_feature;
            }
            if (entry)
            {
                return verdict_t::listed_supported;
            }
            return comparison->waits_for == phase_t::none ? verdict_t::passed : verdict_t::pending;
        }

        bool judge(const allocator_t *allocator, const specification_t *specification, const manifest_t *manifest, uint32_t example, judgement_t *judgement)
        {
            *judgement = {.compiled = {.allocator = allocator}, .comparison = {.mismatches = {.allocator = allocator}}};
            judgement->read = true;
            for (uint32_t index = 0; index < specification->problems.count; index++)
            {
                judgement->read = judgement->read && specification->problems.data[index].example != example + 1;
            }
            bool compiled = compile(specification, example, &judgement->compiled);
            const reported_t *reported = judgement->compiled.reported.data;
            bool compared = compare(specification, example, {.data = reported, .count = judgement->compiled.reported.count}, judgement->compiled.unsupported.length != 0, &judgement->comparison);
            compared = compared && compiled && compare_run(specification, example, &judgement->compiled, &judgement->comparison);
            judgement->entry = entry_for(manifest, example);
            bool accounted = !compiled || errors_accounted_for(&judgement->compiled.model);
            judgement->verdict = verdict(judgement->read && compiled, accounted, &judgement->comparison, judgement->compiled.unsupported, judgement->entry);
            return compared;
        }

        void destroy(judgement_t *judgement)
        {
            destroy(&judgement->comparison);
            destroy(&judgement->compiled);
        }

        bool fails(verdict_t verdict)
        {
            switch (verdict)
            {
            case verdict_t::passed:
            case verdict_t::pending:
            case verdict_t::listed:
                return false;
            case verdict_t::none:
            case verdict_t::failed:
            case verdict_t::unlisted:
            case verdict_t::listed_supported:
            case verdict_t::other_feature:
            case verdict_t::unaccounted:
                return true;
            }
            return true;
        }
    } // namespace spec
} // namespace pyco_script
