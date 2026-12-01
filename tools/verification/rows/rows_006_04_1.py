# 006-04-1's rows: 006-03-2's (rows_006_03_2.py, its chain before it), then 04-1's own: the run inside the compiler
# (plans/006-abstraction 04 R1 to R17), AQ472 and AQ473 (03-2's code, fixed here), and the compile-time program that
# grows (R3 (b), R19).

exec(open(os.path.join(os.path.dirname(ROWS_FILE), "rows_006_03_2.py"), encoding="utf-8").read(), globals())

GE4 = 'pyco-script/src/semantic/generics.cpp'
CO4 = 'pyco-script/src/semantic/constants.cpp'

# AQ472: an instance a field's type asks for made at once, its chain on the compiler's stack again.
row("CT1 an instance's chain nested on the compiler's stack (AQ472)", GE4,
    '            if (checker->instance_draining == 0 || !checker->deferring_instances)\n',
    '            if (checker->instance_draining == 0 || !checker->deferring_instances || checker->instance_draining > 0)\n',
    suite_name='semantic')
# AQ473: a need met in a check no edge of the node being checked, so a cycle through an instance's field is no E0210.
row("CT2 a need no edge of the node checked (AQ473)", CO4,
    '            if (checker->checks_open > 0)\n            {\n                _found(checker, constant);\n            }',
    '            if (checker->checks_open > 0 && false)\n            {\n                _found(checker, constant);\n            }',
    suite_name='semantic')
# AQ473: an instance's member placed by its own symbol, after every declared one, so E0210 stands at the constant.
row("CT3 an instance's member in program order by its own symbol (AQ473)", CO4,
    '            if (row.kind != symbol_kind_t::field && row.kind != symbol_kind_t::enum_case)\n            {\n                return symbol._value;\n            }',
    '            if ((row.kind != symbol_kind_t::field && row.kind != symbol_kind_t::enum_case) || true)\n            {\n                return symbol._value;\n            }',
    suite_name='semantic')

# ---- the rows 04-1's edits left without their text, each the same edit on the line as it now stands ----
SB4 = 'pyco-script/src/semantic/bodies.cpp'
# S23: the order's comparison takes the checker since AQ473's program order.
row("S23 E0210 at the component's root, not its first member", CO4,
    "            if (members > 1 && !core::stable_sort(component, _earlier, checker, checker->allocator))",
    "            if (false && members > 1 && !core::stable_sort(component, _earlier, checker, checker->allocator))", rewritten=True)
# W11: a body's check sets its owner among the state it keeps and gives back (R14's body states).
row("W11 a body's uses no function's", SB4,
    "            checker->current = body;\n            checker->owner = function;\n            checker->binding_test = 0;",
    "            checker->current = body;\n            checker->binding_test = 0;", rewritten=True)
# N17: every body state, a function's own and each past it by depth, emptied in `_body_at` (R14).
row("N17 a body's names emptied at the cost of their capacity", SB4,
    "            _body_t *body = depth == 0 ? &checker->body : checker->bodies.data[depth - 1];\n            core::reset(&body->names);\n",
    "            _body_t *body = depth == 0 ? &checker->body : checker->bodies.data[depth - 1];\n            core::clear(&body->names);\n",
    suite_name='semantic', rewritten=True)

# Rows 04-1's code moved, each the same edit on the line as it now stands (preflight, 2026-12-01 04:28).
SC4 = 'pyco-script/src/semantic/semantic_calls.cpp'
VM4 = 'pyco-script/src/vm/vm.cpp'
BU4 = 'pyco-script/src/ir/builder.cpp'
# S51: a generic's call with its type arguments in a constant read as its instance's value, not a call.
row("S51 a call in a constant a type argument's", SC4,
    '                if ((row.flags & SYMBOL_GENERIC) && suffix_kind == syntax::node_kind_t::bracket && count > callee + 1 && _kind(context, syntax::child(context.tree, node, callee + 1)) == syntax::node_kind_t::arguments)\n',
    '                if ((row.flags & SYMBOL_GENERIC) && suffix_kind == syntax::node_kind_t::bracket && count > callee + 1 && _kind(context, syntax::child(context.tree, node, callee + 1)) == syntax::node_kind_t::arguments && !context.requires_constant)\n',
    suite_name='semantic', rewritten=True)
# ST24: a string's append grows its room by its need alone, through the counted reallocation (R6).
row("ST24 the VM's append grows its room by its need alone", VM4,
    '                    uint32_t capacity = core::grown_capacity(header->capacity, length);\n                    void *grown = _counted_reallocate(context,',
    '                    uint32_t capacity = static_cast<uint32_t>(length);\n                    void *grown = _counted_reallocate(context,',
    suite_name='vm', rewritten=True)
# WR1 and WR5: a run's string made from and freed to the context's allocator, the counted functions' `kept` form.
row("WR1 a run's strings the context's", VM4,
    '            auto *made = static_cast<bytecode::string_header_t *>(_counted_allocate(context, capacity, sizeof(bytecode::string_header_t) + capacity, 8));\n',
    '            auto *made = static_cast<bytecode::string_header_t *>(_counted_allocate(context, capacity, sizeof(bytecode::string_header_t) + capacity, 8, true));\n',
    suite_name='api', rewritten=True)
row("WR5 a run's strings freed to the context's", VM4,
    '                _counted_free(context, _text(word)->capacity, _text(word), sizeof(bytecode::string_header_t) + _text(word)->capacity, 8);\n',
    '                _counted_free(context, _text(word)->capacity, _text(word), sizeof(bytecode::string_header_t) + _text(word)->capacity, 8, true);\n',
    suite_name='api', rewritten=True)
# IF207: a constant holding an interface value E0209, not E1803 (AQ436), on the line R4's run owed moved.
row('IF207 a constant holding an interface value E0209 (AQ436)', CO4,
    '                if (_interface_held(checker, operand.type, code_t::e1803, _range(context, right), core::text("constant form")))',
    '                if (false)',
    rewritten=True)
# GF21: an inline function of a generic's own check built, on the line the closure's filter joined.
row("GF21 an inline function of a generic's own check built (AQ458)", BU4,
    '                if ((row.kind != semantic::symbol_kind_t::function && row.kind != semantic::symbol_kind_t::method) || _generic_code(model, {symbol}))',
    '                if ((row.kind != semantic::symbol_kind_t::function && row.kind != semantic::symbol_kind_t::method) || (row.flags & semantic::SYMBOL_GENERIC))',
    suite_name='codegen', rewritten=True)

# ---- R3 (b), R19: the compile-time program that grows ----
VF4 = 'pyco-script/src/bytecode/bytecode_verifier.cpp'
LA4 = 'pyco-script/src/bytecode/layout.cpp'
BP4 = 'pyco-script/src/bytecode/bytecode_program.cpp'
CG4 = 'pyco-script/src/codegen/codegen.cpp'
# GR2 (a cost row, pass 2): every growth a layout anew and a verification from nothing, the program quadratic.
row("GR2 every growth laid out anew", CG4,
    '            bytecode::extended_t extended = open->resumable != nullptr && !open->options.anew_every_growth ? ',
    '            bytecode::extended_t extended = open->resumable != nullptr && !open->options.anew_every_growth && false ? ',
    suite_name='semantic')
# GR3: a growth's functions not checked (R3: a skipped check for an added function, put back).
row("GR3 a growth's functions unchecked", VF4,
    '            for (uint32_t index = verifier->from.functions; held && index < verifier->header->function_count; index++)',
    '            for (uint32_t index = verifier->resuming ? verifier->header->function_count : verifier->from.functions; held && index < verifier->header->function_count; index++)',
    suite_name='bytecode')
# GR4: a cell's place left in the cells' old table when it grows.
row("GR4 a cell's place not moved with its table", VF4,
    '                    made_places[index] = cell ? reinterpret_cast<const uint8_t *>(made_cells + index) : verified->_constant_places[index];',
    '                    made_places[index] = cell ? verified->_constant_places[index] : verified->_constant_places[index];',
    suite_name='spec')
# GR6: a growth's records' offsets written from the program's first field, past the growth's table.
row("GR6 a growth's offsets at their program's places", LA4,
    "            uint32_t at = 0; // `offsets` from the first record's first field",
    "            uint32_t at = first < count ? record(program, first).first : 0;",
    suite_name='semantic')
# GR8: a growth's signatures written with no split, their first type and mode the builder's own.
row("GR8 a growth's signatures past no split", BP4,
    '            _write_signatures(builder, reinterpret_cast<uint32_t *>(block + header->sections[static_cast<uint32_t>(_section_t::signatures)].offset), signatures, room->types_split, room->modes_split);',
    '            _write_signatures(builder, reinterpret_cast<uint32_t *>(block + header->sections[static_cast<uint32_t>(_section_t::signatures)].offset), signatures, 0, 0);',
    suite_name='semantic')

# ---- the rows R3 (b)'s refactors moved (preflight, 2026-12-01 06:35), each the same edit on its line as it now stands:
# the IR's declaration split into functions (one level less indented), the whole program's generation beside the
# growth's (CG5's loop), the verified program's derive and its tables freed by their rooms (PF1, CL9, SP21), the
# equality marks from a first struct (IF215, IF216), a constant's inline body's top case (FVC17, AQ480), and AQ469's
# build in the API's (RA3) ----
row("L4 E9908 at the function's end of name", BU4,
    '            function.limited_at = function.name;\n',
    '            function.limited_at = {.start = function.name.end, .end = function.name.end};\n', suite_name='ir', rewritten=True)
row('NM4 every function callable, in the IR', BU4,
    "                .callable = module == 0 && !method && !(row.flags & semantic::SYMBOL_INSTANCE) && !_holds_off_the_host(types, row.type), // a method is never a host's to call (005/02 R1), nor an enum (005/03 R10) or an optional (005/04 R9), nor an instance (14)\n",
    "                .callable = !method && !(row.flags & semantic::SYMBOL_INSTANCE) && !_holds_off_the_host(types, row.type), // a method is never a host's to call (005/02 R1), nor an enum (005/03 R10) or an optional (005/04 R9), nor an instance (14)\n", suite_name='codegen', rewritten=True)
row('MI3 a method host-callable', BU4,
    "                .callable = module == 0 && !method && !(row.flags & semantic::SYMBOL_INSTANCE) && !_holds_off_the_host(types, row.type), // a method is never a host's to call (005/02 R1), nor an enum (005/03 R10) or an optional (005/04 R9), nor an instance (14)\n",
    "                .callable = module == 0 && (!method || _reversion) && !(row.flags & semantic::SYMBOL_INSTANCE) && !_holds_off_the_host(types, row.type), // a method is never a host's to call (005/02 R1), nor an enum (005/03 R10) or an optional (005/04 R9), nor an instance (14)\n", flagged=True, suite_name='api', rewritten=True)
row("EU13 a function of an enum a host's to call", BU4,
    "                .callable = module == 0 && !method && !(row.flags & semantic::SYMBOL_INSTANCE) && !_holds_off_the_host(types, row.type), // a method is never a host's to call (005/02 R1), nor an enum (005/03 R10) or an optional (005/04 R9), nor an instance (14)\n",
    "                .callable = module == 0 && !method && !(row.flags & semantic::SYMBOL_INSTANCE) && (_reversion || !_holds_off_the_host(types, row.type)), // a method is never a host's to call (005/02 R1), nor an enum (005/03 R10) or an optional (005/04 R9), nor an instance (14)\n", flagged=True, suite_name='api', rewritten=True)
row('FVB5 a made built-in named after no module (R22)', BU4,
    '            const char *module = semantic::is_math_function(row.built_in) ? "math." : semantic::is_strings_function(row.built_in) ? "strings." : "";\n',
    '            const char *module = "";\n', suite_name='api', rewritten=True)
row('FVR24D a made function a host can call (R22, R24)', BU4,
    '            function_t function = {.symbol = made.symbol, .file = 0, .name = {}, .callable = false, .no_source = true, .built = false};\n',
    '            function_t function = {.symbol = made.symbol, .file = 0, .name = {}, .callable = false, .no_source = false, .built = false};\n', suite_name='spec', rewritten=True)
row('IF211 a table keyed by the lowered types (AQ442)', BU4,
    '            kept = kept && core::insert(&ir->_by_table, uint64_t{pair.interface._value} << 32 | pair.held._value, ir->method_tables.count) && core::push(&ir->method_tables, table);',
    '            kept = kept && (core::find(&ir->_by_table, uint64_t{interface._value} << 32 | held._value) != nullptr || core::insert(&ir->_by_table, uint64_t{interface._value} << 32 | held._value, ir->method_tables.count)) && core::insert(&ir->_by_table, uint64_t{pair.interface._value} << 32 | pair.held._value, core::find(&ir->_by_table, uint64_t{interface._value} << 32 | held._value) != nullptr ? *core::find(&ir->_by_table, uint64_t{interface._value} << 32 | held._value) : ir->method_tables.count) && core::push(&ir->method_tables, table);', suite_name='codegen', rewritten=True)
row("IF220 a built-in method's table entry none (R16)", BU4,
    '                if (entry.built_in != semantic::resolution_t::none)\n                {',
    '                if (entry.built_in != semantic::resolution_t::none && false)\n                {', suite_name='codegen', rewritten=True)
row("GF26 an instance's function's limit at its generic's name (AQ453)", BU4,
    '                function.limited_at = table.asked;\n',
    '', suite_name='api', rewritten=True)
row("GY16 an instance's function named as its generic", BU4,
    '            else if ((row.flags & semantic::SYMBOL_INSTANCE) != 0)',
    '            else if ((row.flags & semantic::SYMBOL_INSTANCE) != 0 && false)', suite_name='codegen', rewritten=True)
row('CG5 a function left unbuilt generated', 'pyco-script/src/codegen/codegen.cpp',
    '            for (uint32_t index = 0; index < ir->functions.count; index++)\n            {\n                if (!ir->functions.data[index].built)\n',
    '            for (uint32_t index = 0; index < ir->functions.count; index++)\n            {\n                if (false)\n', suite_name='codegen', rewritten=True)
row('PF1 an accepted block left in the program as well as moved into the proof', 'pyco-script/src/bytecode/bytecode_verifier.cpp',
    '            *program = {};\n            return outcome;\n',
    '            return outcome;\n', suite_name='codegen', rewritten=True)
row("CL9 verify's cells never freed (R41)", 'pyco-script/src/bytecode/bytecode_verifier.cpp',
    '            core::free(verified->_allocator, verified->_constant_cells, sizeof(uint64_t) * verified->_constant_room, alignof(uint64_t));\n',
    '', suite_name='bytecode', rewritten=True)
row('SP21 a span of a 16-byte element compared by its bytes (plain)', 'pyco-script/src/bytecode/bytecode_verifier.cpp',
    '                plain[index] = all_plain && row.fields.count > 0 && filled && counting[index] == counting_t::none && record_holds_fields(shape);',
    '                plain[index] = all_plain && row.fields.count > 0 && filled && counting[index] == counting_t::none && (record_holds_fields(shape) || shape == record_shape_t::view);', suite_name='spec', rewritten=True)
row("FVC17 an inline function's parameter named as an enclosing variable (R7: E0201)", 'pyco-script/src/semantic/bodies.cpp',
    '                for (const _body_t *enclosing = top ? nullptr : outer; enclosing != nullptr; enclosing = enclosing->parent)\n',
    '                for (const _body_t *enclosing = top ? nullptr : outer; enclosing != nullptr && false; enclosing = enclosing->parent)\n', suite_name='semantic', rewritten=True)
row('IF215 the IR verifier comparing a struct that holds an interface value (AQ435)', 'pyco-script/src/ir/ir.cpp',
    '                marks->data[base + index] = own;\n                if (!own)\n                {\n                    queue.data[queue.count++] = index;\n                }',
    '                marks->data[base + index] = own;', suite_name='codegen', rewritten=True)
row('IF216 the bytecode verifier comparing a record that holds an interface value (AQ435)', 'pyco-script/src/bytecode/bytecode_verifier.cpp',
    '                verifier->equatable.data[base + record] = own;\n                if (!own)\n                {\n                    queue.data[queue.count++] = record;\n                }',
    '                verifier->equatable.data[base + record] = own || !_is_function_value(verifier, base + record);', flagged=True, suite_name='bytecode', rewritten=True)
row("RA3 the API's every check of a list out of memory taken out", 'pyco-script/src/api/compiler.cpp',
    'bool clean = kept && compiler->model.status == semantic::status_t::compiled && !diagnostics::has_errors(&compiler->diagnostics) && !diagnostics::out_of_memory(&compiler->diagnostics);',
    'bool clean = kept && compiler->model.status == semantic::status_t::compiled && !diagnostics::has_errors(&compiler->diagnostics);', suite_name='api', rewritten=True,
    also=[('pyco-script/src/api/compiler.cpp', 'clean = clean && kept && built == ir::built_t::built && !diagnostics::has_errors(&compiler->diagnostics) && !diagnostics::out_of_memory(&compiler->diagnostics);', 'clean = clean && kept && built == ir::built_t::built && !diagnostics::has_errors(&compiler->diagnostics);'), ('pyco-script/src/api/compiler.cpp', '{.warnings_as_errors = options.warnings_as_errors}) && !diagnostics::out_of_memory(&compiler->diagnostics);', '{.warnings_as_errors = options.warnings_as_errors});')])

# ---- found by 04-1's probes of what the reading owed (2026-12-01): a run's closure over a body whose check reported an
# error with no error type behind (E0316 at a `return`), the builder then asserting; and U4's result in a constant ----
row("KT1 a run over a body whose check reported an error (R1, AQ89)", CO4,
    "                reach.sound = !(row.flags & SYMBOL_ERRONEOUS) && core::find(&checker->bodies_in_error, function._value) == nullptr;",
    "                reach.sound = !(row.flags & SYMBOL_ERRONEOUS) && (core::find(&checker->bodies_in_error, function._value) == nullptr || true);",
    suite_name='semantic')
row("KU1 a result held by a constant (U4, E1803)", CO4,
    "                if (is_result(&checker->model->types, operand.type))\n",
    "                if (is_result(&checker->model->types, operand.type) && false)\n",
    suite_name='semantic')

# ---- AQ483 (the auditor's, early and blocking for 006-04-1): `reserve` takes the room asked or twice its room, so a
# reserve of one more before each push is amortized; a cost row (pass 2), caught by the VM's growth case ----
row("KV1 a reserve's room taken exactly at every call (AQ483)", VM4,
    '                uint64_t capacity = core::array_room(header->capacity, room, _most_elements(stride), exact);',
    '                uint64_t capacity = exact ? room : core::array_room(header->capacity, room, _most_elements(stride), exact);',
    suite_name='vm')
# DA17: the doubling is core::array_room's now, the one rule the VM and the evaluator call (AQ485).
row("DA17 an array's room grown by its need alone (R5)", 'pyco-script/src/core/containers.h',
    '            uint64_t grown = present < 4 ? 4 : present;\n            while (grown < room)\n',
    '            uint64_t grown = present < 4 ? 4 : present;\n            grown = grown < room ? room : grown;\n            while (grown < room)\n',
    suite_name='vm', rewritten=True)

# AQ485: the evaluator's reserve doubles past the room asked, so it traps where the VM takes the room.
row("KE1 the evaluator's reserve by the doubling (AQ485)", 'tests/evaluator/evaluator.cpp',
    '                _array_t *own = _own_array(machine, array_place.bytes, element, room, &limited, method == _method_t::reserve);',
    '                _array_t *own = _own_array(machine, array_place.bytes, element, room, &limited, method == _method_t::reserve && false);',
    suite_name='vm')
# AQ486: a block whose signatures hold no mode (or no type) sized as if it held no signature.
row("KS1 the signatures' part sized by its modes, not by its signatures (AQ486)", 'pyco-script/src/bytecode/bytecode_program.cpp',
    '                    bytes = builder->signatures.count > 0 ? uint64_t{room->modes_split} + builder->signature_modes.count : builder->modes.count;\n                    capacities[section]',
    '                    bytes = builder->signature_modes.count > 0 ? uint64_t{room->modes_split} + builder->signature_modes.count : builder->modes.count;\n                    capacities[section]',
    suite_name='semantic')

# AQ487: the instance tables' boxes grown by an exact resize at each instance, quadratic where the allocator moves the
# block (sanitize's: 39.5 times for 8 times the chains, 10.4 with the fix); a cost row on sanitize, caught by
# `instance_chains_scale_linearly` (pass 2).
row("KG1 the instance tables' boxes grown exactly at each instance (AQ487)", 'pyco-script/src/semantic/bodies.cpp',
    'if (count <= index && (!core::reserve_grown(&checker->instance_boxes, uint64_t{index} + 1) || !core::resize(&checker->instance_boxes, index + 1)))',
    'if (count <= index && !core::resize(&checker->instance_boxes, index + 1))',
    suite_name='semantic', preset='sanitize')
