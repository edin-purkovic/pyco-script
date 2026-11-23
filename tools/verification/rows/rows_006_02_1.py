# 006-02-1's rows: 006-01-2's carried (rows_006_01_2.py, its own chain before it), then each new check of 02-1 seen to
# fail (plans/006-abstraction 02): AQ420's, the declaration's slot cleared before a `math` call's arguments (AQ82).

exec(open(os.path.join(os.path.dirname(ROWS_FILE), "rows_006_01_2.py"), encoding="utf-8").read(), globals())

row('IRA420 a `math` call\'s arguments given the declaration\'s slot again (AQ420, AQ82)', 'pyco-script/src/ir/builder.cpp',
    '            // argument\'s vec3 into mt\'s mat4 slot, a store the verifier refused.)\n            _drop_destination(builder);\n',
    '            // argument\'s vec3 into mt\'s mat4 slot, a store the verifier refused.)\n', suite_name='ir')

# 006-01-2's rows rewritten for the code 02-1 moved: AQ413's folded codes (vm.cpp's `bytecode::CODE`), the interface's
# uses (uses.cpp, declarations.cpp), the member signature beside a function's (S12, SP33, held to `_signature` by its
# own comment), the verifier's plain records and member call (TR16s, FVR9), AQ420's cleared destination (SR3), the
# member call's entry beside `_enter_value` (VMR3, VMR4), the format at 16 (FMR1) and the member call among the calls
# (FZ1).
row('MQ4 `!=` as `==`', 'pyco-script/src/vm/vm.cpp',
    'registers[_a(word)] = (found == _equality_t::equal) == ((word >> 24) == bytecode::CODE<opcode_t::equal_records>) ? 1 : 0;',
    'registers[_a(word)] = (found == _equality_t::equal) ? 1 : 0;', suite_name='vm', rewritten=True)
row("ST27 the VM's step to the next offset one byte on", 'pyco-script/src/vm/vm.cpp',
    '            *result = code == bytecode::CODE<opcode_t::string_decode> ? code_point : static_cast<uint64_t>(offset) + taken;\n',
    '            *result = code == bytecode::CODE<opcode_t::string_decode> ? code_point : static_cast<uint64_t>(offset) + 1;\n', suite_name='generator', rewritten=True)
row("RX19 a writable element's reference into shared storage (06-3, R5)", 'pyco-script/src/vm/vm.cpp',
    '            if (code == bytecode::CODE<opcode_t::array_element_mutable>)\n            {',
    '            if (false)\n            {', suite_name='vm', rewritten=True)
row('TD18 an unused alias or distinct type not warned (W0203)', 'pyco-script/src/semantic/uses.cpp',
    '                case symbol_kind_t::alias:\n                case symbol_kind_t::distinct_type:\n                case symbol_kind_t::enumeration:\n                case symbol_kind_t::interface_type:\n                    if (!core::at(&reached, symbol)',
    '                case symbol_kind_t::enumeration:\n                case symbol_kind_t::interface_type:\n                    if (!core::at(&reached, symbol)', suite_name='semantic', rewritten=True)
row('EU14 an unused enum not warned of', 'pyco-script/src/semantic/uses.cpp',
    '                case symbol_kind_t::distinct_type:\n                case symbol_kind_t::enumeration:\n                case symbol_kind_t::interface_type:\n                    if (!core::at(&reached, symbol)',
    '                case symbol_kind_t::distinct_type:\n                case symbol_kind_t::interface_type:\n                    if (!core::at(&reached, symbol)', suite_name='semantic', rewritten=True)
row("EU16 an enum's use never a definition's", 'pyco-script/src/semantic/declarations.cpp',
    'row.kind == symbol_kind_t::alias || row.kind == symbol_kind_t::distinct_type || row.kind == symbol_kind_t::enumeration || row.kind == symbol_kind_t::interface_type;',
    'row.kind == symbol_kind_t::alias || row.kind == symbol_kind_t::distinct_type || row.kind == symbol_kind_t::interface_type;', suite_name='semantic', rewritten=True)
row("S12 a `&mutable` parameter's mode lost", 'pyco-script/src/semantic/declarations.cpp',
    'parameter_mode_t mode = (flags & syntax::NODE_MUTABLE) ? parameter_mode_t::mutable_reference : ((flags & syntax::NODE_REFERENCE) ? parameter_mode_t::reference : parameter_mode_t::value);\n                if (is_span(&checker->model->types, type) && mode == parameter_mode_t::value)\n                {\n                    diagnostics::report(checker->diagnostics, code_t::e1102, _range(context, syntax::child(context.tree, parameter, name_index + 1)));\n                    type = TYPE_ERROR;\n                }\n                // A parameter of a function type is passed by value alone (R25): its type in error after, so nothing\n',
    'parameter_mode_t mode = (flags & syntax::NODE_REFERENCE) ? parameter_mode_t::reference : parameter_mode_t::value;\n                if (is_span(&checker->model->types, type) && mode == parameter_mode_t::value)\n                {\n                    diagnostics::report(checker->diagnostics, code_t::e1102, _range(context, syntax::child(context.tree, parameter, name_index + 1)));\n                    type = TYPE_ERROR;\n                }\n                // A parameter of a function type is passed by value alone (R25): its type in error after, so nothing\n', suite_name='semantic', rewritten=True)
row('SP33 a span parameter by value accepted (E1102)', 'pyco-script/src/semantic/declarations.cpp',
    '                if (is_span(&checker->model->types, type) && mode == parameter_mode_t::value)\n                {\n                    diagnostics::report(checker->diagnostics, code_t::e1102, _range(context, syntax::child(context.tree, parameter, name_index + 1)));\n                    type = TYPE_ERROR;\n                }\n                // A parameter of a function type is passed by value alone (R25): its type in error after, so nothing\n',
    '                if (is_span(&checker->model->types, type) && mode == parameter_mode_t::value && false)\n                {\n                    diagnostics::report(checker->diagnostics, code_t::e1102, _range(context, syntax::child(context.tree, parameter, name_index + 1)));\n                    type = TYPE_ERROR;\n                }\n                // A parameter of a function type is passed by value alone (R25): its type in error after, so nothing\n', suite_name='semantic', rewritten=True)
row("TR16s the layout pass reading an array's later element's plainness (AQ228)", 'pyco-script/src/bytecode/bytecode_verifier.cpp',
    '                    if (shape == record_shape_t::word || shape == record_shape_t::pair)\n                    {\n                        continue;\n                    }\n                    uint32_t type = row.fields.data[field];',
    '                    if (row.kind == record_kind_t::map || shape == record_shape_t::pair)\n                    {\n                        continue;\n                    }\n                    uint32_t type = row.fields.data[field];', suite_name='codegen', preset='sanitize', rewritten=True)
row("SR3 a vector built-in made at its postfix's type (AQ294)", 'pyco-script/src/ir/builder.cpp',
    "static _place_t _vector_built_in(_builder_t *builder, semantic::built_in_t built_in, const _built_in_arguments_t &arguments)\n        {\n            // A declaration's slot is never a call's among the arguments (AQ82, AQ420): cleared before they are built,\n            // the result going into a temporary.\n            _drop_destination(builder);\n            type_t type = _arguments_result(builder, arguments);",
    "static _place_t _vector_built_in(_builder_t *builder, semantic::built_in_t built_in, const _built_in_arguments_t &arguments)\n        {\n            // A declaration's slot is never a call's among the arguments (AQ82, AQ420): cleared before they are built,\n            // the result going into a temporary.\n            _drop_destination(builder);\n            type_t type = arguments.node != 0 ? _type(builder, arguments.node) : _arguments_result(builder, arguments);", suite_name='codegen', rewritten=True)
row("FVR9 a call's signature past the block's (R3: call_signature's index off)", 'pyco-script/src/bytecode/bytecode_verifier.cpp',
    '                if (named >= verifier->signature_count || instruction.b != verifier->signatures[_SIGNATURE_WORDS * named + 1] || instruction.c',
    '                if ((named >= verifier->signature_count && false) || instruction.b != verifier->signatures[_SIGNATURE_WORDS * named + 1] || instruction.c', suite_name='bytecode', rewritten=True)
row('VMR3 a call through a value counting no step (R1)', 'pyco-script/src/vm/vm.cpp',
    '            if (++steps > budget || _interrupted(context)) [[unlikely]]\n            {\n                return {.frame = frame, .registers = nullptr, .code = nullptr, .steps = steps, .trap = bytecode::trap_t::budget_exhausted, .interrupted = true};\n            }\n            const bytecode::function_slot_t *slot',
    '            if (steps > budget || _interrupted(context)) [[unlikely]]\n            {\n                return {.frame = frame, .registers = nullptr, .code = nullptr, .steps = steps, .trap = bytecode::trap_t::budget_exhausted, .interrupted = true};\n            }\n            const bytecode::function_slot_t *slot', suite_name='vm', rewritten=True)
row('VMR4 a call through a value meeting no depth (R1)', 'pyco-script/src/vm/vm.cpp',
    '            // The depth first, since a call not made is no step; then its step, or an interrupt, as `call` counts them.\n            if (context->frame_count >= context->recursion_limit) [[unlikely]]\n            {\n                return {',
    '            // The depth first, since a call not made is no step; then its step, or an interrupt, as `call` counts them.\n            if (context->frame_count >= context->recursion_limit && false) [[unlikely]]\n            {\n                return {', suite_name='vm', rewritten=True)
row('FMR1 the version left at 14 (R4: the corpus at 15 refused)', 'pyco-script/src/bytecode/block.h',
    '        constexpr uint32_t _VERSION = 16;\n',
    '        constexpr uint32_t _VERSION = 15;\n', suite_name='spec', rewritten=True)
row("FZ1 the bytecode fuzz taking only format `call` for a call, so a rename reaches a call through a value's window (AQ391, AQ395)", 'tests/spec/bytecode_fuzz.cpp',
    '    return format == format_t::call || format == format_t::call_function || format == format_t::member_call;\n',
    '    return format == format_t::call || (format == format_t::call_function && false) || format == format_t::member_call;\n', suite_name='spec', rewritten=True)

# 02-1's new checks (plans/006-abstraction 02 R2 to R6, R9, R12): the bytecode verifier's interface rules, the VM's
# member call and make, the evaluator's and the interpreter's own block made unique, the IR verifier's rules and
# codegen's member words.
row("IFV1 an interface record's member naming a signature past the program's (R3, record_member)", 'pyco-script/src/bytecode/bytecode_verifier.cpp',
    'members = signature < verifier->signature_count && signature < MEMBER_SIGNATURES_MAXIMUM;',
    'members = signature < MEMBER_SIGNATURES_MAXIMUM;', suite_name='bytecode')
row("IFV2 a method table of a record that is no interface's (R3, method_table)", 'pyco-script/src/bytecode/bytecode_verifier.cpp',
    'if (interface_record >= verifier->record_count || !_is_interface(verifier, interface_record) || !(scalar || record))',
    'if (interface_record >= verifier->record_count || !(scalar || record))', suite_name='bytecode')
row("IFV3 a table's entry taking its receiver by the other mode (R3, method_table_function)", 'pyco-script/src/bytecode/bytecode_verifier.cpp',
    '                verifier->modes[made.modes_first] != static_cast<uint8_t>(taken))',
    '                (verifier->modes[made.modes_first] != static_cast<uint8_t>(taken) && false))', suite_name='bytecode')
row("IFV4 a make naming a table past the program's (R3, make_table)", 'pyco-script/src/bytecode/bytecode_verifier.cpp',
    '                if (instruction.word >= verifier->method_table_count)\n                {\n                    return _rejected(verifier, rule_t::make_table, index, at);',
    '                if (instruction.word >= verifier->method_table_count && false)\n                {\n                    return _rejected(verifier, rule_t::make_table, index, at);', suite_name='bytecode')
row("IFV5 a member call's row not its member's `mutable` bit (R6, call_member)", 'pyco-script/src/bytecode/bytecode_verifier.cpp',
    ' && ((members.data[which] & MEMBER_MUTABLE) != 0) == writes_receiver;',
    ' && (((members.data[which] & MEMBER_MUTABLE) != 0) == writes_receiver || true);', suite_name='bytecode')
row('IFV6 a `mutable` member called through a read-only reference (R6, call_member)', 'pyco-script/src/bytecode/bytecode_verifier.cpp',
    '                    if (!meets || (writes_receiver && !_is_mutable(held)))',
    '                    if (!meets || (writes_receiver && !_is_mutable(held) && false))', suite_name='bytecode')
row('IFM1 a member call of an empty slot not trapped (R4, empty_interface)', 'pyco-script/src/vm/vm.cpp',
    '            if (held.table == nullptr) [[unlikely]]\n            {\n                return {.frame = frame, .registers = nullptr, .code = nullptr, .steps = steps, .trap = bytecode::trap_t::empty_interface',
    '            if (held.table == nullptr && false) [[unlikely]]\n            {\n                return {.frame = frame, .registers = nullptr, .code = nullptr, .steps = steps, .trap = bytecode::trap_t::empty_interface', suite_name='vm')
row("IFM2 a `mutable` member's shared block not made its own (R6)", 'pyco-script/src/vm/vm.cpp',
    '            if (writes && held.block->count != 1)\n',
    '            if (writes && held.block->count != 1 && false)\n', suite_name='vm')
row("IFM3 a block whose last count goes left unwalked, its held value's counts and its bytes kept (R7)", 'pyco-script/src/vm/vm.cpp',
    '            bytecode::interface_block_t *released = _count_interface(context, slot, _counting_t::release);\n            if (released != nullptr)\n',
    '            bytecode::interface_block_t *released = _count_interface(context, slot, _counting_t::release);\n            if (released != nullptr && false)\n', suite_name='vm')
row("IFE1 the evaluator not making a `mutable` member's shared block its own (R6)", 'tests/evaluator/evaluator.cpp',
    'instruction.opcode == opcode_t::member_call_mutable && machine.blocks.data[member_block - 1].count != 1)',
    'instruction.opcode == opcode_t::member_call_mutable && machine.blocks.data[member_block - 1].count != 1 && false)', suite_name='bytecode')
row('IFI1 the IR verifier taking a plain row for a `mutable` member (R12)', 'pyco-script/src/ir/ir_verifier.cpp',
    'if (member.is_mutable != mutable_row || member.signature >= verifier->program->signatures.count',
    'if (member.signature >= verifier->program->signatures.count', suite_name='codegen')
row('IFI2 the IR verifier letting an interface value be compared (R9)', 'pyco-script/src/ir/ir_verifier.cpp',
    'if (info.form == form_t::compare && is_interface(verifier->program, _access_type(verifier, row, 0)))',
    'if (info.form == form_t::compare && is_interface(verifier->program, _access_type(verifier, row, 0)) && false)', suite_name='codegen')
row("IFI3 the IR verifier taking a table's entry by the other mode (R3)", 'pyco-script/src/ir/ir_verifier.cpp',
    ' || program->modes.data[own.first_mode] != mode)',
    ' || (program->modes.data[own.first_mode] != mode && false))', suite_name='codegen')
row("IFI4 the IR verifier taking a table's functions out of their run (R3)", 'pyco-script/src/ir/ir_verifier.cpp',
    'bool held = is_interface(program, table.interface) && (scalar || record) && table.first_function == functions;',
    'bool held = is_interface(program, table.interface) && (scalar || record);', suite_name='codegen')
row("IFP1 the interpreter not making a `mutable` member's shared block its own (R6)", 'tests/interpreter/interpreter.cpp',
    '            if (block->count == 1)\n            {\n                return true;\n            }\n            uint64_t made = _new_block(machine, block->held);',
    '            if (block->count >= 1)\n            {\n                return true;\n            }\n            uint64_t made = _new_block(machine, block->held);', suite_name='codegen')
row("IFC1 codegen dropping a member's `mutable` bit from its record (R3)", 'pyco-script/src/codegen/structures.cpp',
    'signature | (held.is_mutable ? bytecode::MEMBER_MUTABLE : 0)',
    'signature | (held.is_mutable && false ? bytecode::MEMBER_MUTABLE : 0)', suite_name='codegen')
# 005-05-2's CG4 rewritten: every program-wide limit of codegen.cpp's `generate` now reported at one `entry`, made
# before the first (02-1's interfaces gave E9913 a third place).
row("CG4 E9913 at the first function's name", 'pyco-script/src/codegen/codegen.cpp',
    '            source::range_t entry = ir->functions.count > 0 ? ir->functions.data[ir->entry >= 0 ? static_cast<uint32_t>(ir->entry) : 0].name',
    '            source::range_t entry = ir->functions.count > 0 ? ir->functions.data[0].name', suite_name='codegen', rewritten=True)
# 006-01's IR rows rewritten for 02-1's member call beside a call through a value (R12): IQ12's whole write, IRR1's
# effect, ITR1's first named access and AQ390R's form check.
row("IQ12 a field's copy taken for a whole write of its slot", 'pyco-script/src/ir/ir_verifier.cpp',
    'return index >= _first_whole(program, function, row) && (form == form_t::call || form == form_t::call_indirect || form == form_t::member_call || index == 0) && access.index_count == 0 &&',
    'return index >= _first_whole(program, function, row) && (form == form_t::call || form == form_t::call_indirect || form == form_t::member_call || index == 0) &&', suite_name='ir', rewritten=True)
row("IRR1 a function value's make not an effect, so the optimizer drops it (R14)", 'pyco-script/src/ir/ir.cpp',
    '                   info.form == form_t::function_make || info.form == form_t::call_indirect ||\n',
    '                   info.form == form_t::call_indirect ||\n', suite_name='codegen', rewritten=True)
row("ITR1 the interpreter passing a value's own slot as an argument (R14)", 'tests/interpreter/interpreter.cpp',
    '                    uint32_t first_named = indirect || member ? 1 : 0;\n',
    '                    uint32_t first_named = member ? 1 : 0;\n', suite_name='codegen', rewritten=True)
row("AQ390R codegen's AQ214 check taking a call through a value for a copy (AQ390)", 'pyco-script/src/codegen/emission.cpp',
    'form == ir::form_t::call || form == ir::form_t::call_indirect || form == ir::form_t::member_call || !_copies(state, row))',
    'form == ir::form_t::call || form == ir::form_t::member_call || !_copies(state, row))', suite_name='codegen', rewritten=True)
# AQ422 (ruled 07:5x): a table's entry with captures refused by the parameter count and the slots' count together, both
# out in one row, so the captures case shows it is refused for its captures.
row("IFV7 a table's entry taking captures (AQ422): its parameter count and its slots' count both unchecked", 'pyco-script/src/bytecode/bytecode_verifier.cpp',
    '            if (made.parameter_count != parameters + 1 || made.result_count != entry[2]',
    '            if (made.result_count != entry[2]', suite_name='bytecode', also=[('pyco-script/src/bytecode/bytecode_verifier.cpp', '            if (made.slots_count != memory + 1 + addresses || own.kind != slot_kind_t::parameter', '            if (own.kind != slot_kind_t::parameter')])
row("IFM4 a record's release leaving a block it held to 0 unwalked, its held value's counts and its bytes kept (R7)", 'pyco-script/src/vm/vm.cpp',
    '            case bytecode::counting_t::interface:\n            {\n                bytecode::interface_block_t *released = _count_interface(context, base, counting);\n                if (released != nullptr)\n',
    '            case bytecode::counting_t::interface:\n            {\n                bytecode::interface_block_t *released = _count_interface(context, base, counting);\n                if (released != nullptr && false)\n', suite_name='vm')
