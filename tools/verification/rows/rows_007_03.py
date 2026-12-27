# M5's third cut's rows (plans/007-boundary, AQ694): what a report about a generic's argument says of its type parameter.

CALL = "pyco-script/src/semantic/semantic_calls.cpp"

row("NTP1 E0506's label leaves unsaid what `T` is here (_wrong_argument)", CALL,
    "            if (type_node != 0 && _names_type_parameter(", "            if (type_node != 0 && checker->refused && _names_type_parameter(")
row("NTP2 what `T` is said where it is spelled alike (_wrong_argument)", CALL,
    "                          (core::equal(core::view(&here), ", "                          ((checker->refused && core::equal(core::view(&here), ",
    also=[(CALL, "_text(checker, _range(defined, type_node))) || (core::append(label, core::text(\", here `\"))", "_text(checker, _range(defined, type_node)))) || (core::append(label, core::text(\", here `\"))")])
row("NTP3 every parameter's type taken for one that names a type parameter (_names_type_parameter)", CALL,
    "                if (named._value != 0 && _row(checker, named).kind == symbol_kind_t::type_parameter)\n                {\n                    return true;\n",
    "                if (named._value != 0)\n                {\n                    return true;\n")
row("NTP4 the names read from the table in hand, an instance's or the file's (_names_type_parameter)", CALL,
    "symbol_of(checker->model, defined.file, node)", "core::at(&defined.side->symbols, _place(defined, node))")
row("NTP5 a written type said to be inferred (_generic_call's bind)", CALL,
    "core::append(note, written_types != 0 ? core::text(\"written as `\") : core::text(\"inferred as `\"))", "core::append(note, written_types != 0 && checker->refused ? core::text(\"written as `\") : core::text(\"inferred as `\"))")

LEX = "pyco-script/src/syntax/lexer.cpp"
BLD = "pyco-script/src/ir/builder.cpp"
LST = "pyco-script/src/diagnostics/list.cpp"
BDY = "pyco-script/src/semantic/bodies.cpp"

SPELL = ("                    bytes_invalid = true;\n", "                    bytes_invalid = lexer->refused;\n")

row("NUT1 a name's invalid bytes left in it (_word, AQ696)", LEX, *SPELL, suite_name="syntax")
row("NUT2 the same, met by a constant's text form (AQ696)", LEX, *SPELL)
row("NUT3 the same, the corpus's program (AQ696)", LEX, *SPELL, suite_name="spec")
row("NUT4 a text form's name read from the source again (_text_name, AQ696)", BLD,
    "core::text_of(builder->model->interner, row.name);", "source::text(builder->registry, syntax::range(core::at(&builder->program->files, row.file), row.name_node));")
row("NUT5 a fix that writes what no source holds kept (edit, AQ696)", LST,
    "if (!writable(list, replacement))", "if (!writable(list, replacement) && list->_finished)", suite_name="diagnostics")
row("NUT6 the same, met by the checker's fixes (AQ696)", LST,
    "if (!writable(list, replacement))", "if (!writable(list, replacement) && list->_finished)")
row("NUT7 a fix taken back but for its edits (_fix_taken_back)", LST,
    "            list->_edits.count -= list->_fixes.data[list->_fixes.count - 1].edits.count;\n", "", suite_name="diagnostics")
row("NUT8 a member that can't be written suggested (_undefined, AQ696)", BDY,
    "if (!diagnostics::writable(checker->diagnostics, core::text_of(checker->interner, name)))",
    "if (!diagnostics::writable(checker->diagnostics, core::text_of(checker->interner, name)) && checker->refused)")
