#pragma once
// bytecode/block.h - a program's block as it lies in memory (plans/003 07 R6, 08 R11): the header and the sections in
// their order, which bytecode_program.cpp builds and reads in place and bytecode_verifier.cpp checks, and M8's loader
// will share. It is the bytecode module's own: no other module includes it.

#include "bytecode.h"

#include <stddef.h>

namespace pyco_script
{
    namespace bytecode
    {
        constexpr uint32_t _MAGIC = 0x42435950; // "PYCB"
        // 3 from 005/01-2: records, slots and struct constants (plans/005-data 01 R17); 4 from 005/03-2: a record's
        // kind (plans/005-data 03 R9); 5 from 005/05-1: strings and each function's counted slots (plans/005-data 05
        // R1, R19); 6 from 005/05-2: the text forms and formats (plans/005-data 05 R25, R27); 7 from 005/06-1: the
        // program's arrays (plans/005-data 06 R1); 8 from 005/06-2a: a struct constant's nodes and their references
        // (plans/005-data 06 R36); 9 from 005/06-2b: a record's fourth word, a fixed array's length (06 R2); 10 from
        // 005/06-2c: the extended page's codes, moved by the methods' rows; 11 from 005/06-2f: `constant_address` and
        // the program constants' cells (plans/005-data 06 R41); 12 from 005/06-3: an element's reference rows, before
        // `constant_address` on the extended page (06 R4, R43); 13 from 005/07-1: maps, their records, rows and the
        // program's maps (plans/005-data 07 R1, R15); 14 from 006/01-1: the signatures and their slots, the function
        // record, `call_function` (which moved the primary page's codes after `call`), the function values' makes,
        // `sort_by`'s method and row, and the extended codes 005/07-2 and 07-3c moved under 13 (AQ378); 15 from
        // 006/01-2: the fingerprint's rule, each list's members hashed by name (AQ385), and a function's record's
        // `flags`, its mark of no source (R24).
        // 16 from 006/02-1: the interface record and its slot of two words (plans/006-abstraction 02 R1, R2); 17 from
        // 006/05-1-3: `optional_value_mutable`, last on the extended page (AQ626); a counted slot's record holds at
        // least one counted word, so one whose only counted field is a fixed array of no element is counted nowhere
        // (AQ651); 18 from 006/05-2: `constant_address` names any struct constant with no reference, which its
        // references read, bind an element of and pass, and a struct constant with none may hold a wide field's own
        // bytes (006/05 R16); 19 from 007/01-1: the block and its sections at multiples of 16, a constant at its
        // record's alignment, a map's header 56 bytes, a struct's layout as its host declares it, a handle's text and
        // what the program uses of its host (plans/007-boundary 01); 20 from 007/02-1: the functions of its host's it
        // calls and their traps, `host_call`, last on the primary page, and the three ends it has (007-boundary 02); 21
        // from 007/03-2: the forms of each function a host can call, and an interface's; 22 from 007/03-3: the defaults
        // of the types they name; 23 from 007/04-3: a function's form; 24 from 007/05-1: a host's event among the
        // functions a program calls; 25 from 007/05-3: what the program declares; 26 from 007/07-8: `release`, a
        // counted slot let go of where its value ends; 27 from 008/01-2: the rows of 8 and 16 bits typed in their
        // second word, on the extended page, and 37 rows moved to the primary one; 28 from 008/01-3: the two
        // rows of a loop's round, after `branch_false`; 29 from 008/02-3: a case's payload read where it stands and a
        // case made of a scalar, after `unpack_case`; 30 from 008/03-1: a return of one scalar and of none, after
        // `return_values`; 31 from 008/03-3: the row that counts inlined calls, after `step`, and a function's table of
        // them and of the runs of its rows; 32 from 008/04-3: an immediate's load holds what stands above it, and the
        // row of a remainder by a constant, after `subtract_immediate_uint64`; 33 from
        // 008/04-4: the round that spends inlined calls' steps, and the three over an array, after
        // `round_less_int32_short`; 34 from 008/04-5: the shift and the
        // mask by a constant, after `remainder_immediate_int32`, and registers read by the ninth set, which an older
        // verifier refuses; 35 is a rule's alone (008/06-2); 36 from 008/06-4: the six rows over a whole array, fixed
        // array or span, last on the extended page.
        constexpr uint32_t _VERSION = 36;
        // A field's default's words in the `type_defaults` section (007-boundary 03-3).
        constexpr uint32_t _TYPE_DEFAULT_WORDS = 4;
        constexpr uint32_t _DEFAULT_PAST = 1u << 31; // in its field's word, of a default no program holds whole
        // What a program declares, a row's words in each section (007-boundary 05-3): a module's, a declaration's, a
        // member's, a comment's, an annotation's and a place's.
        constexpr uint32_t _MODULE_WORDS = 2;
        constexpr uint32_t _DECLARATION_WORDS = 5;
        constexpr uint32_t _MEMBER_WORDS = 5;
        constexpr uint32_t _DOCUMENTATION_WORDS = 2;
        constexpr uint32_t _ANNOTATION_WORDS = 4;
        constexpr uint32_t _DECLARATION_PLACE_WORDS = sizeof(debug_position_t) / sizeof(uint32_t);
        constexpr uint32_t _HAS_DEBUG = 1u << 0;
        // A record's words in the `records` section.
        constexpr uint32_t _RECORD_WORDS = 4;
        // A signature's words in the `signatures` section (plans/006-abstraction 01 R3).
        constexpr uint32_t _SIGNATURE_WORDS = 6;
        // A method table's words in the `method_tables` section (plans/006-abstraction 02 R3).
        constexpr uint32_t _METHOD_TABLE_WORDS = 3;
        // A used constant's words in the `host_constants` section (plans/007-boundary 01).
        constexpr uint32_t _HOST_CONSTANT_WORDS = 5;
        // A called function's words in the `host_functions` section, and a trap's in `host_traps` (007-boundary 02 B1).
        constexpr uint32_t _HOST_FUNCTION_WORDS = HOST_FUNCTION_WORDS;
        constexpr uint32_t _HOST_TRAP_WORDS = HOST_TRAP_WORDS;
        // A callable function's words in the `name_index` section (007-boundary 03-2).
        constexpr uint32_t _CALLABLE_WORDS = 2;

        enum class _section_t : uint32_t
        {
            functions = 0,
            types,
            constants,
            code,
            table_directory,
            tables,
            names,
            name_index,       // two words a function a host can call, by their names, rising: its index, and its first form
                              // in `entry_forms`
            debug,
            modes,
            paths,
            records,          // four words a record: its first field in record_fields, its field count, its kind and its
                              // fourth word, a fixed array's length (06 R2), a function value's signature (006/01 R1),
                              // for a struct whose layout its host declares 1 plus its first word in record_layouts,
                              // and 0 for any other
            record_fields,    // a word a field: its type, a scalar or RECORD_BASE plus a record's index
            slots,            // slot_t's three words a slot, each function's from its record's slots_first
            inlined_calls,    // inlined_call_t's eleven words a call, each function's from its record's inlined_first
            inlined_runs,     // inlined_run_t's two words a run, each function's from its record's runs_first, rising
            memory_constants, // five words a struct constant, a node (06 R36): its record, its first byte in memory_bytes,
                              // its own bytes' count, its first reference in constant_references and their count
            memory_bytes,     // the struct constants' own bytes, each its record's in offset order with every
                              // referenced range left out, each at a multiple of its record's alignment, 8 at least
            string_directory, // a word a string: its header's offset in `strings`
            strings,          // each string's header and then its bytes, each header at a multiple of 8
            text_forms,       // text_form_t's six words a form, in containment order
            text_children,    // text_child_t's five words a child, each form's a run in the forms' order
            text_formats,     // text_format_t's three words a format
            text_names,       // the forms' names and then their children's, in the forms' order, each after the previous
            array_directory,  // four words an array: its element's type, its first byte in array_bytes, its length, its size
            array_bytes,      // the arrays' elements, each array's at the multiple of 8 after the previous one's, zeros between
            constant_references, // three words a reference of a struct constant (06 R36): its offset in the constant's
                                 // record, its node (an earlier struct constant) or MEMORY_CONSTANT_ZERO, and its
                                 // record
            map_directory,       // five words a map (plans/005-data 07 R15, R22): its record, its first byte in map_bytes,
                                 // its length, its size, and the arrays made before it
            map_bytes,           // the maps' keys and then their values, each map's at the multiple of 8 after the
                                 // previous one's, zeros between
            signatures,          // six words a signature (plans/006-abstraction 01 R3): its first type in `types`, its
                                 // parameters' and results' counts, its write-backs' count, its first mode in `modes`
                                 // and its first slot in `signature_slots`; its types and modes runs after every
                                 // function's, its slots one for each address parameter
            signature_slots,     // slot_t's three words a slot, each signature's a run in the signatures' order
            method_tables,       // three words a table (plans/006-abstraction 02 R3): its interface's record, the type it
                                 // is for, a scalar or RECORD_BASE plus a record, and its first entry in
                                 // `method_table_functions`; one a pair of the two
            method_table_functions, // a function's index a member, each table's a run in the interface's member order
            record_layouts,      // a host's struct's layout as it declares it (plans/007-boundary 01 H5), each a run in the
                                 // records' order: its size, its alignment, then each field's offset, rising
            host_types,          // a word a type of its host the program uses (plans/007-boundary 01 Y3, D18): its text
                                 // form, which names it and holds what it is; rising
            host_constants,      // five words a constant of its host's: its name's place in `host_names` and its length, its
                                 // type's text form, and its value's low and high words; by their names, rising
            host_functions,      // nine words a function of its host's it calls (plans/007-boundary 02 B1, N9): its names'
                                 // first byte in `host_names`, its module's path's length, or 0 for a method, 1 plus
                                 // its type's form for one and else 0, its own name's length, a dot after its module's;
                                 // its signature; its effect; its first form in `host_function_forms`; its first trap
                                 // in `host_function_traps`, and their count
            host_function_forms, // a word a form, each function's a run: its parameters', then its declared results'
            host_function_traps, // a word a trap a function may raise, each function's a run: its index in `host_traps`
            host_traps,          // three words a trap of its host's: its names' first byte in `host_names`, its module's
                                 // path's length and its own name's, a dot after it
            host_names,          // the constants' names, `test.LIMIT`, in their order, then the functions' and then the
                                 // traps', each after the previous
            entry_forms,         // a word a form, each callable function's a run, as `host_function_forms` holds them, in
                                 // the name index's order (03-2)
            root_path,           // the root module's path, `main` (03 Q6)
            type_defaults,       // four words a field whose default its struct gives itself, in a struct a host may keep a
                                 // value of (03-3): the struct's text form and the field's place in it, rising, and
                                 // the value, low word first, as a host constant's is held; or 0,
                                 // with _DEFAULT_PAST in the field's word (05-3)
            modules,             // two words a module of the program's (05-3): its path's text and its first declaration
            declarations,        // five words a declaration (declaration_t): its name's text; its kind, its flags from
                                 // the ninth bit; its form; its first member, whose run ends where the next
                                 // declaration's begins; and what it holds, an instance's its origin
            members,             // five words a member (member_t), the declarations' own, then the members': its name's
                                 // text; its kind, its mode from the ninth bit; its form and its written type's text,
                                 // or a case's value, low word first; and its first member, whose run ends where the
                                 // next member's begins
            documentation,       // two words a comment: its holder, a declaration or, past the last one, a member, each
                                 // past the one before it; and its text
            annotations,         // four words an annotation: its holder, none before the one before it; its name's text;
                                 // its array and its element there
            declaration_places,  // a declaration's name's debug_position_t, five words, with debug information alone
            declared_text,       // the texts the rows above name by their numbers, NOT_LISTED for none: a word holding
                                 // their count, then where each ends among the bytes that follow, each text once, in
                                 // the order the rows first name them
            count,               // not a section: how many there are, which a section added moves (AQ249)
        };

        static_assert(SECTION_COUNT == static_cast<uint32_t>(_section_t::count), "a section for each of the block's parts");

        // A range of the builder's sources as its debug info names it (bytecode_program.cpp).
        debug_position_t position_of(const builder_t *builder, source::range_t range);

        // The `paths` section, with debug info (plans/003 09 R15): a word holding the files' count, then each file's
        // path as its first byte and its length, from the bytes' start, then the bytes, each path where the previous
        // ended, none empty. Without debug info it is empty.
        struct _path_t
        {
            uint32_t first;
            uint32_t length;
        };

        struct _extent_t
        {
            uint32_t offset; // bytes from the block's start
            uint32_t size;   // bytes
        };

        struct _header_t
        {
            uint32_t magic;
            uint32_t version;
            uint32_t flags;
            uint32_t function_count;
            _extent_t sections[SECTION_COUNT];
        };

        // What is read in place, as the builder writes it: a record and a debug entry as 32-bit words with no padding,
        // a type and a mode a byte, so a change to one of them, or to source::range_t, fails the build, not a loaded
        // file.
        static_assert(sizeof(_function_record_t) == 33 * sizeof(uint32_t) && alignof(_function_record_t) == alignof(uint32_t), "a function's record is 33 words, read in place");
        static_assert(sizeof(inlined_call_t) == 11 * sizeof(uint32_t) && sizeof(inlined_run_t) == 2 * sizeof(uint32_t) && alignof(inlined_call_t) == alignof(uint32_t), "an inlined call is eleven words and a run two, read in place");
        static_assert(sizeof(string_header_t) == 12 && alignof(string_header_t) == alignof(uint32_t), "a string's header is three words, read in place");
        static_assert(sizeof(slot_t) == 3 * sizeof(uint32_t) && alignof(slot_t) == alignof(uint32_t), "a slot is three words, read in place");
        static_assert(sizeof(text_form_t) == 6 * sizeof(uint32_t) && sizeof(text_child_t) == 5 * sizeof(uint32_t) && sizeof(text_format_t) == 3 * sizeof(uint32_t) && alignof(text_form_t) == alignof(uint32_t),
                      "a text form is six words, a child five and a format three, read in place");
        static_assert(sizeof(debug_position_t) == 20 && alignof(debug_position_t) == alignof(uint32_t), "a position is five words");
        static_assert(sizeof(debug_entry_t) == 32 && alignof(debug_entry_t) <= 8 && offsetof(debug_entry_t, offset) == 0 && offsetof(debug_entry_t, range) == 4 && offsetof(debug_entry_t, position) == 12,
                      "a debug entry is its offset, range and position, eight words");
        static_assert(sizeof(_path_t) == 8, "a path's place is two words");
        static_assert(sizeof(source::range_t) == 8 && offsetof(source::range_t, start) == 0 && offsetof(source::range_t, end) == 4, "a range is its start and end, two words");
        static_assert(sizeof(type_t) == 1 && sizeof(parameter_mode_t) == 1, "a type and a mode are a byte each");
        static_assert(sizeof(_extent_t) == 8 && alignof(_header_t) <= 8, "the header is words, read in place at the block's start, which is aligned to 16");

        // The format's fingerprint (AQ378, plans/006-abstraction 01 R4): FNV-1a over everything a saved program's
        // meaning hangs on, each opcode row in order by name with its page and format, the members of the block's
        // sections, record kinds, slot kinds, parameter modes, host's effects, array methods, built-ins, traps, types
        // and text kinds, each in its order by name (AQ380, AQ385), and the sizes read in place, held against
        // `_FINGERPRINT` by the static_assert below. A change to any of them fails the build until the recorded value
        // is brought up to date, and the cut tool (tools/verification/format_check.py) refuses a cut whose recorded
        // fingerprint differs from its base commit's while `_VERSION` does not, so no change of meaning keeps a version
        // a program saved before it would load under (005/07-2 and 07-3c moved extended codes under 13).
        struct _fingerprint_row_t
        {
            const char *name;
            page_t page;
            format_t format;
        };

        constexpr _fingerprint_row_t _FINGERPRINT_ROWS[] = {
#define PYCO_SCRIPT_OPCODE(name, format, page, result, operands, traps, evaluation, kind, other, writes, semantics) {#name, page_t::page, format_t::format},
#include "opcodes.inc"
#undef PYCO_SCRIPT_OPCODE
        };

        constexpr uint64_t _fingerprint_word(uint64_t hash, uint64_t word)
        {
            for (uint32_t byte = 0; byte < 8; byte++)
            {
                hash = (hash ^ ((word >> (8 * byte)) & 0xFF)) * 1099511628211ull;
            }
            return hash;
        }

        // Each list a saved program's meaning reads, member by member in its order (AQ380): an enum's by each of its
        // enumerators named here in a fixed order, its name and its value hashed, so two exchanged, or one taken out
        // and another put in at its position, change the hash (AQ385: by its value alone, a member replaced in place
        // left the values 0 to N - 1 and the hash as it was); each list's count asserted beside it, so a member added
        // and left out fails the build.
        struct _fingerprint_member_t
        {
            const char *name;
            uint32_t value;
        };
#define PYCO_SCRIPT_FINGERPRINT_MEMBER(type, member) _fingerprint_member_t{#member, static_cast<uint32_t>(type::member)}

        constexpr _fingerprint_member_t _FINGERPRINT_SECTIONS[] = {PYCO_SCRIPT_FINGERPRINT_MEMBER(_section_t, functions), PYCO_SCRIPT_FINGERPRINT_MEMBER(_section_t, types), PYCO_SCRIPT_FINGERPRINT_MEMBER(_section_t, constants), PYCO_SCRIPT_FINGERPRINT_MEMBER(_section_t, code), PYCO_SCRIPT_FINGERPRINT_MEMBER(_section_t, table_directory), PYCO_SCRIPT_FINGERPRINT_MEMBER(_section_t, tables),
                                                        PYCO_SCRIPT_FINGERPRINT_MEMBER(_section_t, names), PYCO_SCRIPT_FINGERPRINT_MEMBER(_section_t, name_index), PYCO_SCRIPT_FINGERPRINT_MEMBER(_section_t, debug), PYCO_SCRIPT_FINGERPRINT_MEMBER(_section_t, modes), PYCO_SCRIPT_FINGERPRINT_MEMBER(_section_t, paths), PYCO_SCRIPT_FINGERPRINT_MEMBER(_section_t, records),
                                                        PYCO_SCRIPT_FINGERPRINT_MEMBER(_section_t, record_fields), PYCO_SCRIPT_FINGERPRINT_MEMBER(_section_t, slots), PYCO_SCRIPT_FINGERPRINT_MEMBER(_section_t, inlined_calls), PYCO_SCRIPT_FINGERPRINT_MEMBER(_section_t, inlined_runs), PYCO_SCRIPT_FINGERPRINT_MEMBER(_section_t, memory_constants), PYCO_SCRIPT_FINGERPRINT_MEMBER(_section_t, memory_bytes), PYCO_SCRIPT_FINGERPRINT_MEMBER(_section_t, string_directory),
                                                        PYCO_SCRIPT_FINGERPRINT_MEMBER(_section_t, strings), PYCO_SCRIPT_FINGERPRINT_MEMBER(_section_t, text_forms), PYCO_SCRIPT_FINGERPRINT_MEMBER(_section_t, text_children), PYCO_SCRIPT_FINGERPRINT_MEMBER(_section_t, text_formats), PYCO_SCRIPT_FINGERPRINT_MEMBER(_section_t, text_names),
                                                        PYCO_SCRIPT_FINGERPRINT_MEMBER(_section_t, array_directory), PYCO_SCRIPT_FINGERPRINT_MEMBER(_section_t, array_bytes), PYCO_SCRIPT_FINGERPRINT_MEMBER(_section_t, constant_references), PYCO_SCRIPT_FINGERPRINT_MEMBER(_section_t, map_directory),
                                                        PYCO_SCRIPT_FINGERPRINT_MEMBER(_section_t, map_bytes), PYCO_SCRIPT_FINGERPRINT_MEMBER(_section_t, signatures), PYCO_SCRIPT_FINGERPRINT_MEMBER(_section_t, signature_slots),
                                                        PYCO_SCRIPT_FINGERPRINT_MEMBER(_section_t, method_tables), PYCO_SCRIPT_FINGERPRINT_MEMBER(_section_t, method_table_functions),
                                                        PYCO_SCRIPT_FINGERPRINT_MEMBER(_section_t, record_layouts), PYCO_SCRIPT_FINGERPRINT_MEMBER(_section_t, host_types), PYCO_SCRIPT_FINGERPRINT_MEMBER(_section_t, host_constants),
                                                        PYCO_SCRIPT_FINGERPRINT_MEMBER(_section_t, host_functions), PYCO_SCRIPT_FINGERPRINT_MEMBER(_section_t, host_function_forms),
                                                        PYCO_SCRIPT_FINGERPRINT_MEMBER(_section_t, host_function_traps), PYCO_SCRIPT_FINGERPRINT_MEMBER(_section_t, host_traps),
                                                        PYCO_SCRIPT_FINGERPRINT_MEMBER(_section_t, host_names), PYCO_SCRIPT_FINGERPRINT_MEMBER(_section_t, entry_forms), PYCO_SCRIPT_FINGERPRINT_MEMBER(_section_t, root_path), PYCO_SCRIPT_FINGERPRINT_MEMBER(_section_t, type_defaults),
                                                        PYCO_SCRIPT_FINGERPRINT_MEMBER(_section_t, modules),
                                                        PYCO_SCRIPT_FINGERPRINT_MEMBER(_section_t, declarations),
                                                        PYCO_SCRIPT_FINGERPRINT_MEMBER(_section_t, members),
                                                        PYCO_SCRIPT_FINGERPRINT_MEMBER(_section_t, documentation),
                                                        PYCO_SCRIPT_FINGERPRINT_MEMBER(_section_t, annotations),
                                                        PYCO_SCRIPT_FINGERPRINT_MEMBER(_section_t, declaration_places),
                                                        PYCO_SCRIPT_FINGERPRINT_MEMBER(_section_t, declared_text)};
        static_assert(sizeof(_FINGERPRINT_SECTIONS) / sizeof(_FINGERPRINT_SECTIONS[0]) == SECTION_COUNT, "every section in the fingerprint (AQ380)");
        constexpr _fingerprint_member_t _FINGERPRINT_RECORD_KINDS[] = {PYCO_SCRIPT_FINGERPRINT_MEMBER(record_kind_t, structure), PYCO_SCRIPT_FINGERPRINT_MEMBER(record_kind_t, enumeration), PYCO_SCRIPT_FINGERPRINT_MEMBER(record_kind_t, optional), PYCO_SCRIPT_FINGERPRINT_MEMBER(record_kind_t, string), PYCO_SCRIPT_FINGERPRINT_MEMBER(record_kind_t, array), PYCO_SCRIPT_FINGERPRINT_MEMBER(record_kind_t, fixed),
                                                               PYCO_SCRIPT_FINGERPRINT_MEMBER(record_kind_t, map), PYCO_SCRIPT_FINGERPRINT_MEMBER(record_kind_t, span), PYCO_SCRIPT_FINGERPRINT_MEMBER(record_kind_t, vector), PYCO_SCRIPT_FINGERPRINT_MEMBER(record_kind_t, quaternion), PYCO_SCRIPT_FINGERPRINT_MEMBER(record_kind_t, matrix), PYCO_SCRIPT_FINGERPRINT_MEMBER(record_kind_t, function),
                                                               PYCO_SCRIPT_FINGERPRINT_MEMBER(record_kind_t, interface)};
        static_assert(sizeof(_FINGERPRINT_RECORD_KINDS) / sizeof(_FINGERPRINT_RECORD_KINDS[0]) == RECORD_KIND_COUNT, "every record kind in the fingerprint (AQ380)");
        constexpr _fingerprint_member_t _FINGERPRINT_SLOT_KINDS[] = {PYCO_SCRIPT_FINGERPRINT_MEMBER(slot_kind_t, memory), PYCO_SCRIPT_FINGERPRINT_MEMBER(slot_kind_t, parameter), PYCO_SCRIPT_FINGERPRINT_MEMBER(slot_kind_t, result), PYCO_SCRIPT_FINGERPRINT_MEMBER(slot_kind_t, captures)};
        static_assert(sizeof(_FINGERPRINT_SLOT_KINDS) / sizeof(_FINGERPRINT_SLOT_KINDS[0]) == SLOT_KIND_COUNT, "every slot kind in the fingerprint (AQ380)");
        constexpr _fingerprint_member_t _FINGERPRINT_MODES[] = {PYCO_SCRIPT_FINGERPRINT_MEMBER(parameter_mode_t, value), PYCO_SCRIPT_FINGERPRINT_MEMBER(parameter_mode_t, reference), PYCO_SCRIPT_FINGERPRINT_MEMBER(parameter_mode_t, mutable_reference)};
        static_assert(sizeof(_FINGERPRINT_MODES) / sizeof(_FINGERPRINT_MODES[0]) == PARAMETER_MODE_COUNT, "every mode in the fingerprint (AQ380)");
        constexpr _fingerprint_member_t _FINGERPRINT_EFFECTS[] = {PYCO_SCRIPT_FINGERPRINT_MEMBER(host_effect_t, writes), PYCO_SCRIPT_FINGERPRINT_MEMBER(host_effect_t, reads), PYCO_SCRIPT_FINGERPRINT_MEMBER(host_effect_t, pure),
                                                           PYCO_SCRIPT_FINGERPRINT_MEMBER(host_effect_t, may_call_script), PYCO_SCRIPT_FINGERPRINT_MEMBER(host_effect_t, event)};
        static_assert(sizeof(_FINGERPRINT_EFFECTS) / sizeof(_FINGERPRINT_EFFECTS[0]) == HOST_EFFECT_COUNT, "every effect of a host's function in the fingerprint (AQ736)");
        constexpr _fingerprint_member_t _FINGERPRINT_METHODS[] = {PYCO_SCRIPT_FINGERPRINT_MEMBER(array_method_t, last), PYCO_SCRIPT_FINGERPRINT_MEMBER(array_method_t, remove), PYCO_SCRIPT_FINGERPRINT_MEMBER(array_method_t, remove_record), PYCO_SCRIPT_FINGERPRINT_MEMBER(array_method_t, clear), PYCO_SCRIPT_FINGERPRINT_MEMBER(array_method_t, contains),
                                                           PYCO_SCRIPT_FINGERPRINT_MEMBER(array_method_t, index_of), PYCO_SCRIPT_FINGERPRINT_MEMBER(array_method_t, sort), PYCO_SCRIPT_FINGERPRINT_MEMBER(array_method_t, reversed), PYCO_SCRIPT_FINGERPRINT_MEMBER(array_method_t, swap), PYCO_SCRIPT_FINGERPRINT_MEMBER(array_method_t, sort_by)};
        static_assert(sizeof(_FINGERPRINT_METHODS) / sizeof(_FINGERPRINT_METHODS[0]) == ARRAY_METHOD_COUNT, "every array method in the fingerprint (AQ380)");
        constexpr _fingerprint_member_t _FINGERPRINT_BUILT_INS[] = {PYCO_SCRIPT_FINGERPRINT_MEMBER(built_in_t, text), PYCO_SCRIPT_FINGERPRINT_MEMBER(built_in_t, contains), PYCO_SCRIPT_FINGERPRINT_MEMBER(built_in_t, starts_with), PYCO_SCRIPT_FINGERPRINT_MEMBER(built_in_t, ends_with), PYCO_SCRIPT_FINGERPRINT_MEMBER(built_in_t, find), PYCO_SCRIPT_FINGERPRINT_MEMBER(built_in_t, trim),
                                                         PYCO_SCRIPT_FINGERPRINT_MEMBER(built_in_t, to_upper), PYCO_SCRIPT_FINGERPRINT_MEMBER(built_in_t, to_lower), PYCO_SCRIPT_FINGERPRINT_MEMBER(built_in_t, repeat), PYCO_SCRIPT_FINGERPRINT_MEMBER(built_in_t, join), PYCO_SCRIPT_FINGERPRINT_MEMBER(built_in_t, pad_left), PYCO_SCRIPT_FINGERPRINT_MEMBER(built_in_t, pad_right),
                                                         PYCO_SCRIPT_FINGERPRINT_MEMBER(built_in_t, from_bytes), PYCO_SCRIPT_FINGERPRINT_MEMBER(built_in_t, to_bytes), PYCO_SCRIPT_FINGERPRINT_MEMBER(built_in_t, parse_int), PYCO_SCRIPT_FINGERPRINT_MEMBER(built_in_t, parse_float)};
        static_assert(sizeof(_FINGERPRINT_BUILT_INS) / sizeof(_FINGERPRINT_BUILT_INS[0]) == BUILT_IN_COUNT, "every built-in in the fingerprint (AQ380)");
        constexpr _fingerprint_member_t _FINGERPRINT_TRAPS[] = {PYCO_SCRIPT_FINGERPRINT_MEMBER(trap_t, none), PYCO_SCRIPT_FINGERPRINT_MEMBER(trap_t, integer_overflow), PYCO_SCRIPT_FINGERPRINT_MEMBER(trap_t, division_by_zero), PYCO_SCRIPT_FINGERPRINT_MEMBER(trap_t, shift_out_of_range), PYCO_SCRIPT_FINGERPRINT_MEMBER(trap_t, conversion_out_of_range),
                                                 PYCO_SCRIPT_FINGERPRINT_MEMBER(trap_t, assertion_failed), PYCO_SCRIPT_FINGERPRINT_MEMBER(trap_t, budget_exhausted), PYCO_SCRIPT_FINGERPRINT_MEMBER(trap_t, stack_overflow), PYCO_SCRIPT_FINGERPRINT_MEMBER(trap_t, out_of_memory), PYCO_SCRIPT_FINGERPRINT_MEMBER(trap_t, none_unwrapped),
                                                 PYCO_SCRIPT_FINGERPRINT_MEMBER(trap_t, failure_unwrapped), PYCO_SCRIPT_FINGERPRINT_MEMBER(trap_t, index_out_of_bounds), PYCO_SCRIPT_FINGERPRINT_MEMBER(trap_t, string_boundary), PYCO_SCRIPT_FINGERPRINT_MEMBER(trap_t, array_empty), PYCO_SCRIPT_FINGERPRINT_MEMBER(trap_t, empty_separator),
                                                 PYCO_SCRIPT_FINGERPRINT_MEMBER(trap_t, invalid_step), PYCO_SCRIPT_FINGERPRINT_MEMBER(trap_t, negative_count),
                                                 PYCO_SCRIPT_FINGERPRINT_MEMBER(trap_t, empty_interface), PYCO_SCRIPT_FINGERPRINT_MEMBER(trap_t, host_trap),
                                                 PYCO_SCRIPT_FINGERPRINT_MEMBER(trap_t, host_breach), PYCO_SCRIPT_FINGERPRINT_MEMBER(trap_t, no_host)};
        static_assert(sizeof(_FINGERPRINT_TRAPS) / sizeof(_FINGERPRINT_TRAPS[0]) == TRAP_COUNT, "every trap in the fingerprint (AQ380)");
        constexpr _fingerprint_member_t _FINGERPRINT_TYPES[] = {PYCO_SCRIPT_FINGERPRINT_MEMBER(type_t, boolean), PYCO_SCRIPT_FINGERPRINT_MEMBER(type_t, int8), PYCO_SCRIPT_FINGERPRINT_MEMBER(type_t, int16), PYCO_SCRIPT_FINGERPRINT_MEMBER(type_t, int32), PYCO_SCRIPT_FINGERPRINT_MEMBER(type_t, int64), PYCO_SCRIPT_FINGERPRINT_MEMBER(type_t, uint8), PYCO_SCRIPT_FINGERPRINT_MEMBER(type_t, uint16), PYCO_SCRIPT_FINGERPRINT_MEMBER(type_t, uint32),
                                                 PYCO_SCRIPT_FINGERPRINT_MEMBER(type_t, uint64), PYCO_SCRIPT_FINGERPRINT_MEMBER(type_t, float32), PYCO_SCRIPT_FINGERPRINT_MEMBER(type_t, float64), PYCO_SCRIPT_FINGERPRINT_MEMBER(type_t, address)};
        static_assert(sizeof(_FINGERPRINT_TYPES) / sizeof(_FINGERPRINT_TYPES[0]) == TYPE_COUNT + 1, "every type, the address too, in the fingerprint (AQ380)");
        // A function's record's bits (006/01 R24, AQ387), each by name and value, the verifier's mask exactly theirs.
        constexpr _fingerprint_member_t _FINGERPRINT_FUNCTION_FLAGS[] = {{"no_source", FUNCTION_NO_SOURCE}};
        constexpr uint32_t _fingerprint_mask()
        {
            uint32_t mask = 0;
            for (const _fingerprint_member_t &member : _FINGERPRINT_FUNCTION_FLAGS)
            {
                mask |= member.value;
            }
            return mask;
        }
        static_assert(_fingerprint_mask() == FUNCTION_FLAGS, "every function flag in the fingerprint, and no other (AQ387)");
        // The text kinds, an .inc list, by name in their order.
        constexpr const char *_FINGERPRINT_TEXT_KINDS[] = {
#define PYCO_SCRIPT_TEXT_KIND(name, written) #name,
#include "text_kinds.inc"
#undef PYCO_SCRIPT_TEXT_KIND
        };
        static_assert(sizeof(_FINGERPRINT_TEXT_KINDS) / sizeof(_FINGERPRINT_TEXT_KINDS[0]) == TEXT_KIND_COUNT, "every text kind in the fingerprint (AQ380)");

        constexpr uint64_t _fingerprint_name(uint64_t hash, const char *name)
        {
            for (const char *at = name; *at != 0; at++)
            {
                hash = (hash ^ static_cast<uint8_t>(*at)) * 1099511628211ull;
            }
            return (hash ^ 0xFFu) * 1099511628211ull; // a name's end, so two names are never read as one
        }

        template <uint32_t N>
        constexpr uint64_t _fingerprint_list(uint64_t hash, const _fingerprint_member_t (&list)[N])
        {
            hash = _fingerprint_word(hash, N);
            for (const _fingerprint_member_t &member : list)
            {
                hash = _fingerprint_word(_fingerprint_name(hash, member.name), member.value);
            }
            return hash;
        }
#undef PYCO_SCRIPT_FINGERPRINT_MEMBER

        constexpr uint64_t _fingerprint()
        {
            uint64_t hash = 14695981039346656037ull;
            for (const _fingerprint_row_t &row : _FINGERPRINT_ROWS)
            {
                hash = _fingerprint_name(hash, row.name);
                hash = _fingerprint_word(hash, uint64_t{static_cast<uint8_t>(row.page)} << 8 | static_cast<uint8_t>(row.format));
            }
            hash = _fingerprint_list(hash, _FINGERPRINT_SECTIONS);
            hash = _fingerprint_list(hash, _FINGERPRINT_RECORD_KINDS);
            hash = _fingerprint_list(hash, _FINGERPRINT_SLOT_KINDS);
            hash = _fingerprint_list(hash, _FINGERPRINT_MODES);
            hash = _fingerprint_list(hash, _FINGERPRINT_EFFECTS);
            hash = _fingerprint_list(hash, _FINGERPRINT_METHODS);
            hash = _fingerprint_list(hash, _FINGERPRINT_BUILT_INS);
            hash = _fingerprint_list(hash, _FINGERPRINT_TRAPS);
            hash = _fingerprint_list(hash, _FINGERPRINT_TYPES);
            hash = _fingerprint_list(hash, _FINGERPRINT_FUNCTION_FLAGS);
            for (const char *name : _FINGERPRINT_TEXT_KINDS)
            {
                hash = _fingerprint_name(hash, name);
            }
            const uint64_t sizes[] = {sizeof(inlined_call_t), sizeof(inlined_run_t), _RECORD_WORDS, _SIGNATURE_WORDS, _METHOD_TABLE_WORDS, _HOST_CONSTANT_WORDS, _HOST_FUNCTION_WORDS, _HOST_TRAP_WORDS, _CALLABLE_WORDS, _TYPE_DEFAULT_WORDS, sizeof(_header_t), sizeof(_function_record_t), sizeof(slot_t), sizeof(string_header_t), sizeof(text_form_t), sizeof(text_child_t),
                                      sizeof(text_format_t), sizeof(debug_entry_t), sizeof(array_header_t), sizeof(map_header_t), sizeof(span_slot_t), sizeof(function_slot_t)};
            for (uint64_t size : sizes)
            {
                hash = _fingerprint_word(hash, size);
            }
            return hash;
        }

        constexpr uint64_t _FINGERPRINT = 0x106ec834e8f1179eull; // 008/06-4, version 36
        static_assert(_fingerprint() == _FINGERPRINT, "the format's fingerprint is its recorded one: bring `_FINGERPRINT` up to date, and `_VERSION` with it (AQ378)");

        // Names in the order the name index keeps and `find` searches: byte by byte, a prefix before what it begins.
        inline int32_t _compare_names(core::string_view_t first, core::string_view_t second)
        {
            uint32_t length = first.length < second.length ? first.length : second.length;
            for (uint32_t index = 0; index < length; index++)
            {
                uint8_t left = static_cast<uint8_t>(first.data[index]);
                uint8_t right = static_cast<uint8_t>(second.data[index]);
                if (left != right)
                {
                    return left < right ? -1 : 1;
                }
            }
            return first.length == second.length ? 0 : (first.length < second.length ? -1 : 1);
        }
    } // namespace bytecode
} // namespace pyco_script
