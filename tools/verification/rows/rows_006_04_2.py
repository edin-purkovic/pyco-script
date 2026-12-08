# 006-04-2's rows: 006-04-1's (rows_006_04_1.py, its chain before it), then 04-2's own: the sweep of the exact resizes
# made once an item of a compile (the auditor's ask at 006-04-1c), and the instances' tables read in place by a run.

exec(open(os.path.join(os.path.dirname(ROWS_FILE), "rows_006_04_1.py"), encoding="utf-8").read(), globals())

SB5 = 'pyco-script/src/semantic/bodies.cpp'

# Every instance's table copied to the model at every run, as the lend did before 04-2: n runs over n instances.
row("KL1 every instance's table copied at every run", SB5,
    '            checker->model->instance_boxes = &checker->instance_boxes;\n        }',
    '            checker->model->instance_boxes = &checker->instance_boxes;\n'
    '            uint32_t count = checker->instance_boxes.count;\n'
    '            bool copied = core::resize(&checker->model->instance_tables, count);\n'
    '            for (uint32_t index = 0; index < count && copied; index++)\n'
    '            {\n'
    '                file_model_t *box = checker->instance_boxes.data[index];\n'
    '                checker->model->instance_tables.data[index] = box != nullptr ? *box : file_model_t{.first_node = 0, .file = 0};\n'
    '            }\n'
    '            checker->model->instance_tables.count = 0;\n'
    '        }',
    suite_name='semantic')
RETIRED["KL1"] = ("can never be caught by a growth case: tried by the harness at 04-2 (trial042b, both passes, on f042a), "
                  "`constant_runs_scale_linearly`'s runs each over an instance of its own grew 12.4 times for 8 times the runs "
                  "with every table copied at every run, against the base's 9.7 and the bound 24; the auditor's probe of n "
                  "runs each with an instance (1b's release library, to 16,384) grew 18.8 times for 16 times. A copy of a "
                  "table's few words a run is too little to show at any size a case runs; the lend in place stands for its "
                  "design (no per-run work, a box added by a need during the run's closure read too)")

CO5 = 'pyco-script/src/semantic/constants.cpp'
# AQ489: a label skipped only beside the same symbol, so a generic's body and its instance's are labelled twice.
row("LB1 a cycle's definition labelled once a symbol, not once a place (AQ489)", CO5,
    '                    bool repeated = index > 0 && place == _program_place(checker, component.data[index - 1]);',
    '                    bool repeated = index > 0 && _node_symbol(node)._value == _node_symbol(component.data[index - 1])._value;',
    suite_name='semantic')
# AQ490: program order by the symbol's number, a method's made after every function's.
row("LB2 program order by symbol number (AQ490)", CO5,
    '            return (uint64_t{row.file} << 32) | token;',
    '            return token == UINT32_MAX ? 0 : _node_symbol(node)._value;',
    suite_name='semantic')

# ---- the rows 04-2's edits left without their text, each the same edit on the line as it now stands ----
# B3: `_declare` split, a symbol made first then named in the body (`_named_in_body`), its name read from its row.
row("B3 a refused local unbound against a name outside the body", 'pyco-script/src/semantic/bodies.cpp',
    "            if ((free || !core::find(&context.body->names, name)) && (", "            if ((free) && (",
    suite_name="spec", rewritten=True)
# CT3: program order is the place now (AQ489, AQ490), an instance's member at its generic's; the same defect, such a
# member placed after every declared definition, by its own symbol.
row("CT3 an instance's member in program order by its own symbol (AQ473)", CO5,
    '            return (uint64_t{row.file} << 32) | token;',
    '            return row.kind == symbol_kind_t::field && (_row(checker, row.target).flags & SYMBOL_INSTANCE) ? UINT64_MAX - (uint64_t{1} << 32) + _node_symbol(node)._value : (uint64_t{row.file} << 32) | token;',
    suite_name='semantic', rewritten=True)
# GR4 (04-1c, not caught there): the same edit, judged by the semantic suite, whose eight runs each add a string
# constant and read the first one's cell in place after later growths moved it; the spec suite's examples never move
# a table that holds a cell.
row("GR4 a cell's place not moved with its table", 'pyco-script/src/bytecode/bytecode_verifier.cpp',
    '                    made_places[index] = cell ? reinterpret_cast<const uint8_t *>(made_cells + index) : verified->_constant_places[index];',
    '                    made_places[index] = cell ? verified->_constant_places[index] : verified->_constant_places[index];',
    suite_name='semantic', rewritten=True)

SB6 = 'pyco-script/src/semantic/bodies.cpp'
# R21: an instance's check folds its generic's constant again, charged again, as before 04-2 (`_generic_constant`
# kept referenced, so -Werror's unused function does not refuse the edit).
row("GC1 an instance computes its generic's constant again (R21)", SB6,
    '                _declare(checker, context, name_node, _local_row(context, symbol_kind_t::local_constant, node, name_node, _generic_constant(checker, context, name_node)), 0);',
    '                _declare(checker, context, name_node, _local_row(context, symbol_kind_t::local_constant, node, name_node, checker->refused && false ? _generic_constant(checker, context, name_node) : _constant_value(checker, constant, node)), 0);',
    suite_name='semantic')
SD6 = 'pyco-script/src/semantic/declarations.cpp'
# U5: a generic's constant that names a type parameter is not seen to, so it folds or runs at the generic.
row("GC2 a generic's constant naming its type parameter unseen (U5)", SD6,
    '                        checker->parameter_named = watched && checker->parameter_named._value == 0 ? symbol_t{parameter} : checker->parameter_named;',
    '                        checker->parameter_named = watched && false && checker->parameter_named._value == 0 ? symbol_t{parameter} : checker->parameter_named;',
    suite_name='semantic')
SE6 = 'pyco-script/src/semantic/expressions.cpp'
# 2a: an inline function in a body's constant held by the body's function, so the constant's run has none of it.
row("GC3 an inline function in a body's constant held by its function (Q10)", SE6,
    '            bool held = context.body == nullptr || owner_kind == symbol_kind_t::local_constant || owner_kind == symbol_kind_t::length;',
    '            bool held = context.body == nullptr || (owner_kind == symbol_kind_t::local_constant && false) || owner_kind == symbol_kind_t::length;',
    suite_name='semantic')
SE7 = 'pyco-script/src/semantic/expressions.cpp'
# R22: an instance folds again what its generic's check folded, charged again.
row("GC4 an instance folds its generic's folds again (R22)", SE7,
    '                if (folded._value != 0 && !mentions_parameter(&checker->model->types, type))',
    '                if (folded._value != 0 && !mentions_parameter(&checker->model->types, type) && false)',
    suite_name='semantic')
# R22's line by the type dropped: an instance takes an untyped part its generic folded beside a `T`, typed `T`.
row("GC6 an instance takes a fold whose type names a parameter (R22)", SE7,
    '                if (folded._value != 0 && !mentions_parameter(&checker->model->types, type))',
    '                if (folded._value != 0)',
    suite_name='semantic')
ST7 = 'pyco-script/src/semantic/text_forms.cpp'
# An interpolation's parts read in the file's own table in an instance's check, its `T` a parameter with no value.
row("GC5 an instance's interpolation read in its generic's table", ST7,
    '                type_t type = core::at(&context.side->types, _place(context, expression));',
    '                type_t type = type_of(checker->model, context.file, expression);',
    suite_name='semantic')
SC8 = 'pyco-script/src/semantic/constants.cpp'
# AQ492: a signature's type none from its visit to its check, so a body in its cycle (a parameter's length that calls)
# reads it as made: the assert in `parameter_count` on debug, E0505 at the call on release.
row("SV1 a signature none-typed until its check, read in its cycle (AQ492)", SC8,
    '                _row(checker, _node_symbol(constant)).type = signed_here ? TYPE_ERROR : _row(checker, _node_symbol(constant)).type;',
    '                _row(checker, _node_symbol(constant)).type = signed_here && false ? TYPE_ERROR : _row(checker, _node_symbol(constant)).type;',
    suite_name='semantic')
SG8 = 'pyco-script/src/semantic/generics.cpp'
# AQ493: an instance's member keyed only when the own's was not in error at the copy, so a case put in error after its
# declaration is E0604 at each instance's use.
row("GT2 an instance's member left unkeyed when the own's is in error (AQ493)", SG8,
    '            bool named = record._value != 0 && _member(checker, row.target, row.name)._value == from._value;',
    '            bool named = record._value != 0 && !(row.flags & SYMBOL_ERRONEOUS) && _member(checker, row.target, row.name)._value == from._value;',
    suite_name='semantic')
# R21 and U5 at a generic type: its own default's and case's context with no generic, so a parameter named is E0202 or
# E0315, not the place's code with U5's note.
row("GD1 a generic type's own default checked with no generic (U5)", SC8,
    '                context.generic = _own_generic_of(checker, field);',
    '                context.generic = false ? _own_generic_of(checker, field) : symbol_t{0};',
    suite_name='semantic')
row("GD2 a generic enum's own case checked with no generic (U5)", SC8,
    '                context.generic = _own_generic_of(checker, member);',
    '                context.generic = false ? _own_generic_of(checker, member) : symbol_t{0};',
    suite_name='semantic')
SD8 = 'pyco-script/src/semantic/declarations.cpp'
# An inline function held by a default or a case's value finds no generic, its parameter's `T` E0315.
row("GD4 an inline function in a generic type's default finds no generic (U5)", SD8,
    '            around = holder == symbol_kind_t::field || holder == symbol_kind_t::enum_case ? _owner_record(checker, around) : around;',
    '            around = (holder == symbol_kind_t::field || holder == symbol_kind_t::enum_case) && false ? _owner_record(checker, around) : around;',
    suite_name='semantic')
# The same for one held by a body's constant (GC3's holder), E0315 in the tree before 04-2's whole cut.
row("GD5 an inline function in a generic's body constant finds no generic (U5)", SD8,
    '            while (around._value != 0 && (_row(checker, around).kind == symbol_kind_t::local_constant || _row(checker, around).kind == symbol_kind_t::length))',
    '            while (around._value != 0 && (_row(checker, around).kind == symbol_kind_t::local_constant || _row(checker, around).kind == symbol_kind_t::length) && false)',
    suite_name='semantic')
# The length's node (04-2): its run turned back to a fold in place, which ends `unsupported` or faulted.
row("LN1 a length that calls folded in place, not a node of the walk", SD8,
    '            if (_holds_call(context, length_node))\n            {',
    '            if (_holds_call(context, length_node) && false)\n            {',
    suite_name='semantic')
# Not kept by its (file, node): every resolution, an instance's among them, makes and runs it again (R21).
row("LN2 a length's node not kept by its file and node", SD8,
    '            symbol_t length = found != nullptr ? *found : symbol_t{0};',
    '            symbol_t length = found != nullptr && false ? *found : symbol_t{0};',
    suite_name='semantic')
# A call's value of no integer type, not run and not reported: V3's faulted.
row("LN3 a length's call of no integer type unreported", SD8,
    '            if (!same(length.type, TYPE_ERROR) && !integer && _holds_call(context, length_node))',
    '            if (!same(length.type, TYPE_ERROR) && !integer && _holds_call(context, length_node) && false)',
    suite_name='semantic')
# U5 at a length: a generic's type parameter named in it is not watched for.
row("LN4 a length naming a generic's type parameter unseen (U5)", SC8,
    '            checker->parameters_watched = checker->binding._value == 0 ? context.generic : symbol_t{0};',
    '            checker->parameters_watched = checker->binding._value == 0 && false ? context.generic : symbol_t{0};',
    suite_name='semantic')
# An inline function in a length held by the body's function, so the length's run has none of it.
row("LN5 an inline function in a length held by its function", SE7,
    '            bool held = context.body == nullptr || owner_kind == symbol_kind_t::local_constant || owner_kind == symbol_kind_t::length;',
    '            bool held = context.body == nullptr || owner_kind == symbol_kind_t::local_constant || (owner_kind == symbol_kind_t::length && false);',
    suite_name='semantic')
# The builder's expression for a length its node's last child, not the node: the run builds the wrong expression.
row("LN6 a length's run built from its node's last child", 'pyco-script/src/semantic/semantic_program.cpp',
    '            return constant.kind == symbol_kind_t::length ? constant.node',
    '            return constant.kind == symbol_kind_t::length && false ? constant.node',
    suite_name='semantic')
# R8's labels, said exactly: the frames' walk (compile_time.cpp) and the report's routine (constants.cpp).
CT8 = 'pyco-script/src/compile_time/compile_time.cpp'
# No frame labelled: E1802 at its call alone.
row("RL7 a trap's frames unlabelled (R8)", CT8,
    '                if (sourced <= semantic::RUN_LABELS_MOST || at < HALF || at >= sourced - HALF)',
    '                if ((sourced <= semantic::RUN_LABELS_MOST || at < HALF || at >= sourced - HALF) && false)',
    suite_name='semantic')
# Past sixteen, the outermost eight dropped: the eight innermost alone.
row("RL2 past sixteen labels, the outermost eight dropped (R8)", CT8,
    '                if (sourced <= semantic::RUN_LABELS_MOST || at < HALF || at >= sourced - HALF)',
    '                if (sourced <= semantic::RUN_LABELS_MOST || at < HALF || (at >= sourced - HALF && false))',
    suite_name='semantic')
# The call through a value that reached a built-in does not name it.
row("RL3 a call through a value unnamed for its built-in (R8)", CT8,
    '            label.through = next.no_source ? next.name : core::string_view_t{};',
    '            label.through = next.no_source && false ? next.name : core::string_view_t{};',
    suite_name='semantic')
# A frame with no source labelled as its own, at a range it does not have.
row("RL4 a frame with no source labelled (R8)", CT8,
    '                if (bytecode::function(block, machine->frames[frame].function).no_source)\n                {\n                    continue;',
    '                if (bytecode::function(block, machine->frames[frame].function).no_source && false)\n                {\n                    continue;',
    suite_name='semantic')
# A trap's own message, `assert`'s or `must`'s, not kept.
row("RL5 a trap's message not in a note (R8)", CT8,
    '            report->message = machine->has_message ?',
    '            report->message = machine->has_message && false ?',
    suite_name='semantic')
# The count of frames left out past sixteen not noted.
row("RL6 the labels left out not noted (R8)", SC8,
    '            if (kept && report.labels_left_out > 0)',
    '            if (kept && report.labels_left_out > 0 && false)',
    suite_name='semantic')
# R20's states: a body phase 13 opens gathers nothing first, and leaves the edges no need walked to phase 13's order,
# its closure open. (A need that starts at such a body, an instance's check asking for its generic's own, reopens it
# too; the instance's own edges are the same calls, so no program shows that path, and it has no row.)
SB8 = 'pyco-script/src/semantic/bodies.cpp'
# A body phase 13 opens gathers first, as R20's reverted design did: the queue's order and instances' order change.
row("RS5 a body phase 13 opens gathers first (R20)", SB8,
    '            checker->opening_at_root = true;',
    '            checker->opening_at_root = function._value == 0;',
    suite_name='semantic')
# A root body visits through the edges no need walked, so callees and instances are checked out of the queue's order.
row("RS4 a root body walks the edges no need walked (R20)", SC8,
    '                    if (unwalked && frame.at_root)',
    '                    if (unwalked && frame.at_root && false)',
    suite_name='semantic')
SE8 = 'pyco-script/src/semantic/expressions.cpp'
IB8 = 'pyco-script/src/ir/builder.cpp'
# AQ446's row as 04-2's literal stands: its left-out fields resolved by need (AQ494).
row('AQ446 a struct literal made a constant past a refusal', SE8,
    "            // A field whose type mentions a type parameter has no constant default in its generic's own code (03 R3),\n            // only the default its instance's type has: it fails only where its parameter lacks `defaulted` (R7).\n            core::array_t<symbol_t> lacking = {.allocator = checker->allocator};\n            bool open_defaults = false;\n            for (uint32_t index = 0; index < fields && !checker->refused; index++)\n            {\n                symbol_t field = {structure._value + 1 + index};\n                if (!core::at(&given, index) && !_field_needed(checker, field))\n                {\n                    failed = true;\n                    continue;\n                }\n                const symbol_row_t &row = _row(checker, field);\n                if (!core::at(&given, index))\n                {\n                    bool none = !(row.flags & SYMBOL_ERRONEOUS) && row.value._value == 0;\n                    if (none && !core::push(&lacking, field))\n                    {\n                        _refused(checker);\n                    }\n                    bool open = none && mentions_parameter(&checker->model->types, row.type);\n                    open_defaults = open_defaults || open;\n                    failed = failed || (row.flags & SYMBOL_ERRONEOUS) || (row.value._value == 0 && !open);\n                    core::at(&values, index) = row.value;\n                }\n            }\n            if (lacking.count > 0 && _no_default(checker, type, _range(context, node), {.data = lacking.data, .count = lacking.count}))\n            {\n                failed = failed || open_defaults;\n            }\n            core::destroy(&lacking);\n            // A refusal on either loop's way leaves fields unvisited, so the literal fails, and it is a constant only\n            // when every field's value is one, counted after both (AQ446: a refusal left members of no value in a\n            // constant, which `==` then folded).\n            failed = failed || checker->refused;\n            bool constant = !failed;\n            for (uint32_t index = 0; index < fields && constant; index++)\n            {\n                constant = core::at(&values, index)._value != 0;\n            }\n",
    "            // A field whose type mentions a type parameter has no constant default in its generic's own code (03 R3),\n            // only the default its instance's type has: it fails only where its parameter lacks `defaulted` (R7).\n            bool constant = !failed;\n            core::array_t<symbol_t> lacking = {.allocator = checker->allocator};\n            bool open_defaults = false;\n            for (uint32_t index = 0; index < fields && !checker->refused; index++)\n            {\n                symbol_t field = {structure._value + 1 + index};\n                if (!core::at(&given, index) && !_field_needed(checker, field))\n                {\n                    failed = true;\n                    continue;\n                }\n                const symbol_row_t &row = _row(checker, field);\n                if (!core::at(&given, index))\n                {\n                    bool none = !(row.flags & SYMBOL_ERRONEOUS) && row.value._value == 0;\n                    if (none && !core::push(&lacking, field))\n                    {\n                        _refused(checker);\n                    }\n                    bool open = none && mentions_parameter(&checker->model->types, row.type);\n                    open_defaults = open_defaults || open;\n                    failed = failed || (row.flags & SYMBOL_ERRONEOUS) || (row.value._value == 0 && !open);\n                    core::at(&values, index) = row.value;\n                }\n                constant = constant && core::at(&values, index)._value != 0;\n            }\n            if (lacking.count > 0 && _no_default(checker, type, _range(context, node), {.data = lacking.data, .count = lacking.count}))\n            {\n                failed = failed || open_defaults;\n            }\n            core::destroy(&lacking);\n", suite_name='semantic', rewritten=True)
# AQ494: a literal's left-out fields not resolved by need, so a body checked inside the walk reads a value not yet made.
row("AD1 a literal's left-out fields resolved by need (AQ494)", SE8,
    '                if (!core::at(&given, index) && !_field_needed(checker, field))',
    '                if (!core::at(&given, index) && false && !_field_needed(checker, field))',
    suite_name='semantic')
# AQ494: a type's default read with what it reads not resolved by need (`[2]point{}` in a run).
row("AD2 a default's fields resolved by need (AQ494)", SE8,
    '            if (!_default_needed(checker, type))',
    '            if (false && !_default_needed(checker, type))',
    suite_name='semantic')
# A literal through an alias or a distinct type gathered by its type's default, so it depends on every field's,
# the one it gives among them: a default whose run builds it giving every field is a false E0210.
row("LA1 a literal through an alias depends on what it leaves out (AQ494)", SC8,
    '            symbol_t symbol = _shape_final(checker, _named_definition(checker, context, type_node));',
    '            symbol_t symbol = _named_definition(checker, context, type_node);',
    suite_name='semantic')
# AQ495: R10's literal writes a scalar field it leaves out as a struct value.
row("AB1 a holder's left-out scalar field stored (AQ495)", IB8,
    '                    if (!given && own._value != 0 && !is_scalar(written))',
    '                    if (!given && own._value != 0 && (!is_scalar(written) || true))',
    suite_name='ir')
# R23 (AQ496): a constant expression's arm's binding read as a local, so E0209 at each use.
row("CX1 a constant's binding read as a constant (R23)", SE8,
    '                if (row.flags & SYMBOL_CONSTANT_BINDING)',
    '                if ((row.flags & SYMBOL_CONSTANT_BINDING) && false)',
    suite_name='semantic')
# R23: the taken arm's binding given no part of the constant subject, so a match that folds does not.
row("CX2 a taken arm's binding names the subject's part (R23)", SB8,
    '                bool part = binder.constant && binder.taken == pattern && !same(type, TYPE_ERROR);',
    '                bool part = binder.constant && binder.taken == pattern && !same(type, TYPE_ERROR) && false;',
    suite_name='semantic')
# R23: an alternative after the first that a constant subject matched leaves its names without their parts.
row("CX3 a later alternative's parts given its names (R23)", SB8,
    '                        _row(checker, *declared).value = _bound_part(checker, binder.subject, index);',
    '                        _row(checker, *declared).value = value_t{0};',
    suite_name='semantic')
# R23: a run's made function not walked, so a binding in it has no variable.
row("CX4 a run's expression walked for its bindings (R23)", IB8,
    '            _walk_expression(builder, expression, 1);',
    '            PYCO_SCRIPT_UNUSED(expression);',
    suite_name='semantic')
# R23: an inline function in an arm reads a binding the run alone knows as the binding, no capture.
row("CX5 an inline function captures a run's binding (R23)", SD8,
    '                return _row(checker, held.symbol).value._value != 0 || context.body == nullptr ? held.symbol : _arm_capture(checker, context.body, held.body, held.symbol);',
    '                return _row(checker, held.symbol).value._value != 0 || context.body == nullptr || true ? held.symbol : _arm_capture(checker, context.body, held.body, held.symbol);',
    suite_name='semantic')
