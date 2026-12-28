# M5's stage 01's first half's rows (plans/007-boundary 01, H5, H6, Y3, U8): a declared layout, what a program keeps of
# its host and how the two are compared, a handle's text, a place at 16 and a count shared by two threads.

VER = "pyco-script/src/bytecode/bytecode_verifier.cpp"
HST = "pyco-script/src/host/host.cpp"
TWR = "pyco-script/src/bytecode/text_writer.cpp"
VMC = "pyco-script/src/vm/vm.cpp"
DCL = "pyco-script/src/semantic/declarations.cpp"
STR = "pyco-script/src/codegen/structures.cpp"
ATM = "pyco-script/src/core/atomic.h"

row("DLY1 a declared layout's field over the one before it (_declared_layout_held)", VER,
    "if (offset < end || offset % held.alignment != 0 ||", "if ((offset < end && verifier->refused) || offset % held.alignment != 0 ||", suite_name="bytecode")
row("DLY2 a declared layout of another alignment than a block gives (_declared_layout_held)", VER,
    "own.alignment > PLACE_ALIGNMENT ||", "own.alignment > 2 * PLACE_ALIGNMENT ||", suite_name="bytecode")
row("HTY1 a declared record no listed type names (_host_types_hold)", VER,
    "if (_is_declared(verifier, record) && !verifier->host_records.data[record])",
    "if (_is_declared(verifier, record) && !verifier->host_records.data[record] && verifier->host_type_count == 0)", suite_name="bytecode")
row("HTY2 an enum a listed struct holds left out of the list (_host_types_hold)", VER,
    "                case text_kind_t::enumeration:\n                    if (!listed)\n", "                case text_kind_t::enumeration:\n                    if (!listed && verifier->refused)\n", suite_name="bytecode")
row("HCN1 a constant's value of no value of its type (_host_constants_hold)", VER,
    "|| !_host_value_holds(verifier, verifier->text_forms[entry[2]], uint64_t{entry[4]} << 32 | entry[3]))",
    "|| (!_host_value_holds(verifier, verifier->text_forms[entry[2]], uint64_t{entry[4]} << 32 | entry[3]) && verifier->refused))", suite_name="bytecode")
row("HLD1 a field that stands elsewhere in the host (_same_structure)", HST,
    "if (layout.data[bytecode::DECLARED_LAYOUT_WORDS + child] != field.offset)", "if (layout.data[bytecode::DECLARED_LAYOUT_WORDS + child] > field.offset)", suite_name="bytecode")
row("HLD2 a constant's parts held apart not read (_whole)", HST,
    "kept = zero || (core::push(&waiting, entry[1]) && core::push(&waiting, base + entry[0]));", "kept = zero || base == 0;", suite_name="bytecode")
row("HLD3 a refusal of the comparison told as a difference (held_against)", HST,
    "return held.refused ? held_t::refused : same ?", "return same ?", suite_name="bytecode")
row("HDL1 a handle's digits as many as its value has (_write_value)", TWR,
    ".letter = core::specifier_letter_t::hexadecimal, .width = 16}", ".letter = core::specifier_letter_t::hexadecimal, .width = 1}", suite_name="vm")
row("PLC1 a run's block at 8 (_counted_allocate)", VMC,
    "core::allocate(PYCO_SCRIPT_VM_BLOCK_ALLOCATOR(kept), bytes, bytecode::PLACE_ALIGNMENT)", "core::allocate(PYCO_SCRIPT_VM_BLOCK_ALLOCATOR(kept), bytes, 8)", suite_name="spec")
row("GVN1 a layout refused by who gives it taken for none (_given_layout)", DCL,
    "                    _refused(checker);\n                    return false;\n                }\n                PYCO_SCRIPT_ASSERT(words->count == first ||",
    "                    words->count = first;\n                }\n                PYCO_SCRIPT_ASSERT(words->count == first ||", suite_name="spec")
row("CNT1 a count lowered by a read and a write (subtract_ordered)", ATM,
    "return __atomic_fetch_sub(value, amount, __ATOMIC_ACQ_REL);", "uint32_t before = __atomic_load_n(value, __ATOMIC_ACQUIRE);\n            __atomic_store_n(value, before - amount, __ATOMIC_RELEASE);\n            return before;", suite_name="spec")
