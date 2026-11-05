# 005-04-1's rows: 03-2's carried (rows_005_03_2.py, its own chain before it), then stage 03's test gaps closed (AN4
# and CH5 retired, CQ2 rewritten), then optionals (plans/005-data 04).

exec(open(os.path.join(os.path.dirname(ROWS_FILE), "rows_005_03_2.py"), encoding="utf-8").read(), globals())

# ---- stage 03's test gaps (005-03-2d's table: not caught, the code right) ------------------------------------------
RETIRED["AN4"] = ("moot since 005-03-1 (R3, U2): the `trap` row's kinds hold conversion_out_of_range beside "
                  "assertion_failed, so assertion_failed is never a row's only kind, and its removal from the traps "
                  "capability's kinds changes no program's uses (005-03-2d's table: not caught by either pass)")
RETIRED["CH5"] = ("moot since 005-03-1: `match` and `is` are supported, so `_unsupported_parts` meets neither, and its "
                  "branch for them is removed at 04-1 (005-03-2d's table: not caught by either pass)")
# CQ2, rewritten: 03-2 marks each access's slot by its type, so the access's own mark was no longer the only one; with
# both out, a slot's access is no use of structs.
row("CQ2 a slot's access no use of structs", IC,
    "                capabilities |= held.access_count > 0 ? CAPABILITY_STRUCTURES : 0;\n                for (uint32_t access = 0; access < held.access_count; access++)\n                {\n                    // Each slot's type, an enum's or a payload's, whatever the path reaches into it.\n                    uint32_t slot = row.accesses.data[held.first_access + access].slot;\n                    capabilities |= slot < row.slots.count ? _type_capabilities(program, row.slots.data[slot].type) : 0;\n                }\n",
    "", suite_name="ir", rewritten=True)

# ---- 04-1's findings in code committed before it (AQ110-AQ112) -----------------------------------------------------
BLD_04 = "pyco-script/src/ir/builder.cpp"
IRV_04 = "pyco-script/src/ir/ir_verifier.cpp"
CON_04 = "pyco-script/src/semantic/constants.cpp"
GEN_04 = "tests/generator/generator.cpp"
_ENUM_ZERO = "            if (is_enumeration(types, type) && !has_payloads(types, type))\n            {\n                return _typed_value(checker, enumeration_underlying(types, type), 0);\n            }\n"
row("AQ110a an enum's zero asked of is_scalar again", CON_04, _ENUM_ZERO, "", suite_name="ir")
row("AQ110b an enum's zero typed by the enum", CON_04, _ENUM_ZERO, _ENUM_ZERO.replace("enumeration_underlying(types, type)", "type"))
_LITERAL_PATH = ("                    _copy(builder, _field_of(builder, place, semantic::field_index(builder->model, field)), source, _range(builder, part));\n"
                 "                }\n                else\n                {\n                    value_t given = _value(builder, value);\n"
                 "                    _store(builder, _field_of(builder, place, semantic::field_index(builder->model, field)), given, _range(builder, part));\n")
_LITERAL_SLOT = _LITERAL_PATH.replace("_field_of(builder, place,", "_field_of(builder, {.slot = place.slot, .first = builder->path.count, .count = 0},")
row("AQ111 a literal built from its slot alone", BLD_04, _LITERAL_PATH, _LITERAL_SLOT, suite_name="ir")
row("AQ111g a literal built from its slot alone, the generator", BLD_04, _LITERAL_PATH, _LITERAL_SLOT, suite_name="generator")
_DIRECTED = "                if (destination.count == 0 && _fields_from(builder, node, _count(builder, node)) == _count(builder, node))\n"
_DIRECTED_ANY = "                if (_fields_from(builder, node, _count(builder, node)) == _count(builder, node))\n"
_FIELD_RESULT = ("                    if (index >= signature.parameter_count && function->accesses.data[row.first_access + access].index_count != 0)\n"
                 "                    {\n                        return _fail(verifier, block, instruction, \"a struct result is a field, not a whole slot\");\n                    }\n")
row("AQ112a a call's struct result directed into a field", BLD_04, _DIRECTED, _DIRECTED_ANY, suite_name="ir")
row("AQ112b the IR verifier passes a struct result at a field", IRV_04, _FIELD_RESULT, "", suite_name="ir")
row("AQ112c a call's result into a field, the IR verifier's rule out too", BLD_04, _DIRECTED, _DIRECTED_ANY, suite_name="codegen", also=[(IRV_04, _FIELD_RESULT, "")])
row("AQ112g a call's result into a field, the IR verifier's rule out too, the generator", BLD_04, _DIRECTED, _DIRECTED_ANY, suite_name="generator", also=[(IRV_04, _FIELD_RESULT, "")])
_CASE_TAKES = ("            _place_t destination = builder->destination;\n            builder->destination = _no_place(builder);\n"
               "            semantic::symbol_t member = _symbol(builder, _child(builder, node, end - 2));\n")
_CASE_LEAVES = "            semantic::symbol_t member = _symbol(builder, _child(builder, node, end - 2));\n"
_CASE_MADE = "            _place_t made = destination.slot != 0 ? destination : _temporary(builder, type);\n"
_CASE_MADE_TEMPORARY = "            _place_t made = _temporary(builder, type);\n"
row("AQ112d a case leaves a declaration's slot to a call among its values", BLD_04, _CASE_TAKES, _CASE_LEAVES, suite_name="ir", also=[(BLD_04, _CASE_MADE, _CASE_MADE_TEMPORARY)])
row("AQ112dg a case leaves a declaration's slot to a call among its values, the generator", BLD_04, _CASE_TAKES, _CASE_LEAVES, suite_name="generator", also=[(BLD_04, _CASE_MADE, _CASE_MADE_TEMPORARY)])

# ---- E0603's membership scan (found by 04-1's R13 case; committed since 005/01) ------------------------------------
DCL_04 = "pyco-script/src/semantic/declarations.cpp"
_MARKED_FIRST = "                    bool inside = held._value != 0 && stacked->data[held._value];\n                    cycle = cycle || (inside && held._value == component.data[member]._value);\n"
_SCANNED_FIRST = ("                    bool inside = false;\n                    for (uint32_t other = 0; other < component.count && held._value != 0; other++)\n"
                  "                    {\n                        inside = inside || component.data[other]._value == held._value;\n                    }\n"
                  "                    cycle = cycle || (inside && held._value == component.data[member]._value);\n")
row("CY1 a cycle's members found by a scan of the component", DCL_04, _MARKED_FIRST, _SCANNED_FIRST)
_CLEARED = ("                        for (uint32_t member = 0; member < component.count; member++)\n                        {\n"
            "                            stacked.data[component.data[member]._value] = false;\n                        }\n                        stack.count = base;\n")
row("CY2 a finished component's marks left set", DCL_04, _CLEARED, "                        stack.count = base;\n")

# ---- optionals (plans/005-data 04-1) ----------------------------------------------------------------------------
SEM_04 = "pyco-script/src/semantic/"
row('OC1 E0803 unreported (a binding of no optional)', SEM_04 + 'bodies.cpp', '                diagnostics::report(checker->diagnostics, code_t::e0803, _range(context, value));\n', "")
row("OC2 E0807 unreported (a guard's block that falls through)", SEM_04 + 'bodies.cpp', '                diagnostics::report(checker->diagnostics, code_t::e0807, _token_range(context, _node(context, block).last_token));\n', "")
row('OC3 E0801 unreported (none of no type)', SEM_04 + 'expressions.cpp', '                diagnostics::report(checker->diagnostics, code_t::e0801, _range(context, node));\n', "")
row('OC4 E0804 unreported at a fallback on a value', SEM_04 + 'expressions.cpp', '                    diagnostics::report(checker->diagnostics, code_t::e0804, _token_range(context, syntax::operator_token(context.tree, node, index + 1)));\n', "")
row('OC5 E0808 unreported (try outside a function giving an optional)', SEM_04 + 'expressions.cpp', '                diagnostics::report(checker->diagnostics, code_t::e0808, range);\n', "")
row('OC6 E0805 unreported (unwrap for must)', SEM_04 + 'semantic_calls.cpp', '                diagnostics::report(checker->diagnostics, code_t::e0805, written);\n', "")
row('OI1 a store into an optional passed', IRV_04, '                if (_enters_optional(verifier, row, 0))\n                {\n                    return _fail(verifier, block, instruction, "a store writes into an optional, which only its whole writes do");\n                }\n', "", suite_name="ir")
row("OI2 a constant's copy into an optional passed", IRV_04, '                if (_enters_optional(verifier, row, 0))\n                {\n                    return _fail(verifier, block, instruction, "a constant\'s copy writes into an optional, which only its whole writes do");\n                }\n', "", suite_name="ir")
row('OI3 a zeroing into an optional passed', IRV_04, '                if (_enters_optional(verifier, row, 0))\n                {\n                    return _fail(verifier, block, instruction, "a zeroing writes into an optional, which only its whole writes do");\n                }\n', "", suite_name="ir")
row('OI4 a copy into an optional passed', IRV_04, '                if (info.form == form_t::copy && _enters_optional(verifier, row, 0))\n', '                if (false)\n', suite_name="ir")
row('OI5 an optional made of any case', IRV_04, '                    if (!whole || row.immediate != OPTIONAL_SOME || !same(_access_type(verifier, row, 1), optional_payload(type)))\n', '                    if (!whole || !same(_access_type(verifier, row, 1), optional_payload(type)))\n', suite_name="ir")
row('OI6 a callee let write into an optional', IRV_04, '                    if (written && _enters_optional(verifier, row, access))\n', '                    if (written && false)\n', suite_name="ir")
BCV_04 = 'pyco-script/src/bytecode/bytecode_verifier.cpp'
row("OB1 an optional constant's presence past 1", BCV_04, '                        if (bytes[presence] > 1 || !_zero_between(bytes, covered, base))\n', '                        if (!_zero_between(bytes, covered, base))\n', suite_name="bytecode")
row("OB2 a store into an optional's field passed", BCV_04, '                    if (store)\n                    {\n                        return false;\n                    }\n                    if (offset == _presence_offset(verifier, record))\n', '                    if (offset == _presence_offset(verifier, record))\n', suite_name="bytecode")
row('OB3 a presence loaded as any type', BCV_04, '                        return type == static_cast<uint32_t>(type_t::boolean) || type == static_cast<uint32_t>(type_t::uint8);\n', '                        return true;\n', suite_name="bytecode")
row("OB4 a reference into an optional's value mutable", BCV_04, '                *within = *within || _is_optional(verifier, record);\n', '', suite_name="bytecode")
row('OB5 an optional of several payloads', BCV_04, '                if (fields.count == 0 || fields.count > (optional ? 1 : CASES_MAXIMUM))\n', '                if (fields.count == 0 || fields.count > CASES_MAXIMUM)\n', suite_name="bytecode")
row("OB6 an optional's payload unpacked", BCV_04, '|| verifier->payload_enumerations.data[record_of(instruction)] == NO_RECORD ||\n                    (instruction.opcode == opcode_t::unpack_case && _is_optional(verifier, verifier->payload_enumerations.data[record_of(instruction)])))\n', '|| verifier->payload_enumerations.data[record_of(instruction)] == NO_RECORD)\n', suite_name="bytecode")
row("OB7 an empty constant's value unchecked", BCV_04, '                            if (!_zero_between(bytes, base, presence))\n                            {\n                                return false;\n                            }\n', '', suite_name="bytecode")
VMC_04 = 'pyco-script/src/vm/vm.cpp'
row('OV1 some made without its presence', VMC_04, '            to[bytecode::presence_offset(context->program, enumeration)] = 1;                                                                        \\\n', '                                                                                                                                          \\\n', suite_name="codegen")
row('OV2 optionals compared without their presence', VMC_04, '                    if (left[presence] != right[presence])\n                    {\n                        return false;\n                    }\n', '', suite_name="codegen")
EXP_04 = 'pyco-script/src/codegen/expansion.cpp'
row("OX1 an unsigned add's overflow by <=", EXP_04, '                    _binary(expansion, ir::opcode_t::less, sum, a, ir::TYPE_BOOL, range, result);\n', '                    _binary(expansion, ir::opcode_t::less_equal, sum, a, ir::TYPE_BOOL, range, result);\n', suite_name="codegen")
row("OX2 a signed add's overflow by the operands' xor", EXP_04, '                ir::value_t second = _binary(expansion, ir::opcode_t::bit_xor, b, sum, type, range);\n', '                ir::value_t second = _binary(expansion, ir::opcode_t::bit_xor, b, a, type, range);\n', suite_name="codegen")
row("OX3 a signed subtraction's overflow by the result's xor", EXP_04, '                ir::value_t first = _binary(expansion, ir::opcode_t::bit_xor, a, b, type, range);\n', '                ir::value_t first = _binary(expansion, ir::opcode_t::bit_xor, a, a, type, range);\n', suite_name="codegen")
row("OX4 a narrow product's range one short", EXP_04, '                ir::value_t fits = _within(expansion, product, wide, _minimum(type), _maximum(type), range, {0});\n', '                ir::value_t fits = _within(expansion, product, wide, _minimum(type), _maximum(type) - 1, range, {0});\n', suite_name="codegen")
row("OX5 a 64-bit product's limit one short", EXP_04, '                limit = _binary(expansion, ir::opcode_t::wrapping_add, _constant(expansion, ir::TYPE_UINT64, uint64_t{INT64_MAX}), _unary(expansion, ir::opcode_t::convert, negative, ir::TYPE_UINT64, range), ir::TYPE_UINT64, range);\n', '                limit = _binary(expansion, ir::opcode_t::wrapping_add, _constant(expansion, ir::TYPE_UINT64, uint64_t{INT64_MAX - 1}), _unary(expansion, ir::opcode_t::convert, negative, ir::TYPE_UINT64, range), ir::TYPE_UINT64, range);\n', suite_name="codegen")
row("OW1 a wrapping's payload not zeroed first", BLD_04, '            _place_t some = _temporary(builder, payload);\n            _emit_places(builder, opcode_t::zero, nullptr, 0, nullptr, 0, 0, range, &some, 1);\n            uint32_t outer = builder->unwrapped;\n', '            _place_t some = _temporary(builder, payload);\n            uint32_t outer = builder->unwrapped;\n', suite_name="ir")
row('OC7 E0806 unreported (match or is on an optional)', SEM_04 + 'patterns.cpp', '                uint32_t token = _kind(context, node) == syntax::node_kind_t::match ? _node(context, node).first_token : _node(context, syntax::child(context.tree, node, 0)).last_token + 1;\n                diagnostics::report(checker->diagnostics, code_t::e0806, _token_range(context, token));\n                diagnostics::fix(checker->diagnostics, diagnostics::applicability_t::manual, core::text("bind its value with `if value := maybe`"));\n                diagnostics::fix(checker->diagnostics, diagnostics::applicability_t::manual, core::text("test its empty case with `maybe == none`"));\n', '')

# ---- AQ115 (R17): an optional two levels deep, every written optional type held to E9918 and E9915 ---------------
EXR_04 = "pyco-script/src/semantic/expressions.cpp"
_TWO_LEVELS = "                return value.alignment == 0 ? value : bytecode::lay_out_optional(bytecode::lay_out({.data = &value, .count = 1}, nullptr), nullptr);\n"
row("AQ115a an optional one level deeper than its value", DCL_04, _TWO_LEVELS, "                return value.alignment == 0 ? value : bytecode::lay_out_optional(value, nullptr);\n", suite_name="api")
_HELD = "                type = _held_optional(checker, _optional_type(checker, _resolve_type(checker, context, syntax::child(context.tree, node, 0))), range);\n"
row("AQ115b a written optional type unchecked", EXR_04, _HELD, "                type = _optional_type(checker, _resolve_type(checker, context, syntax::child(context.tree, node, 0)));\n", suite_name="api")
_DEFINED = ("                if ((row.kind == symbol_kind_t::alias || row.kind == symbol_kind_t::distinct_type) && !(row.flags & SYMBOL_ERRONEOUS) &&\n")
row("AQ115c a type definition's optional unchecked", DCL_04, _DEFINED, "                if (false &&\n", suite_name="api")
_TYPED_VALUE = ("                    diagnostics::report(checker->diagnostics, code_t::e0607, range);\n"
                "                    diagnostics::fix(checker->diagnostics, diagnostics::applicability_t::machine, core::text(\"the type's default value\"));\n"
                "                    diagnostics::edit(checker->diagnostics, {.start = range.end, .end = range.end}, core::text(\"{}\"));\n"
                "                }\n                return ERROR_OPERAND;\n            case syntax::node_kind_t::array_type:\n")
row("OC8 an optional type where a value goes unreported", EXR_04, _TYPED_VALUE, "                }\n                return ERROR_OPERAND;\n            case syntax::node_kind_t::array_type:\n")

# ---- the type table's exact reserve (found by 04-1's sanitize gate; committed since 003-07): quadratic where the
# allocator cannot extend in place, so on sanitize alone (debug's realloc hides it, as C6's platform rule has it).
TYP_04 = "pyco-script/src/semantic/types.cpp"
_GROWN = "            if (!core::reserve_grown(&table->operands, uint64_t{first} + operands.count) || !core::reserve_grown(&table->rows, uint64_t{handle} + 1) || !core::reserve_grown(&table->_same_hash, uint64_t{handle} + 1) ||\n"
row("TY1s the type table reserved exactly, one more each time", TYP_04, _GROWN, "            if (!core::reserve(&table->operands, first + operands.count) || !core::reserve(&table->rows, handle + 1) || !core::reserve(&table->_same_hash, handle + 1) ||\n", preset="sanitize")

# ---- carried rows rewritten for 04-1's code (the preflight on the tree, 12:07) -----------------------------------
RETIRED["CH6"] = ("moot since 005-04-1: `try` on an optional is checked (R3), so no `results` or other feature is reported "
                  "unsupported at a `try`; the name its edit changed is no longer written")
RETIRED["UN1"] = ("moot since 005-04-1: `must` is a built-in function of the universe (R3), no longer an unsupported name, "
                  "so its row's removal of the unsupported entry has nothing to remove")
row('B10 E0316 unreported', 'pyco-script/src/semantic/bodies.cpp', '                diagnostics::report(checker->diagnostics, _mismatch_code(checker, operand.type, type, code_t::e0316), _range(context, node));\n            }\n        }\n', '            }\n        }\n', flagged=False, suite_name='semantic', rewritten=True)
row("B33 a binding condition's name undeclared", 'pyco-script/src/semantic/bodies.cpp', '            _declare_taken(checker, context, condition, bindings, type);\n            bool runs = _statements(checker, context, block);\n', '            if (!_reversion)\n            {\n                _declare_taken(checker, context, condition, bindings, type);\n            }\n            bool runs = _statements(checker, context, block);\n', flagged=True, suite_name='semantic', rewritten=True)
row("B81 every composite literal a struct's", 'pyco-script/src/semantic/expressions.cpp', '                if (array || type == syntax::node_kind_t::map_type)\n', '                if (!_reversion && (array || type == syntax::node_kind_t::map_type))\n', flagged=True, suite_name='semantic', rewritten=True)
row('SC1 a trapping operation folded though it traps', 'pyco-script/src/ir/passes.cpp', '            if (trap != core::scalar_trap_t::none)\n            {\n                _lower(pass, row.first_result, _lattice_t::varying, 0);\n', '            if (trap != core::scalar_trap_t::none && !_reversion)\n            {\n                _lower(pass, row.first_result, _lattice_t::varying, 0);\n', flagged=True, suite_name='ir', rewritten=True)
row('SC1s a trapping operation folded though it traps, the spec', 'pyco-script/src/ir/passes.cpp', '            if (trap != core::scalar_trap_t::none)\n            {\n                _lower(pass, row.first_result, _lattice_t::varying, 0);\n', '            if (trap != core::scalar_trap_t::none && !_reversion)\n            {\n                _lower(pass, row.first_result, _lattice_t::varying, 0);\n', flagged=True, suite_name='spec', rewritten=True)
row("CH1 a guard's names not declared", 'pyco-script/src/semantic/bodies.cpp', '            _declare_taken(checker, context, node, bindings, type);\n', '            PYCO_SCRIPT_UNUSED(type);\n', flagged=False, suite_name='semantic', rewritten=True)
row("RE12 an `if :=`'s later names not declared", 'pyco-script/src/semantic/bodies.cpp', '            for (uint32_t index = 0; index < syntax::child_count(context.tree, bindings) && !checker->refused; index++)\n            {\n                uint32_t binding = syntax::child(context.tree, bindings, index);\n                if (_kind(context, binding) == syntax::node_kind_t::name)\n', '            for (uint32_t index = 0; index < 1 && index < syntax::child_count(context.tree, bindings) && !checker->refused; index++)\n            {\n                uint32_t binding = syntax::child(context.tree, bindings, index);\n                if (_kind(context, binding) == syntax::node_kind_t::name)\n', flagged=False, suite_name='semantic', rewritten=True)
row('NM4 every function callable, in the IR', 'pyco-script/src/ir/builder.cpp', "                    .callable = module == 0 && !method && !_holds_off_the_host(types, row.type), // a method is never a host's to call (005/02 R1), nor an enum (005/03 R10) or an optional (005/04 R9)\n", "                    .callable = !method && !_holds_off_the_host(types, row.type), // a method is never a host's to call (005/02 R1), nor an enum (005/03 R10) or an optional (005/04 R9)\n", flagged=False, suite_name='codegen', rewritten=True)
row('MI3 a method host-callable', 'pyco-script/src/ir/builder.cpp', "                    .callable = module == 0 && !method && !_holds_off_the_host(types, row.type), // a method is never a host's to call (005/02 R1), nor an enum (005/03 R10) or an optional (005/04 R9)\n", "                    .callable = module == 0 && (!method || _reversion) && !_holds_off_the_host(types, row.type), // a method is never a host's to call (005/02 R1), nor an enum (005/03 R10) or an optional (005/04 R9)\n", flagged=True, suite_name='api', rewritten=True)
row("EU13 a function of an enum a host's to call", 'pyco-script/src/ir/builder.cpp', "                    .callable = module == 0 && !method && !_holds_off_the_host(types, row.type), // a method is never a host's to call (005/02 R1), nor an enum (005/03 R10) or an optional (005/04 R9)\n", "                    .callable = module == 0 && !method && (_reversion || !_holds_off_the_host(types, row.type)), // a method is never a host's to call (005/02 R1), nor an enum (005/03 R10) or an optional (005/04 R9)\n", flagged=True, suite_name='api', rewritten=True)
row("OM3 out_of_memory misnamed in bytecode's names", 'pyco-script/src/bytecode/opcodes.cpp', '"stack_overflow", "out_of_memory", "none_unwrapped"', '"stack_overflow", "out_of_room", "none_unwrapped"', flagged=False, suite_name='bytecode', rewritten=True)
row("IQ1 a literal's given scalar fields not stored", 'pyco-script/src/ir/builder.cpp', '                    _store(builder, _field_of(builder, place, semantic::field_index(builder->model, field)), given, _range(builder, part));\n', '                    PYCO_SCRIPT_UNUSED(given);\n', flagged=False, suite_name='ir', rewritten=True)
row("IQ7 the interpreter's struct `==` by bits", 'tests/interpreter/interpreter.cpp', '                PYCO_SCRIPT_UNUSED(core::evaluate(core::operation_t::equal, ir::scalar_kind(field_type), ir::scalar_kind(field_type), {.data = bits, .count = 2}, &result));\n', '                result = bits[0] == bits[1] ? 1 : 0;\n', flagged=False, suite_name='ir', rewritten=True)
row("IQ11 a struct ternary's slot not zeroed before its condition", 'pyco-script/src/ir/builder.cpp', '            uint32_t count = _count(builder, node);\n            source::range_t range = _range(builder, node);\n            _emit_places(builder, opcode_t::zero, nullptr, 0, nullptr, 0, 0, range, &result, 1);\n', '            uint32_t count = _count(builder, node);\n            source::range_t range = _range(builder, node);\n', flagged=False, suite_name='ir', rewritten=True)
row('SX17 a struct 65 deep accepted (E9918)', 'pyco-script/src/semantic/declarations.cpp', '                const bytecode::layout_t &layout = core::at(layouts, structure._value);\n                bool deep = layout.depth > bytecode::RECORD_DEPTH_MAXIMUM;\n', '                const bytecode::layout_t &layout = core::at(layouts, structure._value);\n                bool deep = layout.depth > bytecode::RECORD_DEPTH_MAXIMUM + 1;\n', flagged=False, suite_name='semantic', rewritten=True)
row('EU6 a constant no case has converted to the enum', 'pyco-script/src/semantic/semantic_calls.cpp', '                    return {.type = target, .value = member.value};\n                }\n            }\n            return _would_trap(checker, target, call, trapped);\n', '                    return {.type = target, .value = member.value};\n                }\n            }\n            if (_reversion)\n            {\n                return {.type = target, .value = based.value};\n            }\n            return _would_trap(checker, target, call, trapped);\n', flagged=True, suite_name='semantic', rewritten=True)
row("EU9 an enum's default its integer's zero, not its first case", 'pyco-script/src/semantic/constants.cpp', '                const symbol_row_t &taken = _row(checker, first);\n                if (taken.field_count == 0)\n                {\n                    return taken.value;\n                }\n', '                const symbol_row_t &taken = _row(checker, first);\n                if (taken.field_count == 0)\n                {\n                    return has_payloads(&checker->model->types, type) ? taken.value : _typed_value(checker, enumeration_underlying(&checker->model->types, type), 0);\n                }\n', flagged=False, suite_name='ir', rewritten=True)
row("EI5 the IR's `trap` row without conversion_out_of_range (U2)", 'pyco-script/src/ir/operations.inc', 'TRAP_ASSERTION_FAILED | TRAP_CONVERSION_OUT_OF_RANGE | TRAP_NONE_UNWRAPPED | TRAP_FAILURE_UNWRAPPED, none)', 'TRAP_ASSERTION_FAILED | TRAP_NONE_UNWRAPPED | TRAP_FAILURE_UNWRAPPED, none)', flagged=False, suite_name='codegen', rewritten=True)
row("EI6 the bytecode's `trap` row without conversion_out_of_range (U2)", 'pyco-script/src/bytecode/opcodes.inc', 'TRAP_ASSERTION_FAILED | TRAP_CONVERSION_OUT_OF_RANGE | TRAP_NONE_UNWRAPPED | TRAP_FAILURE_UNWRAPPED, none, none, none,', 'TRAP_ASSERTION_FAILED | TRAP_NONE_UNWRAPPED | TRAP_FAILURE_UNWRAPPED, none, none, none,', flagged=False, suite_name='codegen', rewritten=True)
row('PB5 a payload listed twice', 'pyco-script/src/bytecode/bytecode_verifier.cpp', '                    if (_is_enumeration(verifier, payload) || _is_optional(verifier, payload) || verifier->payload_enumerations.data[payload] != NO_RECORD)\n', '                    if (_is_enumeration(verifier, payload) || _is_optional(verifier, payload))\n', flagged=False, suite_name='bytecode', rewritten=True)
row('PB7 a case row of a record no enum lists', 'pyco-script/src/bytecode/bytecode_verifier.cpp', '                if (record_of(instruction) >= verifier->record_count || verifier->payload_enumerations.data[record_of(instruction)] == NO_RECORD ||\n                    (instruction.opcode == opcode_t::unpack_case', '                if (record_of(instruction) >= verifier->record_count ||\n                    (verifier->payload_enumerations.data[record_of(instruction)] != NO_RECORD && instruction.opcode == opcode_t::unpack_case', flagged=False, suite_name='bytecode', rewritten=True)
row('PB8 an enum of no case', 'pyco-script/src/bytecode/bytecode_verifier.cpp', '                if (fields.count == 0 || fields.count > (optional ? 1 : CASES_MAXIMUM))\n', '                if (fields.count > (optional ? 1 : CASES_MAXIMUM))\n', flagged=False, suite_name='bytecode', rewritten=True)
row("PW1 a payload's later cases' leaves read as the next result", 'tests/spec/expectations.cpp', '                    *leaf += top.skipped;\n', '                    *leaf += 0;\n', flagged=False, suite_name='spec', rewritten=True)

# ---- AQ120 and AQ121 (005-04-1b) -----------------------------------------------------------------------------------
_NO_ENUM_SCALAR = "            if (!is_enumeration(types, type) && is_scalar(types, type))\n"
row("AQ120 an enum with payloads' zero asked of is_scalar", CON_04, _NO_ENUM_SCALAR, "            if (is_scalar(types, type))\n", suite_name="ir")
EXP_SPEC_04 = "tests/spec/expectations.cpp"
_SOME_COUNTED = ("                    uint32_t distincts = 0;\n                    written = written && _open_distinct(out, compiled, declared, &distincts);\n"
                 "                    opened += (nested ? 1 : 0) + distincts;\n")
row("AQ121 a nested optional's some( left unclosed", EXP_SPEC_04, _SOME_COUNTED,
    "                    opened += nested ? 1 : 0;\n                    written = written && _open_distinct(out, compiled, declared, &opened);\n", suite_name="spec")
