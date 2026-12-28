# M5's stage 01's second half's rows (plans/007-boundary 01): what a host registers, its declarations in the checker,
# what a program records of it, and the typed C++ forms.

REG = "pyco-script/src/host/registry.cpp"
TXT = "pyco-script/src/host/type_text.cpp"
HMO = "pyco-script/src/semantic/host_modules.cpp"
DCL = "pyco-script/src/semantic/declarations.cpp"
BLD = "pyco-script/src/ir/builder.cpp"
API = "pyco-script/src/api/compiler.cpp"
HDR = "pyco-script/pyco_script.h"
HST = "pyco-script/src/host/host.cpp"
VER = "pyco-script/src/bytecode/bytecode_verifier.cpp"

row("OVR1 two fields of a host's struct over one byte (add_type)", REG,
    "fields.data[index - 1].type].size > fields.data[index].offset)", "fields.data[index - 1].type].size > fields.data[index].offset && !taken)", suite_name="api")
row("CPY1 a host's constant kept with the bytes only the host knows (_copy_value)", REG,
    "                why = _copy_value(registry, type, value, bytes, &wrong, &in) ? nullptr : wrong;",
    "                why = _copy_value(registry, type, value, bytes, &wrong, &in) ? nullptr : wrong;\n                memcpy(bytes, value, row.size);", suite_name="api")
row("LAT1 a declaration taken after a compile (_declared)", REG,
    "if (core::load_relaxed(&registry->closed) != 0)", "if (core::load_relaxed(&registry->closed) != 0 && name == nullptr)", suite_name="api")
row("OOM1 a refusal of the allocator's with no reason (errors)", REG,
    "bool unsaid = registry->out_of_memory && registry->errors.bytes.count == 0;", "bool unsaid = registry->out_of_memory && registry->errors.bytes.count == 1;", suite_name="api")
row("NED1 a module met through another's types alone left out (_needed)", REG,
    "return known || core::push(&registry->needs,", "return known || row.kind == type_kind_t::structure || core::push(&registry->needs,", suite_name="api")
row("TXT1 a type's name read without its module's whole path (_type)", TXT,
    "                reading->at += 2;\n            }\n", "                reading->at += 2;\n                break;\n            }\n", suite_name="api")
row("CNS1 a host's struct laid out by its fields alone (_made_structure)", HMO,
    ".field_count = row.count, .declared = declared}", ".field_count = row.count, .declared = declared * 0}", suite_name="api")
row("NOT1 a host's declaration left out of a note (_label_declared)", HMO,
    "            diagnostics::note(checker->diagnostics, core::view(note));", "            checker->refused = checker->refused || note->bytes.count == 0;", suite_name="api")
row("USE1 a constant's type left out of what a program uses (_mark_host_uses)", HMO,
    "kept = row.kind != symbol_kind_t::constant || _mark_type(checker, row.type, &pending);", "kept = row.kind != symbol_kind_t::constant || pending.count == 0 || _mark_type(checker, row.type, &pending);", suite_name="api")
row("ALS1 an alias of a host's constant followed into no file (_class_of_symbol)", DCL,
    "if (row.kind == symbol_kind_t::constant && has_place(row) && _kind(", "if (row.kind == symbol_kind_t::constant && _kind(", suite_name="api")
row("KND1 an enum's constant recorded by its value, not its case's place (_host_value)", BLD,
    "                PYCO_SCRIPT_ASSERT(at < count, \"a host's constant of an enum's, one of its cases\");\n                return at;",
    "                PYCO_SCRIPT_ASSERT(at < count, \"a host's constant of an enum's, one of its cases\");\n                return bits;", suite_name="api")
row("HTX1 a handle's text a number's (_build_text)", BLD,
    "                    made.kind = text_kind_t::handle;\n                    named = {semantic::handle_symbol(types, type)};\n", "                    made.kind = text_kind_t::scalar;\n", suite_name="api")
row("FND1 a function that takes a handle found by a host as one that takes a number (_off_the_host)", BLD,
    "|| semantic::is_handle(types, type) || semantic::is_optional(types, type)", "|| semantic::is_optional(types, type)", suite_name="api")
row("BAD1 a compile with a host whose declarations were refused (_compile)", API,
    "            if (!host::is_valid(&options.host->registry))\n            {\n                return compiled_t::bad_host;\n            }\n", "", suite_name="api")
row("BAS1 a base's field at its place in the base (field_t)", HDR,
    ".offset = offset + typed::place_in<derived>(base)", ".offset = offset + 0 * typed::place_in<derived>(base)", suite_name="api")
row("SIG1 an enum's value below 0 taken for a large one (add_enum)", HDR,
    ".value = static_cast<uint64_t>(static_cast<integer>(cases[index].value))}", ".value = static_cast<uint64_t>(static_cast<integer>(cases[index].value)) & (UINT64_MAX >> (64 - 8 * sizeof(integer)))}", suite_name="api")
# 007-01-5's trial missed these two: no case had a declared record with no form beside a type that is listed, and the
# field that stands elsewhere was moved one way alone.
row("HTY1 a declared record no listed type names (_host_types_hold)", VER,
    "if (_is_declared(verifier, record) && !verifier->host_records.data[record])",
    "if (_is_declared(verifier, record) && !verifier->host_records.data[record] && verifier->host_type_count == 0)", suite_name="bytecode")
row("HLD1 a field that stands farther in the host (_same_structure)", HST,
    "if (layout.data[bytecode::DECLARED_LAYOUT_WORDS + child] != field.offset)", "if (layout.data[bytecode::DECLARED_LAYOUT_WORDS + child] > field.offset)", suite_name="bytecode")
