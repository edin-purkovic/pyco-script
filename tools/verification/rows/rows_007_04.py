# M5's fourth cut's rows (plans/007-boundary, AQ697, AQ698): an invalid byte in a diagnostic's words, what an inline
# function is named after, and the generator's twins where a limit is passed.

LST = "pyco-script/src/diagnostics/list.cpp"
TXT = "pyco-script/src/core/text.cpp"

row("WSP1 a message's arguments written as the source has them (_format)", LST,
    "                        written += core::spell_utf8(argument, out ? out + written : nullptr);\n",
    "                        if (out)\n                        {\n                            memcpy(out + written, argument.data, argument.length);\n                        }\n                        written += argument.length;\n",
    suite_name="diagnostics")
row("WSP2 a label's, a note's and a fix's written so (_copy)", LST,
    "            uint64_t length = core::spell_utf8(text, nullptr);\n", "            uint64_t length = text.length;\n", suite_name="diagnostics",
    also=[(LST, "            core::spell_utf8(text, bytes);\n", "            memcpy(bytes, text.data, text.length);\n")])
row("WSP3 a byte past an invalid one skipped (spell_utf8)", TXT,
    "                    written += 4;\n                    at++;\n", "                    written += 4;\n                    at += at + 1 < text.length ? 2 : 1;\n", suite_name="core")

BLD = "pyco-script/src/ir/builder.cpp"

row("INN1 an inline function in an instance named by the generic alone (_append_name)", BLD,
    "if (row.kind == semantic::symbol_kind_t::function && (row.flags & semantic::SYMBOL_INSTANCE) != 0)",
    "if (row.kind == semantic::symbol_kind_t::function && (row.flags & semantic::SYMBOL_INSTANCE) != 0 && model->run_faulted)", suite_name="ir")
row("INN2 one in a method's named without its type (_append_name)", BLD,
    "            if (row.kind == semantic::symbol_kind_t::method)\n            {\n                // The type's name whole",
    "            if (row.kind == semantic::symbol_kind_t::method && model->run_faulted)\n            {\n                // The type's name whole", suite_name="ir")
row("INN3 one in a generic function's length named without the parameters (_append_name)", BLD,
    "(row.flags & semantic::SYMBOL_GENERIC) != 0 ? row.field_count : 0;", "(row.flags & semantic::SYMBOL_GENERIC) != 0 && model->run_faulted ? row.field_count : 0;", suite_name="ir")

TWN = "tests/generator/twin_tests.cpp"

row("LIM1 the limit's rule where one form alone passes it (_twins_compared)", TWN,
    "bool limited = _holds_code(first.codes, LIMIT) && _holds_code(second.codes, LIMIT);", "bool limited = _holds_code(first.codes, LIMIT) || _holds_code(second.codes, LIMIT);", suite_name="generator")
row("LIM2 the limit's rule for any code (_twins_compared)", TWN,
    "            if (limited && (cycle || _run_ended(place.code)))\n", "            if (limited)\n", suite_name="generator")
