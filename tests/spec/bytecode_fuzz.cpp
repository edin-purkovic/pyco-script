// tests/spec/bytecode_fuzz.cpp - the bytecode fuzz (plans/003 08 R8, R22, R24, V12): every example of docs/language
// that compiles, generated at O0 and optimized, its block copied to an allocation of exactly its size and mutated one
// way, then verified on the heap, whose verdict is accepted or rejected and never refused. A rejection is counted by
// its rule. An accepted mutant runs each of its functions in the evaluator's trusting mode, where a broken assumption
// is the verifier's gap, then on the VM, held to the evaluator's run (plans/003 09 R8), whose debug net asserts what
// the verifier proved, and is read as the API reads it, its names and modes and a trapping run's position and path
// (plans/003 10 R11); on `sanitize` ASan and UBSan watch the verifier and the runs alike. The mutations are blind (a
// bit, a byte, a word) and structured, each found in the unmutated block, so the structured ones reach the code's
// rules: an instruction's register, opcode or second word, a record's field, a section's extent, a table's word, a
// table directory's entry, near or far past the tables, which table_extent must reject, a debug entry, a switch's table
// named by a second switch or by none (AQ14), or its index moved past its function's tables, which table_index must
// reject, a load's type, a trap's code, a parameter's mode (plans/003 09 R14), a read after a call moved into its
// clobber (DV2's, plans/003 10 R12); the mutations of a table and of a trap drawn from the blocks that have one, so
// each rule is reached by aim, not by chance (AQ39); the block itself cut short or misaligned, each copied to an
// allocation of exactly its bytes (R23); and three that keep the program valid, which the verifier must accept: two
// independent instructions swapped, two registers exchanged over a function, and a call without arguments run twice.
// Such a mutant must also compute what its unmutated block computes (BF3's oracle): a mutation the verifier can't tell
// from a valid one, such as a branch moved by one instruction, is caught by what it computes. With structs, a memory
// section's word and a memory row's operand, drawn from the blocks with records, and a field reference's offset or a
// call's window over one, drawn from the blocks with an address_field (plans/005-data 01 R20, R22a). With vectors, a
// vector row's destination moved onto a source, its count, its component, and a swizzle's other address made a
// register a scalar load wrote (005/08 R11, R12, AQ276); and a `quat`'s or a matrix's row made another's (08-2).

#include "cases.h"

#include "../bytecode/cases.h" // the hand-built struct program, a seed (plans/005-data 01 R20)

#include "differential/differential.h"
#include "differential/drawn_host.h"
#include "differential/drawn_layouts.h"
#include "differential/host_bridge.h"
#include "evaluator/evaluator.h"
#include "fuzzer/fuzzer.h"

#include <pyco-script/src/bytecode/block.h>
#include <pyco-script/src/codegen/codegen.h>

#include <stdio.h>
#include <string.h>

using namespace pyco_script;
using bytecode::format_t;
using bytecode::instruction_t;

struct _corpus_block_t
{
    uint32_t example;
    bool optimized;
    bytecode::verified_program_t program; // as codegen made and verified it, never mutated
};

enum class _mutation_t : uint32_t
{
    bit = 0,
    byte,
    word,
    register_byte,
    opcode_of_format,
    opcode_any,
    target,
    second_word,
    record_field,
    section,
    table_word,
    directory_entry,
    debug_entry,
    table_use,
    load_type,
    trap_code,
    parameter_mode,
    clobbered_read,
    swapped,
    renamed,
    cut,
    misaligned,
    call_duplicated,
    memory_section, // a word of the records, their fields, the slots or the struct constants (plans/005-data 01 R20)
    memory_operand, // a memory row's offset, record or constant index, its type, or a register it names
    field_reference, // an address_field's offset, or a call's window over a field's reference (plans/005-data 01 R22a)
    enumeration,     // an enum's: its constant's tag, its union, a case row's payload, a switch on its tag, its case list (03 C10)
    optional,        // an optional's: its constant's presence or value, a store, a `make_case`'s payload, a write into it (04 R10)
    string,          // a string's: its word read or written as a scalar, its bytes, a copy made a move, its slot (05 R10)
    text,            // a text form's kind, name, operand, children or child, a format's flags, a text write's built-in or format (05 R27)
    array,           // an array's: its length, a row's element type or record, its word as a scalar, a value its reference (06 R15)
    element,         // an element reference's: a place retargeted under it, its mode, its record, its index (06 R43)
    map,             // a map's: its length, two keys made equal, a row's record, its word, a constant's, a value its reference (07 Q18)
    span,            // a span's: its make undone, doubled or left, its slot read, a writable one made read, its record, its element (07 R27)
    vector,          // a vector row's: its destination moved onto a source, its count, its component, a swizzle's other (08 R11, R12)
    record_kind,     // a record's kind word made another kind, a case's payload's half the time (AQ295)
    function_value,  // a function value's: a signature's type, mode, count or slot's record, a function record's
                     // signature, a make's function or captures, a call's signature or value (006/01 Q11)
    interface,       // an interface value's: a table's function, held type, interface or run, a member's signature or
                     // `mutable` bit, a make's table, a member call's signature, row or value (006/02 Q13, R13)
    constant,        // a constant read in place: a slot's address made one's, and one made another, of its record, of
                     // another, one held apart, or none (006/05 R16)
    host,            // a declared layout's: its size, alignment, a field's offset, its record's place; a type or a constant of
                     // the host's: its form, its place, its value, its name (plans/007-boundary 01)
    zeroed,          // a run of 2 to 16 bytes made zero, the block's length kept (003/10-3-3; 005/11 R7)
    replaced,        // a run of 2 to 16 bytes made bytes drawn at random, the block's length kept (005/11 R7)
    count,
};

static const char *const _MUTATION_NAMES[] = {"a bit", "a byte", "a word", "a register", "an opcode of its format", "an opcode byte", "a target", "a second word", "a record's field", "a section's extent", "a table's word", "a table directory's entry", "a debug entry", "a table's switch", "a load's type", "a trap's code", "a parameter's mode", "a read moved into a call's clobber", "two independent instructions swapped", "a register renamed", "the block cut short", "the block misaligned", "a call duplicated", "a memory section's word", "a memory row's operand", "a field reference's offset or window", "an enum's tag, union, case or case list", "an optional's presence, value, store, payload or write", "a string's word, bytes, move or slot", "a text form's, a format's or a text write's", "an array's length, type, record, word or value", "an element reference's place, mode, record or index",
                                             "a map's length, keys, record, word, constant or value", "a span's make, slot, mode, record or element",
                                             "a vector row's operands, count or component", "a record's kind made another",
                                             "a function value's signature, record, make or call",
                                             "an interface value's table, member, make or member call", "a constant read in place made another", "a declared layout's or a host's", "a run of bytes zeroed",
                                             "a run of bytes replaced"};
static_assert(PYCO_SCRIPT_COUNT_OF(_MUTATION_NAMES) == static_cast<uint32_t>(_mutation_t::count), "a name for each mutation");

// The heap, whose blocks are exactly as large as asked for, as ASan sees them.
static const allocator_t *const HEAP = nullptr;

// A mutant's own allocation: its block's bytes exactly, after `offset` bytes, so a read past the block is ASan's to see
// and a read the offset misaligns UBSan's.
struct _copy_t
{
    uint8_t *allocation;
    uint32_t allocated;
    bytecode::program_t program;
};

// The first `size` bytes of `block`, `offset` bytes into an allocation of exactly that; false when the heap refused.
static bool _copy(const uint8_t *block, uint32_t size, uint32_t offset, _copy_t *copy)
{
    copy->allocated = size + offset;
    copy->allocation = static_cast<uint8_t *>(core::allocate(HEAP, copy->allocated, bytecode::PLACE_ALIGNMENT));
    copy->program = {.allocator = nullptr, .block = copy->allocation == nullptr ? nullptr : copy->allocation + offset, .size = size};
    if (copy->allocation != nullptr)
    {
        memcpy(copy->program.block, block, size);
    }
    return copy->allocation != nullptr;
}

// An allocation of exactly `size` bytes for a block built in it, nothing copied; false when the heap refused.
static bool _blank(uint32_t size, _copy_t *copy)
{
    copy->allocated = size;
    copy->allocation = static_cast<uint8_t *>(core::allocate(HEAP, size, bytecode::PLACE_ALIGNMENT));
    copy->program = {.allocator = nullptr, .block = copy->allocation, .size = size};
    return copy->allocation != nullptr;
}

static void _free_copy(_copy_t *copy)
{
    core::free(HEAP, copy->allocation, copy->allocated, bytecode::PLACE_ALIGNMENT);
    *copy = {};
}

// What a mutation changed, for a failure to name.
struct _change_t
{
    _mutation_t mutation;
    uint32_t offset; // in the block, in bytes
    uint64_t before; // the word, or an instruction's two, the second in the high half
    uint64_t after;
    uint32_t trapping_pairs; // a swap's: the independent pairs it turned away, both able to trap
    bool expects;            // an aimed mutation's: the verifier must reject it by `expected` (AQ39)
    bool rejects;            // an aimed mutation's: the verifier must reject it, by the first rule its change reaches
    bool entry_moved;        // a swap's: an instruction's debug entry moved with it
    bool on_node;            // an optional constant's mutation's: its constant holds a reference, a node or zeros (AQ336)
    bytecode::rule_t expected;
    uint32_t enum_kind;     // an enum's mutation's: which of the five, from 1 (005/03 C10)
    uint32_t optional_kind; // an optional's mutation's: which of the five, from 1 (005/04 R10)
    uint32_t string_kind;   // a string's mutation's: which of the six, from 1 (005/05 R10, 06 R41)
    uint32_t text_kind;     // a text form's mutation's: which of the eleven, from 1 (005/05 R27, 10-2 R10)
    uint32_t array_kind;    // an array's mutation's: which of the seven, from 1 (005/06 R15, R41, R25)
    uint32_t element_kind;  // an element reference's mutation's: which of the twenty-three, from 1 (005/06 R43)
    uint32_t map_kind;      // a map's mutation's: which of the ten, from 1 (005/07 Q18, AQ255, AQ262)
    uint32_t span_kind;     // a span's mutation's: which of the nine, from 1 (005/07 R23, R27, R28)
    uint32_t vector_kind;   // a vector's mutation's: which of the four, from 1 (005/08 R11, R12, AQ276)
    uint32_t function_kind; // a function value's mutation's: which of the nine, from 1 (006/01 Q11)
    uint32_t interface_kind; // an interface value's mutation's: which of the twelve, from 1 (006/02 R13)
    uint32_t constant_kind;  // a constant's read in place, its mutation's: which of the five, from 1 (006/05 R16)
    uint32_t host_kind;      // a declared layout's or a host's record's mutation's: which of the twenty-one, from 1 (007/01, 02)
    // An aimed mutation whose rule must fall at its own row (AQ262), its function and the row's word: a hole there
    // could let the verifier refuse the mutant later by the same rule.
    bool expects_here;
    uint32_t expected_function;
    uint32_t expected_offset;
};

constexpr uint32_t _ENUM_KINDS = 5;
constexpr uint32_t _OPTIONAL_KINDS = 5;
constexpr uint32_t _STRING_KINDS = 6;
constexpr uint32_t _TEXT_KINDS = 11;
constexpr uint32_t _ARRAY_KINDS = 7;
constexpr uint32_t _ELEMENT_KINDS = 23;
constexpr uint32_t _MAP_KINDS = 10;
constexpr uint32_t _SPAN_KINDS = 9;
constexpr uint32_t _FUNCTION_KINDS = 9;
constexpr uint32_t _INTERFACE_KINDS = 12;
constexpr uint32_t _CONSTANT_KINDS = 5;
constexpr uint32_t _HOST_KINDS = 21;
constexpr uint32_t _HOST_FUNCTION_KIND = 11; // the first of those of its functions
constexpr uint32_t _VECTOR_KINDS = 10;

// The block's 32-bit word at byte `offset`, read and written through memcpy, as the block's alignment may not hold.
static uint32_t _word_at(const uint8_t *block, uint32_t offset)
{
    uint32_t word = 0;
    memcpy(&word, block + offset, sizeof(word));
    return word;
}

static void _set_word(uint8_t *block, uint32_t offset, uint32_t word, _change_t *change)
{
    change->offset = offset;
    change->before = _word_at(block, offset);
    change->after = word;
    memcpy(block + offset, &word, sizeof(word));
}

// A table directory's entry far past the tables, from it to twice it: the table it names lies 4 to 8 GiB past them,
// where a read faults, so a verifier that reads a table before it checks where the table begins is seen.
static constexpr uint32_t _FAR_ENTRY = 1u << 30;

// A small value or any: the structured mutations mostly move a value by a little, so they meet the rules' edges.
static uint32_t _nudged(test::random_t *random, uint32_t value)
{
    switch (test::below(random, 4))
    {
    case 0:
        return value + 1;
    case 1:
        return value - 1;
    case 2:
        return test::below(random, 16);
    default:
        return static_cast<uint32_t>(test::next(random));
    }
}

// An instruction of the unmutated block, at random: its function, its word offset there, its byte offset in the block,
// and its decoding. False when the block has no code.
static bool _pick_instruction(const bytecode::program_t *program, test::random_t *random, uint32_t *function, uint32_t *offset, instruction_t *instruction, uint32_t *words)
{
    uint32_t count = bytecode::function_count(program);
    if (count == 0)
    {
        return false;
    }
    *function = test::below(random, count);
    bytecode::function_t chosen = bytecode::function(program, *function);
    uint32_t instructions = 0;
    for (uint32_t at = 0; at < chosen.code.count && bytecode::decode(chosen.code.data, chosen.code.count, at, instruction, words); at += *words)
    {
        instructions++;
    }
    uint32_t pick = test::below(random, instructions > 0 ? instructions : 1);
    for (uint32_t at = 0, index = 0; at < chosen.code.count && bytecode::decode(chosen.code.data, chosen.code.count, at, instruction, words); at += *words, index++)
    {
        if (index == pick)
        {
            *offset = static_cast<uint32_t>(reinterpret_cast<const uint8_t *>(chosen.code.data + at) - program->block);
            return true;
        }
    }
    return false;
}

// Another opcode of the instruction's format and page, so the mutant still decodes to its operands.
static bytecode::opcode_t _another_of_format(test::random_t *random, bytecode::opcode_t opcode)
{
    const bytecode::opcode_info_t &info = bytecode::opcode_info(opcode);
    uint32_t candidates = 0;
    for (uint32_t code = 0; code < bytecode::opcode_count(); code++)
    {
        const bytecode::opcode_info_t &other = bytecode::opcode_info(static_cast<bytecode::opcode_t>(code));
        candidates += other.format == info.format && other.page == info.page ? 1 : 0;
    }
    uint32_t pick = test::below(random, candidates);
    for (uint32_t code = 0; code < bytecode::opcode_count(); code++)
    {
        const bytecode::opcode_info_t &other = bytecode::opcode_info(static_cast<bytecode::opcode_t>(code));
        if (other.format == info.format && other.page == info.page && pick-- == 0)
        {
            return static_cast<bytecode::opcode_t>(code);
        }
    }
    return opcode;
}

// The two-word instruction at byte `offset` of the block replaced by `instruction`, two words too.
static void _set_instruction(uint8_t *block, uint32_t offset, const instruction_t &instruction, _change_t *change)
{
    uint32_t encoded[2] = {};
    PYCO_SCRIPT_UNUSED(bytecode::encode(instruction, encoded));
    change->offset = offset;
    change->before = _word_at(block, offset) | static_cast<uint64_t>(_word_at(block, offset + 4)) << 32;
    change->after = encoded[0] | static_cast<uint64_t>(encoded[1]) << 32;
    memcpy(block + offset, encoded, sizeof(encoded));
}

// A switch of the unmutated block, at random, its table named by a second switch, another two-word instruction of its
// function made one, or by none, the switch made a jump to its default (AQ14), so table_use is reached whether or not
// any function has two switches; or the switch's index moved past its function's tables, a little or far, which
// table_index must reject (AQ39). False when the block has no switch.
static bool _misuse_a_table(const bytecode::program_t *program, uint8_t *block, test::random_t *random, _change_t *change)
{
    instruction_t instruction = {};
    uint32_t words = 0;
    uint32_t switches = 0;
    for (uint32_t function = 0; function < bytecode::function_count(program); function++)
    {
        bytecode::function_t chosen = bytecode::function(program, function);
        for (uint32_t at = 0; at < chosen.code.count && bytecode::decode(chosen.code.data, chosen.code.count, at, &instruction, &words); at += words)
        {
            switches += bytecode::opcode_info(instruction.opcode).format == format_t::switch_table ? 1 : 0;
        }
    }
    if (switches == 0)
    {
        return false;
    }
    uint32_t pick = test::below(random, switches);
    uint32_t shape = test::below(random, 3);
    bool twice = shape == 0;
    for (uint32_t function = 0; function < bytecode::function_count(program); function++)
    {
        bytecode::function_t chosen = bytecode::function(program, function);
        for (uint32_t at = 0; at < chosen.code.count && bytecode::decode(chosen.code.data, chosen.code.count, at, &instruction, &words); at += words)
        {
            if (bytecode::opcode_info(instruction.opcode).format != format_t::switch_table || pick-- != 0)
            {
                continue;
            }
            if (shape == 2)
            {
                uint32_t past = chosen.table_count + (test::below(random, 2) == 0 ? test::below(random, 4) : test::below(random, _FAR_ENTRY));
                instruction_t moved = {.opcode = instruction.opcode, .a = instruction.a, .b = 0, .c = 0, .d = 0, .word = past};
                _set_instruction(block, static_cast<uint32_t>(reinterpret_cast<const uint8_t *>(chosen.code.data + at) - program->block), moved, change);
                change->expects = true;
                change->expected = bytecode::rule_t::table_index;
                return true;
            }
            instruction_t other = {};
            uint32_t other_words = 0;
            for (uint32_t second = 0; twice && second < chosen.code.count && bytecode::decode(chosen.code.data, chosen.code.count, second, &other, &other_words); second += other_words)
            {
                if (second != at && other_words == 2)
                {
                    instruction_t named = {.opcode = instruction.opcode, .a = instruction.a, .b = 0, .c = 0, .d = 0, .word = instruction.word};
                    _set_instruction(block, static_cast<uint32_t>(reinterpret_cast<const uint8_t *>(chosen.code.data + second) - program->block), named, change);
                    return true;
                }
            }
            instruction_t jump = {.opcode = bytecode::opcode_t::jump, .a = 0, .b = 0, .c = 0, .d = 0, .word = static_cast<uint32_t>(bytecode::table(program, function, instruction.word).default_offset)};
            _set_instruction(block, static_cast<uint32_t>(reinterpret_cast<const uint8_t *>(chosen.code.data + at) - program->block), jump, change);
            return true;
        }
    }
    return false;
}

// An instruction of the unmutated block whose format `matches` takes, at random: its byte offset in the block and its
// decoding. False when the block has none.
static bool _pick_of_format(const bytecode::program_t *program, test::random_t *random, bool (*matches)(format_t), uint32_t *offset, instruction_t *instruction)
{
    uint32_t found = 0;
    uint32_t pick = UINT32_MAX;
    for (uint32_t pass = 0; pass < 2; pass++)
    {
        for (uint32_t function = 0; function < bytecode::function_count(program); function++)
        {
            bytecode::function_t chosen = bytecode::function(program, function);
            uint32_t words = 0;
            for (uint32_t at = 0; at < chosen.code.count && bytecode::decode(chosen.code.data, chosen.code.count, at, instruction, &words); at += words)
            {
                if (!matches(bytecode::opcode_info(instruction->opcode).format))
                {
                    continue;
                }
                if (pass == 0)
                {
                    found++;
                }
                else if (pick-- == 0)
                {
                    *offset = static_cast<uint32_t>(reinterpret_cast<const uint8_t *>(chosen.code.data + at) - program->block);
                    return true;
                }
            }
        }
        if (found == 0)
        {
            return false;
        }
        pick = test::below(random, found);
    }
    return false;
}

static bool _is_load(format_t format)
{
    return format == format_t::a_type_immediate || format == format_t::a_type_constant;
}

static bool _is_memory(format_t format)
{
    return format == format_t::frame_load || format == format_t::frame_store || format == format_t::through_load || format == format_t::through_store || format == format_t::address_of ||
           format == format_t::memory_copy || format == format_t::memory_constant || format == format_t::memory_zero || format == format_t::memory_compare || format == format_t::memory_field ||
           format == format_t::memory_case || format == format_t::case_load || format == format_t::case_at || format == format_t::case_make;
}

static bool _is_case(format_t format)
{
    return format == format_t::memory_case;
}

static bool _is_scalar_load(format_t format)
{
    return format == format_t::frame_load || format == format_t::through_load;
}

// ---- a function's rows as its code runs them (AQ680) ----------------------------------------------------------------
//
// What a mutation claims of a row is claimed of every path that reaches it, as the verifier's rules are asked: a walk
// of the rows in the order they stand meets a register's last writer in another arm of a branch, and finds a reference
// still read where the arm it stands in is done with it. So a function's rows are walked by where each goes.

constexpr uint32_t _AIMED_ROWS = 4096; // a function longer than this is passed over
constexpr uint32_t _NONE = UINT32_MAX;

// What a register holds as a row is reached, alike on every path that reaches it.
struct _traced_t
{
    uint32_t place;      // the slot's place its reference names, or _NONE
    uint32_t address_of; // the offset of the `address_of` that made it, in the block
    uint32_t element;    // the row index of the element row that made it, or _NONE
    bool field;          // a field of `place`'s slot or of the element's, by `address_field`
    bool apart;          // the paths bring references made apart, so it names none of them
    uint8_t loaded;      // for a value loaded from memory, its type and one, else 0
};

constexpr _traced_t _UNTRACED = {.place = _NONE, .address_of = 0, .element = _NONE, .field = false, .apart = false, .loaded = 0};

struct _flow_t
{
    instruction_t rows[_AIMED_ROWS];
    uint32_t offsets[_AIMED_ROWS];              // each row's, in the block
    bool reached[_AIMED_ROWS];
    _traced_t traces[_AIMED_ROWS * 256];        // each row's registers, `frame_size` of them, as it is reached
    bytecode::function_t shown;
    uint32_t function;
    uint32_t count;
};

// The one function's walk a mutation holds at a time, too large for the stack.
static _flow_t _flow;

static bool _is_element_row(const instruction_t &row);

static bool _ends_flow(format_t format)
{
    return format == format_t::jump || format == format_t::switch_table || format == format_t::return_values || format == format_t::trap || format == format_t::trap_message;
}

// Whether a row of `format` goes to a target of its own, in its second word.
static bool _branches(format_t format)
{
    return format == format_t::jump || format == format_t::branch_registers || format == format_t::branch_registers_unless || format == format_t::branch_short || format == format_t::branch_bool || format == format_t::branch_bool_unless ||
           format == format_t::round_registers || format == format_t::round_short || format == format_t::round_array;
}

// Whether a row of `format` is its block's last: it goes somewhere of its own, or it calls.
static bool _ends_block(format_t format)
{
    return _branches(format) || _ends_flow(format) || format == format_t::call || format == format_t::call_function || format == format_t::member_call;
}

// The row that `row` goes to by its `which`th way: the next one, then its branch's or its table's; _NONE past its last.
static uint32_t _way(const bytecode::program_t *program, const _flow_t *flow, uint32_t row, uint32_t which)
{
    const instruction_t &at_hand = flow->rows[row];
    format_t format = bytecode::opcode_info(at_hand.opcode).format;
    if (!_ends_flow(format) && which == 0)
    {
        return row + 1 < flow->count ? row + 1 : _NONE;
    }
    which -= _ends_flow(format) ? 0 : 1;
    bool switches = format == format_t::switch_table && at_hand.word < flow->shown.table_count;
    bytecode::table_t table = switches ? bytecode::table(program, flow->function, at_hand.word) : bytecode::table_t{};
    if (which >= (switches ? table.count + 1 : _branches(format) ? 1u : 0u))
    {
        return _NONE;
    }
    uint32_t word = !switches ? at_hand.word : static_cast<uint32_t>(which < table.count ? table.offsets[which] : table.default_offset);
    uint32_t at = (flow->offsets[row] - flow->offsets[0]) / 4;
    int64_t target = 4 * bytecode::target_of(at, bytecode::instruction_words(at_hand.opcode), word) + flow->offsets[0];
    uint32_t low = 0;
    uint32_t high = flow->count;
    while (low < high)
    {
        uint32_t middle = (low + high) / 2;
        bool before = flow->offsets[middle] < target;
        low = before ? middle + 1 : low;
        high = before ? high : middle;
    }
    return low < flow->count && flow->offsets[low] == target ? low : _NONE;
}

static _traced_t *_trace_at(_flow_t *flow, uint32_t row, uint32_t held)
{
    return &flow->traces[row * flow->shown.frame_size + held];
}

// What register `held` holds as `row` is reached; nothing for a field of the row that names no register.
static _traced_t _trace(const _flow_t *flow, uint32_t row, uint32_t held)
{
    return flow->reached[row] && held < flow->shown.frame_size ? flow->traces[row * flow->shown.frame_size + held] : _UNTRACED;
}

static bool _alike(const _traced_t &first, const _traced_t &second)
{
    return first.place == second.place && first.address_of == second.address_of && first.element == second.element && first.field == second.field && first.apart == second.apart && first.loaded == second.loaded;
}

// Whether a row reads `held`, and whether it leaves it holding something else.
static bool _reads(const instruction_t &row, uint32_t held)
{
    bytecode::registers_t touched = {};
    bytecode::registers_of(row, &touched);
    bool reads = false;
    for (uint32_t read = 0; read < touched.read_count; read++)
    {
        reads = reads || touched.reads[read] == held;
    }
    return reads;
}

static bool _writes(const instruction_t &row, uint32_t held)
{
    bytecode::registers_t touched = {};
    bytecode::registers_of(row, &touched);
    bool writes = touched.clobber >= 0 && held >= static_cast<uint32_t>(touched.clobber);
    for (uint32_t write = 0; write < touched.write_count; write++)
    {
        writes = writes || touched.writes[write] == held;
    }
    return writes;
}

// What the register a row writes holds after it: the slot's `address_of` made it, through `move` and `address_field`,
// or the element row, or the type it was loaded with.
static _traced_t _made(const _flow_t *flow, uint32_t row)
{
    const instruction_t &at_hand = flow->rows[row];
    format_t format = bytecode::opcode_info(at_hand.opcode).format;
    _traced_t made = _UNTRACED;
    if (at_hand.opcode == bytecode::opcode_t::address_of)
    {
        made.place = at_hand.word;
        made.address_of = flow->offsets[row];
    }
    else if (at_hand.opcode == bytecode::opcode_t::move || at_hand.opcode == bytecode::opcode_t::address_field)
    {
        made = _trace(flow, row, at_hand.b);
        made.field = made.field || (at_hand.opcode == bytecode::opcode_t::address_field && (made.place != _NONE || made.element != _NONE));
    }
    else if (_is_element_row(at_hand))
    {
        made.element = row;
    }
    else if (format == format_t::frame_load || format == format_t::through_load)
    {
        made.loaded = static_cast<uint8_t>((format == format_t::frame_load ? at_hand.b : at_hand.c) + 1);
    }
    return made;
}

// The function's rows and each register's trace as each is reached, to a fixed point over the paths. False for a
// function longer than _AIMED_ROWS.
static bool _walk_flow(const bytecode::program_t *program, uint32_t function, _flow_t *flow)
{
    flow->shown = bytecode::function(program, function);
    flow->function = function;
    flow->count = 0;
    uint32_t words = 0;
    for (uint32_t at = 0; at < flow->shown.code.count; at += words)
    {
        if (flow->count == _AIMED_ROWS || !bytecode::decode(flow->shown.code.data, flow->shown.code.count, at, &flow->rows[flow->count], &words))
        {
            return false;
        }
        flow->offsets[flow->count] = static_cast<uint32_t>(reinterpret_cast<const uint8_t *>(flow->shown.code.data + at) - program->block);
        flow->reached[flow->count++] = false;
    }
    uint32_t frame_size = flow->shown.frame_size;
    for (uint32_t held = 0; held < frame_size && flow->count > 0; held++)
    {
        *_trace_at(flow, 0, held) = _UNTRACED;
    }
    flow->reached[0] = flow->count > 0;
    for (bool changed = flow->count > 0; changed;)
    {
        changed = false;
        for (uint32_t row = 0; row < flow->count; row++)
        {
            if (!flow->reached[row])
            {
                continue;
            }
            _traced_t after[256];
            memcpy(after, _trace_at(flow, row, 0), frame_size * sizeof(_traced_t));
            bytecode::registers_t touched = {};
            bytecode::registers_of(flow->rows[row], &touched);
            _traced_t made = _made(flow, row);
            for (uint32_t clobbered = touched.clobber < 0 ? frame_size : static_cast<uint32_t>(touched.clobber); clobbered < frame_size; clobbered++)
            {
                after[clobbered] = _UNTRACED;
            }
            for (uint32_t write = 0; write < touched.write_count; write++)
            {
                after[touched.writes[write]] = made;
            }
            uint32_t goes = _way(program, flow, row, 0);
            for (uint32_t which = 0; goes != _NONE; goes = _way(program, flow, row, ++which))
            {
                bool first = !flow->reached[goes];
                bool moved = first;
                flow->reached[goes] = true;
                for (uint32_t held = 0; held < frame_size; held++)
                {
                    _traced_t *joined = _trace_at(flow, goes, held);
                    if (first)
                    {
                        *joined = after[held];
                    }
                    else if (!_alike(*joined, after[held]))
                    {
                        // What the paths bring apart names nothing; two references, or one and a value, are marked so.
                        _traced_t none = _UNTRACED;
                        none.apart = joined->apart || after[held].apart || joined->place != _NONE || after[held].place != _NONE || joined->element != _NONE || after[held].element != _NONE;
                        moved = moved || !_alike(*joined, none);
                        *joined = none;
                    }
                }
                changed = changed || (moved && goes <= row);
            }
        }
    }
    return true;
}

// Whether `held` is live into each row, read on some path from it before it is written or clobbered: what the
// verifier's pins ask (`_check_pins`), by a walk of this file's own.
static void _live_rows(const bytecode::program_t *program, const _flow_t *flow, uint32_t held, bool *live)
{
    for (uint32_t row = 0; row < flow->count; row++)
    {
        live[row] = false;
    }
    for (bool changed = true; changed;)
    {
        changed = false;
        for (uint32_t row = flow->count; row-- > 0;)
        {
            bool into = _reads(flow->rows[row], held);
            uint32_t goes = into || _writes(flow->rows[row], held) ? _NONE : _way(program, flow, row, 0);
            for (uint32_t which = 0; goes != _NONE && !into; goes = _way(program, flow, row, ++which))
            {
                into = live[goes];
            }
            changed = changed || into != live[row];
            live[row] = into;
        }
    }
}

// Whether the reference the `address_of` at block offset `made` wrote is read by no row before `row` in the code, where
// the verifier would meet it first, and by none that another `address_of`'s may reach too.
static bool _read_first_at(const _flow_t *flow, uint32_t row, uint32_t made)
{
    for (uint32_t other = 0; other < flow->count; other++)
    {
        bytecode::registers_t touched = {};
        bytecode::registers_of(flow->rows[other], &touched);
        for (uint32_t read = 0; read < touched.read_count; read++)
        {
            _traced_t held = _trace(flow, other, touched.reads[read]);
            if (held.apart || (other < row && held.place != _NONE && held.address_of == made))
            {
                return false;
            }
        }
    }
    return true;
}

static uint32_t _slot_record_at(const bytecode::function_t &shown, uint32_t place);

// Whether a block holds an enum's record (plans/005-data 03 R9).
static bool _has_enumeration(const bytecode::program_t *program)
{
    for (uint32_t index = 0; index < bytecode::record_count(program); index++)
    {
        if (bytecode::record(program, index).kind == bytecode::record_kind_t::enumeration)
        {
            return true;
        }
    }
    return false;
}

// An enum record of the block at random, or NO_RECORD.
static uint32_t _pick_enumeration(const bytecode::program_t *program, test::random_t *random)
{
    uint32_t found = 0;
    uint32_t pick = bytecode::NO_RECORD;
    for (uint32_t index = 0; index < bytecode::record_count(program); index++)
    {
        if (bytecode::record(program, index).kind == bytecode::record_kind_t::enumeration && test::below(random, ++found) == 0)
        {
            pick = index;
        }
    }
    return pick;
}

static void _set_byte(uint8_t *block, uint32_t offset, uint32_t index, uint32_t value, _change_t *change);

// An enum's mutation (plans/005-data 03 C10), one of five, each refused or run as R9 rules: a constant's tag past its
// case count (memory_constant); a uint32 load moved 8 bytes into a union, or made a store (memory_access,
// reference_record, or a field it reaches); a case row naming another case's payload of its enum
// (reference_record); two entries of a jump table swapped in a block of case rows, which runs, an arm's unpack then
// meeting another case's tag (R9's (i)); an enum record's case list with a payload swapped for another record, one
// listed twice, or one left out (record_case, record_field, record_extent, or what the change reaches). False when the
// block has nothing of the kind drawn.
static uint32_t _constant_place(const bytecode::verified_program_t *verified, const bytecode::memory_constant_t &constant, uint32_t at);

static bool _mutate_enumeration(const bytecode::verified_program_t *verified, uint8_t *block, test::random_t *random, _change_t *change)
{
    const bytecode::program_t *program = bytecode::program(verified);
    const bytecode::_header_t *header = reinterpret_cast<const bytecode::_header_t *>(program->block);
    uint32_t offset = 0;
    instruction_t instruction = {};
    uint32_t kind = change->enum_kind > 0 ? change->enum_kind - 1 : test::below(random, _ENUM_KINDS); // aimed, or drawn here
    change->enum_kind = kind + 1;
    switch (kind)
    {
    case 0:
        for (uint32_t index = 0; index < bytecode::memory_constant_count(program); index++)
        {
            bytecode::memory_constant_t constant = bytecode::memory_constant(program, index);
            // The tag, record offset 0, at its stored place (005/11 R7).
            uint32_t at = bytecode::record(program, constant.record).kind == bytecode::record_kind_t::enumeration ? _constant_place(verified, constant, 0) : UINT32_MAX;
            if (at == UINT32_MAX || test::below(random, 2) == 0)
            {
                continue;
            }
            _set_word(block, at, bytecode::record(program, constant.record).fields.count + test::below(random, 3), change);
            change->expects = true;
            change->expected = bytecode::rule_t::memory_constant;
            return true;
        }
        return false;
    case 1:
        if (!_pick_of_format(program, random, _is_scalar_load, &offset, &instruction))
        {
            return false;
        }
        if (test::below(random, 2) == 0)
        {
            _set_word(block, offset + 4, instruction.word + 8, change);
            return true;
        }
        _set_byte(block, offset, 0, bytecode::code_of(instruction.opcode == bytecode::opcode_t::load_frame ? bytecode::opcode_t::store_frame : bytecode::opcode_t::store_through), change);
        return true;
    case 2:
    {
        if (!_pick_of_format(program, random, _is_case, &offset, &instruction))
        {
            return false;
        }
        // The enum listing its payload, and another of its cases' payloads.
        uint32_t payload = bytecode::record_of(instruction);
        for (uint32_t index = 0; index < bytecode::record_count(program); index++)
        {
            bytecode::record_t row = bytecode::record(program, index);
            bool lists = false;
            for (uint32_t field = 0; row.kind == bytecode::record_kind_t::enumeration && field < row.fields.count; field++)
            {
                lists = lists || row.fields.data[field] == bytecode::RECORD_BASE + payload;
            }
            if (lists && row.fields.count > 1)
            {
                // A case of the enum's at random, the next one when it is the row's own.
                uint32_t field = test::below(random, row.fields.count);
                uint32_t other = row.fields.data[field] - bytecode::RECORD_BASE;
                other = other == payload ? row.fields.data[(field + 1) % row.fields.count] - bytecode::RECORD_BASE : other;
                _set_word(block, offset + 4, other << 8, change);
                return true;
            }
        }
        return false;
    }
    case 3:
        if (!_pick_of_format(program, random, _is_case, &offset, &instruction))
        {
            return false;
        }
        // A table of two entries or more at random, by a count of them then a pick.
        for (uint32_t pass = 0, found = 0, pick = UINT32_MAX; pass < 2; pass++)
        {
            for (uint32_t function = 0; function < bytecode::function_count(program); function++)
            {
                bytecode::function_t chosen = bytecode::function(program, function);
                for (uint32_t index = 0; index < chosen.table_count; index++)
                {
                    bytecode::table_t table = bytecode::table(program, function, index);
                    if (table.count < 2)
                    {
                        continue;
                    }
                    if (pass == 0)
                    {
                        found++;
                        continue;
                    }
                    if (pick-- != 0)
                    {
                        continue;
                    }
                    uint32_t first = test::below(random, table.count);
                    uint32_t second = (first + 1 + test::below(random, table.count - 1)) % table.count;
                    uint32_t at = static_cast<uint32_t>(reinterpret_cast<const uint8_t *>(table.offsets + first) - program->block);
                    uint32_t other = static_cast<uint32_t>(reinterpret_cast<const uint8_t *>(table.offsets + second) - program->block);
                    uint32_t held = _word_at(block, other);
                    _set_word(block, other, _word_at(block, at), change);
                    _set_word(block, at, held, change);
                    return true;
                }
            }
            if (found == 0)
            {
                return false;
            }
            pick = test::below(random, found);
        }
        return false;
    default:
    {
        uint32_t enumeration = _pick_enumeration(program, random);
        if (enumeration == bytecode::NO_RECORD)
        {
            return false;
        }
        bytecode::record_t row = bytecode::record(program, enumeration);
        uint32_t records = header->sections[static_cast<uint32_t>(bytecode::_section_t::records)].offset;
        uint32_t fields = static_cast<uint32_t>(reinterpret_cast<const uint8_t *>(row.fields.data) - program->block);
        uint32_t field = test::below(random, row.fields.count);
        switch (test::below(random, 3))
        {
        case 0: // a payload swapped for another earlier record
            _set_word(block, fields + 4 * field, bytecode::RECORD_BASE + test::below(random, enumeration), change);
            return true;
        case 1: // one case listed twice
            if (row.fields.count < 2)
            {
                return false;
            }
            _set_word(block, fields + 4 * field, row.fields.data[(field + 1) % row.fields.count], change);
            return true;
        default: // the last case left out
            _set_word(block, records + 4 * bytecode::_RECORD_WORDS * enumeration + 4, row.fields.count - 1, change); // its field count
            return true;
        }
    }
    }
}

static bool _is_optional_record(const bytecode::program_t *program, uint32_t record)
{
    return record < bytecode::record_count(program) && bytecode::record(program, record).kind == bytecode::record_kind_t::optional;
}

static bool _has_optional(const bytecode::program_t *program)
{
    for (uint32_t index = 0; index < bytecode::record_count(program); index++)
    {
        if (_is_optional_record(program, index))
        {
            return true;
        }
    }
    return false;
}

// An instruction at random that reaches into an optional slot, by `kind`: 0, a frame load of an optional slot's
// presence byte; 1, a `make_case` naming an optional's payload; 2, a through load by a reference an address_field made
// into an optional slot's value, where another register holds a value loaded of its type, which `*stored` names, so a
// store of it is otherwise sound, each by every path to the row alike (`_walk_flow`). False when the block has none.
static bool _pick_into_optional(const bytecode::verified_program_t *verified, test::random_t *random, uint32_t kind, uint32_t *offset, instruction_t *instruction, uint8_t *stored)
{
    const bytecode::program_t *program = bytecode::program(verified);
    uint32_t found = 0;
    for (uint32_t function = 0; function < bytecode::function_count(program); function++)
    {
        bytecode::function_t chosen = bytecode::function(program, function);
        if (kind == 2 && !_walk_flow(program, function, &_flow))
        {
            continue;
        }
        uint32_t row_index = 0;
        uint32_t words = 0;
        instruction_t at_hand = {};
        for (uint32_t at = 0; at < chosen.code.count && bytecode::decode(chosen.code.data, chosen.code.count, at, &at_hand, &words); at += words)
        {
            uint8_t held = 0;
            bool matches = false;
            if (at_hand.opcode == bytecode::opcode_t::load_frame && kind == 0)
            {
                for (uint32_t slot = 0; slot < chosen.slots.count && !matches; slot++)
                {
                    const bytecode::slot_t &row = chosen.slots.data[slot];
                    matches = row.kind == bytecode::slot_kind_t::memory && _is_optional_record(program, row.record) && at_hand.word == row.place + bytecode::presence_offset(verified, row.record);
                }
            }
            else if (at_hand.opcode == bytecode::opcode_t::make_case && kind == 1)
            {
                for (uint32_t record = 0; record < bytecode::record_count(program) && !matches; record++)
                {
                    matches = _is_optional_record(program, record) && bytecode::record(program, record).fields.data[0] == bytecode::RECORD_BASE + bytecode::record_of(at_hand);
                }
            }
            else if (at_hand.opcode == bytecode::opcode_t::load_through && kind == 2)
            {
                // The first register that holds one, but the reference's own.
                _traced_t into = _trace(&_flow, row_index, at_hand.b);
                uint32_t value = into.place != _NONE && into.field && _is_optional_record(program, _slot_record_at(chosen, into.place)) ? 0 : chosen.frame_size;
                while (value < chosen.frame_size && _trace(&_flow, row_index, value).loaded != at_hand.c + 1)
                {
                    value++;
                }
                matches = value < chosen.frame_size;
                held = static_cast<uint8_t>(value);
            }
            if (matches && test::below(random, ++found) == 0)
            {
                *offset = static_cast<uint32_t>(reinterpret_cast<const uint8_t *>(chosen.code.data + at) - program->block);
                *instruction = at_hand;
                *stored = held;
            }
            row_index++;
        }
    }
    return found > 0;
}

// Where a constant's record offset `at` is among its stored bytes (06 R36): the offset less every reference's bytes
// before it, a node's its record's size and a zero run's its length; UINT32_MAX when a reference covers it or it is
// past the stored bytes (AQ336: a node took a `?holder`'s payload, and the record offset fell past the block).
static uint32_t _stored_offset(const bytecode::verified_program_t *verified, const bytecode::memory_constant_t &constant, uint32_t at)
{
    uint64_t before = 0;
    for (uint32_t index = 0; index + 2 < constant.references.count; index += 3)
    {
        const uint32_t *reference = constant.references.data + index;
        uint64_t size = reference[1] == bytecode::MEMORY_CONSTANT_ZERO ? reference[2] : bytecode::record_layout(verified, reference[2]).size;
        if (at >= reference[0] && at < reference[0] + size)
        {
            return UINT32_MAX;
        }
        before += reference[0] < at ? size : 0;
    }
    return at - before < constant.bytes.count ? static_cast<uint32_t>(at - before) : UINT32_MAX;
}

// Whether `offset` of the block is one of a memory constant's stored bytes.
static bool _within_constant(const bytecode::program_t *program, const bytecode::memory_constant_t &constant, uint32_t offset)
{
    uint64_t base = static_cast<uint64_t>(constant.bytes.data - program->block);
    return offset >= base && offset < base + constant.bytes.count;
}

// The block offset of a memory constant's byte at record offset `at` (005/11 R7): the one routine every write into a
// constant's bytes takes its place from, by the stored form (06 R36), never by the record offset; UINT32_MAX when a
// reference covers the byte or it lies past the stored bytes (AQ336: the optional's mutations wrote by the record
// offset, which on a `?holder` whose payload is a node fell past the block). Its case plants that write
// (a_constant_byte_is_placed_by_its_stored_form).
static uint32_t _constant_place(const bytecode::verified_program_t *verified, const bytecode::memory_constant_t &constant, uint32_t at)
{
    const bytecode::program_t *program = bytecode::program(verified);
    uint32_t stored = _stored_offset(verified, constant, at);
    uint32_t place = stored == UINT32_MAX ? UINT32_MAX : static_cast<uint32_t>(constant.bytes.data - program->block) + stored;
    return place != UINT32_MAX && _within_constant(program, constant, place) ? place : UINT32_MAX;
}

// Whether a constant's value, its record's bytes before `presence`, is not all zero: a stored byte not zero, or a node
// (never all zero, 06 R36) among them.
static bool _valued(const bytecode::verified_program_t *verified, const bytecode::memory_constant_t &constant, uint32_t presence)
{
    for (uint32_t index = 0; index + 2 < constant.references.count; index += 3)
    {
        if (constant.references.data[index + 1] != bytecode::MEMORY_CONSTANT_ZERO && constant.references.data[index] < presence)
        {
            return true;
        }
    }
    for (uint32_t at = 0; at < presence; at++)
    {
        uint32_t stored = _stored_offset(verified, constant, at);
        if (stored != UINT32_MAX && constant.bytes.data[stored] != 0)
        {
            return true;
        }
    }
    return false;
}

// An optional's mutation (plans/005-data 04 R10), one of five, each refused, as R5 rules: a constant's presence 2, or
// an empty constant given a value (memory_constant); a frame load of an optional slot's presence made a store
// (memory_access); a `make_case` of an optional's `some` naming another record as its payload (record_index, or
// reference_record for another payload), which must be rejected by whichever its change reaches first; a through load
// by a reference into an optional's value made a store of a value loaded of its type, a write through a read-only
// reference (reference_mutable). False when the block has nothing of the kind drawn.
static bool _mutate_optional(const bytecode::verified_program_t *verified, uint8_t *block, test::random_t *random, _change_t *change)
{
    const bytecode::program_t *program = bytecode::program(verified);
    uint32_t kind = change->optional_kind > 0 ? change->optional_kind - 1 : test::below(random, _OPTIONAL_KINDS); // aimed, or drawn here
    change->optional_kind = kind + 1;
    uint32_t offset = 0;
    instruction_t instruction = {};
    uint8_t stored = 0;
    switch (kind)
    {
    case 0:
    case 1:
    {
        // A constant of an optional at random: its presence 2, or, for an empty one with a value, its value's first
        // byte set; a present one made empty, its value then not zero, where its value has a byte not zero. Each byte
        // at its stored offset (06 R36, AQ336), so a constant whose payload is a node is aimed at too; one whose byte a
        // reference covers is passed over.
        uint32_t found = 0;
        uint32_t chosen = UINT32_MAX;
        for (uint32_t index = 0; index < bytecode::memory_constant_count(program); index++)
        {
            bytecode::memory_constant_t constant = bytecode::memory_constant(program, index);
            if (!_is_optional_record(program, constant.record))
            {
                continue;
            }
            uint32_t presence = bytecode::presence_offset(verified, constant.record);
            uint32_t held_at = _constant_place(verified, constant, presence);
            if (held_at == UINT32_MAX)
            {
                continue;
            }
            bool empty = program->block[held_at] == 0;
            bool fits = kind == 0 || (empty ? presence > 0 && _constant_place(verified, constant, 0) != UINT32_MAX : _valued(verified, constant, presence));
            if (fits && test::below(random, ++found) == 0)
            {
                chosen = index;
            }
        }
        if (chosen == UINT32_MAX)
        {
            return false;
        }
        bytecode::memory_constant_t constant = bytecode::memory_constant(program, chosen);
        change->on_node = constant.references.count > 0;
        uint32_t presence = _constant_place(verified, constant, bytecode::presence_offset(verified, constant.record));
        if (kind == 0)
        {
            _set_byte(block, presence & ~3u, presence & 3u, 2, change);
        }
        else if (block[presence] == 0)
        {
            uint32_t value = _constant_place(verified, constant, 0);
            _set_byte(block, value & ~3u, value & 3u, 1, change);
        }
        else
        {
            _set_byte(block, presence & ~3u, presence & 3u, 0, change);
        }
        change->expects = true;
        change->expected = bytecode::rule_t::memory_constant;
        return true;
    }
    case 2:
        if (!_pick_into_optional(verified, random, 0, &offset, &instruction, &stored))
        {
            return false;
        }
        _set_byte(block, offset, 0, bytecode::code_of(bytecode::opcode_t::store_frame), change);
        change->expects = true;
        change->expected = bytecode::rule_t::memory_access;
        return true;
    case 3:
    {
        if (!_pick_into_optional(verified, random, 1, &offset, &instruction, &stored))
        {
            return false;
        }
        // Another record, any but its own payload.
        uint32_t records = bytecode::record_count(program);
        if (records < 2)
        {
            return false;
        }
        uint32_t own = bytecode::record_of(instruction);
        uint32_t other = (own + 1 + test::below(random, records - 1)) % records;
        _set_word(block, offset + 4, (instruction.word & 0xFFu) | (other << 8), change);
        change->rejects = true;
        return true;
    }
    default:
        if (!_pick_into_optional(verified, random, 2, &offset, &instruction, &stored))
        {
            return false;
        }
        // A store of a value loaded of its type, through the read-only reference.
        _set_word(block, offset, (_word_at(block, offset) & ~0xFFFFu) | bytecode::code_of(bytecode::opcode_t::store_through) | (static_cast<uint32_t>(stored) << 8), change);
        change->expects = true;
        change->expected = bytecode::rule_t::reference_mutable;
        return true;
    }
}

static bool _is_string_record(const bytecode::program_t *program, uint32_t record)
{
    return record < bytecode::record_count(program) && bytecode::record(program, record).kind == bytecode::record_kind_t::string;
}

static bool _has_string(const bytecode::program_t *program)
{
    for (uint32_t index = 0; index < bytecode::record_count(program); index++)
    {
        if (_is_string_record(program, index))
        {
            return true;
        }
    }
    return false;
}

static constexpr uint32_t _kind_bit(bytecode::record_kind_t kind)
{
    return 1u << static_cast<uint32_t>(kind);
}

// A slot read through a program constant's place (plans/005-data 06 R41, plans/006-abstraction 05 R16): an `address_of`
// of a memory slot whose record is of one of `kinds`, a bit for each, drawn among those the program has a constant of,
// one that has a place, made `constant_address` of that constant, its two words as the address's; one time in four any
// constant of the program, which the verifier refuses where it has none (`constant_place`). Every row reading the
// register then reads the constant, a read-only reference: the verifier refuses each row that writes through it or
// moves from it, and a call that passes it to be written (`argument_reference`); a program it accepts runs alike on the
// VM and the evaluator, whose own rules hold a write to a read-only reference. False when the block has no such
// address.
static bool _address_made_a_constant(const bytecode::program_t *program, uint8_t *block, test::random_t *random, uint32_t kinds, _change_t *change)
{
    uint32_t found = 0;
    uint32_t offset = 0;
    instruction_t instruction = {};
    bool any = test::below(random, 4) == 0;
    for (uint32_t function = 0; function < bytecode::function_count(program); function++)
    {
        bytecode::function_t shown = bytecode::function(program, function);
        uint32_t words = 0;
        instruction_t at_hand = {};
        for (uint32_t at = 0; at < shown.code.count && bytecode::decode(shown.code.data, shown.code.count, at, &at_hand, &words); at += words)
        {
            if (at_hand.opcode != bytecode::opcode_t::address_of)
            {
                continue;
            }
            uint32_t record = UINT32_MAX;
            for (uint32_t slot = 0; slot < shown.slots.count; slot++)
            {
                const bytecode::slot_t &row = shown.slots.data[slot];
                bool held = row.kind == bytecode::slot_kind_t::memory && row.place == at_hand.word && row.record < bytecode::record_count(program);
                record = held && (kinds & _kind_bit(bytecode::record(program, row.record).kind)) != 0 ? row.record : record;
            }
            for (uint32_t constant = 0; constant < bytecode::memory_constant_count(program) && record != UINT32_MAX; constant++)
            {
                bytecode::memory_constant_t held = bytecode::memory_constant(program, constant);
                bool placed = held.record == record && bytecode::constant_placed(held);
                if ((any || placed) && test::below(random, ++found) == 0)
                {
                    offset = static_cast<uint32_t>(reinterpret_cast<const uint8_t *>(shown.code.data + at) - program->block);
                    instruction = {.opcode = bytecode::opcode_t::constant_address, .a = at_hand.a, .b = 0, .c = 0, .d = 0, .word = constant};
                }
            }
        }
    }
    if (found == 0)
    {
        return false;
    }
    uint32_t encoded[2] = {};
    PYCO_SCRIPT_UNUSED(bytecode::encode(instruction, encoded));
    change->offset = offset;
    change->before = static_cast<uint64_t>(_word_at(block, offset)) | static_cast<uint64_t>(_word_at(block, offset + 4)) << 32;
    change->after = static_cast<uint64_t>(encoded[0]) | static_cast<uint64_t>(encoded[1]) << 32;
    memcpy(block + offset, encoded, sizeof(encoded));
    return true;
}

// A constant's read in place, mutated (plans/006-abstraction 05 R16), one of five: an `address_of` of a slot of any
// record but a string's, an array's or a map's, whose own mutations have it, made a constant's
// (`_address_made_a_constant`); and a `constant_address`'s constant made another: one of its record with a place, which
// changes what the program reads and nothing else; one of another record with a place, which the rows that read it are
// refused for, if any does; one held apart, by a node or a zero run (`constant_place`, there); and one past the
// program's (`record_index`, there). False when the block has nothing of the kind drawn.
static bool _mutate_constant(const bytecode::program_t *program, uint8_t *block, test::random_t *random, _change_t *change)
{
    uint32_t kind = change->constant_kind > 0 ? change->constant_kind - 1 : test::below(random, _CONSTANT_KINDS); // aimed, or drawn here
    change->constant_kind = kind + 1;
    if (kind == 0)
    {
        return _address_made_a_constant(program, block, random, ~(_kind_bit(bytecode::record_kind_t::string) | _kind_bit(bytecode::record_kind_t::array) | _kind_bit(bytecode::record_kind_t::map)), change);
    }
    uint32_t count = bytecode::memory_constant_count(program);
    uint32_t found = 0;
    uint32_t offset = 0;
    uint32_t made = 0;
    for (uint32_t function = 0; function < bytecode::function_count(program); function++)
    {
        bytecode::function_t shown = bytecode::function(program, function);
        uint32_t words = 0;
        instruction_t at_hand = {};
        for (uint32_t at = 0; at < shown.code.count && bytecode::decode(shown.code.data, shown.code.count, at, &at_hand, &words); at += words)
        {
            if (at_hand.opcode != bytecode::opcode_t::constant_address)
            {
                continue;
            }
            uint32_t record = bytecode::memory_constant(program, at_hand.word).record;
            for (uint32_t constant = 0; constant < (kind == 4 ? 1 : count); constant++)
            {
                bytecode::memory_constant_t held = bytecode::memory_constant(program, constant);
                bool placed = bytecode::constant_placed(held);
                bool fits = kind == 1 ? placed && held.record == record && constant != at_hand.word : kind == 2 ? placed && held.record != record : kind == 3 ? !placed : true;
                if (fits && test::below(random, ++found) == 0)
                {
                    offset = static_cast<uint32_t>(reinterpret_cast<const uint8_t *>(shown.code.data + at + 1) - program->block);
                    made = kind == 4 ? count + test::below(random, 3) : constant;
                    change->expected_function = function;
                    change->expected_offset = at;
                }
            }
        }
    }
    if (found == 0)
    {
        return false;
    }
    _set_word(block, offset, made, change);
    change->expects = kind >= 3;
    change->expects_here = kind >= 3;
    change->expected = kind == 3 ? bytecode::rule_t::constant_place : bytecode::rule_t::record_index;
    return true;
}

// Whether a block has a declared layout or anything of its host's (plans/007-boundary 01, 02).
static bool _has_host(const bytecode::program_t *program)
{
    return bytecode::declared_layout_words(program) > 0 || bytecode::host_type_count(program) > 0 || bytecode::host_constant_count(program) > 0 ||
           bytecode::host_function_count(program) > 0;
}

// The bytes `type` takes in a field.
static uint64_t _field_size(const bytecode::verified_program_t *verified, uint32_t type)
{
    return type < bytecode::TYPE_COUNT ? bytecode::scalar_layout(static_cast<bytecode::type_t>(type)).size : bytecode::record_layout(verified, type - bytecode::RECORD_BASE).size;
}

// A call of a function of the host's, drawn from the program's: its function and its offset there. False with none.
static bool _drawn_host_call(const bytecode::program_t *program, test::random_t *random, uint32_t *function, uint32_t *at)
{
    uint32_t found = 0;
    for (uint32_t index = 0; index < bytecode::function_count(program); index++)
    {
        bytecode::function_t shown = bytecode::function(program, index);
        instruction_t row = {};
        uint32_t words = 0;
        for (uint32_t place = 0; place < shown.code.count && bytecode::decode(shown.code.data, shown.code.count, place, &row, &words); place += words)
        {
            if (row.opcode == bytecode::opcode_t::host_call && test::below(random, ++found) == 0)
            {
                *function = index;
                *at = place;
            }
        }
    }
    return found > 0;
}

// A mutation of what the program calls of its host (plans/007-boundary 02), one of ten: a function's effect past the
// effects, its signature past the signatures, a method's type a number's or a function's of a module given one, and a
// name's byte 0xFF (host_function, or host_trap a trap's name's); a form of a type another than its value's
// (host_function_form); a trap's index past the traps (host_trap); a call's function past the last (host_callee); and,
// which the verifier may accept, any word of the four lists moved, a call given another function, and a function's
// effect made one any may have. False when the block has nothing of the kind drawn.
static bool _mutate_host_function(const bytecode::program_t *program, uint8_t *block, test::random_t *random, uint32_t kind, _change_t *change)
{
    const bytecode::_extent_t *sections = reinterpret_cast<const bytecode::_header_t *>(program->block)->sections;
    uint32_t count = bytecode::host_function_count(program);
    if (count == 0)
    {
        return false;
    }
    uint32_t functions = sections[static_cast<uint32_t>(bytecode::_section_t::host_functions)].offset;
    uint32_t index = test::below(random, count);
    uint32_t entry = functions + 4 * bytecode::_HOST_FUNCTION_WORDS * index;
    const bytecode::host_function_t called = bytecode::host_function(program, index);
    change->expects = kind < 7;
    change->expected = kind == 4 ? bytecode::rule_t::host_function_form : kind == 5 ? bytecode::rule_t::host_trap : bytecode::rule_t::host_function;
    switch (kind)
    {
    case 0:
        _set_word(block, entry + 20, bytecode::HOST_EFFECT_COUNT + test::below(random, 3), change);
        return true;
    case 1:
        _set_word(block, entry + 16, bytecode::signature_count(program) + test::below(random, 3), change);
        return true;
    case 2:
    {
        uint32_t form = test::below(random, bytecode::text_form_count(program));
        if (called.type_form == bytecode::NO_TYPE_FORM ? false : bytecode::text_form(program, form).kind != bytecode::text_kind_t::scalar)
        {
            return false; // it may be a type of the host's
        }
        _set_word(block, entry + 8, form + 1, change);
        return true;
    }
    case 3:
    {
        uint32_t traps = bytecode::host_trap_count(program);
        uint32_t chosen = test::below(random, count + traps);
        core::string_view_t name = chosen < count ? bytecode::host_function(program, chosen).name : bytecode::host_trap(program, chosen - count).name;
        uint32_t at = static_cast<uint32_t>(reinterpret_cast<const uint8_t *>(name.data) - program->block) + test::below(random, name.length);
        _set_byte(block, at & ~3u, at & 3u, 0xFF, change);
        change->expected = chosen < count ? bytecode::rule_t::host_function : bytecode::rule_t::host_trap;
        return true;
    }
    case 4:
    case 5:
    {
        const bytecode::_extent_t &list = sections[static_cast<uint32_t>(kind == 4 ? bytecode::_section_t::host_function_forms : bytecode::_section_t::host_function_traps)];
        if (list.size == 0)
        {
            return false;
        }
        uint32_t offset = list.offset + 4 * test::below(random, list.size / 4);
        uint32_t other = kind == 4 ? bytecode::text_form_count(program) : bytecode::host_trap_count(program) + test::below(random, 3);
        for (uint32_t form = 0, found = 1; form < bytecode::text_form_count(program) && kind == 4; form++)
        {
            // A scalar's of another type, or one past them: not an enum the program may not list, which another rule
            // refuses.
            bool wrong = bytecode::text_form(program, form).kind == bytecode::text_kind_t::scalar && bytecode::form_type(program, form) != bytecode::form_type(program, _word_at(block, offset));
            other = wrong && test::below(random, ++found) == 0 ? form : other;
        }
        _set_word(block, offset, other, change);
        return true;
    }
    case 9:
        _set_word(block, entry + 20, static_cast<uint32_t>(called.effect == bytecode::host_effect_t::writes ? bytecode::host_effect_t::may_call_script : bytecode::host_effect_t::writes), change);
        return true;
    case 7:
    {
        constexpr bytecode::_section_t LISTS[] = {bytecode::_section_t::host_functions, bytecode::_section_t::host_function_forms, bytecode::_section_t::host_function_traps, bytecode::_section_t::host_traps};
        const bytecode::_extent_t &list = sections[static_cast<uint32_t>(LISTS[test::below(random, PYCO_SCRIPT_COUNT_OF(LISTS))])];
        if (list.size < 4)
        {
            return false;
        }
        uint32_t offset = list.offset + 4 * test::below(random, list.size / 4);
        _set_word(block, offset, _nudged(random, _word_at(block, offset)), change);
        return true;
    }
    default:
        break;
    }
    uint32_t function = 0;
    uint32_t at = 0;
    if (!_drawn_host_call(program, random, &function, &at) || (kind == 8 && count < 2))
    {
        return false;
    }
    uint32_t offset = static_cast<uint32_t>(reinterpret_cast<const uint8_t *>(bytecode::function(program, function).code.data + at) - program->block) + 4;
    if (kind == 8)
    {
        _set_word(block, offset, (_word_at(block, offset) + 1 + test::below(random, count - 1)) % count, change);
        return true;
    }
    _set_word(block, offset, count + test::below(random, 3), change);
    change->expected = bytecode::rule_t::host_callee;
    change->expects_here = true;
    change->expected_function = function;
    change->expected_offset = at;
    return true;
}

// A mutation of a declared layout or of what the program keeps of its host (plans/007-boundary 01), one of eleven: a
// layout's size no multiple of its alignment, its alignment 0, 3 or 32, a field moved onto the one before it, a field
// moved past the size, and its record naming a word later (record_layout); any word of the layouts moved, by a little,
// by 16 or anywhere, which the verifier may accept where nothing reads the place, and the VM and the evaluator must
// then run alike; a type of the host's past the forms, or the one before it again (host_type); and a constant's form
// past the forms, its value no value of its type, and its name's first byte 0xFF (host_constant). False when the block
// has nothing of the kind drawn. The ten past them are its functions' (_mutate_host_function).
static bool _mutate_host(const bytecode::verified_program_t *verified, uint8_t *block, test::random_t *random, _change_t *change)
{
    const bytecode::program_t *program = bytecode::program(verified);
    const bytecode::_extent_t *sections = reinterpret_cast<const bytecode::_header_t *>(program->block)->sections;
    uint32_t layouts = sections[static_cast<uint32_t>(bytecode::_section_t::record_layouts)].offset;
    uint32_t types = sections[static_cast<uint32_t>(bytecode::_section_t::host_types)].offset;
    uint32_t constants = sections[static_cast<uint32_t>(bytecode::_section_t::host_constants)].offset;
    uint32_t kind = change->host_kind > 0 ? change->host_kind - 1 : test::below(random, _HOST_KINDS); // aimed, or drawn here
    change->host_kind = kind + 1;
    if (kind >= _HOST_FUNCTION_KIND)
    {
        return _mutate_host_function(program, block, random, kind - _HOST_FUNCTION_KIND, change);
    }
    change->expects = kind != 5;
    change->expected = kind < 5 ? bytecode::rule_t::record_layout : kind < 8 ? bytecode::rule_t::host_type : bytecode::rule_t::host_constant;
    if (kind == 5)
    {
        uint32_t words = bytecode::declared_layout_words(program);
        if (words == 0)
        {
            return false;
        }
        uint32_t offset = layouts + 4 * test::below(random, words);
        uint32_t word = _word_at(block, offset);
        _set_word(block, offset, test::below(random, 2) == 0 ? word + 16 : _nudged(random, word), change);
        return true;
    }
    if (kind < 5)
    {
        // A struct's record with a declared layout, with two fields where a field is moved onto another, of any size.
        uint32_t found = 0;
        uint32_t chosen = UINT32_MAX;
        for (uint32_t index = 0; index < bytecode::record_count(program); index++)
        {
            const bytecode::record_t row = bytecode::record(program, index);
            bool fits = bytecode::declared_layout(program, row).count > 0 && (kind != 2 || row.fields.count > 1) && (kind != 3 || row.fields.count > 0);
            chosen = fits && test::below(random, ++found) == 0 ? index : chosen;
        }
        if (chosen == UINT32_MAX)
        {
            return false;
        }
        const bytecode::record_t row = bytecode::record(program, chosen);
        core::view_t<const uint32_t> layout = bytecode::declared_layout(program, row);
        uint32_t first = static_cast<uint32_t>(reinterpret_cast<const uint8_t *>(layout.data) - program->block);
        constexpr uint32_t ALIGNMENTS[] = {0, 3, 32};
        uint32_t field = kind == 2 ? 1 + test::below(random, row.fields.count - 1) : kind == 3 ? test::below(random, row.fields.count) : 0;
        if ((kind == 2 && _field_size(verified, row.fields.data[field - 1]) == 0) || (kind == 3 && _field_size(verified, row.fields.data[field]) == 0))
        {
            return false; // a field of no byte stands anywhere
        }
        switch (kind)
        {
        case 0:
            _set_word(block, first, layout.data[1] > 1 ? layout.data[0] + 1 : 0, change);
            break;
        case 1:
            _set_word(block, first + 4, ALIGNMENTS[test::below(random, PYCO_SCRIPT_COUNT_OF(ALIGNMENTS))], change);
            break;
        case 2:
            _set_word(block, first + 4 * (bytecode::DECLARED_LAYOUT_WORDS + field), layout.data[bytecode::DECLARED_LAYOUT_WORDS + field - 1], change);
            break;
        case 3:
            _set_word(block, first + 4 * (bytecode::DECLARED_LAYOUT_WORDS + field), layout.data[0], change);
            break;
        default:
            _set_word(block, sections[static_cast<uint32_t>(bytecode::_section_t::records)].offset + 4 * (bytecode::_RECORD_WORDS * chosen + 3), row.length + 1, change);
            break;
        }
        return true;
    }
    if (kind < 8)
    {
        uint32_t count = bytecode::host_type_count(program);
        if (count < (kind == 6 ? 1u : 2u))
        {
            return false;
        }
        uint32_t index = kind == 6 ? test::below(random, count) : 1 + test::below(random, count - 1);
        _set_word(block, types + 4 * index, kind == 6 ? bytecode::text_form_count(program) + test::below(random, 3) : bytecode::host_type(program, index - 1), change);
        return true;
    }
    uint32_t count = bytecode::host_constant_count(program);
    if (count == 0)
    {
        return false;
    }
    uint32_t index = test::below(random, count);
    const bytecode::host_constant_t constant = bytecode::host_constant(program, index);
    uint32_t entry = constants + 4 * bytecode::_HOST_CONSTANT_WORDS * index;
    if (kind == 8)
    {
        _set_word(block, entry + 8, bytecode::text_form_count(program) + test::below(random, 3), change);
        return true;
    }
    if (kind == 10)
    {
        uint32_t at = static_cast<uint32_t>(reinterpret_cast<const uint8_t *>(constant.name.data) - program->block);
        _set_byte(block, at & ~3u, at & 3u, 0xFF, change);
        return true;
    }
    const bytecode::text_form_t &form = bytecode::text_form(program, constant.form);
    bool scalar = form.kind == bytecode::text_kind_t::scalar;
    if (scalar && bytecode::scalar_layout(static_cast<bytecode::type_t>(form.operand)).size == 8)
    {
        return false; // every value of 64 bits is one
    }
    uint32_t past = form.kind == bytecode::text_kind_t::enumeration ? form.child_count : form.kind == bytecode::text_kind_t::string ? bytecode::string_count(program) : bytecode::memory_constant_count(program);
    // A scalar's high word made neither a sign nor zeros.
    _set_word(block, entry + (scalar ? 16 : 12), scalar ? 1 : past + test::below(random, 3), change);
    return true;
}

// A string's mutation (plans/005-data 05 R10), one of six: a string slot's `address_of` made a frame load of its word
// as a uint64, or a store of one into it, a counted slot read or written as a scalar (memory_access); a program
// string's first byte made 0xFF, no UTF-8 (string_pool); a counted copy made a move, whose source is then "" wherever
// it is read after, a program the verifier may accept and the VM and the evaluator must then run alike, or refuse when
// the source is read-only; a counted memory slot moved onto the one before it, two slots that overlap (record_slot);
// and a string slot's `address_of` made a program constant's reference (06 R41, `_address_made_a_constant`). False when
// the block has nothing of the kind drawn.
static bool _mutate_string(const bytecode::verified_program_t *verified, uint8_t *block, test::random_t *random, _change_t *change)
{
    const bytecode::program_t *program = bytecode::program(verified);
    uint32_t kind = change->string_kind > 0 ? change->string_kind - 1 : test::below(random, _STRING_KINDS); // aimed, or drawn here
    change->string_kind = kind + 1;
    uint32_t found = 0;
    uint32_t chosen = UINT32_MAX;
    if (kind == 5)
    {
        return _address_made_a_constant(program, block, random, _kind_bit(bytecode::record_kind_t::string), change);
    }
    if (kind == 2)
    {
        for (uint32_t index = 0; index < bytecode::string_count(program); index++)
        {
            if (bytecode::string(program, index)->length > 0 && test::below(random, ++found) == 0)
            {
                chosen = index;
            }
        }
        if (chosen == UINT32_MAX)
        {
            return false;
        }
        uint32_t at = static_cast<uint32_t>(reinterpret_cast<const uint8_t *>(bytecode::string(program, chosen) + 1) - program->block);
        _set_byte(block, at & ~3u, at & 3u, 0xFF, change);
        change->expects = true;
        change->expected = bytecode::rule_t::string_pool;
        return true;
    }
    uint32_t offset = 0;
    instruction_t instruction = {};
    for (uint32_t function = 0; function < bytecode::function_count(program); function++)
    {
        bytecode::function_t shown = bytecode::function(program, function);
        if (kind == 4)
        {
            // A counted memory slot after another, its place made the one before's.
            for (uint32_t slot = 1; slot < shown.slots.count; slot++)
            {
                const bytecode::slot_t &row = shown.slots.data[slot];
                bool after = row.kind == bytecode::slot_kind_t::memory && shown.slots.data[slot - 1].kind == bytecode::slot_kind_t::memory && bytecode::record_counted(verified, row.record);
                if (after && test::below(random, ++found) == 0)
                {
                    offset = static_cast<uint32_t>(reinterpret_cast<const uint8_t *>(&row.place) - program->block);
                    instruction.word = shown.slots.data[slot - 1].place;
                }
            }
            continue;
        }
        uint32_t words = 0;
        instruction_t at_hand = {};
        for (uint32_t at = 0; at < shown.code.count && bytecode::decode(shown.code.data, shown.code.count, at, &at_hand, &words); at += words)
        {
            bool matches = false;
            if (kind < 2 && at_hand.opcode == bytecode::opcode_t::address_of)
            {
                for (uint32_t slot = 0; slot < shown.slots.count && !matches; slot++)
                {
                    const bytecode::slot_t &row = shown.slots.data[slot];
                    matches = row.kind == bytecode::slot_kind_t::memory && row.place == at_hand.word && _is_string_record(program, row.record);
                }
            }
            else if (kind == 3 && at_hand.opcode == bytecode::opcode_t::copy)
            {
                matches = bytecode::record_counted(verified, bytecode::record_of(at_hand));
            }
            if (matches && test::below(random, ++found) == 0)
            {
                offset = static_cast<uint32_t>(reinterpret_cast<const uint8_t *>(shown.code.data + at) - program->block);
                instruction = at_hand;
            }
        }
    }
    if (found == 0)
    {
        return false;
    }
    switch (kind)
    {
    case 0:
    case 1:
    {
        // `load_frame a, uint64, place`, or `store_frame a, uint64, place`: the second word, the place, as it was.
        bytecode::opcode_t opcode = kind == 0 ? bytecode::opcode_t::load_frame : bytecode::opcode_t::store_frame;
        _set_word(block, offset, bytecode::code_of(opcode) | static_cast<uint32_t>(instruction.a) << 8 | static_cast<uint32_t>(bytecode::type_t::uint64) << 16, change);
        change->expects = true;
        change->expected = bytecode::rule_t::memory_access;
        return true;
    }
    case 3:
        // The extended row's code, its first word's top byte.
        _set_byte(block, offset, 3, bytecode::code_of(bytecode::opcode_t::move_record), change);
        return true;
    default:
        _set_word(block, offset, instruction.word, change);
        change->expects = true;
        change->expected = bytecode::rule_t::record_slot;
        return true;
    }
}

static bool _has_array(const bytecode::program_t *program)
{
    for (uint32_t index = 0; index < bytecode::record_count(program); index++)
    {
        if (bytecode::record(program, index).kind == bytecode::record_kind_t::array)
        {
            return true;
        }
    }
    return false;
}

static bool _push_from_holder(const bytecode::program_t *program, uint8_t *block, test::random_t *random, _change_t *change);

// An array's mutation (plans/005-data 06 R15), one of seven, the first five refused: a program array's length one past
// its bytes (array_pool); a scalar row's element type another scalar's (reference_record); a record row's record one
// past its element's (refused by the first rule it reaches); an array slot's `address_of` made a frame load of its
// word as a uint64 (memory_access); a push's value made the array's own reference (reference_read); an array slot's
// `address_of` made a program constant's reference (R41, `_address_made_a_constant`); and a record push's source made
// the array's holder (R25, `_push_from_holder`). False when the block has nothing of the kind drawn.
static bool _mutate_array(const bytecode::program_t *program, uint8_t *block, test::random_t *random, _change_t *change)
{
    uint32_t kind = change->array_kind > 0 ? change->array_kind - 1 : test::below(random, _ARRAY_KINDS); // aimed, or drawn here
    change->array_kind = kind + 1;
    if (kind == 5)
    {
        return _address_made_a_constant(program, block, random, _kind_bit(bytecode::record_kind_t::array), change);
    }
    if (kind == 6)
    {
        return _push_from_holder(program, block, random, change);
    }
    uint32_t found = 0;
    uint32_t offset = 0;
    instruction_t instruction = {};
    if (kind == 0)
    {
        for (uint32_t index = 0; index < bytecode::array_count(program); index++)
        {
            if (bytecode::array_constant(program, index).length > 0 && test::below(random, ++found) == 0)
            {
                // The directory's length word: the entry is four words, its length the third.
                const uint32_t *entry = reinterpret_cast<const uint32_t *>(program->block + reinterpret_cast<const bytecode::_header_t *>(program->block)->sections[static_cast<uint32_t>(bytecode::_section_t::array_directory)].offset) + 4 * index;
                offset = static_cast<uint32_t>(reinterpret_cast<const uint8_t *>(entry + 2) - program->block);
                instruction.word = entry[2] + 1;
            }
        }
        if (found == 0)
        {
            return false;
        }
        _set_word(block, offset, instruction.word, change);
        change->expects = true;
        change->expected = bytecode::rule_t::array_pool;
        return true;
    }
    for (uint32_t function = 0; function < bytecode::function_count(program); function++)
    {
        bytecode::function_t shown = bytecode::function(program, function);
        uint32_t words = 0;
        instruction_t at_hand = {};
        for (uint32_t at = 0; at < shown.code.count && bytecode::decode(shown.code.data, shown.code.count, at, &at_hand, &words); at += words)
        {
            bytecode::format_t format = bytecode::opcode_info(at_hand.opcode).format;
            bool matches = false;
            if (kind == 1)
            {
                matches = format == bytecode::format_t::array_at || format == bytecode::format_t::array_put || format == bytecode::format_t::array_push || format == bytecode::format_t::array_pop;
            }
            else if (kind == 2)
            {
                matches = format == bytecode::format_t::array_record_at || format == bytecode::format_t::array_record_put || format == bytecode::format_t::array_record_push || format == bytecode::format_t::array_record_pop;
            }
            else if (kind == 3 && at_hand.opcode == bytecode::opcode_t::address_of)
            {
                for (uint32_t slot = 0; slot < shown.slots.count && !matches; slot++)
                {
                    const bytecode::slot_t &row = shown.slots.data[slot];
                    matches = row.kind == bytecode::slot_kind_t::memory && row.place == at_hand.word && row.record < bytecode::record_count(program) && bytecode::record(program, row.record).kind == bytecode::record_kind_t::array;
                }
            }
            else if (kind == 4)
            {
                matches = at_hand.opcode == bytecode::opcode_t::array_push;
            }
            if (matches && test::below(random, ++found) == 0)
            {
                offset = static_cast<uint32_t>(reinterpret_cast<const uint8_t *>(shown.code.data + at) - program->block);
                instruction = at_hand;
            }
        }
    }
    if (found == 0)
    {
        return false;
    }
    switch (kind)
    {
    case 1:
    {
        // Another scalar type: one past the element's, wrapping within the scalars. A push's and a pop's is `c`, the
        // first word's top byte; a load's and a store's the second word.
        uint32_t other = (bytecode::element_type_of(instruction) + 1) % (static_cast<uint32_t>(bytecode::type_t::address));
        bool in_c = instruction.opcode == bytecode::opcode_t::array_push || instruction.opcode == bytecode::opcode_t::array_pop;
        if (in_c)
        {
            _set_byte(block, offset, 3, other, change);
        }
        else
        {
            _set_word(block, offset + 4, other, change);
        }
        change->expects = true;
        change->expected = bytecode::rule_t::reference_record;
        return true;
    }
    case 2:
        // The record above the second word's low byte, one past it.
        _set_word(block, offset + 4, instruction.word + (1u << 8), change);
        change->rejects = true;
        return true;
    case 3:
        _set_word(block, offset, bytecode::code_of(bytecode::opcode_t::load_frame) | static_cast<uint32_t>(instruction.a) << 8 | static_cast<uint32_t>(bytecode::type_t::uint64) << 16, change);
        change->expects = true;
        change->expected = bytecode::rule_t::memory_access;
        return true;
    default:
        // The pushed value's register `b` made the array's reference, `a`.
        _set_byte(block, offset, 2, instruction.a, change);
        change->expects = true;
        change->expected = bytecode::rule_t::reference_read;
        return true;
    }
}

static bool _has_map(const bytecode::program_t *program)
{
    for (uint32_t index = 0; index < bytecode::record_count(program); index++)
    {
        if (bytecode::record(program, index).kind == bytecode::record_kind_t::map)
        {
            return true;
        }
    }
    return false;
}

// A map's mutation (plans/005-data 07 Q18), one of six: a program map's length one past its bytes (map_pool); a
// program map's key made the one before it, two equal keys (map_pool, the check-only verifier's and the loader's one
// verdict, R22); a map row's record, above its second word's low byte, one past it (refused by the first rule it
// reaches); a map slot's `address_of` made a frame load of its word as a uint64 (memory_access); a map slot's
// `address_of` made a program constant's reference (`_address_made_a_constant`); an insert's value made the map's own
// reference (refused); and a `map_next`, or a binding's `map_find` (R20), made a `load_immediate` of a crafted
// position, 0 to 7, into its register (AQ255): the verifier can't hold a position, so the mutant runs, and the
// evaluator and the VM name the same entry at it, or both trap. And three aimed at a map's word (AQ262): a map's own
// element row, `map_value_element[_mutable] a, b[c]`, b the map's reference and c an int32 position, made a row
// through b at 0 that no field of a map's slot holds: 7 `load_through a, T, [b + 0]`, T the scalar a struct's walk
// finds at 0 of the map's value, and 8 `store_through int32 [b + 0], c` where that scalar is an int32, each refused by
// reference_record; 9 `address_field a, b, 0` where the value is a record, refused by field_offset. Each must be
// refused at its own row: the hole AQ262 closed took them for the map's value's fields. False when the block has
// nothing of the kind drawn.
static bool _mutate_map(const bytecode::verified_program_t *verified, uint8_t *block, test::random_t *random, _change_t *change)
{
    const bytecode::program_t *program = bytecode::program(verified);
    uint32_t kind = change->map_kind > 0 ? change->map_kind - 1 : test::below(random, _MAP_KINDS); // aimed, or drawn here
    change->map_kind = kind + 1;
    if (kind == 4)
    {
        return _address_made_a_constant(program, block, random, _kind_bit(bytecode::record_kind_t::map), change);
    }
    uint32_t found = 0;
    uint32_t offset = 0;
    instruction_t instruction = {};
    if (kind <= 1)
    {
        const bytecode::_header_t *header = reinterpret_cast<const bytecode::_header_t *>(program->block);
        const uint32_t *directory = reinterpret_cast<const uint32_t *>(program->block + header->sections[static_cast<uint32_t>(bytecode::_section_t::map_directory)].offset);
        uint32_t chosen = UINT32_MAX;
        for (uint32_t index = 0; index < bytecode::map_count(program); index++)
        {
            if (bytecode::map_constant(program, index).length > kind && test::below(random, ++found) == 0)
            {
                chosen = index;
            }
        }
        if (found == 0)
        {
            return false;
        }
        const uint32_t *entry = directory + 5 * chosen;
        if (kind == 0)
        {
            // The directory's length word: the entry is five words, its length the third.
            _set_word(block, static_cast<uint32_t>(reinterpret_cast<const uint8_t *>(entry + 2) - program->block), entry[2] + 1, change);
        }
        else
        {
            // A key, other than the first, made the one before it: its bytes whole, at the map's first byte.
            uint32_t key = bytecode::record(program, entry[0]).fields.data[0];
            uint64_t key_size = key < bytecode::TYPE_COUNT ? bytecode::scalar_layout(static_cast<bytecode::type_t>(key)).size : bytecode::record_layout(verified, key - bytecode::RECORD_BASE).size;
            uint32_t at = 1 + test::below(random, entry[2] - 1);
            uint32_t first = header->sections[static_cast<uint32_t>(bytecode::_section_t::map_bytes)].offset + entry[1];
            change->offset = static_cast<uint32_t>(first + at * key_size);
            uint64_t shown_bytes = key_size < sizeof(uint64_t) ? key_size : sizeof(uint64_t);
            change->before = 0;
            memcpy(&change->before, block + first + at * key_size, static_cast<size_t>(shown_bytes));
            memmove(block + first + at * key_size, block + first + (at - 1) * key_size, static_cast<size_t>(key_size));
            change->after = 0;
            memcpy(&change->after, block + first + at * key_size, static_cast<size_t>(shown_bytes));
        }
        change->expects = true;
        change->expected = bytecode::rule_t::map_pool;
        return true;
    }
    for (uint32_t function = 0; function < bytecode::function_count(program); function++)
    {
        bytecode::function_t shown = bytecode::function(program, function);
        uint32_t words = 0;
        instruction_t at_hand = {};
        for (uint32_t at = 0; at < shown.code.count && bytecode::decode(shown.code.data, shown.code.count, at, &at_hand, &words); at += words)
        {
            bytecode::format_t format = bytecode::opcode_info(at_hand.opcode).format;
            bool matches = false;
            if (kind == 2)
            {
                matches = format == bytecode::format_t::map_at || format == bytecode::format_t::map_method;
            }
            else if (kind == 3 && at_hand.opcode == bytecode::opcode_t::address_of)
            {
                for (uint32_t slot = 0; slot < shown.slots.count && !matches; slot++)
                {
                    const bytecode::slot_t &row = shown.slots.data[slot];
                    matches = row.kind == bytecode::slot_kind_t::memory && row.place == at_hand.word && row.record < bytecode::record_count(program) && bytecode::record(program, row.record).kind == bytecode::record_kind_t::map;
                }
            }
            else if (kind == 5)
            {
                matches = at_hand.opcode == bytecode::opcode_t::map_insert;
            }
            else if (kind == 6)
            {
                matches = at_hand.opcode == bytecode::opcode_t::map_next || at_hand.opcode == bytecode::opcode_t::map_find;
            }
            else if (kind >= 7 && (at_hand.opcode == bytecode::opcode_t::map_value_element || at_hand.opcode == bytecode::opcode_t::map_value_element_mutable))
            {
                // The scalar a struct's walk finds at 0 of the map's value, its first field level by level down
                // structs alone; for the field reference, a record value. The scalar is carried in `d`, unused here.
                uint32_t map = at_hand.word >> 8;
                uint32_t value = map < bytecode::record_count(program) ? bytecode::record(program, map).fields.data[1] : 0;
                uint32_t scalar = value;
                while (scalar >= bytecode::RECORD_BASE && bytecode::record(program, scalar - bytecode::RECORD_BASE).kind == bytecode::record_kind_t::structure &&
                       bytecode::record(program, scalar - bytecode::RECORD_BASE).fields.count > 0)
                {
                    scalar = bytecode::record(program, scalar - bytecode::RECORD_BASE).fields.data[0];
                }
                matches = kind == 9 ? value >= bytecode::RECORD_BASE : kind == 8 ? scalar == static_cast<uint32_t>(bytecode::type_t::int32) : scalar < bytecode::TYPE_COUNT;
                at_hand.d = static_cast<uint8_t>(scalar < bytecode::TYPE_COUNT ? scalar : 0);
            }
            if (matches && test::below(random, ++found) == 0)
            {
                offset = static_cast<uint32_t>(reinterpret_cast<const uint8_t *>(shown.code.data + at) - program->block);
                instruction = at_hand;
                change->expected_function = function;
                change->expected_offset = at;
            }
        }
    }
    if (found == 0)
    {
        return false;
    }
    switch (kind)
    {
    case 2:
        // The record above the second word's low byte, one past it.
        _set_word(block, offset + 4, instruction.word + (1u << 8), change);
        change->rejects = true;
        return true;
    case 3:
        _set_word(block, offset, bytecode::code_of(bytecode::opcode_t::load_frame) | static_cast<uint32_t>(instruction.a) << 8 | static_cast<uint32_t>(bytecode::type_t::uint64) << 16, change);
        change->expects = true;
        change->expected = bytecode::rule_t::memory_access;
        return true;
    case 6:
        // Both words: the position its second, then the row its first (shown), an int32 into the same register.
        _set_word(block, offset + 4, test::below(random, 8), change);
        _set_word(block, offset, bytecode::code_of(bytecode::opcode_t::load_immediate) | static_cast<uint32_t>(instruction.a) << 8 | static_cast<uint32_t>(bytecode::type_t::int32) << 16, change);
        return true;
    case 7:
    case 8:
    case 9:
    {
        // The element row's two words made a row through the map's reference at 0, refused at its own row.
        instruction_t made = kind == 7   ? instruction_t{.opcode = bytecode::opcode_t::load_through, .a = instruction.a, .b = instruction.b, .c = instruction.d, .d = 0, .word = 0}
                             : kind == 8 ? instruction_t{.opcode = bytecode::opcode_t::store_through, .a = instruction.c, .b = instruction.b, .c = instruction.d, .d = 0, .word = 0}
                                         : instruction_t{.opcode = bytecode::opcode_t::address_field, .a = instruction.a, .b = instruction.b, .c = 0, .d = 0, .word = 0};
        _set_instruction(block, offset, made, change);
        change->expects = true;
        change->expects_here = true;
        change->expected = kind == 9 ? bytecode::rule_t::field_offset : bytecode::rule_t::reference_record;
        return true;
    }
    default:
        // The inserted value's register `c` made the map's reference, `a`.
        _set_byte(block, offset, 3, instruction.a, change);
        change->rejects = true;
        return true;
    }
}

// Whether the block has a span's record (005/07 R23).
static bool _has_span(const bytecode::program_t *program)
{
    for (uint32_t index = 0; index < bytecode::record_count(program); index++)
    {
        if (bytecode::record(program, index).kind == bytecode::record_kind_t::span)
        {
            return true;
        }
    }
    return false;
}

static bool _has_span_row(const bytecode::program_t *program, uint32_t function)
{
    bytecode::function_t shown = bytecode::function(program, function);
    instruction_t row = {};
    uint32_t words = 0;
    bool spans = false;
    for (uint32_t at = 0; at < shown.code.count && !spans && bytecode::decode(shown.code.data, shown.code.count, at, &row, &words); at += words)
    {
        spans = row.opcode == bytecode::opcode_t::span_make || row.opcode == bytecode::opcode_t::span_make_mutable || row.opcode == bytecode::opcode_t::span_element || row.opcode == bytecode::opcode_t::span_element_mutable;
    }
    return spans;
}

// A span's mutation (005/07 R23, R27, R28), one of nine, each aimed at a rule and, where it falls at one row, held to
// that row (`expects_here`). Over a caller's make, `span_make[_mutable] a, b`, its slot's `address_of` before it and
// the `address_of` reloading the slot and the call after it, as codegen lays a span's argument out:
// 0. the make made the slot's `address_of` again, so nothing is made: `span_unmade` at the call;
// 1. the reload made a `jump` to the call, ending the make's block: `span_unconsumed` at the jump;
// 2. a read make's reload made the make again: `span_remade` there;
// 3. a second make of one call made from the first's slot, the span's record named: `span_touched` there;
// 4. a writable make made read, for its `&mutable` parameter: `span_writable` at the call;
// 5. a make's record one past it (refused by the first rule it reaches).
// Inside a callee: 6. a load or a store through a scalar element at 4, past its bytes (`reference_record` there); 7. a
// read element's row made `span_element_mutable` through a `&` span parameter (`reference_mutable` there). And 8. a
// struct's field made a span (`record_field`). False when the block has nothing of the kind drawn.
static bool _mutate_span(const bytecode::program_t *program, uint8_t *block, test::random_t *random, _change_t *change)
{
    uint32_t kind = change->span_kind > 0 ? change->span_kind - 1 : test::below(random, _SPAN_KINDS); // aimed, or drawn here
    change->span_kind = kind + 1;
    uint32_t found = 0;
    if (kind == 8)
    {
        uint32_t span_record = UINT32_MAX;
        for (uint32_t index = 0; index < bytecode::record_count(program) && span_record == UINT32_MAX; index++)
        {
            span_record = bytecode::record(program, index).kind == bytecode::record_kind_t::span ? index : UINT32_MAX;
        }
        const uint32_t *chosen = nullptr;
        for (uint32_t index = 0; index < bytecode::record_count(program) && span_record != UINT32_MAX; index++)
        {
            bytecode::record_t row = bytecode::record(program, index);
            if (row.kind == bytecode::record_kind_t::structure && row.fields.count > 0 && test::below(random, ++found) == 0)
            {
                chosen = row.fields.data + test::below(random, row.fields.count);
            }
        }
        if (chosen == nullptr)
        {
            return false;
        }
        _set_word(block, static_cast<uint32_t>(reinterpret_cast<const uint8_t *>(chosen) - program->block), bytecode::RECORD_BASE + span_record, change);
        change->expects = true;
        change->expected = bytecode::rule_t::record_field;
        return true;
    }
    uint32_t chosen_function = UINT32_MAX;
    uint32_t chosen_row = 0;
    uint32_t chosen_other = 0; // the call, the reload or the load, by the kind
    instruction_t chosen_made = {};
    for (uint32_t function = 0; function < bytecode::function_count(program); function++)
    {
        if (!_has_span_row(program, function) || !_walk_flow(program, function, &_flow))
        {
            continue;
        }
        const bytecode::function_t &shown = _flow.shown;
        const instruction_t *rows = _flow.rows;
        uint32_t count = _flow.count;
        for (uint32_t index = 0; index < count; index++)
        {
            const instruction_t &row = rows[index];
            bool make = row.opcode == bytecode::opcode_t::span_make || row.opcode == bytecode::opcode_t::span_make_mutable;
            // The call that ends a row's block, `count` where its block ends otherwise, and whether a slice lies
            // between, which would read the make's span first.
            uint32_t call = index;
            bool sliced = false;
            while (call < count && rows[call].opcode != bytecode::opcode_t::call)
            {
                sliced = sliced || rows[call].opcode == bytecode::opcode_t::span_slice || rows[call].opcode == bytecode::opcode_t::span_slice_mutable;
                call = _ends_block(bytecode::opcode_info(rows[call].opcode).format) ? count : call + 1;
            }
            // The `address_of` of the make's slot, by its register.
            _traced_t into = make ? _trace(&_flow, index, row.a) : _UNTRACED;
            bool loaded = into.place != _NONE && !into.field;
            // The slot reloaded into the make's own register, which the call then passes (AQ336: reloaded into another,
            // a jump or a second make in its place leaves the call's argument register as it was, argument_reference
            // first).
            bool reloaded = make && index + 2 < count && rows[index + 1].opcode == bytecode::opcode_t::address_of && rows[index + 1].a == row.a && rows[index + 2].opcode == bytecode::opcode_t::call;
            bool matches = false;
            uint32_t other = 0;
            instruction_t made = {};
            switch (kind)
            {
            case 0:
                matches = loaded && call < count && !sliced;
                other = call;
                made = {.opcode = bytecode::opcode_t::address_of, .a = row.a, .b = 0, .c = 0, .d = 0, .word = into.place};
                break;
            case 1:
                matches = reloaded;
                other = index + 1;
                made = {.opcode = bytecode::opcode_t::jump, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0};
                break;
            case 2:
                matches = reloaded && row.opcode == bytecode::opcode_t::span_make;
                other = index + 1;
                made = row;
                break;
            case 3:
            {
                // The next make before the call, into a slot of its own of one span's record: made from the first's
                // slot, that record named.
                uint32_t second = index + 1;
                while (make && second < call && rows[second].opcode != bytecode::opcode_t::span_make && rows[second].opcode != bytecode::opcode_t::span_make_mutable)
                {
                    second++;
                }
                bool first = loaded && second < call && call < count && rows[second].a != row.a;
                _traced_t beside = first ? _trace(&_flow, second, rows[second].a) : _UNTRACED;
                uint32_t record = first ? _slot_record_at(shown, into.place) : _NONE;
                matches = record != _NONE && beside.place != _NONE && !beside.field && record == _slot_record_at(shown, beside.place);
                other = second;
                made = first ? rows[second] : row;
                made.b = row.a;
                made.word = record << 8;
                break;
            }
            case 4:
                matches = row.opcode == bytecode::opcode_t::span_make_mutable && call < count && !sliced;
                other = call;
                made = row;
                made.opcode = bytecode::opcode_t::span_make;
                break;
            case 5:
                matches = make;
                other = index;
                made = row;
                made.word = row.word + (1u << 8);
                break;
            case 6:
            {
                // A scalar element's load or store right after its row, through the element's register.
                bool scalar = (row.opcode == bytecode::opcode_t::span_element || row.opcode == bytecode::opcode_t::span_element_mutable) && (row.word >> 8) < bytecode::record_count(program) &&
                              bytecode::record(program, row.word >> 8).kind == bytecode::record_kind_t::span && bytecode::record(program, row.word >> 8).fields.data[0] < bytecode::TYPE_COUNT;
                const instruction_t *next = index + 1 < count ? &rows[index + 1] : nullptr;
                matches = scalar && next != nullptr && (next->opcode == bytecode::opcode_t::load_through || next->opcode == bytecode::opcode_t::store_through) && next->b == row.a;
                other = index + 1;
                if (matches)
                {
                    made = *next;
                    made.word = 4;
                }
                break;
            }
            case 7:
            {
                // A read element through a parameter's span passed by `&`.
                bool read = row.opcode == bytecode::opcode_t::span_element && row.b < shown.parameters.count && shown.parameters.data[row.b] == bytecode::type_t::address && row.b < shown.modes.count &&
                            shown.modes.data[row.b] == bytecode::parameter_mode_t::reference;
                matches = read;
                other = index;
                made = row;
                made.opcode = bytecode::opcode_t::span_element_mutable;
                break;
            }
            default:
                break;
            }
            if (matches && test::below(random, ++found) == 0)
            {
                chosen_function = function;
                chosen_row = (_flow.offsets[index] - _flow.offsets[0]) / 4;
                chosen_other = (_flow.offsets[other] - _flow.offsets[0]) / 4;
                chosen_made = made;
            }
        }
    }
    if (found == 0)
    {
        return false;
    }
    bytecode::function_t shown = bytecode::function(program, chosen_function);
    uint32_t changed = kind == 1 || kind == 2 || kind == 3 || kind == 6 ? chosen_other : chosen_row;
    _set_instruction(block, static_cast<uint32_t>(reinterpret_cast<const uint8_t *>(shown.code.data + changed) - program->block), chosen_made, change);
    if (kind == 5)
    {
        change->rejects = true;
        return true;
    }
    static const bytecode::rule_t RULES[] = {bytecode::rule_t::span_unmade, bytecode::rule_t::span_unconsumed, bytecode::rule_t::span_remade, bytecode::rule_t::span_touched, bytecode::rule_t::span_writable,
                                             bytecode::rule_t::span_unmade, bytecode::rule_t::reference_record, bytecode::rule_t::reference_mutable};
    change->expects = true;
    change->expected = RULES[kind];
    change->expects_here = true;
    change->expected_function = chosen_function;
    change->expected_offset = chosen_other;
    return true;
}

static bool _has_vector(const bytecode::program_t *program)
{
    for (uint32_t index = 0; index < bytecode::record_count(program); index++)
    {
        if (bytecode::record(program, index).kind == bytecode::record_kind_t::vector)
        {
            return true;
        }
    }
    // Or a `math_float` row of 21's (005/09), which kinds 5 to 7 change with no vector in the block.
    for (uint32_t function = 0; function < bytecode::function_count(program); function++)
    {
        bytecode::function_t shown = bytecode::function(program, function);
        uint32_t words = 0;
        instruction_t at_hand = {};
        for (uint32_t at = 0; at < shown.code.count && bytecode::decode(shown.code.data, shown.code.count, at, &at_hand, &words); at += words)
        {
            if (bytecode::opcode_info(at_hand.opcode).format == format_t::math_call)
            {
                return true;
            }
        }
    }
    return false;
}

static bool _offsets(const bytecode::function_t &function, core::array_t<uint32_t> *offsets);
static bool _is_target(const bytecode::program_t *program, uint32_t function, const core::array_t<uint32_t> *offsets, uint32_t target);

// A float vector row's integer twin, or an integer one's float twin, a conversion the other way round, into `twin`;
// false for a swizzle and for `vector_equal`, which have none.
static bool _vector_twin(bytecode::opcode_t opcode, bytecode::opcode_t *twin)
{
    using bytecode::opcode_t;
    static const opcode_t PAIRS[][2] = {{opcode_t::vector_add, opcode_t::ivector_add},           {opcode_t::vector_subtract, opcode_t::ivector_subtract},
                                        {opcode_t::vector_multiply, opcode_t::ivector_multiply}, {opcode_t::vector_divide, opcode_t::ivector_divide},
                                        {opcode_t::vector_scale, opcode_t::ivector_scale},       {opcode_t::vector_divide_scalar, opcode_t::ivector_divide_scalar},
                                        {opcode_t::vector_scalar_divide, opcode_t::ivector_scalar_divide}, {opcode_t::vector_negate, opcode_t::ivector_negate},
                                        {opcode_t::vector_absolute, opcode_t::ivector_absolute}, {opcode_t::vector_minimum, opcode_t::ivector_minimum},
                                        {opcode_t::vector_maximum, opcode_t::ivector_maximum},   {opcode_t::vector_clamp, opcode_t::ivector_clamp},
                                        {opcode_t::vector_to_ivector, opcode_t::ivector_to_vector}};
    for (const opcode_t *pair : PAIRS)
    {
        if (pair[0] == opcode || pair[1] == opcode)
        {
            *twin = pair[0] == opcode ? pair[1] : pair[0];
            return true;
        }
    }
    return false;
}

// A vector's mutation (005/08 R11, R12, AQ276), at a vector row of the block:
// 0. its destination moved onto one of its sources, or a source onto its destination (R11's overlap): every engine
//    reads a row's sources whole before it writes, so a mutant the verifier accepts runs alike on the VM and the
//    evaluator;
// 1. its count made another of 2 to 4: a vector of another size, or past its slot's end, `reference_record` there (a
//    product's, a resize's or a cross product's left, whose count its opcode fixes, 08-2, AQ336);
// 2. its float row made the integer one, or the integer the float, at a vector's count, 2 to 4: a slot of another
//    record, `reference_record` there;
// 3. a swizzle's other address made the register a scalar row wrote last before it, in its straight run with no call:
//    `reference_read` there (AQ276: its record was read before it was held to a reference);
// 4. a `quat`'s or a matrix's row made another's (08-2): a matrix product's or resize's count 3 made 4 or 4 made 3, a
//    quaternion's product the matrix's of 4 (`quaternion_multiply` made `matrix_multiply`, `quaternion_rotate` made
//    `matrix_vector`), or a component-wise row's count 9 made 16 or 16 made 9: records of another kind or size,
//    `reference_record` there;
// 5. to 7., 21's coded rows (005/09 R17), a `math_float` row's or a `vector_math`'s: its function made one past the
//    routine's; made `floor`, of one operand, where it took two or three; or, where it takes one, its `c` made nonzero.
//    `math_code` there for each, but a `vector_math`'s unused `c` or `d`, which is `vector_row`;
// 8. and 9., 21's matrix rows (005/09-4, R26), a `matrix_math`'s or a `matrix_determinant`'s: its function made one
//    past the routine's, `math_code` there; or its count made another of 3, 4, 9 and 16, `vector_row` there. Kinds 1
//    and 4, a vector's and a component-wise row's counts, leave the matrix rows to these.
// Kind 0 ranges over every vector row, 21's among them, so an accepted mutant of one runs alike on the two engines by
// its sources as its code gives them (AQ306).
// False when the block has nothing of the kind drawn.
// Whether the block has a function value's record or a signature (006/01 R1, R3).
static bool _has_function_value(const bytecode::program_t *program)
{
    for (uint32_t index = 0; index < bytecode::record_count(program); index++)
    {
        if (bytecode::record(program, index).kind == bytecode::record_kind_t::function)
        {
            return true;
        }
    }
    return bytecode::signature_count(program) > 0;
}

// A byte of the block at `offset` made `value`, through its word (a section starts at a multiple of 8, so the word
// lies in the block).
static void _set_block_byte(uint8_t *block, uint32_t offset, uint32_t value, _change_t *change)
{
    _set_byte(block, offset & ~3u, offset & 3u, value, change);
}

// A function value's mutation (plans/006-abstraction 01 Q11), one of nine, each aimed at a part of 01-1's format:
// 0. a signature's parameter or result type made another (an address among them); 1. a signature's mode made another;
// 2. a signature's parameter, result or write-back count moved by one; 3. a signature slot's record made another, or
// one past the records; 4. a function value's record's signature made one past the signatures (`record_signature`);
// 5. a make's function made one past the functions (`make_function`, at its row); 6. a make's captures register made
// another; 7. a call through a value naming one past the signatures (`call_signature`, at its row); 8. that call's `d`
// made another register. The verifier decides the kinds aimed at no rule, and an accepted mutant runs alike. False
// when the block has nothing of the kind drawn.
static bool _mutate_function_value(const bytecode::program_t *program, uint8_t *block, test::random_t *random, _change_t *change)
{
    uint32_t kind = change->function_kind > 0 ? change->function_kind - 1 : test::below(random, _FUNCTION_KINDS); // aimed, or drawn here
    change->function_kind = kind + 1;
    const bytecode::_header_t *header = reinterpret_cast<const bytecode::_header_t *>(program->block);
    uint32_t signatures = bytecode::signature_count(program);
    uint32_t found = 0;
    if (kind <= 3)
    {
        // A signature with something of the kind, then the place in it.
        uint32_t chosen = UINT32_MAX;
        for (uint32_t index = 0; index < signatures; index++)
        {
            bytecode::signature_t shown = bytecode::signature(program, index);
            bool has = kind == 0 ? shown.parameters.count + shown.results.count > 0 : kind == 1 ? shown.modes.count > 0 : kind == 2 ? true : shown.slots.count > 0;
            if (has && test::below(random, ++found) == 0)
            {
                chosen = index;
            }
        }
        if (chosen == UINT32_MAX)
        {
            return false;
        }
        bytecode::signature_t shown = bytecode::signature(program, chosen);
        switch (kind)
        {
        case 0:
        {
            uint32_t place = test::below(random, shown.parameters.count + shown.results.count);
            const bytecode::type_t *type = place < shown.parameters.count ? shown.parameters.data + place : shown.results.data + (place - shown.parameters.count);
            uint32_t other = (static_cast<uint32_t>(*type) + 1 + test::below(random, bytecode::TYPE_COUNT)) % (bytecode::TYPE_COUNT + 1);
            _set_block_byte(block, static_cast<uint32_t>(reinterpret_cast<const uint8_t *>(type) - program->block), other, change);
            return true;
        }
        case 1:
        {
            const bytecode::parameter_mode_t *mode = shown.modes.data + test::below(random, shown.modes.count);
            uint32_t other = (static_cast<uint32_t>(*mode) + 1 + test::below(random, bytecode::PARAMETER_MODE_COUNT - 1)) % bytecode::PARAMETER_MODE_COUNT;
            _set_block_byte(block, static_cast<uint32_t>(reinterpret_cast<const uint8_t *>(mode) - program->block), other, change);
            return true;
        }
        case 2:
        {
            // Words 1 to 3: the parameters', the results' and the write-backs' counts.
            uint32_t at = header->sections[static_cast<uint32_t>(bytecode::_section_t::signatures)].offset + 4 * (bytecode::_SIGNATURE_WORDS * chosen + 1 + test::below(random, 3));
            uint32_t count = _word_at(block, at);
            _set_word(block, at, test::below(random, 2) == 0 || count == 0 ? count + 1 : count - 1, change);
            return true;
        }
        default:
        {
            // A slot's three words: its kind, its record, its place.
            const bytecode::slot_t *slot = shown.slots.data + test::below(random, shown.slots.count);
            uint32_t at = static_cast<uint32_t>(reinterpret_cast<const uint8_t *>(slot) - program->block) + 4;
            _set_word(block, at, test::below(random, bytecode::record_count(program) + 1), change);
            return true;
        }
        }
    }
    if (kind == 4)
    {
        uint32_t chosen = UINT32_MAX;
        for (uint32_t index = 0; index < bytecode::record_count(program); index++)
        {
            if (bytecode::record(program, index).kind == bytecode::record_kind_t::function && test::below(random, ++found) == 0)
            {
                chosen = index;
            }
        }
        if (chosen == UINT32_MAX)
        {
            return false;
        }
        _set_word(block, header->sections[static_cast<uint32_t>(bytecode::_section_t::records)].offset + 4 * (bytecode::_RECORD_WORDS * chosen + 3), signatures + test::below(random, 4), change);
        change->expects = true;
        change->expected = bytecode::rule_t::record_signature;
        return true;
    }
    // A make's or a call's row.
    uint32_t chosen_function = UINT32_MAX;
    uint32_t chosen_at = 0;
    instruction_t chosen_row = {};
    for (uint32_t function = 0; function < bytecode::function_count(program); function++)
    {
        bytecode::function_t shown = bytecode::function(program, function);
        instruction_t row = {};
        uint32_t words = 0;
        for (uint32_t at = 0; at < shown.code.count && bytecode::decode(shown.code.data, shown.code.count, at, &row, &words); at += words)
        {
            bool matches = kind == 5   ? row.opcode == bytecode::opcode_t::function_make || row.opcode == bytecode::opcode_t::function_make_captures
                           : kind == 6 ? row.opcode == bytecode::opcode_t::function_make_captures
                                       : row.opcode == bytecode::opcode_t::call_function;
            if (matches && test::below(random, ++found) == 0)
            {
                chosen_function = function;
                chosen_at = at;
                chosen_row = row;
            }
        }
    }
    if (chosen_function == UINT32_MAX)
    {
        return false;
    }
    bytecode::function_t shown = bytecode::function(program, chosen_function);
    uint32_t offset = static_cast<uint32_t>(reinterpret_cast<const uint8_t *>(shown.code.data + chosen_at) - program->block);
    switch (kind)
    {
    case 5:
        _set_word(block, offset + 4, bytecode::function_count(program) + test::below(random, 4), change);
        change->expected = bytecode::rule_t::make_function;
        break;
    case 6:
        _set_byte(block, offset, 2, (chosen_row.b + 1 + test::below(random, 255)) & 0xFFu, change);
        return true;
    case 7:
        _set_word(block, offset + 4, chosen_row.d | (signatures + test::below(random, 4)) << 8, change);
        change->expected = bytecode::rule_t::call_signature;
        break;
    default:
        _set_byte(block, offset + 4, 0, (chosen_row.d + 1 + test::below(random, 255)) & 0xFFu, change);
        return true;
    }
    change->expects = true;
    change->expects_here = true;
    change->expected_function = chosen_function;
    change->expected_offset = chosen_at;
    return true;
}

// Whether the block has an interface's record (006/02 R3).
static bool _has_interface(const bytecode::program_t *program)
{
    for (uint32_t index = 0; index < bytecode::record_count(program); index++)
    {
        if (bytecode::record(program, index).kind == bytecode::record_kind_t::interface)
        {
            return true;
        }
    }
    return false;
}

// An interface value's mutation (plans/006-abstraction 02 Q13, R13), one of ten, each aimed at a part of 02-1's
// format: 0. a table's function made one past the functions (`method_table_function`); 1. a table's held type made
// another scalar or record; 2. a table's interface made a record that is no interface's, or one past the records
// (`method_table`); 3. a table's first function moved by one, its run no longer where the previous one's ends
// (`method_table`); 4. an interface record's member's signature made one past the signatures (`record_member`); 5. a
// member's `mutable` bit flipped; 6. a make's table made one past the tables (`make_table`, at its row); 7. a member
// call's signature made one past the signatures (`call_signature`, at its row); 8. a member call made the other row,
// `mutable` or not, which its member's bit no longer meets (`call_member`, at its row); 9. a member call's `d` made
// another register; 10. a copy of an interface slot made a comparison of it, `==` or `!=`, an equality no record that
// is or holds an interface value has (AQ435, refused); 11. an interface slot's address made a scalar's load from its
// place by the frame, at its first word or its second, of a scalar type drawn, so the slot's words are read as a
// scalar (AQ437, refused). The verifier decides the kinds aimed at no rule, and an accepted mutant runs alike. False
// when the block has nothing of the kind drawn.
static bool _mutate_interface(const bytecode::program_t *program, uint8_t *block, test::random_t *random, _change_t *change)
{
    uint32_t kind = change->interface_kind > 0 ? change->interface_kind - 1 : test::below(random, _INTERFACE_KINDS); // aimed, or drawn here
    change->interface_kind = kind + 1;
    const bytecode::_header_t *header = reinterpret_cast<const bytecode::_header_t *>(program->block);
    uint32_t tables = bytecode::method_table_count(program);
    uint32_t found = 0;
    if (kind <= 3)
    {
        if (tables == 0)
        {
            return false;
        }
        uint32_t chosen = test::below(random, tables);
        uint32_t entry = header->sections[static_cast<uint32_t>(bytecode::_section_t::method_tables)].offset + 4 * bytecode::_METHOD_TABLE_WORDS * chosen;
        switch (kind)
        {
        case 0:
        {
            bytecode::method_table_t shown = bytecode::method_table(program, chosen);
            if (shown.functions.count == 0)
            {
                return false;
            }
            const uint32_t *function = shown.functions.data + test::below(random, shown.functions.count);
            _set_word(block, static_cast<uint32_t>(reinterpret_cast<const uint8_t *>(function) - program->block), bytecode::function_count(program) + test::below(random, 4), change);
            change->expected = bytecode::rule_t::method_table_function;
            break;
        }
        case 1:
        {
            // Another scalar type, an address among them, or any record, or one past them.
            uint32_t held = _word_at(block, entry + 4);
            uint32_t other = test::below(random, 2) == 0 ? test::below(random, bytecode::TYPE_COUNT + 1) : bytecode::RECORD_BASE + test::below(random, bytecode::record_count(program) + 1);
            _set_word(block, entry + 4, other == held ? other + 1 : other, change);
            return true;
        }
        case 2:
        {
            uint32_t chosen_record = bytecode::record_count(program) + test::below(random, 4);
            for (uint32_t index = 0; index < bytecode::record_count(program); index++)
            {
                if (bytecode::record(program, index).kind != bytecode::record_kind_t::interface && test::below(random, ++found) == 0)
                {
                    chosen_record = index;
                }
            }
            _set_word(block, entry, chosen_record, change);
            change->expected = bytecode::rule_t::method_table;
            break;
        }
        default:
        {
            uint32_t first = _word_at(block, entry + 8);
            _set_word(block, entry + 8, test::below(random, 2) == 0 || first == 0 ? first + 1 : first - 1, change);
            change->expected = bytecode::rule_t::method_table;
            break;
        }
        }
        change->expects = true;
        return true;
    }
    if (kind <= 5)
    {
        // A member of an interface's record.
        const uint32_t *chosen = nullptr;
        for (uint32_t index = 0; index < bytecode::record_count(program); index++)
        {
            bytecode::record_t shown = bytecode::record(program, index);
            for (uint32_t member = 0; shown.kind == bytecode::record_kind_t::interface && member < shown.fields.count; member++)
            {
                chosen = test::below(random, ++found) == 0 ? shown.fields.data + member : chosen;
            }
        }
        if (chosen == nullptr)
        {
            return false;
        }
        uint32_t at = static_cast<uint32_t>(reinterpret_cast<const uint8_t *>(chosen) - program->block);
        uint32_t word = _word_at(block, at);
        if (kind == 5)
        {
            _set_word(block, at, word ^ bytecode::MEMBER_MUTABLE, change);
            return true;
        }
        _set_word(block, at, (word & bytecode::MEMBER_MUTABLE) | (bytecode::signature_count(program) + test::below(random, 4)), change);
        change->expects = true;
        change->expected = bytecode::rule_t::record_member;
        return true;
    }
    // A make's or a member call's row; a copy of an interface slot (10); an interface slot's address (11).
    uint32_t chosen_function = UINT32_MAX;
    uint32_t chosen_at = 0;
    instruction_t chosen_row = {};
    for (uint32_t function = 0; function < bytecode::function_count(program); function++)
    {
        bytecode::function_t shown = bytecode::function(program, function);
        instruction_t row = {};
        uint32_t words = 0;
        for (uint32_t at = 0; at < shown.code.count && bytecode::decode(shown.code.data, shown.code.count, at, &row, &words); at += words)
        {
            bool interface_slot = false;
            for (uint32_t slot = 0; slot < shown.slots.count && kind == 11 && row.opcode == bytecode::opcode_t::address_of; slot++)
            {
                const bytecode::slot_t &held = shown.slots.data[slot];
                interface_slot = interface_slot || (held.kind == bytecode::slot_kind_t::memory && held.place == row.word && held.record < bytecode::record_count(program) &&
                                                    bytecode::record(program, held.record).kind == bytecode::record_kind_t::interface);
            }
            bool matches = kind == 6    ? row.opcode == bytecode::opcode_t::interface_make || row.opcode == bytecode::opcode_t::interface_make_scalar
                           : kind == 10 ? row.opcode == bytecode::opcode_t::copy && (row.word >> 8) < bytecode::record_count(program) &&
                                              bytecode::record(program, row.word >> 8).kind == bytecode::record_kind_t::interface
                           : kind == 11 ? interface_slot
                                        : row.opcode == bytecode::opcode_t::member_call || row.opcode == bytecode::opcode_t::member_call_mutable;
            if (matches && test::below(random, ++found) == 0)
            {
                chosen_function = function;
                chosen_at = at;
                chosen_row = row;
            }
        }
    }
    if (chosen_function == UINT32_MAX)
    {
        return false;
    }
    bytecode::function_t shown = bytecode::function(program, chosen_function);
    uint32_t offset = static_cast<uint32_t>(reinterpret_cast<const uint8_t *>(shown.code.data + chosen_at) - program->block);
    switch (kind)
    {
    case 6:
        // Its second word, the table's index (an extended row's, as a function value's make is).
        _set_word(block, offset + 4, tables + test::below(random, 4), change);
        change->expected = bytecode::rule_t::make_table;
        break;
    case 7:
        _set_word(block, offset + 4, (_word_at(block, offset + 4) & 0xFFFFu) | (bytecode::signature_count(program) + test::below(random, 4)) << 16, change);
        change->expected = bytecode::rule_t::call_signature;
        break;
    case 8:
        _set_byte(block, offset, 0, bytecode::code_of(chosen_row.opcode == bytecode::opcode_t::member_call ? bytecode::opcode_t::member_call_mutable : bytecode::opcode_t::member_call), change);
        change->expected = bytecode::rule_t::call_member;
        break;
    case 10:
        // The extended row's code, its first word's top byte: the copy's two places compared, its record the slot's.
        _set_byte(block, offset, 3, bytecode::code_of(test::below(random, 2) == 0 ? bytecode::opcode_t::equal_records : bytecode::opcode_t::not_equal_records), change);
        change->rejects = true;
        return true;
    case 11:
    {
        // `load_frame a, <scalar>, place`, at the slot's place or its second word.
        uint32_t scalar = test::below(random, static_cast<uint32_t>(bytecode::type_t::address));
        _set_word(block, offset, bytecode::code_of(bytecode::opcode_t::load_frame) | static_cast<uint32_t>(chosen_row.a) << 8 | scalar << 16, change);
        _set_word(block, offset + 4, chosen_row.word + (test::below(random, 2) == 0 ? 0u : 8u), change);
        change->rejects = true;
        return true;
    }
    default:
        _set_byte(block, offset + 4, 0, (chosen_row.d + 1 + test::below(random, 255)) & 0xFFu, change);
        return true;
    }
    change->expects = true;
    change->expects_here = true;
    change->expected_function = chosen_function;
    change->expected_offset = chosen_at;
    return true;
}

static bool _mutate_vector(const bytecode::program_t *program, uint8_t *block, test::random_t *random, _change_t *change)
{
    uint32_t kind = change->vector_kind > 0 ? change->vector_kind - 1 : test::below(random, _VECTOR_KINDS); // aimed, or drawn here
    change->vector_kind = kind + 1;
    core::array_t<uint32_t> offsets = {.allocator = HEAP};
    uint32_t found = 0;
    uint32_t chosen_function = UINT32_MAX;
    uint32_t chosen_at = 0;
    instruction_t chosen_made = {};
    for (uint32_t function = 0; function < bytecode::function_count(program); function++)
    {
        bytecode::function_t shown = bytecode::function(program, function);
        if (!_offsets(shown, &offsets))
        {
            continue;
        }
        for (uint32_t index = 0; index < offsets.count; index++)
        {
            instruction_t row = {};
            uint32_t words = 0;
            PYCO_SCRIPT_UNUSED(bytecode::decode(shown.code.data, shown.code.count, offsets.data[index], &row, &words));
            bool coded = bytecode::opcode_info(row.opcode).format == format_t::math_call || row.opcode == bytecode::opcode_t::vector_math;
            if (bytecode::opcode_info(row.opcode).format != format_t::vector && !(kind >= 5 && coded))
            {
                continue;
            }
            bool swizzle = row.opcode == bytecode::opcode_t::swizzle_read || row.opcode == bytecode::opcode_t::swizzle_write;
            bool equal = row.opcode == bytecode::opcode_t::vector_equal;
            bool matrix = row.opcode == bytecode::opcode_t::matrix_math || row.opcode == bytecode::opcode_t::matrix_determinant;
            bool matches = false;
            instruction_t made = row;
            switch (kind)
            {
            case 0:
                matches = !equal && row.a != row.b;
                if (matches && test::below(random, 2) == 0)
                {
                    made.a = row.b;
                }
                else
                {
                    made.b = row.a;
                }
                break;
            case 1:
            {
                uint32_t count = bytecode::vector_count_of(row);
                uint32_t other = 2 + (count - 2 + 1 + test::below(random, 2)) % 3;
                // Not a product's, a resize's or a cross product's, whose count its opcode fixes, so another is its
                // encoding's (08-2; AQ336: `vector_cross` made 2 met vector_row first).
                bool product = row.opcode == bytecode::opcode_t::quaternion_multiply || row.opcode == bytecode::opcode_t::quaternion_rotate || row.opcode == bytecode::opcode_t::matrix_vector ||
                               row.opcode == bytecode::opcode_t::matrix_multiply || row.opcode == bytecode::opcode_t::matrix_resize || row.opcode == bytecode::opcode_t::vector_cross;
                matches = !swizzle && !product && !matrix && count >= 2 && count <= 4;
                made.word = (row.word & ~0xFF00u) | other << 8;
                break;
            }
            case 8:
                matches = matrix;
                made.word = (row.word & 0x00FFFFFFu) | core::MATRIX_FUNCTION_COUNT << 24;
                break;
            case 9:
            {
                static const uint32_t COUNTS[4] = {3, 4, 9, 16};
                uint32_t count = bytecode::vector_count_of(row);
                uint32_t other = COUNTS[test::below(random, 4)];
                other = other == count ? COUNTS[(test::below(random, 3) + 1 + (count == 3 ? 0 : count == 4 ? 1 : count == 9 ? 2 : 3)) % 4] : other;
                matches = matrix;
                made.word = (row.word & ~0xFF00u) | other << 8;
                break;
            }
            case 2:
                // A vector's count alone, 2 to 4: a matrix's component-wise row, of 9 or 16, has no integer twin, and
                // made one it meets vector_row first (AQ336).
                matches = _vector_twin(row.opcode, &made.opcode) && bytecode::vector_count_of(row) <= 4;
                break;
            case 5:
            case 6:
            case 7:
            {
                // The function's byte: a `math_float` row's third, a `vector_math`'s fourth.
                bool of_vector = row.opcode == bytecode::opcode_t::vector_math;
                uint32_t shift = of_vector ? 24 : 16;
                uint32_t code = (row.word >> shift) & 0xFF;
                uint32_t taken = code < core::MATH_FUNCTION_COUNT ? core::math_operands(static_cast<core::math_function_t>(code)) : 0;
                matches = coded;
                if (kind == 5)
                {
                    made.word = (row.word & ~(0xFFu << shift)) | core::MATH_FUNCTION_COUNT << shift;
                }
                else if (kind == 6)
                {
                    matches = coded && taken >= 2 && row.c != 0;
                    made.word = row.word & ~(0xFFu << shift); // floor's code, 0, of one operand
                }
                else
                {
                    matches = coded && taken == 1;
                    made.c = 1 + static_cast<uint8_t>(test::below(random, 8));
                }
                break;
            }
            case 4:
            {
                uint32_t count = bytecode::vector_count_of(row);
                bool matrix_product = row.opcode == bytecode::opcode_t::matrix_vector || row.opcode == bytecode::opcode_t::matrix_multiply || row.opcode == bytecode::opcode_t::matrix_resize;
                if (row.opcode == bytecode::opcode_t::quaternion_multiply || row.opcode == bytecode::opcode_t::quaternion_rotate)
                {
                    made.opcode = row.opcode == bytecode::opcode_t::quaternion_multiply ? bytecode::opcode_t::matrix_multiply : bytecode::opcode_t::matrix_vector;
                    matches = true;
                }
                else if (((matrix_product && (count == 3 || count == 4)) || count == 9 || count == 16) && !matrix)
                {
                    uint32_t other = count == 3 ? 4 : count == 4 ? 3 : count == 9 ? 16 : 9;
                    made.word = (row.word & ~0xFF00u) | other << 8;
                    matches = true;
                }
                break;
            }
            default:
            {
                // The nearest scalar load back in the swizzle's straight run whose register nothing between writes.
                uint8_t scalar = 0;
                bool held = false;
                bool straight = swizzle;
                for (uint32_t back = index; back-- > 0 && straight && !held;)
                {
                    instruction_t earlier = {};
                    uint32_t earlier_words = 0;
                    PYCO_SCRIPT_UNUSED(bytecode::decode(shown.code.data, shown.code.count, offsets.data[back], &earlier, &earlier_words));
                    format_t format = bytecode::opcode_info(earlier.opcode).format;
                    straight = !_is_target(program, function, &offsets, offsets.data[back + 1]) && earlier.opcode != bytecode::opcode_t::call && !_branches(format) && format != format_t::switch_table;
                    // A row whose result is a scalar: an operation's, or a load's of the type it names; never a move's,
                    // which may move a reference.
                    bytecode::type_class_t result = bytecode::opcode_info(earlier.opcode).result;
                    bool loads = result != bytecode::type_class_t::none && result != bytecode::type_class_t::address && earlier.opcode != bytecode::opcode_t::move;
                    if (straight && loads && earlier.a != row.a && earlier.a != row.b)
                    {
                        bool written = false;
                        for (uint32_t between = back + 1; between < index && !written; between++)
                        {
                            instruction_t middle = {};
                            uint32_t middle_words = 0;
                            PYCO_SCRIPT_UNUSED(bytecode::decode(shown.code.data, shown.code.count, offsets.data[between], &middle, &middle_words));
                            bytecode::registers_t registers = {};
                            bytecode::registers_of(middle, &registers);
                            for (uint32_t which = 0; which < registers.write_count; which++)
                            {
                                written = written || registers.writes[which] == earlier.a;
                            }
                        }
                        held = !written;
                        scalar = earlier.a;
                    }
                }
                matches = held;
                made.b = scalar;
                break;
            }
            }
            if (matches && test::below(random, ++found) == 0)
            {
                chosen_function = function;
                chosen_at = offsets.data[index];
                chosen_made = made;
            }
        }
    }
    core::destroy(&offsets);
    if (found == 0)
    {
        return false;
    }
    bytecode::function_t shown = bytecode::function(program, chosen_function);
    _set_instruction(block, static_cast<uint32_t>(reinterpret_cast<const uint8_t *>(shown.code.data + chosen_at) - program->block), chosen_made, change);
    if (kind == 0)
    {
        return true; // accepted or rejected alike; accepted, it runs alike on the two engines
    }
    change->expects = true;
    change->expected = kind == 3 ? bytecode::rule_t::reference_read : bytecode::rule_t::reference_record;
    if (kind >= 8)
    {
        change->expected = kind == 8 ? bytecode::rule_t::math_code : bytecode::rule_t::vector_row; // 09-4's (R26)
    }
    else if (kind >= 5)
    {
        // A `vector_math`'s unused operand is its encoding's, `vector_row`; every other is `math_code` (005/09 R17).
        bool vector = chosen_made.opcode == bytecode::opcode_t::vector_math;
        change->expected = vector && kind != 5 ? bytecode::rule_t::vector_row : bytecode::rule_t::math_code;
    }
    change->expects_here = true;
    change->expected_function = chosen_function;
    change->expected_offset = chosen_at;
    return true;
}

// Whether a row makes an element reference: an array's, a map's or a span's element's (06 R4), or an optional's
// value's, the element of a container of one at most (006/05, AQ626).
static bool _is_element_row(const instruction_t &row)
{
    bytecode::format_t format = bytecode::opcode_info(row.opcode).format;
    return format == bytecode::format_t::element_at || format == bytecode::format_t::optional_at;
}

// Whether a function of the block makes an element reference.
static bool _has_element(const bytecode::program_t *program)
{
    for (uint32_t function = 0; function < bytecode::function_count(program); function++)
    {
        bytecode::function_t shown = bytecode::function(program, function);
        uint32_t words = 0;
        instruction_t at_hand = {};
        for (uint32_t at = 0; at < shown.code.count && bytecode::decode(shown.code.data, shown.code.count, at, &at_hand, &words); at += words)
        {
            if (_is_element_row(at_hand))
            {
                return true;
            }
        }
    }
    return false;
}

// R43.5's twelve aimed element mutations, kinds 4 to 15 of `_mutate_element`, each where an element reference is live
// and each with its expected rule. Each register is traced to the `address_of` that made it (through `move` and
// `address_field`, the field's root kept) or to the element row that did, by every path alike (`_walk_flow`), and an
// element row's reference is live into each row from which some path reads it before its register is written again
// (`_live_rows`, AQ680: by the rows' order alone, the other arm of a branch passed for its last read). A row of the
// kind wanted that it is live into, whose reference comes from another slot of the record wanted, has that slot's
// `address_of` retargeted to the base's place:
// - 4 a push on the base, 5 a store of the base's word, 6 a copy of the base under a writable reference, 8 a pop, each
//   `element_pinned`;
// - 7 a call passing the base `&mutable` while the reference is live and no argument of the call is an element's,
//   `element_pinned`;
// - 9 nested: a push on the outer array under an inner element's reference, `element_pinned` through the chain;
// - 10 a writable reference into the base under a read one, `element_writable`;
// - 11 the base `&mutable` beside an element of it at one call, `element_pinned` (AQ623);
// - 12 a store of the struct whose field the base is, `element_pinned`;
// - 13 a call's struct result's address put on one of its reference arguments' slots, `argument_overlap`;
// - 14 a write inside a fixed array under a reference into one of its elements: a row that writes through another
//   slot of the fixed array's record, or through a field's address taken from it (a store at a constant index, an
//   element's array pushed to), `element_pinned`, since a fixed array's elements are one place and its place is
//   pinned whole (the counts' own-count answer);
// - 15 a case made of the payload whose field the base is, under a writable reference: a `make_case` whose source is
//   another slot of the payload's record, `element_pinned`, since the case copies the payload (AQ214);
// - 17 (07 R7) a map row writing through another map of the base's record (an insert, a removal, a clear, an owning, a
//   value's store) under a reference to a map's value or to an element inside one, `element_pinned`;
// - 18 (07 R7) a writable reference to a value of another map of the base's record under a read one into the base,
//   `element_writable`.
// Kinds 17 and 18 take only a map value's reference and its map's `address_of` read by no row before the one aimed at,
// since a `&mutable` loop's `map_own` may share it, and would then be refused first by `element_pinned`.
// False when the block has no candidate.
static uint32_t _slot_record_at(const bytecode::function_t &shown, uint32_t place)
{
    for (uint32_t slot = 0; slot < shown.slots.count; slot++)
    {
        if (shown.slots.data[slot].kind == bytecode::slot_kind_t::memory && shown.slots.data[slot].place == place)
        {
            return shown.slots.data[slot].record;
        }
    }
    return _NONE;
}

// A call's arguments' traces, its window's registers' as it is reached; whether any is an element's.
static bool _call_arguments(const _flow_t *flow, uint32_t row, _traced_t *arguments)
{
    const instruction_t &call = flow->rows[row];
    bool any_element = false;
    for (uint32_t argument = 0; argument < call.b && argument < 64; argument++)
    {
        arguments[argument] = _trace(flow, row, call.a + argument);
        any_element = any_element || arguments[argument].element != _NONE;
    }
    return any_element;
}

static bool _has_element_row(const bytecode::program_t *program, uint32_t function)
{
    bytecode::function_t shown = bytecode::function(program, function);
    instruction_t row = {};
    uint32_t words = 0;
    bool elements = false;
    for (uint32_t at = 0; at < shown.code.count && !elements && bytecode::decode(shown.code.data, shown.code.count, at, &row, &words); at += words)
    {
        elements = _is_element_row(row);
    }
    return elements;
}

static bool _aim_element(const bytecode::program_t *program, uint8_t *block, test::random_t *random, _change_t *change, uint32_t kind)
{
    static bool live[_AIMED_ROWS]; // the element's reference into each row
    uint32_t found = 0;
    uint32_t chosen_offset = 0;
    uint32_t chosen_place = 0;
    for (uint32_t function = 0; function < bytecode::function_count(program); function++)
    {
        if (!_has_element_row(program, function) || !_walk_flow(program, function, &_flow))
        {
            continue;
        }
        const bytecode::function_t &shown = _flow.shown;
        const instruction_t *rows = _flow.rows;
        uint32_t count = _flow.count;
        // Kind 13: every call with a struct result's address and another address argument of the result's record.
        for (uint32_t row = 0; row < count && kind == 13; row++)
        {
            const instruction_t &target = rows[row];
            if (target.opcode != bytecode::opcode_t::call)
            {
                continue;
            }
            bytecode::function_t callee = bytecode::function(program, target.word);
            uint32_t memory_slots = 0;
            for (uint32_t slot = 0; slot < callee.slots.count; slot++)
            {
                memory_slots += callee.slots.data[slot].kind == bytecode::slot_kind_t::memory ? 1 : 0;
            }
            _traced_t arguments[64] = {};
            PYCO_SCRIPT_UNUSED(_call_arguments(&_flow, row, arguments));
            uint32_t ordinal = 0;
            for (uint32_t argument = 0; argument < target.b && argument < 64 && argument < callee.parameters.count; argument++)
            {
                if (callee.parameters.data[argument] != bytecode::type_t::address)
                {
                    continue;
                }
                uint32_t slot = memory_slots + ordinal++;
                const _traced_t &named = arguments[argument];
                if (slot >= callee.slots.count || callee.slots.data[slot].kind != bytecode::slot_kind_t::result || named.place == _NONE || named.field || named.element != _NONE)
                {
                    continue;
                }
                uint32_t named_record = _slot_record_at(shown, named.place);
                for (uint32_t other = 0; other < target.b && other < 64; other++)
                {
                    const _traced_t &argument_place = arguments[other];
                    if (other != argument && argument_place.place != _NONE && !argument_place.field && argument_place.element == _NONE && argument_place.place != named.place &&
                        _slot_record_at(shown, argument_place.place) == named_record && test::below(random, ++found) == 0)
                    {
                        chosen_offset = named.address_of;
                        chosen_place = argument_place.place;
                    }
                }
            }
        }
        // Each element row, its base, its live range, and the rows in it.
        for (uint32_t element = 0; element < count && kind != 13; element++)
        {
            const instruction_t &bound = rows[element];
            if (!_is_element_row(bound))
            {
                continue;
            }
            bool writable = bound.opcode == bytecode::opcode_t::array_element_mutable || bound.opcode == bytecode::opcode_t::fixed_element_mutable ||
                            bound.opcode == bytecode::opcode_t::map_value_element_mutable || bound.opcode == bytecode::opcode_t::optional_value_mutable;
            _traced_t base = _trace(&_flow, element, bound.b);
            bool nested = base.element != _NONE;
            // Kinds 17 and 18 take a map value's reference, or for 17 an element's reference inside a map's value.
            const instruction_t &outermost = nested ? rows[base.element] : bound;
            bool map = outermost.opcode == bytecode::opcode_t::map_value_element || outermost.opcode == bytecode::opcode_t::map_value_element_mutable;
            // Kind 14's reference is a fixed array's element's, or an element's of an array inside it, whose chain
            // pins the fixed array's place too.
            bool fixed = bound.opcode == bytecode::opcode_t::fixed_element || bound.opcode == bytecode::opcode_t::fixed_element_mutable ||
                         (nested && (rows[base.element].opcode == bytecode::opcode_t::fixed_element || rows[base.element].opcode == bytecode::opcode_t::fixed_element_mutable));
            _traced_t outer = nested ? _trace(&_flow, base.element, rows[base.element].b) : base;
            if (outer.place == _NONE || (kind == 14 ? !fixed : kind == 17 ? !map : kind == 18 ? !map || nested : (kind == 9) != nested))
            {
                continue;
            }
            uint32_t base_record = (kind == 12 || kind == 15) == outer.field ? _slot_record_at(shown, outer.place) : _NONE;
            if (base_record == _NONE)
            {
                continue;
            }
            _live_rows(program, &_flow, bound.a, live);
            for (uint32_t row = 0; row < count; row++)
            {
                // Its reference live into the row; or, of a call that takes the element, moved into the call's window,
                // past its register's last read: kind 11 asks the window.
                if (row == element || (kind != 11 && (!live[row] || _trace(&_flow, row, bound.a).element != element)))
                {
                    continue;
                }
                const instruction_t &target = rows[row];
                bytecode::format_t format = bytecode::opcode_info(target.opcode).format;
                bool store = format == bytecode::format_t::memory_zero || target.opcode == bytecode::opcode_t::copy || target.opcode == bytecode::opcode_t::move_record ||
                             format == bytecode::format_t::memory_constant;
                // The operand whose slot is retargeted, a's (0) or b's (1); none when the row is not the kind's.
                uint32_t operand = _NONE;
                switch (kind)
                {
                case 4:
                case 9:
                    operand = target.opcode == bytecode::opcode_t::array_push || target.opcode == bytecode::opcode_t::array_push_record ? 0 : _NONE;
                    break;
                case 5:
                case 12:
                    operand = store ? 0 : _NONE;
                    break;
                case 6:
                    operand = writable && target.opcode == bytecode::opcode_t::copy ? 1 : _NONE;
                    break;
                case 8:
                    operand = target.opcode == bytecode::opcode_t::array_pop || target.opcode == bytecode::opcode_t::array_pop_record ? 1 : _NONE;
                    break;
                case 10:
                    operand = !writable && (target.opcode == bytecode::opcode_t::array_element_mutable || target.opcode == bytecode::opcode_t::fixed_element_mutable) ? 1 : _NONE;
                    break;
                case 15:
                    operand = writable && target.opcode == bytecode::opcode_t::make_case ? 1 : _NONE;
                    break;
                case 17:
                    // A map row writing through a or b: its slot's record is held to the base's below.
                    if (format == bytecode::format_t::map_at || format == bytecode::format_t::map_method)
                    {
                        uint8_t written_through[2] = {};
                        uint32_t written_count = bytecode::written_references(target, written_through);
                        for (uint32_t at = 0; at < written_count && operand == _NONE; at++)
                        {
                            operand = written_through[at] == target.a ? 0 : written_through[at] == target.b ? 1 : _NONE;
                        }
                    }
                    break;
                case 18:
                    operand = !writable && target.opcode == bytecode::opcode_t::map_value_element_mutable ? 1 : _NONE;
                    break;
                case 14:
                    // A row writing through a or b, but an element row or a call, whose rules are their own.
                    if (!_is_element_row(target) && target.opcode != bytecode::opcode_t::call)
                    {
                        uint8_t written_through[2] = {};
                        uint32_t written_count = bytecode::written_references(target, written_through);
                        for (uint32_t at = 0; at < written_count && operand == _NONE; at++)
                        {
                            operand = written_through[at] == target.a ? 0 : written_through[at] == target.b ? 1 : _NONE;
                        }
                    }
                    break;
                default:
                    break;
                }
                if (operand != _NONE)
                {
                    _traced_t named = _trace(&_flow, row, operand == 0 ? target.a : target.b);
                    if (named.place != _NONE && (!named.field || kind == 14) && named.element == _NONE && named.place != outer.place && _slot_record_at(shown, named.place) == base_record &&
                        (kind < 17 || _read_first_at(&_flow, row, named.address_of)) && test::below(random, ++found) == 0)
                    {
                        chosen_offset = named.address_of;
                        chosen_place = outer.place;
                    }
                    continue;
                }
                if (target.opcode != bytecode::opcode_t::call || (kind != 7 && kind != 11))
                {
                    continue;
                }
                // A call: its window's arguments' traces.
                bytecode::function_t callee = bytecode::function(program, target.word);
                uint32_t memory_slots = 0;
                for (uint32_t slot = 0; slot < callee.slots.count; slot++)
                {
                    memory_slots += callee.slots.data[slot].kind == bytecode::slot_kind_t::memory ? 1 : 0;
                }
                _traced_t arguments[64] = {};
                bool any_element = _call_arguments(&_flow, row, arguments);
                uint32_t ordinal = 0;
                for (uint32_t argument = 0; argument < target.b && argument < 64 && argument < callee.parameters.count; argument++)
                {
                    if (callee.parameters.data[argument] != bytecode::type_t::address)
                    {
                        continue;
                    }
                    uint32_t slot = memory_slots + ordinal++;
                    bool result = slot < callee.slots.count && callee.slots.data[slot].kind == bytecode::slot_kind_t::result;
                    bool mutable_parameter = callee.modes.data[argument] == bytecode::parameter_mode_t::mutable_reference;
                    _traced_t named = arguments[argument];
                    // Nor beside an argument of the base's own slot, which `argument_overlap` would refuse first.
                    bool beside_base = false;
                    for (uint32_t other = 0; other < target.b && other < 64; other++)
                    {
                        beside_base = beside_base || arguments[other].place == outer.place;
                    }
                    if (result || beside_base || named.place == _NONE || named.field || named.element != _NONE)
                    {
                        continue;
                    }
                    uint32_t named_record = _slot_record_at(shown, named.place);
                    if (kind == 7 && mutable_parameter && !any_element && named.place != outer.place && named_record == base_record && test::below(random, ++found) == 0)
                    {
                        chosen_offset = named.address_of;
                        chosen_place = outer.place;
                    }
                    if (kind == 11 && mutable_parameter && named.place != outer.place && named_record == base_record)
                    {
                        // The base's element among the call's other arguments.
                        bool beside = false;
                        for (uint32_t other = 0; other < target.b && other < 64; other++)
                        {
                            beside = beside || arguments[other].element == element;
                        }
                        if (beside && test::below(random, ++found) == 0)
                        {
                            chosen_offset = named.address_of;
                            chosen_place = outer.place;
                        }
                    }
                }
            }
        }
    }
    if (found == 0)
    {
        return false;
    }
    _set_word(block, chosen_offset + 4, chosen_place, change);
    change->expects = true;
    change->expected = kind == 10 || kind == 18 ? bytecode::rule_t::element_writable : kind == 13 ? bytecode::rule_t::argument_overlap : bytecode::rule_t::element_pinned;
    return true;
}

// An element reference's mutation (plans/005-data 06 R43), one of twenty-three, in a function with an element row; the
// first four here, the fourteen aimed ones (4 to 15, 17, 18) by `_aim_element`, 16 by `_element_of_a_constant`, 19 by
// `_holder_unwritten`, 20 by `_argument_another`, 21 by `_value_of_none` and 22 by `_element_of_a_constant` too:
// - a memory slot's `address_of` made another slot's of the same record: what the row then writes, copies or passes
//   may be a place a live element reference pins, or a call's reference argument, or its result's area, may overlap
//   another (`element_pinned`, `argument_overlap`), or nothing does; accepted, the evaluator's own pin holds it;
// - an element row's mode flipped, read to writable or back, a map value's among them: refused, or accepted and held
//   by the evaluator;
// - an element row's record one past (refused, by the first rule it reaches);
// - an element row's index register made its array's reference (`reference_read`, or `round_loaded` where a round over
//   the array takes the element too).
// False when the block has nothing of the kind drawn.
// Kind 16 (R43; plans/006-abstraction 05 R16): an element row's array made a program constant. The `address_of` its
// base comes from, of a memory slot whose record the program has a constant of with a place, is made `constant_address`
// of that constant, its two words as the address's, so the row takes an element of the constant. A row that takes a
// writable one is refused, `reference_mutable`, and so is a row before it that writes through the register, or
// `argument_reference` where a call passes it to be written; a program the verifier accepts reads the constant's
// elements alike on the VM and the evaluator. Kind 22, `of_optional`: the same under an optional's value bound for
// writing, which the program would write the constant through; it takes only a row that is the first in the code to
// read the reference, so `reference_mutable` must fall there. False when there is none.
static bool _element_of_a_constant(const bytecode::program_t *program, uint8_t *block, test::random_t *random, bool of_optional, _change_t *change)
{
    uint32_t found = 0;
    uint32_t offset = 0;
    bool writable = false; // the element row chosen takes a mutable reference
    instruction_t instruction = {};
    uint32_t chosen_function = 0;
    uint32_t chosen_at = 0;
    for (uint32_t function = 0; function < bytecode::function_count(program); function++)
    {
        if (!_has_element_row(program, function) || !_walk_flow(program, function, &_flow))
        {
            continue;
        }
        for (uint32_t row = 0; row < _flow.count; row++)
        {
            const instruction_t &at_hand = _flow.rows[row];
            bool taken = of_optional ? at_hand.opcode == bytecode::opcode_t::optional_value_mutable : _is_element_row(at_hand);
            _traced_t base = taken ? _trace(&_flow, row, at_hand.b) : _UNTRACED;
            if (base.place == _NONE || base.field || (of_optional && !_read_first_at(&_flow, row, base.address_of)))
            {
                continue;
            }
            uint32_t record = _slot_record_at(_flow.shown, base.place);
            for (uint32_t constant = 0; constant < bytecode::memory_constant_count(program) && record != _NONE; constant++)
            {
                bytecode::memory_constant_t held = bytecode::memory_constant(program, constant);
                if (held.record == record && bytecode::constant_placed(held) && test::below(random, ++found) == 0)
                {
                    offset = base.address_of;
                    chosen_function = function;
                    chosen_at = (_flow.offsets[row] - _flow.offsets[0]) / 4;
                    writable = bytecode::opcode_info(at_hand.opcode).writes != bytecode::writes_t::none;
                    instruction = {.opcode = bytecode::opcode_t::constant_address, .a = static_cast<uint8_t>(_word_at(program->block, base.address_of) >> 8), .b = 0, .c = 0, .d = 0, .word = constant};
                }
            }
        }
    }
    if (found == 0)
    {
        return false;
    }
    uint32_t encoded[2] = {};
    PYCO_SCRIPT_UNUSED(bytecode::encode(instruction, encoded));
    change->offset = offset;
    change->before = static_cast<uint64_t>(_word_at(block, offset)) | static_cast<uint64_t>(_word_at(block, offset + 4)) << 32;
    change->after = static_cast<uint64_t>(encoded[0]) | static_cast<uint64_t>(encoded[1]) << 32;
    memcpy(block + offset, encoded, sizeof(encoded));
    change->rejects = writable;
    change->expects = of_optional;
    change->expects_here = of_optional;
    change->expected = bytecode::rule_t::reference_mutable;
    change->expected_function = chosen_function;
    change->expected_offset = chosen_at;
    return true;
}

// Kind 19 (AQ265): an element row's holder made the function's result, unwritten there. The row's base comes from an
// `address_of` of a memory slot of the record of one of the function's results, and some path reaches the row through
// none that names the result's address parameter's register; the row's `b` is made that register, so the row reads the
// result's slot before any row of that path writes it (`slot_unwritten` at the row). False when there is none.
static bool _holder_unwritten(const bytecode::program_t *program, uint8_t *block, test::random_t *random, _change_t *change)
{
    uint32_t found = 0;
    uint32_t offset = 0;
    instruction_t instruction = {};
    for (uint32_t function = 0; function < bytecode::function_count(program); function++)
    {
        if (!_has_element_row(program, function) || !_walk_flow(program, function, &_flow))
        {
            continue;
        }
        const bytecode::function_t &shown = _flow.shown;
        // Each result's address register and record, as `_struct_areas` lays the addresses out: the struct
        // parameters' first, then the results'.
        uint32_t parameter_slots = 0;
        for (uint32_t slot = 0; slot < shown.slots.count; slot++)
        {
            parameter_slots += shown.slots.data[slot].kind == bytecode::slot_kind_t::parameter ? 1 : 0;
        }
        uint32_t result_record[256]; // each register's result record, or _NONE
        for (uint32_t index = 0; index < 256; index++)
        {
            result_record[index] = _NONE;
        }
        uint32_t ordinal = 0;
        for (uint32_t parameter = 0; parameter < shown.parameters.count; parameter++)
        {
            if (shown.parameters.data[parameter] != bytecode::type_t::address)
            {
                continue;
            }
            for (uint32_t slot = 0; slot < shown.slots.count && ordinal >= parameter_slots; slot++)
            {
                const bytecode::slot_t &row = shown.slots.data[slot];
                result_record[parameter] = row.kind == bytecode::slot_kind_t::result && row.place == ordinal - parameter_slots ? row.record : result_record[parameter];
            }
            ordinal++;
        }
        for (uint32_t parameter = 0; parameter < shown.parameters.count; parameter++)
        {
            if (result_record[parameter] == _NONE)
            {
                continue;
            }
            // The rows some path reaches before it names the parameter's register.
            static bool unnamed[_AIMED_ROWS];
            for (uint32_t row = 0; row < _flow.count; row++)
            {
                unnamed[row] = row == 0;
            }
            for (bool changed = true; changed;)
            {
                changed = false;
                for (uint32_t row = 0; row < _flow.count; row++)
                {
                    bool names = !unnamed[row] || _reads(_flow.rows[row], parameter) || _writes(_flow.rows[row], parameter);
                    uint32_t goes = names ? _NONE : _way(program, &_flow, row, 0);
                    for (uint32_t which = 0; goes != _NONE; goes = _way(program, &_flow, row, ++which))
                    {
                        changed = changed || (!unnamed[goes] && goes < row);
                        unnamed[goes] = true;
                    }
                }
            }
            for (uint32_t row = 0; row < _flow.count; row++)
            {
                _traced_t base = unnamed[row] && _is_element_row(_flow.rows[row]) ? _trace(&_flow, row, _flow.rows[row].b) : _UNTRACED;
                if (base.place != _NONE && !base.field && _slot_record_at(shown, base.place) == result_record[parameter] && test::below(random, ++found) == 0)
                {
                    offset = _flow.offsets[row];
                    instruction = _flow.rows[row];
                    instruction.b = static_cast<uint8_t>(parameter);
                    change->expected_function = function;
                    change->expected_offset = (_flow.offsets[row] - _flow.offsets[0]) / 4;
                }
            }
        }
    }
    if (found == 0)
    {
        return false;
    }
    uint32_t encoded[2] = {};
    PYCO_SCRIPT_UNUSED(bytecode::encode(instruction, encoded));
    change->offset = offset;
    change->before = static_cast<uint64_t>(_word_at(block, offset)) | static_cast<uint64_t>(_word_at(block, offset + 4)) << 32;
    change->after = static_cast<uint64_t>(encoded[0]) | static_cast<uint64_t>(encoded[1]) << 32;
    memcpy(block + offset, encoded, sizeof(encoded));
    change->expects = true;
    change->expected = bytecode::rule_t::slot_unwritten;
    change->expects_here = true;
    return true;
}

// The record of the field of `record` at `offset`, or _NONE for a scalar's or no field's: an `address_field`'s.
static uint32_t _field_record(const bytecode::verified_program_t *verified, uint32_t record, uint32_t offset)
{
    bytecode::record_t held = bytecode::record(bytecode::program(verified), record);
    uint32_t type = _NONE;
    if (held.kind == bytecode::record_kind_t::structure)
    {
        for (uint32_t field = 0; field < held.fields.count; field++)
        {
            type = bytecode::field_offset(verified, record, field) == offset ? held.fields.data[field] : type;
        }
    }
    else if (held.kind == bytecode::record_kind_t::fixed)
    {
        type = held.fields.data[0];
    }
    return type != _NONE && type >= bytecode::RECORD_BASE ? type - bytecode::RECORD_BASE : _NONE;
}

// The element row's own reference's record: an array's and a span's element's as the row names it, a fixed array's, a
// map value's and a scalar element's read from the holder's, an optional's value's from its payload's one field.
static uint32_t _element_record(const bytecode::program_t *program, const instruction_t &row)
{
    uint32_t named = row.word >> 8;
    if (named >= bytecode::record_count(program))
    {
        return _NONE;
    }
    bytecode::record_t held = bytecode::record(program, named);
    bool map = row.opcode == bytecode::opcode_t::map_value_element || row.opcode == bytecode::opcode_t::map_value_element_mutable;
    bool plain = row.opcode == bytecode::opcode_t::array_element || row.opcode == bytecode::opcode_t::array_element_mutable;
    if (plain)
    {
        return named;
    }
    uint32_t type = map ? held.fields.data[1] : held.fields.data[0];
    if (row.opcode == bytecode::opcode_t::optional_value_mutable && type >= bytecode::RECORD_BASE)
    {
        type = bytecode::record(program, type - bytecode::RECORD_BASE).fields.data[0];
    }
    return type >= bytecode::RECORD_BASE ? type - bytecode::RECORD_BASE : _NONE;
}

// Kind 20 (AQ623): a call's reference argument made another reference. An argument of a call of two or more reference
// arguments, its window register written by a `move`, is given another register's reference of its parameter's record,
// one made before that move and still held, whichever place it names: the other argument's own, one inside it, one
// around it, or one apart. So the call names what no binding's own rule was asked of: refused, by the places
// (`argument_overlap`), by a pin (`element_pinned`) or by its mode (`argument_reference`), or accepted, and then held
// by the evaluator, which asks a call's arguments' bytes as it runs. False when no call has a candidate.
static bool _argument_another(const bytecode::verified_program_t *verified, uint8_t *block, test::random_t *random, _change_t *change)
{
    struct _held_t
    {
        bool reference;
        uint32_t record; // _NONE when it is a scalar's
    };
    struct _moved_t
    {
        uint32_t offset; // the `move`'s, in the block, or _NONE
        uint8_t source;
        _held_t held[256]; // the registers as the row met them
    };
    constexpr uint32_t MOVES = 32; // the last moves kept, a call's window's among them
    static _moved_t moves[MOVES];
    const bytecode::program_t *program = bytecode::program(verified);
    uint32_t found = 0;
    uint32_t offset = 0;
    uint8_t source = 0;
    for (uint32_t function = 0; function < bytecode::function_count(program); function++)
    {
        bytecode::function_t shown = bytecode::function(program, function);
        _held_t registers[256] = {};
        uint32_t written_by[256]; // the move of `moves` that wrote each register last, counted from the function's first, or _NONE
        uint32_t moved = 0;
        for (uint32_t index = 0; index < 256; index++)
        {
            written_by[index] = _NONE;
        }
        uint32_t words = 0;
        instruction_t row = {};
        for (uint32_t at = 0; at < shown.code.count && bytecode::decode(shown.code.data, shown.code.count, at, &row, &words); at += words)
        {
            if (row.opcode == bytecode::opcode_t::call)
            {
                bytecode::function_t callee = bytecode::function(program, row.word);
                uint32_t memory_slots = 0;
                for (uint32_t slot = 0; slot < callee.slots.count; slot++)
                {
                    memory_slots += callee.slots.data[slot].kind == bytecode::slot_kind_t::memory ? 1 : 0;
                }
                uint32_t references = 0;
                for (uint32_t argument = 0; argument < callee.parameters.count; argument++)
                {
                    references += callee.parameters.data[argument] == bytecode::type_t::address ? 1 : 0;
                }
                uint32_t ordinal = 0;
                for (uint32_t argument = 0; argument < row.b && argument < callee.parameters.count && references >= 2; argument++)
                {
                    if (callee.parameters.data[argument] != bytecode::type_t::address)
                    {
                        continue;
                    }
                    uint32_t slot = memory_slots + ordinal++;
                    uint32_t by = written_by[(row.a + argument) % 256];
                    if (slot >= callee.slots.count || by == _NONE || by + MOVES < moved || callee.slots.data[slot].kind == bytecode::slot_kind_t::result)
                    {
                        continue;
                    }
                    const _moved_t &move = moves[by % MOVES];
                    for (uint32_t other = 0; other < shown.frame_size && other < 256; other++)
                    {
                        if (other != move.source && move.held[other].reference && move.held[other].record == callee.slots.data[slot].record && test::below(random, ++found) == 0)
                        {
                            offset = move.offset;
                            source = static_cast<uint8_t>(other);
                        }
                    }
                }
            }
            _held_t made = {.reference = false, .record = _NONE};
            if (row.opcode == bytecode::opcode_t::address_of)
            {
                made = {.reference = true, .record = _slot_record_at(shown, row.word)};
            }
            else if (row.opcode == bytecode::opcode_t::move)
            {
                made = registers[row.b];
            }
            else if (row.opcode == bytecode::opcode_t::address_field && registers[row.b].reference && registers[row.b].record != _NONE)
            {
                made = {.reference = true, .record = _field_record(verified, registers[row.b].record, row.word)};
            }
            else if (_is_element_row(row))
            {
                made = {.reference = true, .record = _element_record(program, row)};
            }
            if (row.opcode == bytecode::opcode_t::move && registers[row.b].reference)
            {
                _moved_t &move = moves[moved % MOVES];
                move.offset = static_cast<uint32_t>(reinterpret_cast<const uint8_t *>(shown.code.data + at) - program->block);
                move.source = row.b;
                memcpy(move.held, registers, sizeof(registers));
            }
            bytecode::registers_t touched = {};
            bytecode::registers_of(row, &touched);
            for (uint32_t write = 0; write < touched.write_count; write++)
            {
                registers[touched.writes[write]] = made;
                written_by[touched.writes[write]] = row.opcode == bytecode::opcode_t::move && made.reference ? moved : _NONE;
            }
            moved += row.opcode == bytecode::opcode_t::move && made.reference ? 1 : 0;
            for (uint32_t clobbered = touched.clobber < 0 ? 256u : static_cast<uint32_t>(touched.clobber); clobbered < 256; clobbered++)
            {
                registers[clobbered] = {.reference = false, .record = _NONE};
                written_by[clobbered] = _NONE;
            }
        }
    }
    if (found == 0)
    {
        return false;
    }
    _set_byte(block, offset, 2, source, change); // the move's `b`
    return true;
}

// Kind 21 (006/05, AQ626): the value of an optional that holds none. The last branch before an optional's value's row
// that jumps over it, its presence's test, is turned round, so the row runs where the test found no value and is passed
// over where it found one: `none_unwrapped` in both engines, or whatever else the change reaches. False when no such
// row has one.
static bool _value_of_none(const bytecode::program_t *program, uint8_t *block, test::random_t *random, _change_t *change)
{
    struct _branch_t
    {
        uint32_t at;
        int64_t target;
        bytecode::opcode_t opcode;
    };
    constexpr uint32_t BRANCHES = 64; // the last branches kept
    uint32_t found = 0;
    uint32_t offset = 0;
    bytecode::opcode_t turned = bytecode::opcode_t::branch_true;
    for (uint32_t function = 0; function < bytecode::function_count(program); function++)
    {
        bytecode::function_t shown = bytecode::function(program, function);
        _branch_t branches[BRANCHES] = {};
        uint32_t branch_count = 0;
        uint32_t words = 0;
        instruction_t row = {};
        for (uint32_t at = 0; at < shown.code.count && bytecode::decode(shown.code.data, shown.code.count, at, &row, &words); at += words)
        {
            if (row.opcode == bytecode::opcode_t::branch_true || row.opcode == bytecode::opcode_t::branch_false)
            {
                branches[branch_count++ % BRANCHES] = {.at = at, .target = bytecode::target_of(at, words, row.word), .opcode = row.opcode};
            }
            for (uint32_t back = 0; row.opcode == bytecode::opcode_t::optional_value_mutable && back < branch_count && back < BRANCHES; back++)
            {
                const _branch_t &branch = branches[(branch_count - 1 - back) % BRANCHES];
                if (branch.target > static_cast<int64_t>(at))
                {
                    if (test::below(random, ++found) == 0)
                    {
                        offset = static_cast<uint32_t>(reinterpret_cast<const uint8_t *>(shown.code.data + branch.at) - program->block);
                        turned = branch.opcode == bytecode::opcode_t::branch_true ? bytecode::opcode_t::branch_false : bytecode::opcode_t::branch_true;
                    }
                    break;
                }
            }
        }
    }
    if (found == 0)
    {
        return false;
    }
    _set_byte(block, offset, 0, bytecode::code_of(turned), change);
    return true;
}

// Whether a round over an array takes the element that the row at `at` does, so that the row is held to it (008/04 E).
static bool _taken_by_a_round(const bytecode::function_t &shown, uint32_t at)
{
    uint32_t words = 0;
    instruction_t row = {};
    bool taken = false;
    for (uint32_t from = 0; from < shown.code.count && !taken && bytecode::decode(shown.code.data, shown.code.count, from, &row, &words); from += words)
    {
        taken = bytecode::opcode_info(row.opcode).format == bytecode::format_t::round_array && bytecode::target_of(from, words, row.word) + 1 == at;
    }
    return taken;
}

static bool _mutate_element(const bytecode::verified_program_t *verified, uint8_t *block, test::random_t *random, _change_t *change)
{
    const bytecode::program_t *program = bytecode::program(verified);
    uint32_t kind = change->element_kind > 0 ? change->element_kind - 1 : test::below(random, _ELEMENT_KINDS); // aimed, or drawn here
    change->element_kind = kind + 1;
    if (kind == 16 || kind == 22)
    {
        return _element_of_a_constant(program, block, random, kind == 22, change);
    }
    if (kind == 19)
    {
        return _holder_unwritten(program, block, random, change);
    }
    if (kind == 20)
    {
        return _argument_another(verified, block, random, change);
    }
    if (kind == 21)
    {
        return _value_of_none(program, block, random, change);
    }
    if (kind >= 4)
    {
        return _aim_element(program, block, random, change, kind);
    }
    uint32_t found = 0;
    uint32_t offset = 0;
    uint32_t other_place = 0;
    bool taken = false; // the row chosen, by a round over its array
    instruction_t instruction = {};
    for (uint32_t function = 0; function < bytecode::function_count(program); function++)
    {
        bytecode::function_t shown = bytecode::function(program, function);
        uint32_t words = 0;
        instruction_t at_hand = {};
        bool elements = false;
        for (uint32_t at = 0; at < shown.code.count && bytecode::decode(shown.code.data, shown.code.count, at, &at_hand, &words) && !elements; at += words)
        {
            elements = _is_element_row(at_hand);
        }
        for (uint32_t at = 0; elements && at < shown.code.count && bytecode::decode(shown.code.data, shown.code.count, at, &at_hand, &words); at += words)
        {
            // An optional's value has no index, and no reading form to be flipped to: of these, its record's alone.
            bool element_row = _is_element_row(at_hand) && (kind == 2 || at_hand.opcode != bytecode::opcode_t::optional_value_mutable);
            if (kind > 0 && element_row && test::below(random, ++found) == 0)
            {
                taken = _taken_by_a_round(shown, at);
                offset = static_cast<uint32_t>(reinterpret_cast<const uint8_t *>(shown.code.data + at) - program->block);
                instruction = at_hand;
            }
            if (kind != 0 || at_hand.opcode != bytecode::opcode_t::address_of)
            {
                continue;
            }
            // Another memory slot of the slot's record at another place.
            uint32_t record = UINT32_MAX;
            for (uint32_t slot = 0; slot < shown.slots.count; slot++)
            {
                const bytecode::slot_t &row = shown.slots.data[slot];
                record = row.kind == bytecode::slot_kind_t::memory && row.place == at_hand.word ? row.record : record;
            }
            for (uint32_t slot = 0; slot < shown.slots.count && record != UINT32_MAX; slot++)
            {
                const bytecode::slot_t &row = shown.slots.data[slot];
                if (row.kind == bytecode::slot_kind_t::memory && row.record == record && row.place != at_hand.word && test::below(random, ++found) == 0)
                {
                    offset = static_cast<uint32_t>(reinterpret_cast<const uint8_t *>(shown.code.data + at) - program->block);
                    instruction = at_hand;
                    other_place = row.place;
                }
            }
        }
    }
    if (found == 0)
    {
        return false;
    }
    switch (kind)
    {
    case 0:
        _set_word(block, offset + 4, other_place, change);
        return true;
    case 1:
    {
        bytecode::opcode_t flipped = instruction.opcode == bytecode::opcode_t::array_element               ? bytecode::opcode_t::array_element_mutable
                                     : instruction.opcode == bytecode::opcode_t::array_element_mutable     ? bytecode::opcode_t::array_element
                                     : instruction.opcode == bytecode::opcode_t::fixed_element             ? bytecode::opcode_t::fixed_element_mutable
                                     : instruction.opcode == bytecode::opcode_t::fixed_element_mutable     ? bytecode::opcode_t::fixed_element
                                     : instruction.opcode == bytecode::opcode_t::map_value_element         ? bytecode::opcode_t::map_value_element_mutable
                                                                                                           : bytecode::opcode_t::map_value_element;
        _set_byte(block, offset, 3, bytecode::code_of(flipped), change);
        return true;
    }
    case 2:
        // The record above the second word's low byte, one past it.
        _set_word(block, offset + 4, instruction.word + (1u << 8), change);
        change->rejects = true;
        return true;
    default:
        // The index's register, the second word's low byte, made the array's, `b`, a reference.
        _set_word(block, offset + 4, (instruction.word & 0xFFFFFF00u) | instruction.b, change);
        change->expects = true;
        change->expected = taken ? bytecode::rule_t::round_loaded : bytecode::rule_t::reference_read;
        return true;
    }
}

// A text mutation (plans/005-data 05 R25, R27), one of nine, each refused by the rule it is aimed at, a mutation for
// each rule of the text forms', the formats' and the text write's: a form's kind past every kind (text_form_kind), a
// name's first byte 0xFF (text_form_name), a form's operand past every type, record and form (text_form_operand), a
// form whose count is held given one more child (text_form_children, at it or at the form after), a child's form its
// own form's (text_form_child), a format's flag past its four (text_format), and a text write's built-in past the
// table's or its format past the formats, or a method's row (05-2) a bit its built-in does not read (built_in). False
// when the block has nothing of the kind drawn.
static bool _mutate_text(const bytecode::program_t *program, uint8_t *block, test::random_t *random, _change_t *change)
{
    uint32_t kind = change->text_kind > 0 ? change->text_kind - 1 : test::below(random, _TEXT_KINDS); // aimed, or drawn here
    change->text_kind = kind + 1;
    uint32_t forms = bytecode::text_form_count(program);
    uint32_t found = 0;
    uint32_t chosen = UINT32_MAX;
    uint32_t offset = 0;
    change->expects = true;
    switch (kind)
    {
    case 0:
    case 2:
    case 3:
    {
        if (forms == 0)
        {
            return false;
        }
        // One more child is met by text_form_children only where the count is held exactly: not an enum's of no
        // payload, whose cases may number up to CASES_MAXIMUM, so one more passes and the child taken from the next
        // form meets its name's or its own rule first (seed 10700237466810920009, example 312's `level`).
        for (uint32_t index = 0; index < forms; index++)
        {
            bool held = kind != 3 || bytecode::text_form(program, index).kind != bytecode::text_kind_t::enumeration;
            chosen = held && test::below(random, ++found) == 0 ? index : chosen;
        }
        if (chosen == UINT32_MAX)
        {
            return false;
        }
        const bytecode::text_form_t &form = bytecode::text_form(program, chosen);
        offset = static_cast<uint32_t>(reinterpret_cast<const uint8_t *>(&form) - program->block);
        if (kind == 0)
        {
            _set_word(block, offset, bytecode::TEXT_KIND_COUNT, change);
            change->expected = bytecode::rule_t::text_form_kind;
        }
        else if (kind == 2)
        {
            _set_word(block, offset + 3 * sizeof(uint32_t), UINT32_MAX, change);
            change->expected = bytecode::rule_t::text_form_operand;
        }
        else
        {
            _set_word(block, offset + 5 * sizeof(uint32_t), form.child_count + 1, change);
            change->expected = bytecode::rule_t::text_form_children;
        }
        return true;
    }
    case 1:
    {
        if (bytecode::text_names_size(program) == 0)
        {
            return false;
        }
        // A named form's first byte, or a child's, each a name's start.
        for (uint32_t index = 0; index < forms; index++)
        {
            const bytecode::text_form_t &form = bytecode::text_form(program, index);
            if (form.name_length > 0 && test::below(random, ++found) == 0)
            {
                chosen = form.name_first;
            }
        }
        if (chosen == UINT32_MAX)
        {
            return false;
        }
        uint32_t at = static_cast<uint32_t>(reinterpret_cast<const uint8_t *>(bytecode::text_name(program, chosen, 1).data) - program->block);
        _set_byte(block, at & ~3u, at & 3u, 0xFF, change);
        change->expected = bytecode::rule_t::text_form_name;
        return true;
    }
    case 4:
    {
        // A child of a form that names forms, made its own form's index, which is no earlier form.
        for (uint32_t index = 0; index < forms; index++)
        {
            const bytecode::text_form_t &form = bytecode::text_form(program, index);
            if (form.kind != bytecode::text_kind_t::enumeration && form.child_count > 0 && test::below(random, ++found) == 0)
            {
                chosen = index;
            }
        }
        if (chosen == UINT32_MAX)
        {
            return false;
        }
        const bytecode::text_form_t &form = bytecode::text_form(program, chosen);
        const bytecode::text_child_t &child = bytecode::text_child(program, form.first_child + test::below(random, form.child_count));
        offset = static_cast<uint32_t>(reinterpret_cast<const uint8_t *>(&child.form) - program->block);
        _set_word(block, offset, chosen, change);
        change->expected = bytecode::rule_t::text_form_child;
        return true;
    }
    case 5:
    {
        uint32_t formats = bytecode::text_format_count(program);
        if (formats == 0)
        {
            return false;
        }
        const bytecode::text_format_t &format = bytecode::text_format_at(program, test::below(random, formats));
        offset = static_cast<uint32_t>(reinterpret_cast<const uint8_t *>(&format.flags) - program->block);
        _set_word(block, offset, format.flags | (bytecode::TEXT_FLAGS + 1), change);
        change->expected = bytecode::rule_t::text_format;
        return true;
    }
    default:
        break;
    }
    // A `string_call`'s second word: its built-in past the table's (any row's, 22's among them, 005-data 10 R5), a text
    // write's format past the formats, or a method's or a `strings` function's stray bit; or a parser's `T` (10-2,
    // R10): a type outside its kind, `built_in`, or another type of its kind than its destination's `?T`'s,
    // `reference_record`.
    instruction_t instruction = {};
    for (uint32_t function = 0; function < bytecode::function_count(program); function++)
    {
        bytecode::function_t shown = bytecode::function(program, function);
        uint32_t words = 0;
        instruction_t at_hand = {};
        for (uint32_t at = 0; at < shown.code.count && bytecode::decode(shown.code.data, shown.code.count, at, &at_hand, &words); at += words)
        {
            bool text = at_hand.opcode == bytecode::opcode_t::string_call && bytecode::built_in_of(at_hand) == bytecode::built_in_t::text;
            bool method = at_hand.opcode == bytecode::opcode_t::string_call && !text;
            bool parser = method && (bytecode::built_in_of(at_hand) == bytecode::built_in_t::parse_int || bytecode::built_in_of(at_hand) == bytecode::built_in_t::parse_float);
            if ((kind == 9 || kind == 10 ? parser : kind == 8 ? method : kind == 6 ? text || method : text) && test::below(random, ++found) == 0)
            {
                offset = static_cast<uint32_t>(reinterpret_cast<const uint8_t *>(shown.code.data + at + 1) - program->block);
                instruction = at_hand;
            }
        }
    }
    if (found == 0)
    {
        return false;
    }
    // A stray bit just past what its built-in reads (bytecode::built_in_bytes): above its byte for `trim` and a
    // function of one place, above its third register for a search, `repeat` or `join`, above a padding's fill. Only
    // kind 8's methods take it: `text` reads three bytes, so its shift would be 32 (005-10-1, UBSan on sanitize).
    uint32_t stray = kind == 8 ? 1u << (8 * (1 + bytecode::built_in_bytes(bytecode::built_in_of(instruction)))) : 0;
    uint32_t word = kind == 6 ? (instruction.word & ~0xFFu) | bytecode::BUILT_IN_COUNT : kind == 7 ? static_cast<uint32_t>(bytecode::built_in_t::text) | bytecode::text_format_count(program) << 8 : instruction.word | stray;
    change->expected = bytecode::rule_t::built_in;
    if (kind == 9 || kind == 10)
    {
        // Kind 9: `parse_int`'s T a float64, `parse_float`'s an int32. Kind 10: the next integer type in its table's
        // order, wrapping, or the other float type.
        bool integer = bytecode::built_in_of(instruction) == bytecode::built_in_t::parse_int;
        uint32_t held = bytecode::built_in_type_of(instruction);
        uint32_t other = static_cast<uint32_t>(integer ? bytecode::type_t::float64 : bytecode::type_t::int32);
        if (kind == 10)
        {
            uint32_t first = static_cast<uint32_t>(bytecode::type_t::int8);
            uint32_t last = static_cast<uint32_t>(bytecode::type_t::uint64);
            other = integer ? (held >= last ? first : held + 1) : (held == static_cast<uint32_t>(bytecode::type_t::float32) ? static_cast<uint32_t>(bytecode::type_t::float64) : static_cast<uint32_t>(bytecode::type_t::float32));
            change->expected = bytecode::rule_t::reference_record;
        }
        word = (instruction.word & ~0xFF00u) | other << 8;
    }
    _set_word(block, offset, word, change);
    return true;
}

static bool _is_field(format_t format)
{
    return format == format_t::memory_field;
}

// A call's row, direct, through a function value (006/01 R1), through an interface value's table (006/02 R6) or of a
// function of the host's (007-boundary 02): its
// window at `a`, every register from it on clobbered by the call.
static bool _is_call(format_t format)
{
    return format == format_t::call || format == format_t::call_function || format == format_t::member_call || format == format_t::host_call;
}

// A trap's row, a message's too (005/05 R28), so trap_code is met on both.
static bool _is_trap(format_t format)
{
    return format == format_t::trap || format == format_t::trap_message;
}

static bool _is_trap_message(format_t format)
{
    return format == format_t::trap_message;
}

// The first word at byte `offset` with its byte `index` set to `value`.
static void _set_byte(uint8_t *block, uint32_t offset, uint32_t index, uint32_t value, _change_t *change)
{
    _set_word(block, offset, (_word_at(block, offset) & ~(0xFFu << (8 * index))) | ((value & 0xFFu) << (8 * index)), change);
}

// The mutation `change` names, of `block`, the unmutated `program`'s copy, in place.
// ---- the mutations that keep a program valid, and DV2's (plans/003 10 R12) ---------------------------------------

// Whether a mutation keeps the program valid, so the verifier must accept it: shapes codegen never makes, which the
// evaluator and the VM must still run alike.
static bool _keeps_valid(_mutation_t mutation)
{
    return mutation == _mutation_t::swapped || mutation == _mutation_t::renamed || mutation == _mutation_t::call_duplicated;
}

// The fields of an instruction that name a register it reads or writes, by its format; a call's window and a return's
// run are positional, and none of them.
struct _register_fields_t
{
    uint8_t *fields[4];
    uint32_t count;
    uint32_t reads_from; // the first field read: those before it are written
};

static _register_fields_t _register_fields(instruction_t *instruction)
{
    switch (bytecode::opcode_info(instruction->opcode).format)
    {
    case format_t::abc:
    case format_t::abc_count:
    case format_t::narrow_abc:
    case format_t::narrow_abc_count:
        return {.fields = {&instruction->a, &instruction->b, &instruction->c}, .count = 3, .reads_from = 1};
    case format_t::abcd:
        return {.fields = {&instruction->a, &instruction->b, &instruction->c, &instruction->d}, .count = 4, .reads_from = 1};
    case format_t::ab:
    case format_t::ab_immediate:
    case format_t::narrow_ab:
    case format_t::narrow_ab_immediate:
        return {.fields = {&instruction->a, &instruction->b}, .count = 2, .reads_from = 1};
    case format_t::a_type_immediate:
    case format_t::a_type_constant:
        return {.fields = {&instruction->a}, .count = 1, .reads_from = 1};
    case format_t::branch_registers:
    case format_t::branch_registers_unless:
    case format_t::round_registers:
    case format_t::round_array:
        return {.fields = {&instruction->a, &instruction->b}, .count = 2, .reads_from = 0};
    case format_t::branch_short:
    case format_t::round_short:
    case format_t::branch_bool:
    case format_t::branch_bool_unless:
    case format_t::switch_table:
        return {.fields = {&instruction->a}, .count = 1, .reads_from = 0};
    default:
        return {.count = 0};
    }
}

// The function's instructions' word offsets, decoded, into `offsets`; false when one does not decode.
static bool _offsets(const bytecode::function_t &function, core::array_t<uint32_t> *offsets)
{
    instruction_t instruction = {};
    uint32_t words = 0;
    core::clear(offsets);
    for (uint32_t at = 0; at < function.code.count; at += words)
    {
        if (!bytecode::decode(function.code.data, function.code.count, at, &instruction, &words) || !core::push(offsets, at))
        {
            return false;
        }
    }
    return true;
}

// DV2's mutation (08's ruling): a register a later instruction reads moved into what a call clobbers, past its results,
// the read reached from the call with nothing writing it between, so the read is of a register the call left unset
// whatever the paths join, and only the call's clobber rejects it. False when no function has such a call and read.
static bool _clobbered_read(const bytecode::program_t *program, uint8_t *block, test::random_t *random, _change_t *change)
{
    core::array_t<uint32_t> offsets = {.allocator = HEAP};
    uint32_t count = bytecode::function_count(program);
    uint32_t first = count == 0 ? 0 : test::below(random, count);
    bool done = false;
    for (uint32_t tried = 0; tried < count && !done; tried++)
    {
        uint32_t function = (first + tried) % count;
        bytecode::function_t shown = bytecode::function(program, function);
        if (!_offsets(shown, &offsets))
        {
            break;
        }
        for (uint32_t index = 0; index < offsets.count && !done; index++)
        {
            instruction_t call = {};
            uint32_t words = 0;
            PYCO_SCRIPT_UNUSED(bytecode::decode(shown.code.data, shown.code.count, offsets.data[index], &call, &words));
            uint32_t clobbered = static_cast<uint32_t>(call.a) + call.c;
            if (bytecode::opcode_info(call.opcode).format != format_t::call || clobbered >= shown.frame_size || test::below(random, 2) == 0)
            {
                continue;
            }
            uint32_t moved = clobbered + test::below(random, shown.frame_size - clobbered);
            for (uint32_t next = index + 1; next < offsets.count && !done; next++)
            {
                instruction_t read = {};
                PYCO_SCRIPT_UNUSED(bytecode::decode(shown.code.data, shown.code.count, offsets.data[next], &read, &words));
                _register_fields_t fields = _register_fields(&read);
                if (fields.reads_from < fields.count)
                {
                    *fields.fields[fields.reads_from + test::below(random, fields.count - fields.reads_from)] = static_cast<uint8_t>(moved);
                    uint32_t at = static_cast<uint32_t>(reinterpret_cast<const uint8_t *>(shown.code.data + offsets.data[next]) - program->block);
                    uint32_t encoded[2] = {};
                    PYCO_SCRIPT_UNUSED(bytecode::encode(read, encoded));
                    _set_word(block, at, encoded[0], change);
                    if (words == 2)
                    {
                        memcpy(block + at + 4, &encoded[1], sizeof(encoded[1])); // abcd's d is the second word's low byte
                    }
                    done = true;
                    break;
                }
                bytecode::registers_t registers = {};
                bytecode::registers_of(read, &registers);
                bool written = false;
                for (uint32_t write = 0; write < registers.write_count; write++)
                {
                    written = written || registers.writes[write] == moved;
                }
                format_t format = bytecode::opcode_info(read.opcode).format;
                if (written || _ends_flow(format) || _is_call(format))
                {
                    break;
                }
            }
        }
    }
    core::destroy(&offsets);
    return done;
}

// Whether the function's code jumps to word offset `target`: a branch's or a jump's target, or a table's entry or
// default from a switch.
static bool _is_target(const bytecode::program_t *program, uint32_t function, const core::array_t<uint32_t> *offsets, uint32_t target)
{
    bytecode::function_t shown = bytecode::function(program, function);
    for (uint32_t index = 0; index < offsets->count; index++)
    {
        instruction_t instruction = {};
        uint32_t words = 0;
        uint32_t at = offsets->data[index];
        PYCO_SCRIPT_UNUSED(bytecode::decode(shown.code.data, shown.code.count, at, &instruction, &words));
        format_t format = bytecode::opcode_info(instruction.opcode).format;
        int64_t end = static_cast<int64_t>(at) + words;
        bool branches = _branches(format);
        if (branches && end + static_cast<int32_t>(instruction.word) == target)
        {
            return true;
        }
        if (format == format_t::switch_table && instruction.word < shown.table_count)
        {
            bytecode::table_t table = bytecode::table(program, function, instruction.word);
            bool hit = end + table.default_offset == target;
            for (uint32_t entry = 0; entry < table.count && !hit; entry++)
            {
                hit = end + table.offsets[entry] == target;
            }
            if (hit)
            {
                return true;
            }
        }
    }
    return false;
}

// The array mutation's seventh kind (06 R25, AQ227): a record push whose array is a field of a struct, `a` made by
// `address_field` from a base register, gets that base register as its source `b`, so the struct is pushed into its
// own array, which record_source_meets_destination refuses. The rows are walked in code order, each register's last
// writer and, for an `address_field`'s, its base and the base's writer as they stood, a call clearing what it
// clobbers. The base must be unwritten from its writer to the push and the rows between no jump's target, so on the
// one path in its state at the push is its writer's. The rule is `expected` when the base's writer is an `address_of`
// of a memory slot of the pushed record, the one case its type rules pass; any other is refused by the first rule its
// change reaches. False when the block has no candidate.
static bool _push_from_holder(const bytecode::program_t *program, uint8_t *block, test::random_t *random, _change_t *change)
{
    struct written_t
    {
        uint32_t row;      // the row that last wrote the register, or _NONE (a parameter, or not yet written)
        uint32_t base;     // an `address_field`'s: its base register, or _NONE
        uint32_t base_row; // an `address_field`'s: its base's writer as it stood
    };
    core::array_t<uint32_t> offsets = {.allocator = HEAP};
    uint32_t found = 0;
    uint32_t chosen_offset = 0;
    uint8_t chosen_base = 0;
    bool chosen_expects = false;
    for (uint32_t function = 0; function < bytecode::function_count(program); function++)
    {
        bytecode::function_t shown = bytecode::function(program, function);
        if (!_offsets(shown, &offsets) || offsets.count > _AIMED_ROWS) // a function longer is passed over, as _aim_element's
        {
            continue;
        }
        written_t registers[256];
        for (written_t &held : registers)
        {
            held = {.row = _NONE, .base = _NONE, .base_row = _NONE};
        }
        for (uint32_t row = 0; row < offsets.count; row++)
        {
            instruction_t held = {};
            uint32_t words = 0;
            PYCO_SCRIPT_UNUSED(bytecode::decode(shown.code.data, shown.code.count, offsets.data[row], &held, &words));
            if (held.opcode == bytecode::opcode_t::array_push_record && registers[held.a].base != _NONE)
            {
                uint32_t base = registers[held.a].base;
                uint32_t from = registers[held.a].base_row;
                bool unwritten = registers[base].row == from;
                // Straight from the base's writer (or the function's entry) to the push: no row after it a target.
                bool straight = unwritten;
                for (uint32_t between = from == _NONE ? 0 : from + 1; between <= row && straight; between++)
                {
                    straight = !_is_target(program, function, &offsets, offsets.data[between]);
                }
                if (straight && test::below(random, ++found) == 0)
                {
                    chosen_offset = static_cast<uint32_t>(reinterpret_cast<const uint8_t *>(shown.code.data + offsets.data[row]) - program->block);
                    chosen_base = static_cast<uint8_t>(base);
                    chosen_expects = false;
                    if (from != _NONE)
                    {
                        instruction_t writer = {};
                        PYCO_SCRIPT_UNUSED(bytecode::decode(shown.code.data, shown.code.count, offsets.data[from], &writer, &words));
                        chosen_expects = writer.opcode == bytecode::opcode_t::address_of && _slot_record_at(shown, writer.word) == (held.word >> 8);
                    }
                }
            }
            bytecode::registers_t touched = {};
            bytecode::registers_of(held, &touched);
            written_t made = {.row = row, .base = _NONE, .base_row = _NONE};
            if (held.opcode == bytecode::opcode_t::address_field)
            {
                made.base = held.b;
                made.base_row = registers[held.b].row;
            }
            for (uint32_t write = 0; write < touched.write_count; write++)
            {
                registers[touched.writes[write]] = made;
            }
            for (uint32_t clobbered = touched.clobber < 0 ? 256u : static_cast<uint32_t>(touched.clobber); clobbered < 256; clobbered++)
            {
                registers[clobbered] = {.row = row, .base = _NONE, .base_row = _NONE};
            }
        }
    }
    core::destroy(&offsets);
    if (found == 0)
    {
        return false;
    }
    _set_byte(block, chosen_offset, 2, chosen_base, change);
    change->expects = chosen_expects;
    change->rejects = !chosen_expects;
    change->expected = bytecode::rule_t::record_source_meets_destination;
    return true;
}

// Two adjacent instructions of one block swapped: of one size, neither a branch, a call, a return or a trap, at most
// one able to trap, neither reading or writing what the other writes, and the second no jump's target, so every path
// runs both, in either order, and ends as it did: a trap is the same one, and else the same values are left. False
// when no function has such a pair.
static bool _swap_independent(const bytecode::program_t *program, uint8_t *block, test::random_t *random, _change_t *change, bool entried)
{
    core::array_t<uint32_t> offsets = {.allocator = HEAP};
    uint32_t count = bytecode::function_count(program);
    uint32_t first = count == 0 ? 0 : test::below(random, count);
    bool done = false;
    for (uint32_t tried = 0; tried < count && !done; tried++)
    {
        uint32_t function = (first + tried) % count;
        bytecode::function_t shown = bytecode::function(program, function);
        if (!_offsets(shown, &offsets) || offsets.count < 2)
        {
            continue;
        }
        uint32_t start = test::below(random, offsets.count - 1);
        for (uint32_t step = 0; step + 1 < offsets.count && !done; step++)
        {
            uint32_t index = (start + step) % (offsets.count - 1);
            instruction_t pair[2] = {};
            uint32_t words[2] = {};
            bytecode::registers_t registers[2] = {};
            bool simple = true;
            uint32_t trapping = 0;
            for (uint32_t which = 0; which < 2; which++)
            {
                PYCO_SCRIPT_UNUSED(bytecode::decode(shown.code.data, shown.code.count, offsets.data[index + which], &pair[which], &words[which]));
                bytecode::registers_of(pair[which], &registers[which]);
                format_t format = bytecode::opcode_info(pair[which].opcode).format;
                simple = simple && (bytecode::is_narrow(format) || format == format_t::abc || format == format_t::abc_count || format == format_t::abcd || format == format_t::ab || format == format_t::ab_immediate || format == format_t::a_type_immediate || format == format_t::a_type_constant);
                trapping += bytecode::opcode_info(pair[which].opcode).traps != 0 ? 1 : 0;
            }
            if (!simple || words[0] != words[1] || _is_target(program, function, &offsets, offsets.data[index + 1]))
            {
                continue;
            }
            bool independent = true;
            for (uint32_t which = 0; which < 2 && independent; which++)
            {
                const bytecode::registers_t &writer = registers[which];
                const bytecode::registers_t &other = registers[1 - which];
                for (uint32_t write = 0; write < writer.write_count && independent; write++)
                {
                    for (uint32_t read = 0; read < other.read_count; read++)
                    {
                        independent = independent && other.reads[read] != writer.writes[write];
                    }
                    for (uint32_t written = 0; written < other.write_count; written++)
                    {
                        independent = independent && other.writes[written] != writer.writes[write];
                    }
                }
            }
            if (!independent)
            {
                continue;
            }
            if (trapping > 1)
            {
                change->trapping_pairs++;
                continue;
            }
            // An aimed swap takes only a pair one of whose instructions has a debug entry, which must move with it.
            bool entry_moved = false;
            for (uint32_t entry = 0; entry < shown.entries.count && entried; entry++)
            {
                entry_moved = entry_moved || shown.entries.data[entry].offset == offsets.data[index] || shown.entries.data[entry].offset == offsets.data[index + 1];
            }
            if (entried && !entry_moved)
            {
                continue;
            }
            uint32_t at = static_cast<uint32_t>(reinterpret_cast<const uint8_t *>(shown.code.data + offsets.data[index]) - program->block);
            uint32_t bytes = 4 * words[0];
            uint8_t held[8] = {};
            change->offset = at;
            change->before = _word_at(block, at) | static_cast<uint64_t>(_word_at(block, at + bytes)) << 32;
            memcpy(held, block + at, bytes);
            memmove(block + at, block + at + bytes, bytes);
            memcpy(block + at + bytes, held, bytes);
            // The debug entries go with their instructions (debug_missing): both swapped in place, so their order
            // holds, or the one moved to the other's offset.
            const bytecode::_header_t *header = reinterpret_cast<const bytecode::_header_t *>(program->block);
            const bytecode::_function_record_t *records = reinterpret_cast<const bytecode::_function_record_t *>(program->block + header->sections[static_cast<uint32_t>(bytecode::_section_t::functions)].offset);
            bytecode::debug_entry_t *entries = reinterpret_cast<bytecode::debug_entry_t *>(block + header->sections[static_cast<uint32_t>(bytecode::_section_t::debug)].offset) + records[function].debug_first;
            uint32_t first_entry = UINT32_MAX;
            uint32_t second_entry = UINT32_MAX;
            for (uint32_t entry = 0; entry < shown.entries.count; entry++)
            {
                first_entry = shown.entries.data[entry].offset == offsets.data[index] ? entry : first_entry;
                second_entry = shown.entries.data[entry].offset == offsets.data[index + 1] ? entry : second_entry;
            }
            change->entry_moved = first_entry != UINT32_MAX || second_entry != UINT32_MAX;
            if (first_entry != UINT32_MAX && second_entry != UINT32_MAX)
            {
                bytecode::debug_entry_t kept = entries[first_entry];
                entries[first_entry] = entries[second_entry];
                entries[second_entry] = kept;
                entries[second_entry].offset = offsets.data[index + 1];
                entries[first_entry].offset = offsets.data[index];
            }
            else if (first_entry != UINT32_MAX)
            {
                entries[first_entry].offset = offsets.data[index + 1];
            }
            else if (second_entry != UINT32_MAX)
            {
                entries[second_entry].offset = offsets.data[index];
            }
            change->after = _word_at(block, at) | static_cast<uint64_t>(_word_at(block, at + bytes)) << 32;
            done = true;
        }
    }
    core::destroy(&offsets);
    return done;
}

// A register renamed over the whole of a function, every read and write of it, to another, whose own reads and writes
// take the first's name, or to one the function never names: two registers exchanged, each over all of its ranges.
// Neither is a parameter, any call's window or past it, or a return's run, so no position fixes either. The register
// that alone makes the frame as high as it is, past the parameters and the results, goes to a named one only, or the
// function would need a lower frame than it says (AQ822). False when no function has two such registers.
static bool _rename_register(const bytecode::program_t *program, uint8_t *block, test::random_t *random, _change_t *change)
{
    core::array_t<uint32_t> offsets = {.allocator = HEAP};
    uint32_t count = bytecode::function_count(program);
    uint32_t first = count == 0 ? 0 : test::below(random, count);
    bool done = false;
    for (uint32_t tried = 0; tried < count && !done; tried++)
    {
        uint32_t function = (first + tried) % count;
        bytecode::function_t shown = bytecode::function(program, function);
        if (!_offsets(shown, &offsets))
        {
            continue;
        }
        // The registers below every window, and which of them the code names, and whether positionally.
        uint32_t below = shown.frame_size;
        bool named[bytecode::FRAME_REGISTERS_MAXIMUM] = {};
        bool fixed[bytecode::FRAME_REGISTERS_MAXIMUM] = {}; // named where a position fixes it, or a field not listed
        for (uint32_t index = 0; index < offsets.count; index++)
        {
            instruction_t instruction = {};
            uint32_t words = 0;
            PYCO_SCRIPT_UNUSED(bytecode::decode(shown.code.data, shown.code.count, offsets.data[index], &instruction, &words));
            format_t format = bytecode::opcode_info(instruction.opcode).format;
            below = _is_call(format) && instruction.a < below ? instruction.a : below;
            bytecode::registers_t registers = {};
            bytecode::registers_of(instruction, &registers);
            uint32_t namings[bytecode::FRAME_REGISTERS_MAXIMUM] = {};
            for (uint32_t read = 0; read < registers.read_count; read++)
            {
                namings[registers.reads[read]]++;
                fixed[registers.reads[read]] = fixed[registers.reads[read]] || format == format_t::return_values;
            }
            for (uint32_t write = 0; write < registers.write_count; write++)
            {
                namings[registers.writes[write]]++;
            }
            // A register named more often than the listed fields hold it is named where the fields do not reach.
            _register_fields_t fields = _register_fields(&instruction);
            for (uint32_t index_named = 0; index_named < bytecode::FRAME_REGISTERS_MAXIMUM; index_named++)
            {
                uint32_t held = 0;
                for (uint32_t field = 0; field < fields.count; field++)
                {
                    held += *fields.fields[field] == index_named ? 1 : 0;
                }
                named[index_named] = named[index_named] || namings[index_named] > 0 || held > 0;
                fixed[index_named] = fixed[index_named] || namings[index_named] > held;
            }
        }
        uint32_t from = UINT32_MAX;
        uint32_t to = UINT32_MAX;
        uint32_t parameters = static_cast<uint32_t>(shown.parameters.count);
        uint32_t span = below > parameters ? below - parameters : 0;
        uint32_t pick = span == 0 ? 0 : test::below(random, span);
        for (uint32_t step = 0; step < span && from == UINT32_MAX; step++)
        {
            const uint32_t candidate = parameters + (pick + step) % span;
            from = named[candidate] && !fixed[candidate] ? candidate : from;
        }
        const bool highest = from + 1 == shown.frame_size && parameters < shown.frame_size && shown.results.count < shown.frame_size;
        for (uint32_t step = 0; step < span && to == UINT32_MAX; step++)
        {
            const uint32_t candidate = parameters + (pick + step) % span;
            to = candidate != from && !fixed[candidate] && (named[candidate] || !highest) ? candidate : to;
        }
        if (from == UINT32_MAX || to == UINT32_MAX)
        {
            continue;
        }
        change->offset = UINT32_MAX;
        for (uint32_t index = 0; index < offsets.count; index++)
        {
            instruction_t instruction = {};
            uint32_t words = 0;
            PYCO_SCRIPT_UNUSED(bytecode::decode(shown.code.data, shown.code.count, offsets.data[index], &instruction, &words));
            _register_fields_t fields = _register_fields(&instruction);
            bool renamed = false;
            for (uint32_t field = 0; field < fields.count; field++)
            {
                uint8_t held = *fields.fields[field];
                renamed = renamed || held == from || held == to;
                *fields.fields[field] = held == from ? static_cast<uint8_t>(to) : held == to ? static_cast<uint8_t>(from)
                                                                                             : held;
            }
            if (!renamed)
            {
                continue;
            }
            uint32_t at = static_cast<uint32_t>(reinterpret_cast<const uint8_t *>(shown.code.data + offsets.data[index]) - program->block);
            uint32_t encoded[2] = {};
            PYCO_SCRIPT_UNUSED(bytecode::encode(instruction, encoded));
            if (change->offset == UINT32_MAX)
            {
                change->offset = at;
                change->before = from;
                change->after = to;
            }
            memcpy(block + at, encoded, 4 * words);
        }
        done = true;
    }
    core::destroy(&offsets);
    return done;
}

// A call with no arguments, at random, run twice: its two words copied after it, every later section, the later
// functions' code, the function's branches, tables and debug entries that cross the copy moved by its two words, so a
// jump that reached the call's next instruction still does. False when no call has no arguments.
static bool _duplicate_call(const bytecode::program_t *program, test::random_t *random, _copy_t *mutant, _change_t *change)
{
    core::array_t<uint32_t> offsets = {.allocator = HEAP};
    uint32_t count = bytecode::function_count(program);
    uint32_t first = count == 0 ? 0 : test::below(random, count);
    uint32_t function = UINT32_MAX;
    uint32_t call_at = 0;
    for (uint32_t tried = 0; tried < count && function == UINT32_MAX; tried++)
    {
        uint32_t candidate = (first + tried) % count;
        bytecode::function_t shown = bytecode::function(program, candidate);
        if (!_offsets(shown, &offsets))
        {
            continue;
        }
        uint32_t calls = 0;
        for (uint32_t pass = 0; pass < 2 && function == UINT32_MAX; pass++)
        {
            uint32_t pick = pass == 1 && calls > 0 ? test::below(random, calls) : 0;
            for (uint32_t index = 0; index < offsets.count; index++)
            {
                instruction_t instruction = {};
                uint32_t words = 0;
                PYCO_SCRIPT_UNUSED(bytecode::decode(shown.code.data, shown.code.count, offsets.data[index], &instruction, &words));
                if (bytecode::opcode_info(instruction.opcode).format != format_t::call || instruction.b != 0)
                {
                    continue;
                }
                if (pass == 0)
                {
                    calls++;
                }
                else if (pick-- == 0)
                {
                    function = candidate;
                    call_at = offsets.data[index];
                    break;
                }
            }
            if (calls == 0)
            {
                break;
            }
        }
    }
    if (function == UINT32_MAX)
    {
        core::destroy(&offsets);
        return false;
    }
    bytecode::function_t shown = bytecode::function(program, function);
    PYCO_SCRIPT_UNUSED(_offsets(shown, &offsets));
    const bytecode::_header_t *header = reinterpret_cast<const bytecode::_header_t *>(program->block);
    const bytecode::_extent_t code = header->sections[static_cast<uint32_t>(bytecode::_section_t::code)];
    const bytecode::_function_record_t *records = reinterpret_cast<const bytecode::_function_record_t *>(program->block + header->sections[static_cast<uint32_t>(bytecode::_section_t::functions)].offset);
    uint32_t inserted = call_at + 2; // the copy's word offset in its function, where the call's next instruction was
    uint32_t byte = code.offset + 4 * (records[function].code_first + inserted);
    // A call can trap, so the copy has a debug entry of its own, its call's again, right after it (debug_missing).
    const bytecode::_extent_t debug = header->sections[static_cast<uint32_t>(bytecode::_section_t::debug)];
    uint32_t call_entry = UINT32_MAX;
    for (uint32_t entry = 0; entry < shown.entries.count; entry++)
    {
        call_entry = shown.entries.data[entry].offset == call_at ? entry : call_entry;
    }
    uint32_t entry_bytes = call_entry == UINT32_MAX ? 0 : static_cast<uint32_t>(sizeof(bytecode::debug_entry_t));
    uint32_t entry_byte = debug.offset + static_cast<uint32_t>(sizeof(bytecode::debug_entry_t)) * (records[function].debug_first + call_entry + 1);
    // The sections as the builder lays them: the code longer by the copy's 8 bytes and the entries by its entry, each
    // section where the one before it ends, at a multiple of 16.
    bytecode::_header_t laid = *header;
    uint64_t end_of_last = bytecode::place_aligned(sizeof(laid));
    for (uint32_t section = 0; section < bytecode::SECTION_COUNT; section++)
    {
        bytecode::_extent_t &extent = laid.sections[section];
        extent.size += section == static_cast<uint32_t>(bytecode::_section_t::code) ? 8 : section == static_cast<uint32_t>(bytecode::_section_t::debug) ? entry_bytes : 0;
        extent.offset = static_cast<uint32_t>(end_of_last);
        end_of_last = bytecode::place_aligned(end_of_last + extent.size);
    }
    _copy_t grown = {};
    if (!_blank(static_cast<uint32_t>(end_of_last), &grown))
    {
        core::destroy(&offsets);
        return false;
    }
    uint8_t *block = grown.program.block;
    memset(block, 0, static_cast<size_t>(end_of_last));
    memcpy(block, &laid, sizeof(laid));
    const bytecode::_header_t *moved_header = reinterpret_cast<const bytecode::_header_t *>(block);
    for (uint32_t section = 0; section < bytecode::SECTION_COUNT; section++)
    {
        // Up to the copy as it was, the copy, which is the bytes just before it again, and the rest after it.
        const bytecode::_extent_t &extent = header->sections[section];
        uint32_t added = laid.sections[section].size - extent.size;
        uint32_t before = added == 0 ? extent.size : (section == static_cast<uint32_t>(bytecode::_section_t::code) ? byte : entry_byte) - extent.offset;
        uint8_t *to = block + laid.sections[section].offset;
        const uint8_t *from = program->block + extent.offset;
        memcpy(to, from, before);
        memcpy(to + before, from + before - added, added);
        memcpy(to + before + added, from + before, extent.size - before);
    }
    // The records: the function's code two words longer and its entries one more, every later function's code two
    // words on and its entries one on.
    bytecode::_function_record_t *moved_records = reinterpret_cast<bytecode::_function_record_t *>(block + moved_header->sections[static_cast<uint32_t>(bytecode::_section_t::functions)].offset);
    for (uint32_t other = 0; other < count; other++)
    {
        moved_records[other].code_first += moved_records[other].code_first > records[function].code_first ? 2 : 0;
        moved_records[other].debug_first += entry_bytes > 0 && other != function && moved_records[other].debug_first > records[function].debug_first ? 1 : 0;
    }
    moved_records[function].code_count += 2;
    moved_records[function].debug_count += entry_bytes > 0 ? 1 : 0;
    // A word offset in the function as it was, as it is now: the copy's two words before every one from `inserted` on.
    uint32_t *moved_code = reinterpret_cast<uint32_t *>(block + moved_header->sections[static_cast<uint32_t>(bytecode::_section_t::code)].offset) + records[function].code_first;
    for (uint32_t index = 0; index < offsets.count; index++)
    {
        instruction_t instruction = {};
        uint32_t words = 0;
        uint32_t at = offsets.data[index];
        PYCO_SCRIPT_UNUSED(bytecode::decode(shown.code.data, shown.code.count, at, &instruction, &words));
        format_t format = bytecode::opcode_info(instruction.opcode).format;
        bool branches = _branches(format);
        int64_t end = static_cast<int64_t>(at) + words;
        int64_t moved_end = end + (at >= inserted ? 2 : 0);
        if (branches)
        {
            int64_t target = end + static_cast<int32_t>(instruction.word);
            int64_t moved_target = target + (target >= inserted ? 2 : 0);
            moved_code[at + (at >= inserted ? 2 : 0) + 1] = static_cast<uint32_t>(static_cast<int32_t>(moved_target - moved_end));
        }
        if (format == format_t::switch_table && instruction.word < shown.table_count)
        {
            // Its table's words: low (two), count, default, then the entries, each from the switch's end.
            uint32_t directory = moved_header->sections[static_cast<uint32_t>(bytecode::_section_t::table_directory)].offset;
            uint32_t table_first = reinterpret_cast<const uint32_t *>(block + directory)[records[function].tables_first + instruction.word];
            int32_t *table = reinterpret_cast<int32_t *>(block + moved_header->sections[static_cast<uint32_t>(bytecode::_section_t::tables)].offset) + table_first;
            uint32_t entries = static_cast<uint32_t>(table[2]);
            for (uint32_t entry = 3; entry < 4 + entries; entry++)
            {
                int64_t target = end + table[entry];
                table[entry] = static_cast<int32_t>(target + (target >= inserted ? 2 : 0) - moved_end);
            }
        }
    }
    // The debug entries from the copy on, two words on; the copy's own, after its call's, at the copy.
    if (entry_bytes > 0)
    {
        bytecode::debug_entry_t *entries = reinterpret_cast<bytecode::debug_entry_t *>(block + moved_header->sections[static_cast<uint32_t>(bytecode::_section_t::debug)].offset) + records[function].debug_first;
        for (uint32_t entry = 0; entry < records[function].debug_count + 1; entry++)
        {
            entries[entry].offset += entry == call_entry + 1 ? 2 : (entries[entry].offset >= inserted ? 2 : 0);
        }
    }
    *change = {.mutation = _mutation_t::call_duplicated, .offset = byte, .before = program->size, .after = grown.program.size};
    _free_copy(mutant);
    *mutant = grown;
    core::destroy(&offsets);
    return true;
}

// Whether a function of the program has a row of a format `of` takes.
static bool _has_format(const bytecode::program_t *program, bool (*of)(format_t))
{
    for (uint32_t function = 0; function < bytecode::function_count(program); function++)
    {
        bytecode::function_t shown = bytecode::function(program, function);
        instruction_t instruction = {};
        uint32_t words = 0;
        for (uint32_t at = 0; at < shown.code.count && bytecode::decode(shown.code.data, shown.code.count, at, &instruction, &words); at += words)
        {
            if (of(bytecode::opcode_info(instruction.opcode).format))
            {
                return true;
            }
        }
    }
    return false;
}

// Whether a function of the program has a trap, which a trap's code needs.
static bool _has_trap(const bytecode::program_t *program)
{
    return _has_format(program, _is_trap);
}

// Whether the program has a table, which a table's word, a table's switch and a table directory's entry need.
static bool _has_tables(const bytecode::program_t *program)
{
    const bytecode::_header_t *header = reinterpret_cast<const bytecode::_header_t *>(program->block);
    return header->sections[static_cast<uint32_t>(bytecode::_section_t::table_directory)].size >= 4;
}

// Whether a function of the program has a call without arguments, which a duplicate needs.
static bool _has_bare_call(const bytecode::program_t *program)
{
    for (uint32_t function = 0; function < bytecode::function_count(program); function++)
    {
        bytecode::function_t shown = bytecode::function(program, function);
        instruction_t instruction = {};
        uint32_t words = 0;
        for (uint32_t at = 0; at < shown.code.count && bytecode::decode(shown.code.data, shown.code.count, at, &instruction, &words); at += words)
        {
            if (bytecode::opcode_info(instruction.opcode).format == format_t::call && instruction.b == 0)
            {
                return true;
            }
        }
    }
    return false;
}

// Whether a record's fields meet a vector's rule: 2 to 4 of one type, float32 or int32.
static bool _vector_fields(const bytecode::record_t &row)
{
    bool same = row.fields.count >= 2 && row.fields.count <= 4;
    for (uint32_t field = 1; field < row.fields.count && same; field++)
    {
        same = row.fields.data[field] == row.fields.data[0];
    }
    return same && (row.fields.data[0] == static_cast<uint32_t>(bytecode::type_t::float32) || row.fields.data[0] == static_cast<uint32_t>(bytecode::type_t::int32));
}

// Whether a case's payload of the block, an enum's or an optional's field, has fields a vector's rule takes (AQ295).
static bool _has_fitting_payload(const bytecode::program_t *program)
{
    for (uint32_t index = 0; index < bytecode::record_count(program); index++)
    {
        bytecode::record_t row = bytecode::record(program, index);
        for (uint32_t field = 0; field < row.fields.count && (row.kind == bytecode::record_kind_t::enumeration || row.kind == bytecode::record_kind_t::optional); field++)
        {
            if (row.fields.data[field] >= bytecode::RECORD_BASE && _vector_fields(bytecode::record(program, row.fields.data[field] - bytecode::RECORD_BASE)))
            {
                return true;
            }
        }
    }
    return false;
}

// AQ295: a record's kind word made another of the kinds, each other kind alike: half the time a case's payload's (an
// enum's or an optional's field), else any record's. The verifier's rules decide; an accepted mutant runs alike, so a
// kind a rule takes by exclusion is found where it breaks an oracle's assumption (a one bit flip found AQ295 at
// iteration 151,792). False when the block has no record.
static bool _mutate_record_kind(const bytecode::program_t *program, uint8_t *block, test::random_t *random, _change_t *change)
{
    uint32_t count = bytecode::record_count(program);
    if (count == 0)
    {
        return false;
    }
    uint32_t chosen = test::below(random, count);
    bool payload = test::below(random, 2) == 0;
    if (payload)
    {
        // A payload, the reservoir's choice among every enum's and optional's fields.
        uint32_t seen = 0;
        for (uint32_t index = 0; index < count; index++)
        {
            bytecode::record_t row = bytecode::record(program, index);
            if (row.kind != bytecode::record_kind_t::enumeration && row.kind != bytecode::record_kind_t::optional)
            {
                continue;
            }
            for (uint32_t field = 0; field < row.fields.count; field++)
            {
                if (row.fields.data[field] >= bytecode::RECORD_BASE && test::below(random, ++seen) == 0)
                {
                    chosen = row.fields.data[field] - bytecode::RECORD_BASE;
                }
            }
        }
    }
    const bytecode::_header_t *header = reinterpret_cast<const bytecode::_header_t *>(program->block);
    uint32_t at = header->sections[static_cast<uint32_t>(bytecode::_section_t::records)].offset + 4 * (bytecode::_RECORD_WORDS * chosen + 2);
    uint32_t kind = _word_at(block, at);
    uint32_t other = (kind + 1 + test::below(random, bytecode::RECORD_KIND_COUNT - 1)) % bytecode::RECORD_KIND_COUNT;
    // A payload's kind, half the time, one whose field rule its fields meet, so the mutant passes the record's own rule
    // and meets the payload's: a vector's for 2 to 4 fields of one type, float32 or int32, a `quat`'s for 4 float32s.
    bytecode::record_t row = bytecode::record(program, chosen);
    if (payload && _vector_fields(row) && test::below(random, 2) == 0)
    {
        bool four_floats = row.fields.count == 4 && row.fields.data[0] == static_cast<uint32_t>(bytecode::type_t::float32);
        other = static_cast<uint32_t>(four_floats && test::below(random, 2) == 0 ? bytecode::record_kind_t::quaternion : bytecode::record_kind_t::vector);
    }
    _set_word(block, at, other, change);
    return true;
}

static void _mutate(const bytecode::verified_program_t *verified, uint8_t *block, test::random_t *random, _change_t *change)
{
    const bytecode::program_t *program = bytecode::program(verified);
    const bytecode::_header_t *header = reinterpret_cast<const bytecode::_header_t *>(program->block);
    uint32_t size = program->size;
    uint32_t function = 0;
    uint32_t offset = 0;
    uint32_t words = 0;
    instruction_t instruction = {};
    switch (change->mutation)
    {
    case _mutation_t::register_byte:
    case _mutation_t::opcode_of_format:
    case _mutation_t::opcode_any:
    case _mutation_t::target:
    case _mutation_t::second_word:
        if (!_pick_instruction(program, random, &function, &offset, &instruction, &words))
        {
            break;
        }
        if (change->mutation == _mutation_t::register_byte)
        {
            uint32_t frame = bytecode::function(program, function).frame_size;
            uint32_t byte = 1 + test::below(random, 3);
            uint32_t word = _word_at(block, offset);
            word = (word & ~(0xFFu << (8 * byte))) | (test::below(random, frame + 4) << (8 * byte));
            _set_word(block, offset, word, change);
            return;
        }
        if (change->mutation == _mutation_t::opcode_of_format)
        {
            instruction.opcode = _another_of_format(random, instruction.opcode);
            uint32_t encoded[2] = {};
            PYCO_SCRIPT_UNUSED(bytecode::encode(instruction, encoded));
            _set_word(block, offset, encoded[0], change);
            return;
        }
        if (change->mutation == _mutation_t::opcode_any)
        {
            _set_word(block, offset, (_word_at(block, offset) & ~0xFFu) | test::below(random, 256), change);
            return;
        }
        if (words == 2)
        {
            _set_word(block, offset + 4, _nudged(random, _word_at(block, offset + 4)), change);
            return;
        }
        break;
    case _mutation_t::record_field:
    {
        uint32_t records = header->function_count;
        uint32_t fields = sizeof(bytecode::_function_record_t) / sizeof(uint32_t);
        if (records == 0)
        {
            break;
        }
        uint32_t at = header->sections[static_cast<uint32_t>(bytecode::_section_t::functions)].offset + 4 * (test::below(random, records) * fields + test::below(random, fields));
        _set_word(block, at, _nudged(random, _word_at(block, at)), change);
        return;
    }
    case _mutation_t::section:
    {
        uint32_t at = static_cast<uint32_t>(reinterpret_cast<const uint8_t *>(&header->sections[test::below(random, bytecode::SECTION_COUNT)]) - program->block) + 4 * test::below(random, 2);
        _set_word(block, at, _nudged(random, _word_at(block, at)), change);
        return;
    }
    case _mutation_t::table_word:
    case _mutation_t::debug_entry:
    {
        bytecode::_section_t section = change->mutation == _mutation_t::table_word ? bytecode::_section_t::tables : bytecode::_section_t::debug;
        const bytecode::_extent_t &extent = header->sections[static_cast<uint32_t>(section)];
        if (extent.size < 4)
        {
            break;
        }
        uint32_t at = extent.offset + 4 * test::below(random, extent.size / 4);
        _set_word(block, at, _nudged(random, _word_at(block, at)), change);
        return;
    }
    case _mutation_t::directory_entry:
    {
        // A table's first word as the directory gives it, moved a little or far past the tables (AQ39), which no
        // program holds, as each table begins where the previous one ended: table_extent rejects it before it reads
        // the table it names.
        const bytecode::_extent_t &extent = header->sections[static_cast<uint32_t>(bytecode::_section_t::table_directory)];
        if (extent.size < 4)
        {
            break;
        }
        uint32_t at = extent.offset + 4 * test::below(random, extent.size / 4);
        uint32_t was = _word_at(block, at);
        uint32_t moved = test::below(random, 2) == 0 ? _nudged(random, was) : _FAR_ENTRY + test::below(random, _FAR_ENTRY);
        _set_word(block, at, moved == was ? was + 1 : moved, change);
        change->expects = true;
        change->expected = bytecode::rule_t::table_extent;
        return;
    }
    case _mutation_t::table_use:
        if (_misuse_a_table(program, block, random, change))
        {
            return;
        }
        break;
    case _mutation_t::load_type:
        // Another type, so the type rules and the dataflow meet registers of sets the code did not give them (R1's 9).
        if (_pick_of_format(program, random, _is_load, &offset, &instruction))
        {
            _set_byte(block, offset, 2, (instruction.b + 1 + test::below(random, bytecode::TYPE_COUNT - 1)) % bytecode::TYPE_COUNT, change);
            return;
        }
        break;
    case _mutation_t::trap_code:
        // Another code, its row's or not, none, or past the codes, so trap_code is met alone (R1's 10).
        if (_pick_of_format(program, random, _is_trap, &offset, &instruction))
        {
            _set_byte(block, offset, 1, (instruction.a + 1 + test::below(random, bytecode::TRAP_COUNT)) % (bytecode::TRAP_COUNT + 1), change);
            return;
        }
        break;
    case _mutation_t::parameter_mode:
    {
        // Another mode, or a byte that is no mode, so record_mode and record_write_backs are met alone (plans/003 09
        // R14). The block ends at a multiple of 8, so the word around any mode byte is the block's.
        const bytecode::_extent_t &extent = header->sections[static_cast<uint32_t>(bytecode::_section_t::modes)];
        if (extent.size == 0)
        {
            break;
        }
        uint32_t at = extent.offset + test::below(random, extent.size);
        _set_byte(block, at & ~3u, at & 3u, (program->block[at] + 1 + test::below(random, bytecode::PARAMETER_MODE_COUNT)) % (bytecode::PARAMETER_MODE_COUNT + 1), change);
        return;
    }
    case _mutation_t::clobbered_read:
        if (_clobbered_read(program, block, random, change))
        {
            return;
        }
        break;
    case _mutation_t::memory_section:
    {
        // A word of the records, their fields, the slots, the struct constants' directory or bytes, or of the inlined
        // calls and the runs of their rows, nudged, so the records' and slots' block rules are met (plans/005-data 01
        // R17, R20), and the inlined calls' (plans/008-speed 03 T3): what is accepted is reported alike.
        const bytecode::_section_t sections[] = {bytecode::_section_t::records, bytecode::_section_t::record_fields, bytecode::_section_t::slots, bytecode::_section_t::memory_constants,
                                                 bytecode::_section_t::memory_bytes, bytecode::_section_t::inlined_calls, bytecode::_section_t::inlined_runs};
        const bytecode::_extent_t &extent = header->sections[static_cast<uint32_t>(sections[test::below(random, PYCO_SCRIPT_COUNT_OF(sections))])];
        if (extent.size < 4)
        {
            break;
        }
        uint32_t at = extent.offset + 4 * test::below(random, extent.size / 4);
        _set_word(block, at, _nudged(random, _word_at(block, at)), change);
        return;
    }
    case _mutation_t::memory_operand:
        // A memory row's second word (an offset, a record above `c` or a constant's index) nudged, or one of its first
        // word's bytes another: a register, a reference among them, or a type (plans/005-data 01 R20).
        if (_pick_of_format(program, random, _is_memory, &offset, &instruction))
        {
            if (test::below(random, 2) == 0)
            {
                _set_word(block, offset + 4, _nudged(random, _word_at(block, offset + 4)), change);
                return;
            }
            uint32_t byte = 1 + test::below(random, 3);
            _set_byte(block, offset, byte, test::below(random, 2) == 0 ? test::below(random, 16) : static_cast<uint32_t>(test::next(random)) & 0xFFu, change);
            return;
        }
        break;
    case _mutation_t::field_reference:
        // An address_field's offset set to 0, 4, 8, 16 or 24, another record field's start, a field's inside or a
        // scalar's, which may make a target past the cap; or a call's window moved down a register, so a field's
        // reference below it is passed where a whole slot was, as a result's address too (R22a: field_offset,
        // reference_targets, field_result).
        if (test::below(random, 2) == 0 && _pick_of_format(program, random, _is_field, &offset, &instruction))
        {
            const uint32_t offsets[] = {0, 4, 8, 16, 24};
            _set_word(block, offset + 4, offsets[test::below(random, 5)], change);
            return;
        }
        if (_pick_of_format(program, random, _is_call, &offset, &instruction) && instruction.a > 0)
        {
            _set_byte(block, offset, 1, instruction.a - 1u, change);
            return;
        }
        break;
    case _mutation_t::enumeration:
        if (_mutate_enumeration(verified, block, random, change))
        {
            return;
        }
        change->enum_kind = 0;
        break;
    case _mutation_t::optional:
        if (_mutate_optional(verified, block, random, change))
        {
            return;
        }
        change->optional_kind = 0;
        change->expects = false;
        change->rejects = false;
        break;
    case _mutation_t::string:
        if (_mutate_string(verified, block, random, change))
        {
            return;
        }
        change->string_kind = 0;
        change->expects = false;
        change->rejects = false;
        break;
    case _mutation_t::text:
        if (_mutate_text(bytecode::program(verified), block, random, change))
        {
            return;
        }
        change->text_kind = 0;
        change->expects = false;
        change->rejects = false;
        break;
    case _mutation_t::array:
        if (_mutate_array(bytecode::program(verified), block, random, change))
        {
            return;
        }
        change->array_kind = 0;
        change->expects = false;
        change->rejects = false;
        break;
    case _mutation_t::element:
        if (_mutate_element(verified, block, random, change))
        {
            return;
        }
        change->element_kind = 0;
        change->expects = false;
        change->rejects = false;
        change->expects_here = false;
        break;
    case _mutation_t::map:
        if (_mutate_map(verified, block, random, change))
        {
            return;
        }
        change->map_kind = 0;
        change->expects = false;
        change->rejects = false;
        break;
    case _mutation_t::span:
        if (_mutate_span(bytecode::program(verified), block, random, change))
        {
            return;
        }
        change->span_kind = 0;
        change->expects = false;
        change->rejects = false;
        change->expects_here = false;
        break;
    case _mutation_t::record_kind:
        if (_mutate_record_kind(program, block, random, change))
        {
            return;
        }
        break;
    case _mutation_t::function_value:
        if (_mutate_function_value(bytecode::program(verified), block, random, change))
        {
            return;
        }
        change->function_kind = 0;
        change->expects = false;
        change->rejects = false;
        change->expects_here = false;
        break;
    case _mutation_t::interface:
        if (_mutate_interface(bytecode::program(verified), block, random, change))
        {
            return;
        }
        change->interface_kind = 0;
        change->expects = false;
        change->rejects = false;
        change->expects_here = false;
        break;
    case _mutation_t::constant:
        if (_mutate_constant(bytecode::program(verified), block, random, change))
        {
            return;
        }
        change->constant_kind = 0;
        change->expects = false;
        change->rejects = false;
        change->expects_here = false;
        break;
    case _mutation_t::host:
        if (_mutate_host(verified, block, random, change))
        {
            return;
        }
        change->host_kind = 0;
        change->expects = false;
        break;
    case _mutation_t::vector:
        if (_mutate_vector(bytecode::program(verified), block, random, change))
        {
            return;
        }
        change->vector_kind = 0;
        change->expects = false;
        change->rejects = false;
        change->expects_here = false;
        break;
    case _mutation_t::swapped:
    {
        // Half of them aimed at a pair with a debug entry, a trapping instruction's, so an entry's move is met
        // whatever else the stream draws (01-3b's table, BF1).
        bool entried = test::below(random, 2) == 0;
        if (_swap_independent(program, block, random, change, entried) || (entried && _swap_independent(program, block, random, change, false)))
        {
            return;
        }
        break;
    }
    case _mutation_t::renamed:
        if (_rename_register(program, block, random, change))
        {
            return;
        }
        break;
    default:
        break;
    }
    // The blind ones, and a structured one that found nothing to change.
    if (change->mutation == _mutation_t::zeroed || change->mutation == _mutation_t::replaced)
    {
        // The passes that keep a block's length and its structure's places (003/10-3-3; 005/11 R7): a run of 2 to
        // 16 bytes made zero, or made bytes drawn at random, in place; the change names the run's first byte.
        uint32_t length = 2 + test::below(random, 15);
        uint32_t first = test::below(random, size > length ? size - length + 1 : 1);
        change->offset = first;
        change->before = block[first];
        for (uint32_t at = first; at < first + length && at < size; at++)
        {
            block[at] = change->mutation == _mutation_t::zeroed ? 0 : static_cast<uint8_t>(test::next(random));
        }
        change->after = block[first];
        return;
    }
    if (change->mutation != _mutation_t::byte && change->mutation != _mutation_t::word)
    {
        change->mutation = _mutation_t::bit;
    }
    offset = test::below(random, size);
    if (change->mutation == _mutation_t::word)
    {
        _set_word(block, offset & ~3u, test::below(random, 2) == 0 ? test::below(random, 64) : static_cast<uint32_t>(test::next(random)), change);
        return;
    }
    change->offset = offset;
    change->before = block[offset];
    block[offset] = change->mutation == _mutation_t::byte ? static_cast<uint8_t>(test::next(random)) : static_cast<uint8_t>(block[offset] ^ (1u << test::below(random, 8)));
    change->after = block[offset];
}

// One mutation of `mutant`, the unmutated `program`'s copy of exactly its size, at random: the block itself cut short
// or misaligned, each a new copy (R1's 1), or any other in place. False when the heap refused a new copy.
static bool _mutate_copy(const bytecode::verified_program_t *verified, _mutation_t mutation, _copy_t *mutant, test::random_t *random, _change_t *change)
{
    const bytecode::program_t *program = bytecode::program(verified);
    change->mutation = mutation;
    if (change->mutation == _mutation_t::cut)
    {
        // Short of the header half the time, so block_size is met, and else anywhere short of the end.
        uint32_t header = static_cast<uint32_t>(sizeof(bytecode::_header_t));
        uint32_t size = 1 + test::below(random, test::below(random, 2) == 0 ? header - 1 : program->size - 1);
        *change = {.mutation = _mutation_t::cut, .offset = size, .before = program->size, .after = size};
        _free_copy(mutant);
        return _copy(program->block, size, 0, mutant);
    }
    if (change->mutation == _mutation_t::misaligned)
    {
        uint32_t offset = 1 + test::below(random, 7);
        *change = {.mutation = _mutation_t::misaligned, .offset = offset, .before = 0, .after = offset};
        _free_copy(mutant);
        return _copy(program->block, program->size, offset, mutant);
    }
    if (change->mutation == _mutation_t::call_duplicated)
    {
        if (_duplicate_call(program, random, mutant, change))
        {
            return true;
        }
        change->mutation = _mutation_t::bit; // no call without arguments: a bit, as a structured one finding nothing
    }
    _mutate(verified, mutant->program.block, random, change);
    return true;
}

// Canonical bits of `type`, at random.
static uint64_t _canonical(bytecode::type_t type, test::random_t *random)
{
    uint64_t bits = test::next(random);
    switch (type)
    {
    case bytecode::type_t::boolean:
        return bits & 1;
    case bytecode::type_t::int8:
        return static_cast<uint64_t>(static_cast<int64_t>(static_cast<int8_t>(bits)));
    case bytecode::type_t::int16:
        return static_cast<uint64_t>(static_cast<int64_t>(static_cast<int16_t>(bits)));
    case bytecode::type_t::int32:
        return static_cast<uint64_t>(static_cast<int64_t>(static_cast<int32_t>(bits)));
    case bytecode::type_t::uint8:
        return bits & 0xFF;
    case bytecode::type_t::uint16:
        return bits & 0xFFFF;
    case bytecode::type_t::uint32:
    case bytecode::type_t::float32:
        return bits & 0xFFFFFFFF;
    default:
        return bits;
    }
}

// The fuzz's own programs, compiled beside the examples, so the corpus holds what its mutations target and no example
// that compiles has (R23): a trap that `main`'s run reaches, two switches in one function, loads of every width with
// free conversions and class rows on narrow sets, three times two class rows in a loop, the first of a register the
// loop loads again and the second of the first, whose results alone are read after the loop, so a load's type widened
// there rises around the loop through both to that read, nested field references (005/01 R22), and, written by
// _write_spread, values past the first 64 registers.
static const char *const _OWN_PROGRAMS[] = {
    "divide :: function(a int, b int) int {\n"
    "    assert(b != 0)\n"
    "    return a / b\n"
    "}\n"
    "\n"
    "find :: function(limit int) int {\n"
    "    total := 0\n"
    "    for index in 0 ..< limit {\n"
    "        defer { total += 100 }\n"
    "        if index == 3 {\n"
    "            return index + total\n"
    "        }\n"
    "        if index == 1 {\n"
    "            continue\n"
    "        }\n"
    "        total += index\n"
    "    }\n"
    "    for index in 0 ..< limit {\n"
    "        defer { total += 7 }\n"
    "        if index == 5 {\n"
    "            return index - total\n"
    "        }\n"
    "        if index == 2 {\n"
    "            continue\n"
    "        }\n"
    "        total += index * 2\n"
    "    }\n"
    "    return total\n"
    "}\n"
    "\n"
    "main :: function() int {\n"
    "    return find(10) + divide(9, 0)\n"
    "}\n",
    "mix :: function(a int8, b uint8, c int16, d uint16) int64 {\n"
    "    e := int16(b) + c\n"
    "    f := int32(d) - int32(a)\n"
    "    h := int64(e) * int64(f)\n"
    "    if a < 3 {\n"
    "        h = h + int64(b)\n"
    "    }\n"
    "    return h\n"
    "}\n"
    "\n"
    "floats :: function(x float32, y float64) float64 {\n"
    "    return float64(x) * y + 1.5\n"
    "}\n"
    "\n"
    "flags :: function(p bool, q bool) bool {\n"
    "    return (p && !q) || (q && !p)\n"
    "}\n"
    "\n"
    "main :: function() int64 {\n"
    "    m := mix(-3, 200, 1000, 60000)\n"
    "    v := floats(1.25, 2.5)\n"
    "    if flags(true, false) && v > 2.0 {\n"
    "        return m\n"
    "    }\n"
    "    return m + 1\n"
    "}\n",
    "narrow :: function(n int) int {\n"
    "    r := 0\n"
    "    s := 0\n"
    "    u := 0\n"
    "    e := 0\n"
    "    f := 0\n"
    "    g := 0\n"
    "    for _index in 0 ..< n {\n"
    "        t := r & r\n"
    "        e = t | t\n"
    "        v := s & s\n"
    "        f = v | v\n"
    "        w := u & u\n"
    "        g = w | w\n"
    "        r = 7\n"
    "        s = 8\n"
    "        u = 9\n"
    "    }\n"
    "    return e + f + g\n"
    "}\n"
    "\n"
    "main :: function() int {\n"
    "    return narrow(3)\n"
    "}\n",
    // Calls without arguments inside branches and loops, so a duplicate's copy lies between branches and their targets,
    // forward and back, each of which must move by it.
    "seven :: function() int {\n"
    "    return 7\n"
    "}\n"
    "\n"
    "three :: function() int {\n"
    "    return 3\n"
    "}\n"
    "\n"
    "calls :: function(limit int) int {\n"
    "    total := 0\n"
    "    for index in 0 ..< limit {\n"
    "        if index % 2 == 0 {\n"
    "            total += seven()\n"
    "        } else {\n"
    "            total -= three()\n"
    "        }\n"
    "        while total > 20 {\n"
    "            total -= seven()\n"
    "        }\n"
    "    }\n"
    "    if total > 5 {\n"
    "        return total + three()\n"
    "    }\n"
    "    return total\n"
    "}\n"
    "\n"
    "main :: function() int {\n"
    "    return calls(9) + seven()\n"
    "}\n",
    // Field references (plans/005-data 01 R22, R22a): nested fields copied into and passed `&` and `&mutable`, a path
    // through a record at 0 of another, and a struct returned through a defer chain, so address_field's offsets and
    // records, and the field targets' rules, are one mutation away.
    "point :: struct { x int, y int }\n"
    "inner :: struct { spot point, z int }\n"
    "outer :: struct { w int, held inner }\n"
    "\n"
    "width :: function(&spot point) int {\n"
    "    return spot.x * 10 + spot.y\n"
    "}\n"
    "\n"
    "grow :: function(&mutable spot point, amount int) {\n"
    "    spot.x += amount\n"
    "}\n"
    "\n"
    "make :: function(c bool) point {\n"
    "    defer {\n"
    "    }\n"
    "    if c {\n"
    "        return point { .x = 1 }\n"
    "    }\n"
    "    return point { .y = 2 }\n"
    "}\n"
    "\n"
    "main :: function() (int, bool) {\n"
    "    o := outer{}\n"
    "    o.held.spot = make(true)\n"
    "    grow(&mutable o.held.spot, 3)\n"
    "    o.held.z = width(o.held.spot)\n"
    "    return o.held.z + width(make(false)), o.held.spot == point { .x = 4 }\n"
    "}\n",
    // Element references (06 R4, R43), a shape for each of R43.5's aimed mutations: a reference loop over `cells` that
    // pushes to, stores, copies, passes `&mutable` and pops another array of its record (4 to 8); a nested reference
    // loop pushing to another array of the outer's record (9); a read loop binding another array's element for writing
    // (10); an element argument beside a `&mutable` array (11); a loop over a struct's field storing another struct of
    // its record (12); a call whose struct result is of its argument's record (13); and a reference loop over a fixed
    // array of records that hold arrays, storing into another fixed array of its record at a constant index and pushing
    // to an element's array there (14); and a constant array's element passed by `&`, which unoptimized code copies
    // into a frame slot first, so its `address_of` can be made the constant's (16).
    "cell :: struct { x int, y int }\n"
    "\n"
    "holder :: struct { rows []cell, n int }\n"
    "\n"
    "bin :: struct { items []cell, n int }\n"
    "\n"
    "CELLS :: [cell{ .x = 5 }, cell{ .x = 6 }]\n"
    "\n"
    "peek :: function(&c cell) int {\n"
    "    return c.x\n"
    "}\n"
    "\n"
    "pair :: function(&first cell, &mutable rows []cell) int {\n"
    "    rows.push(cell{ .x = first.x })\n"
    "    return rows.length()\n"
    "}\n"
    "\n"
    "grow :: function(&mutable rows []cell) {\n"
    "    rows.push(cell{ .y = 1 })\n"
    "}\n"
    "\n"
    "bump :: function(&mutable spot cell) {\n"
    "    spot.y += 1\n"
    "}\n"
    "\n"
    "grown :: function(&rows []cell) []cell {\n"
    "    more := rows\n"
    "    more.push(cell{ .x = 9 })\n"
    "    return more\n"
    "}\n"
    "\n"
    "main :: function() int {\n"
    "    cells := [cell{ .x = 1 }, cell{ .x = 2 }]\n"
    "    others := [cell{ .x = 3 }]\n"
    "    kept := []cell{}\n"
    "    total := 0\n"
    "    for &mutable c in cells {\n"
    "        c.x += 1\n"
    "        others.push(cell{ .x = total })\n"
    "        kept = others\n"
    "        grow(&mutable others)\n"
    "        _ = others.pop()\n"
    "        others = [cell{ .y = c.x }]\n"
    "        total += c.x\n"
    "    }\n"
    "    grid := [[cell{ .x = 4 }], [cell{ .x = 5 }]]\n"
    "    rows := [[cell{ .x = 6 }]]\n"
    "    for &mutable row in grid {\n"
    "        for &mutable d in row {\n"
    "            d.x += 1\n"
    "            rows.push([cell{ .y = d.x }])\n"
    "            total += d.x\n"
    "        }\n"
    "    }\n"
    "    for &c in cells {\n"
    "        bump(&mutable others[0])\n"
    "        total += c.y\n"
    "    }\n"
    "    total += pair(cells[0], &mutable others)\n"
    "    h := holder{ .rows = [cell{ .x = 7 }] }\n"
    "    h2 := holder{}\n"
    "    for &mutable e in h.rows {\n"
    "        h2 = holder{ .n = e.x }\n"
    "        total += e.x\n"
    "    }\n"
    "    spare := grown(others)\n"
    "    total += peek(CELLS[total % 2])\n"
    "    fs := [2]bin{}\n"
    "    gs := [2]bin{}\n"
    "    fs[0].items.push(cell{ .x = 8 })\n"
    "    for &mutable b in fs {\n"
    "        b.n += 1\n"
    "        gs[1].n = b.n\n"
    "        gs[0].items.push(cell{ .x = b.n })\n"
    "        total += b.n\n"
    "    }\n"
    "    return total + spare.length() + kept.length() + rows.length() + h2.n + cells[0].x + gs[1].n + gs[0].items.length()\n"
    "}\n",
    // A map value's references (07 R7), a shape for each of its aimed mutations: a read loop over a map of records that
    // inserts into and removes from another map of its record (17) and binds that map's values for writing (18), a
    // writable loop that inserts into and clears it (17), and a loop over the array in a map's value that inserts into
    // another map of the outer's record (17, through the chain); and a binding (R20), whose `map_find` the map
    // mutations' crafted position takes too.
    "cell :: struct { x int, y int }\n"
    "\n"
    "main :: function() int {\n"
    "    scores := [\"a\": cell{ .x = 1 }, \"b\": cell{ .x = 2 }]\n"
    "    others := [\"c\": cell{ .x = 3 }]\n"
    "    total := 0\n"
    "    for &v in scores {\n"
    "        others[\"d\"] = cell{ .x = v.x }\n"
    "        _ = others.remove(\"c\")\n"
    "        for &mutable w in others {\n"
    "            w.y += v.x\n"
    "        }\n"
    "        total += v.x\n"
    "    }\n"
    "    for &mutable u in scores {\n"
    "        u.x += 1\n"
    "        others[\"e\"] = cell{ .y = u.x }\n"
    "        others.clear()\n"
    "        total += u.x\n"
    "    }\n"
    "    lists := [\"a\": [cell{ .x = 1 }]]\n"
    "    spare := [\"b\": [cell{ .x = 2 }]]\n"
    "    for &mutable row in lists {\n"
    "        for &mutable c in row {\n"
    "            c.x += 1\n"
    "            spare[\"c\"] = [cell{ .y = c.x }]\n"
    "            total += c.x\n"
    "        }\n"
    "    }\n"
    "    if &mutable got := others[\"e\"] {\n"
    "        got.x += 1\n"
    "    } else {\n"
    "        others[\"e\"] = cell{ .y = total }\n"
    "    }\n"
    "    return total + others.length() + spare.length()\n"
    "}\n",
    // Constants read in place (006/05 R16), a shape for each of `_mutate_constant`'s: two tables of one record, whose
    // rows hold a string, read by an index and passed by `&`; and a struct with a field past CONSTANT_INLINE_BYTES,
    // which its constant holds as a node, copied whole.
    "row :: struct { name string, cost int }\n"
    "\n"
    "wide :: struct { first int, body [300]int, last row }\n"
    "\n"
    "rows_of :: function(cost int) [3]row {\n"
    "    return [row{ .name = \"a\", .cost = cost }, row{ .name = \"bc\", .cost = 2 * cost }, row{ .cost = 3 }]\n"
    "}\n"
    "\n"
    "wide_of :: function() wide {\n"
    "    made := wide{ .first = 1 }\n"
    "    made.body[7] = 5\n"
    "    made.last = row{ .name = \"wide\", .cost = 4 }\n"
    "    return made\n"
    "}\n"
    "\n"
    "ROWS :: rows_of(1)\n"
    "\n"
    "MORE :: rows_of(5)\n"
    "\n"
    "WIDE :: wide_of()\n"
    "\n"
    "cost_of :: function(&one row) int {\n"
    "    return one.cost + one.name.length()\n"
    "}\n"
    "\n"
    "main :: function() (int, bool) {\n"
    "    total := 0\n"
    "    for index in 0 ..< 3 {\n"
    "        total += cost_of(ROWS[index]) + MORE[index].cost\n"
    "    }\n"
    "    mine := WIDE\n"
    "    mine.body[total % 300] += 1\n"
    "    return total + mine.body[7] + mine.last.cost, ROWS[total % 3] == MORE[0]\n"
    "}\n",
    // An optional copied from a constant of its type, its value then bound for writing by a step (element kind 22).
    "tally :: struct { hits int }\n"
    "\n"
    "tally.hit :: mutable function(more int) {\n"
    "    this.hits += more\n"
    "}\n"
    "\n"
    "main :: function() int {\n"
    "    kept := ?tally{}\n"
    "    kept = tally{ .hits = 3 }\n"
    "    kept?.hit(2)\n"
    "    kept?.hit(5)\n"
    "    return (kept ?? tally{}).hits\n"
    "}\n",
    // AQ336 (005-10-2): an optional whose payload passes CONSTANT_INLINE_BYTES, so its constants hold it as a node (06
    // R36) and the optional's mutations aim at a presence and a value by their stored offsets; one empty, one present.
    "holder :: struct { cells [2000][0]int, n int = 4 }\n"
    "\n"
    "wrapped :: struct { maybe ?holder, n int = 2 }\n"
    "\n"
    "main :: function() (int, bool, int) {\n"
    "    first := wrapped{}\n"
    "    second := wrapped { .maybe = holder { .n = 9 } }\n"
    "    return (second.maybe ?? holder{}).n, first.maybe == none, first.n\n"
    "}\n",
    // AQ336: spans made from fields of a span's elements, a make's slot reloaded into another register than the
    // make's before the call (the optimized code's), which span kinds 1 and 2 pass over.
    "team :: struct { name string, scores []int }\n"
    "\n"
    "total :: function(&values span[int]) int {\n"
    "    sum := 0\n"
    "    for value in values {\n"
    "        sum += value\n"
    "    }\n"
    "    return sum\n"
    "}\n"
    "\n"
    "raise :: function(&mutable values span[int]) {\n"
    "    for &mutable value in values {\n"
    "        value += 1\n"
    "    }\n"
    "}\n"
    "\n"
    "best :: function(&teams span[team]) int {\n"
    "    return total(teams[1].scores) + total(teams[0].scores[1 ..< 3])\n"
    "}\n"
    "\n"
    "main :: function() (int, int, []int) {\n"
    "    teams := [team { .name = \"a\", .scores = [1, 2, 3] }, team { .name = \"b\", .scores = [10, 20] }]\n"
    "    grid := [[1, 2], [3, 4, 5]]\n"
    "    raise(&mutable teams[0].scores[0 ..< 2])\n"
    "    raise(&mutable grid[1])\n"
    "    return best(teams), total(teams[0].scores), grid[1]\n"
    "}\n",
    // AQ336: a matrix's component-wise rows, of 9 components, which vector kind 2 passes over, and a cross product,
    // whose count kind 1 leaves.
    "import math\n"
    "\n"
    "main :: function() (mat3, mat3, mat3, vec3) {\n"
    "    a := mat3(vec3(1.0, 2.0, 3.0), vec3(4.0, 5.0, 6.0), vec3(7.0, 8.0, 10.0))\n"
    "    b := mat3(vec3(1.0, 0.0, 0.0), vec3(0.0, 1.0, 0.0), vec3(0.0, 0.0, 1.0))\n"
    "    return a + b, a - b, a * 2.0, math.cross(vec3(1.0, 2.0, 3.0), vec3(4.0, 5.0, 6.0))\n"
    "}\n",
    // References into one array's elements, two and three to a call (AQ623), for an argument made another's.
    "part :: struct { value int, list []int }\n"
    "\n"
    "item :: struct { first part, second part, rest []part }\n"
    "\n"
    "both :: function(&mutable one part, &mutable other part) int {\n"
    "    one.value += 1\n"
    "    one.list.push(one.value)\n"
    "    other.list.push(other.value)\n"
    "    other.value += one.list.length()\n"
    "    return one.value * 100 + other.value\n"
    "}\n"
    "\n"
    "look :: function(&one part, &mutable other part) int {\n"
    "    other.list.push(one.value)\n"
    "    other.value += one.list.length()\n"
    "    return one.value + other.list[other.list.length() - 1]\n"
    "}\n"
    "\n"
    "three :: function(&one part, &two part, &mutable other part) int {\n"
    "    other = two\n"
    "    other.list.push(one.value)\n"
    "    return one.list.length() + two.list.length() + other.value\n"
    "}\n"
    "\n"
    "pass :: function(&mutable whole item, &mutable lone part) int {\n"
    "    total := both(&mutable whole.first, &mutable lone)\n"
    "    total += both(&mutable whole.rest[0], &mutable whole.second)\n"
    "    return total + look(whole.second, &mutable whole.rest[1])\n"
    "}\n"
    "\n"
    "main :: function() (int, int) {\n"
    "    seed := part { .value = 1, .list = [1, 2] }\n"
    "    items := [item { .first = seed, .second = seed, .rest = [seed, seed] }, item { .first = seed, .second = seed, .rest = [seed, seed] }]\n"
    "    lone := seed\n"
    "    total := both(&mutable items[0].first, &mutable items[0].second)\n"
    "    total += both(&mutable items[1].rest[0], &mutable lone)\n"
    "    total += both(&mutable items[0].first, &mutable items[0].rest[1])\n"
    "    total += look(items[0].first, &mutable items[0].second)\n"
    "    total += look(items[1].second, &mutable items[1].rest[0])\n"
    "    total += three(items[0].second, lone, &mutable items[0].first)\n"
    "    total += three(items[1].first, items[1].second, &mutable items[1].rest[1])\n"
    "    total += pass(&mutable items[1], &mutable lone)\n"
    "    return total, items[0].rest[1].list.length() + items[1].rest[0].value\n"
    "}\n",
};

// `spread(seed, n)`: 70 int64 values made first and summed last, live through a loop of `n` trips and then two calls,
// so its frame passes the first 64 registers, the dataflow's first word of bits, and the block between the calls, which
// each end a block, is the only way to the sum and writes none of them: what reaches the sum past r63 is what that
// block carries on as it entered.
static bool _write_spread(core::string_builder_t *out)
{
    bool written = core::append(out, core::text("bump :: function(x int64) int64 {\n    return wrapping_add(x, 1)\n}\n\nspread :: function(seed int64, n int) int64 {\n"));
    for (uint32_t index = 0; index < 70 && written; index++)
    {
        written = core::append(out, core::text("    v")) && core::append_unsigned(out, index) && core::append(out, core::text(" := seed + ")) && core::append_unsigned(out, index) && core::append(out, core::text("\n"));
    }
    written = written && core::append(out, core::text("    total := seed\n    for _index in 0 ..< n {\n        total = wrapping_add(total, v0)\n    }\n    total = bump(total)\n    total = bump(total)\n"));
    for (uint32_t index = 0; index < 70 && written; index++)
    {
        written = core::append(out, core::text("    total += v")) && core::append_unsigned(out, index) && core::append(out, core::text("\n"));
    }
    return written && core::append(out, core::text("    return total\n}\n\nmain :: function() int64 {\n    return spread(5, 3)\n}\n"));
}

// `texts`, each one file's whole program, added to `specification` as examples of their own, after its own; false
// when the allocator refused.
static bool _add_own(spec::specification_t *specification, const core::string_view_t *texts, uint32_t count)
{
    bool kept = true;
    for (uint32_t index = 0; index < count && kept; index++)
    {
        uint32_t example = specification->examples.count;
        kept = core::push(&specification->files, spec::example_file_t{.example = example, .path = core::text("main.pyco"), .text = texts[index], .offset = 0}) &&
               core::push(&specification->examples, spec::example_t{.fence = 0, .bytes = false, .anchor = core::text("the fuzz's own"), .text = texts[index], .hash = 0, .first_file = specification->files.count - 1, .file_count = 1, .first_tag = 0, .tag_count = 0, .first_line_start = 0, .line_start_count = 0});
    }
    return kept;
}

// What the corpus holds of what the mutations target, so a target it lacks shows at a glance (R23).
static void _print_census(const core::array_t<_corpus_block_t> *blocks)
{
    uint64_t traps = 0;
    uint64_t loads = 0;
    uint64_t switches = 0;
    uint64_t calls = 0;
    uint64_t short_branches = 0;
    uint64_t entries = 0;
    uint64_t modes[bytecode::PARAMETER_MODE_COUNT] = {};
    // The debug info's bytes (plans/003 09 R15): its entries, the functions' name positions and the paths, of the
    // blocks' bytes.
    uint64_t block_bytes = 0;
    uint64_t entry_bytes = 0;
    uint64_t name_position_bytes = 0;
    uint64_t path_bytes = 0;
    for (uint32_t index = 0; index < blocks->count; index++)
    {
        const bytecode::program_t *program = bytecode::program(&blocks->data[index].program);
        const bytecode::_header_t *header = reinterpret_cast<const bytecode::_header_t *>(program->block);
        block_bytes += program->size;
        entry_bytes += header->sections[static_cast<uint32_t>(bytecode::_section_t::debug)].size;
        path_bytes += header->sections[static_cast<uint32_t>(bytecode::_section_t::paths)].size;
        name_position_bytes += (header->flags & bytecode::_HAS_DEBUG) != 0 ? uint64_t(bytecode::function_count(program)) * sizeof(bytecode::debug_position_t) : 0;
        for (uint32_t function = 0; function < bytecode::function_count(program); function++)
        {
            bytecode::function_t chosen = bytecode::function(program, function);
            entries += chosen.entries.count;
            for (uint32_t parameter = 0; parameter < chosen.modes.count; parameter++)
            {
                modes[static_cast<uint32_t>(chosen.modes.data[parameter])]++;
            }
            instruction_t instruction = {};
            uint32_t words = 0;
            for (uint32_t at = 0; at < chosen.code.count && bytecode::decode(chosen.code.data, chosen.code.count, at, &instruction, &words); at += words)
            {
                format_t format = bytecode::opcode_info(instruction.opcode).format;
                traps += format == format_t::trap ? 1 : 0;
                loads += _is_load(format) ? 1 : 0;
                switches += format == format_t::switch_table ? 1 : 0;
                calls += format == format_t::call ? 1 : 0;
                short_branches += format == format_t::branch_short ? 1 : 0;
            }
        }
    }
    printf("pyco-script-spec-tests: the bytecode fuzz's corpus: %u blocks: %llu traps, %llu loads, %llu switches, %llu calls, %llu short branches, %llu debug entries, parameters %llu by value, %llu &, %llu &mutable\n", blocks->count,
           static_cast<unsigned long long>(traps), static_cast<unsigned long long>(loads), static_cast<unsigned long long>(switches), static_cast<unsigned long long>(calls), static_cast<unsigned long long>(short_branches),
           static_cast<unsigned long long>(entries), static_cast<unsigned long long>(modes[0]), static_cast<unsigned long long>(modes[1]), static_cast<unsigned long long>(modes[2]));
    printf("pyco-script-spec-tests: the bytecode fuzz's corpus: %llu bytes of blocks, the debug info's %llu in entries, %llu in name positions, %llu in paths\n", static_cast<unsigned long long>(block_bytes), static_cast<unsigned long long>(entry_bytes),
           static_cast<unsigned long long>(name_position_bytes), static_cast<unsigned long long>(path_bytes));
}

// The corpus: each example that compiles, its bytecode at O0 as the spec's run made it, and at the optimized level,
// generated again from the IR the run optimized in place, with its plain forms, as a host gets it (AQ286). False when
// an allocator refused.
// With `drawn` more than 0, a third of the first `drawn` examples, chosen by the run's seed, are compiled with a layout
// drawn for each struct (differential/drawn_layouts.h), so mutants of declared layouts, their constants and the rows
// that read them are met beside the plain ones.
static bool _gather(test::context_t *context, const spec::specification_t *specification, uint32_t drawn, core::array_t<_corpus_block_t> *blocks)
{
    bool kept = true;
    uint32_t declared = 0;
    for (uint32_t example = 0; example < specification->examples.count && kept; example++)
    {
        uint64_t draw_seed = core::mix64(test::seed(context) ^ core::mix64(example));
        differential::layout_draw_t draw = {.seed = draw_seed, .left = {.allocator = context->allocator}, .drawn = 0, .raised = 0, .plain = 0};
        spec::compiled_t compiled = {.allocator = context->allocator};
        compiled.layouts = example < drawn && draw_seed % 3 == 0 ? differential::drawn_layouts(&draw) : semantic::layout_giver_t{};
        kept = spec::compile(specification, example, &compiled);
        if (kept && bytecode::program(&compiled.bytecode)->block != nullptr && compiled.internal.bytes.count == 0)
        {
            declared += draw.drawn + draw.plain > 0 ? 1 : 0;
            kept = core::push(blocks, _corpus_block_t{.example = example, .optimized = false, .program = compiled.bytecode});
            compiled.bytecode = {};
            diagnostics::list_t list = {.allocator = context->allocator};
            core::string_builder_t message = {.bytes = {.allocator = context->allocator}};
            bytecode::verified_program_t optimized = {};
            if (kept && codegen::generate(context->allocator, &compiled.ir, &compiled.registry, &list, &optimized, &message,
                                                 {.debug = true, .function_words_maximum = 0, .program_bytes_maximum = 0, .map_seed = 0, .unoptimized = {.data = compiled.plain.data, .count = compiled.plain_count == compiled.ir.functions.count ? compiled.plain_count : 0}}) == codegen::generated_t::generated)
            {
                kept = core::push(blocks, _corpus_block_t{.example = example, .optimized = true, .program = optimized});
                optimized = {};
            }
            bytecode::destroy(&optimized);
            core::destroy(&message.bytes);
            diagnostics::destroy(&list);
        }
        spec::destroy(&compiled);
        differential::destroy(&draw);
    }
    if (drawn > 0)
    {
        printf("pyco-script-spec-tests: %u of the corpus's programs hold a struct of a drawn layout\n", declared);
    }
    return kept;
}

// What the API reads of an accepted program and its run (plans/003 10 R11), through the readers it reads with: each
// function's name and its parameters' modes, as `find` does, and a trapping run's position and its file's path, as
// `trap_frame` does, so a verifier weakened on the modes' or the positions' rules lets a mutant through to a read
// past the block, which ASan sees. The sum keeps every byte read.
static uint64_t _read_as_the_api_does(const bytecode::program_t *program, const evaluator::outcome_t *outcome)
{
    uint64_t read = 0;
    for (uint32_t function = 0; function < bytecode::function_count(program); function++)
    {
        bytecode::function_t shown = bytecode::function(program, function);
        for (uint32_t parameter = 0; parameter < shown.parameters.count; parameter++)
        {
            read += static_cast<uint64_t>(shown.modes.data[parameter]);
        }
        for (uint32_t at = 0; at < shown.name.length; at++)
        {
            read += static_cast<uint8_t>(shown.name.data[at]);
        }
    }
    bytecode::debug_position_t at = {};
    if (outcome->trap != bytecode::trap_t::none && bytecode::debug_position(program, outcome->function, outcome->offset, &at))
    {
        core::string_view_t path = bytecode::debug_path(program, at.file);
        for (uint32_t index = 0; index < path.length; index++)
        {
            read += static_cast<uint8_t>(path.data[index]);
        }
        read += at.line + at.column + at.end_line + at.end_column;
    }
    return read;
}

// Whether a mutant that keeps its program valid computes what its unmutated block computes (BF3's oracle), `function`
// run on both with `arguments`: given twice the original's budget, as a duplicated call may take twice the steps, the
// mutant ends as the original did, with the same trap or the same results. An original that ran out of its budget
// says nothing of what it computes, and holds the mutant to nothing (`*held` false). Both runs make their bytes on
// `work`'s evaluator side, the input's (AQ200). False when the allocator refused.
static bool _computes_alike(const allocator_t *allocator, const bytecode::program_t *original, const bytecode::program_t *mutant, uint32_t function, core::view_t<const uint64_t> arguments, const evaluator::limits_t &limits, const host_caller::caller_t *original_host,
                            differential::input_work_t *work, bool *held, bool *alike)
{
    // Each run under the cap (N16, AQ161) and the input's work (AQ200); either one they end says nothing of what it
    // computes.
    differential::work_allocator_t working = {.parent = allocator, .work = &work->evaluator, .view = {}};
    core::tracking_allocator_t first = {.parent = differential::working(&working), .limit_bytes = differential::RUN_BYTES_MOST};
    core::tracking_allocator_t second = {.parent = differential::working(&working), .limit_bytes = differential::RUN_BYTES_MOST};
    evaluator::outcome_t expected = {.allocator = allocator};
    evaluator::outcome_t outcome = {.allocator = allocator};
    evaluator::limits_t counted = limits;
    counted.host = original_host;
    counted.unpaid = &work->evaluator_unpaid.made;
    counted.unpaid_limit = work->evaluator_unpaid.limit;
    evaluator::ran_t ran = differential::run_evaluator(&first, original, function, arguments, counted, &expected, evaluator::mode_t::trusting);
    bool capped = (ran == evaluator::ran_t::refused && (core::past_limit(&first) > 0 || work->evaluator.refused)) || ran == evaluator::ran_t::unpaid;
    bool kept = ran == evaluator::ran_t::ran || capped;
    *held = ran == evaluator::ran_t::ran && expected.trap != bytecode::trap_t::budget_exhausted;
    *alike = true;
    if (*held)
    {
        const evaluator::limits_t doubled = {.recursion_limit = limits.recursion_limit, .step_budget = 2 * limits.step_budget, .unpaid = &work->evaluator_unpaid.made, .unpaid_limit = work->evaluator_unpaid.limit, .host = limits.host};
        ran = differential::run_evaluator(&second, mutant, function, arguments, doubled, &outcome, evaluator::mode_t::trusting);
        capped = (ran == evaluator::ran_t::refused && (core::past_limit(&second) > 0 || work->evaluator.refused)) || ran == evaluator::ran_t::unpaid;
        kept = ran == evaluator::ran_t::ran || capped;
        *held = !capped;
        *alike = capped || (kept && outcome.trap == expected.trap && (expected.trap != bytecode::trap_t::none || outcome.results.count == expected.results.count));
        for (uint32_t index = 0; index < expected.results.count && *alike && !capped && expected.trap == bytecode::trap_t::none; index++)
        {
            *alike = outcome.results.data[index] == expected.results.data[index] && outcome.types.data[index] == expected.types.data[index];
        }
    }
    evaluator::destroy(&outcome);
    evaluator::destroy(&expected);
    core::destroy(&second);
    core::destroy(&first);
    return kept;
}

// What the runs of accepted mutants came to, for the fuzz's lines.
struct _tally_t
{
    uint64_t runs;
    uint64_t vm_runs;
    uint64_t api_reads;  // R11's reads, summed so none is skipped
    uint64_t held;       // the runs of mutants that keep a program valid held to the original's, which ended within its budget
    uint64_t unheld;     // and those whose original ran out of it
    uint32_t traps_read; // the trapping runs whose position and path were read
    uint64_t capped;      // the runs the cap ended (N16, AQ161), passed over
    uint64_t work_capped; // the runs the input's work ended (AQ200), passed over
    uint64_t unpaid;      // the runs the input's unpaid work ended (AQ201), passed over
    // The functions taking a span, which no host calls until M5 (005/07 R28), or a function value or captures, which
    // no host can give (006/01 R6, AQ384), passed over.
    uint64_t unhosted_entries;
    uint64_t host_calls; // the calls of a host's functions the evaluator made (007/02)
};

// Whether a function takes what no host gives: a span (005/07 R23, R28), whose address and length a host gives at
// M5's entry alone, so until then no run starts at one, and its spans are its callers'; a function value, made by a
// frame alone; or captures, which a call through a value passes (006/01 R1, R6, AQ384).
static bool _takes_no_host_value(const bytecode::program_t *program, const bytecode::function_t &running)
{
    for (uint32_t index = 0; index < running.slots.count; index++)
    {
        const bytecode::slot_t &slot = running.slots.data[index];
        bytecode::record_kind_t kind = bytecode::record(program, slot.record).kind;
        if (slot.kind == bytecode::slot_kind_t::captures || (slot.kind == bytecode::slot_kind_t::parameter && (kind == bytecode::record_kind_t::span || kind == bytecode::record_kind_t::function)))
        {
            return true;
        }
    }
    return false;
}

// An accepted mutant's runs, which the fuzz and the block target share (plans/003 10 R18): each function, its
// arguments canonical bits of their types, run in the evaluator's trusting mode, where a broken assumption is the
// verifier's gap, read as the API reads it (R11), and run on the VM, held to the evaluator's run (09 R8). With
// `original`, the mutant keeps the program valid and must also compute what `original` computes (BF3's oracle). What
// went wrong, or null.
// The areas a function's address parameters take (plans/005-data 01 R10): each a zeroed struct of its slot's record,
// aligned to 8, in one block from `allocator`, its address the argument, as the VM's entry asks; the evaluator gives
// itself its own. `*block` and `*size` are the block to free; false when the allocator refused.
static bool _struct_areas(const allocator_t *allocator, const bytecode::verified_program_t *verified_program, const bytecode::function_t &running, uint64_t *arguments, uint8_t **block, uint64_t *size)
{
    uint32_t parameters = 0;
    for (uint32_t index = 0; index < running.slots.count; index++)
    {
        parameters += running.slots.data[index].kind == bytecode::slot_kind_t::parameter ? 1 : 0;
    }
    // Each address's record, by its slot: the struct parameters' first, then the results'.
    uint32_t records[bytecode::PARAMETERS_MAXIMUM] = {};
    uint64_t offsets[bytecode::PARAMETERS_MAXIMUM] = {};
    uint64_t total = 0;
    uint32_t ordinal = 0;
    for (uint32_t parameter = 0; parameter < running.parameters.count; parameter++)
    {
        if (running.parameters.data[parameter] != bytecode::type_t::address)
        {
            continue;
        }
        bytecode::slot_kind_t kind = ordinal < parameters ? bytecode::slot_kind_t::parameter : bytecode::slot_kind_t::result;
        uint32_t place = ordinal < parameters ? ordinal : ordinal - parameters;
        ordinal++;
        for (uint32_t index = 0; index < running.slots.count; index++)
        {
            if (running.slots.data[index].kind == kind && running.slots.data[index].place == place)
            {
                records[parameter] = running.slots.data[index].record;
            }
        }
        offsets[parameter] = total;
        total = bytecode::place_aligned(total + bytecode::record_layout(verified_program, records[parameter]).size);
    }
    *block = nullptr;
    *size = total;
    if (total == 0)
    {
        return true;
    }
    *block = static_cast<uint8_t *>(core::allocate(allocator, total, bytecode::PLACE_ALIGNMENT));
    if (*block == nullptr)
    {
        return false;
    }
    memset(*block, 0, total);
    for (uint32_t parameter = 0; parameter < running.parameters.count; parameter++)
    {
        if (running.parameters.data[parameter] == bytecode::type_t::address)
        {
            arguments[parameter] = reinterpret_cast<uint64_t>(*block + offsets[parameter]);
        }
    }
    return true;
}

// The runs an accepted block's function ended at its budget, which the block target's cost calibration counts
// (AQ178), and the block target's WORK, BLOCK_WORK unless the calibration sets another (AQ177).
static uint64_t _budget_runs = 0;
static uint64_t _block_work = BLOCK_WORK;

uint64_t block_step_budget(size_t bytes, uint64_t work)
{
    uint64_t budget = bytes == 0 ? BLOCK_MOST_STEPS : work / bytes;
    return budget < BLOCK_FLOOR_STEPS ? BLOCK_FLOOR_STEPS : (budget > BLOCK_MOST_STEPS ? BLOCK_MOST_STEPS : budget);
}

void set_block_work(uint64_t work)
{
    _block_work = work;
}

uint64_t block_work()
{
    return _block_work;
}

static const char *_run_accepted(const allocator_t *allocator, bytecode::verified_program_t *verified_program, bytecode::verified_program_t *original, uint64_t step_budget, test::random_t *random, _tally_t *tally, core::string_builder_t *difference)
{
    const char *what = nullptr;
    const bytecode::program_t *mutant = bytecode::program(verified_program);
    // Its host's functions, each answered by something drawn, right two times in three, the same whichever engine calls
    // and whether the mutant or its original does (plans/007-boundary 02).
    bool hosted = bytecode::host_function_count(mutant) > 0;
    const differential::drawn_host_t drawn = {.seed = hosted ? test::next(random) : 0, .wrong_values = 4, .broken_calls = 16};
    differential::host_bridge_t bridges[2] = {};
    bool bridged[2] = {};
    for (uint32_t side = 0; side < 2 && hosted; side++)
    {
        bytecode::verified_program_t *called = side == 0 ? verified_program : original;
        if (called != nullptr)
        {
            differential::give_drawn_host(called, &drawn);
            bridged[side] = differential::make_bridge(allocator, called, &bridges[side]);
            what = bridged[side] ? what : "a bridge to an accepted mutant's host was refused";
        }
    }
    const host_caller::caller_t *callers[2] = {bridged[0] ? &bridges[0].caller : nullptr, bridged[1] ? &bridges[1].caller : nullptr};
    // The input's work (AQ200): every function's runs, on each side, make their bytes on one count.
    differential::input_work_t work = differential::input_work();
    differential::work_allocator_t evaluator_work = {.parent = allocator, .work = &work.evaluator, .view = {}};
    for (uint32_t function = 0; function < bytecode::function_count(mutant) && what == nullptr; function++)
    {
        bytecode::function_t running = bytecode::function(mutant, function);
        if (_takes_no_host_value(mutant, running))
        {
            tally->unhosted_entries++;
            continue;
        }
        uint64_t arguments[bytecode::PARAMETERS_MAXIMUM] = {};
        for (uint32_t parameter = 0; parameter < running.parameters.count; parameter++)
        {
            arguments[parameter] = _canonical(running.parameters.data[parameter], random);
        }
        uint8_t *areas = nullptr;
        uint64_t areas_size = 0;
        if (!_struct_areas(allocator, verified_program, running, arguments, &areas, &areas_size))
        {
            what = "an accepted mutant's struct areas were refused";
            break;
        }
        core::tracking_allocator_t evaluated = {.parent = differential::working(&evaluator_work), .limit_bytes = differential::RUN_BYTES_MOST};
        evaluator::outcome_t outcome = {.allocator = allocator};
        const evaluator::limits_t limits = {.recursion_limit = 16, .step_budget = step_budget, .unpaid = nullptr, .unpaid_limit = 0, .host = callers[0]};
        // AQ201: the evaluator's run counts its rows' unpaid work on the input's count; the VM, run only after it.
        const evaluator::limits_t counted = {.recursion_limit = 16, .step_budget = step_budget, .unpaid = &work.evaluator_unpaid.made, .unpaid_limit = work.evaluator_unpaid.limit, .host = callers[0]};
        uint64_t evaluator_before = work.evaluator.made;
        evaluator::ran_t ran = differential::run_evaluator(&evaluated, mutant, function, {arguments, running.parameters.count}, counted, &outcome, evaluator::mode_t::trusting);
        uint64_t evaluator_made = work.evaluator.made - evaluator_before; // the run's own, for AQ293's judgement
        tally->runs++;
        if (ran == evaluator::ran_t::refused && core::past_limit(&evaluated) > 0)
        {
            tally->capped++; // the cap's end, passed over (AQ161)
        }
        else if (ran == evaluator::ran_t::refused && work.evaluator.refused)
        {
            tally->work_capped++; // the input's work spent, passed over (AQ200)
        }
        else if (ran == evaluator::ran_t::unpaid)
        {
            tally->unpaid++; // the input's unpaid work spent, passed over (AQ201)
        }
        else if (ran == evaluator::ran_t::gap)
        {
            core::string_view_t broken = evaluator::assumption_name(outcome.broken);
            printf("the verifier's gap: function %u broke %.*s\n", function, static_cast<int>(broken.length), broken.data);
            what = "an accepted mutant broke an assumption";
        }
        else if (ran != evaluator::ran_t::ran)
        {
            what = "an accepted mutant's run was refused";
        }
        else
        {
            tally->api_reads += _read_as_the_api_does(mutant, &outcome);
            tally->traps_read += outcome.trap != bytecode::trap_t::none ? 1 : 0;
            _budget_runs += outcome.trap == bytecode::trap_t::budget_exhausted ? 1 : 0;
            differential::compared_t compared = differential::vm_alike(allocator, verified_program, function, {arguments, running.parameters.count}, limits, &outcome, core::peak_bytes(&evaluated), difference, &work, evaluator_made);
            tally->vm_runs++;
            if (compared == differential::compared_t::capped)
            {
                tally->capped++; // the cap's end, passed over (AQ161)
            }
            else if (compared == differential::compared_t::work_capped)
            {
                tally->work_capped++; // the input's work spent, passed over (AQ200)
            }
            else if (compared == differential::compared_t::refused)
            {
                what = "an accepted mutant's VM run was refused";
            }
            else if (compared != differential::compared_t::alike)
            {
                printf("the VM's run of function %u: %.*s\n", function, static_cast<int>(difference->bytes.count), difference->bytes.data);
                what = "an accepted mutant ran on the VM unlike the evaluator";
            }
            else if (original != nullptr)
            {
                bool compared_to = false;
                bool alike = false;
                if (!_computes_alike(allocator, bytecode::program(original), mutant, function, {arguments, running.parameters.count}, limits, callers[1], &work, &compared_to, &alike))
                {
                    what = "a run held to the original's was refused";
                }
                else if (!alike)
                {
                    printf("function %u computes otherwise than its unmutated block\n", function);
                    what = "a mutant that keeps the program valid computes otherwise";
                }
                tally->held += compared_to ? 1 : 0;
                tally->unheld += compared_to ? 0 : 1;
            }
        }
        evaluator::destroy(&outcome);
        core::destroy(&evaluated);
        if (areas != nullptr)
        {
            core::free(allocator, areas, areas_size, bytecode::PLACE_ALIGNMENT);
        }
    }
    for (uint32_t side = 0; side < 2; side++)
    {
        if (bridged[side])
        {
            tally->host_calls += bridges[side].calls;
            differential::destroy(&bridges[side]);
        }
    }
    return what;
}

// The fuzz's corpus, which the block target's seeds are too: docs/language's examples and the fuzz's own programs,
// `spread`'s among them, each that compiles at O0 and optimized (_gather), each of the fuzz's own at both levels, which
// the context checks. False when the docs can't be read or an allocator refused.
// A corpus block that is no example's: the bytecode suite's hand-built struct program (plans/005-data 01 R20), a seed
// since 01-2, before codegen compiled structs, and the hand-built programs at the memory rules' edges below, each with
// and without debug info.
constexpr uint32_t _STRUCT_SEED = UINT32_MAX;

// Programs at the edge of a rule no other seed's mutant is one step from (AQ71), each accepted as it is:
// - records nested exactly 64 deep, and a record of sixteen fields each 63 deep, so a field's type nudged up by one
//   nests it 65 (record_depth);
// - records doubling from one byte to 2^30, and one holding a record of each size, 2^31 - 1 bytes, so any field grown
//   reaches 2^31 (record_size); no slot is of either, so nothing is laid out in a frame;
// - two struct results, each written whole just before the return, so a write moved to the other result, or lost,
//   leaves one unwritten (result_unwritten);
// - a call passing a whole point as a result's address, a pair's point's reference in the register below its window,
//   so the window moved down one passes a field target (field_result);
// - SLOTS_MAXIMUM - 1 slots, a duo {point, size} and points, and one field target, the duo's point, made twice, so the
//   second's offset moved to 8 makes a target of the size past the cap (reference_targets): a target is a slot and a
//   record, so a second point of one slot would be the first's.
constexpr uint32_t _WIDE_DEPTH_FIELDS = 16;
constexpr uint32_t _DOUBLINGS = 31;
static uint32_t _deep_fields[bytecode::RECORD_DEPTH_MAXIMUM + _WIDE_DEPTH_FIELDS];
static hand_record_t _deep_records[bytecode::RECORD_DEPTH_MAXIMUM + 1];
static uint32_t _doubling_fields[2 * _DOUBLINGS + _DOUBLINGS];
static hand_record_t _doubling_records[_DOUBLINGS + 1];
static const instruction_t _RETURNING[] = {{.opcode = bytecode::opcode_t::return_values, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0}};
static const hand_function_t _LONE = {.name = "lone", .parameters = {}, .results = {}, .write_back_count = 0, .frame_size = 0, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {_RETURNING, 1}, .name_range = {}, .modes = {}, .slots = {}, .memory_size = 0};
static const uint32_t _POINT_FIELDS[] = {static_cast<uint32_t>(bytecode::type_t::int32), static_cast<uint32_t>(bytecode::type_t::int32)};
static const hand_record_t _POINT[] = {{{_POINT_FIELDS, 2}}};
static const bytecode::type_t _TWO_ADDRESSES[] = {bytecode::type_t::address, bytecode::type_t::address};
static const bytecode::parameter_mode_t _BY_VALUE[] = {bytecode::parameter_mode_t::value, bytecode::parameter_mode_t::value};
static const bytecode::slot_t _TWO_RESULTS[] = {{bytecode::slot_kind_t::result, 0, 0}, {bytecode::slot_kind_t::result, 0, 1}};
static const instruction_t _BOTH_ZEROED[] = {{.opcode = bytecode::opcode_t::zero, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0}, {.opcode = bytecode::opcode_t::zero, .a = 1, .b = 0, .c = 0, .d = 0, .word = 0},
                                             {.opcode = bytecode::opcode_t::return_values, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0}};
static const hand_function_t _RESULTS = {.name = "results", .parameters = {_TWO_ADDRESSES, 2}, .results = {}, .write_back_count = 0, .frame_size = 2, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {_BOTH_ZEROED, 3}, .name_range = {}, .modes = {_BY_VALUE, 2}, .slots = {_TWO_RESULTS, 2}, .memory_size = 0};

// Point, pair {point, float64, bool} and duo {point, size {int32, int32, int32}}, for the field targets' edges.
static const uint32_t _PAIR_FIELDS[] = {bytecode::RECORD_BASE + 0, static_cast<uint32_t>(bytecode::type_t::float64), static_cast<uint32_t>(bytecode::type_t::boolean)};
static const uint32_t _SIZE_FIELDS[] = {static_cast<uint32_t>(bytecode::type_t::int32), static_cast<uint32_t>(bytecode::type_t::int32), static_cast<uint32_t>(bytecode::type_t::int32)};
static const uint32_t _DUO_FIELDS[] = {bytecode::RECORD_BASE + 0, bytecode::RECORD_BASE + 2};
static const hand_record_t _FIELD_RECORDS[] = {{{_POINT_FIELDS, 2}}, {{_PAIR_FIELDS, 3}}, {{_SIZE_FIELDS, 3}}, {{_DUO_FIELDS, 2}}};
static const bytecode::type_t _ONE_ADDRESS[] = {bytecode::type_t::address};
static const bytecode::slot_t _ONE_RESULT[] = {{bytecode::slot_kind_t::result, 0, 0}};
static const instruction_t _MADE[] = {{.opcode = bytecode::opcode_t::zero, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0}, {.opcode = bytecode::opcode_t::return_values, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0}};
static const bytecode::slot_t _PAIR_AND_POINT[] = {{bytecode::slot_kind_t::memory, 1, 0}, {bytecode::slot_kind_t::memory, 0, 24}};
static const instruction_t _WHOLE_FOR_A_RESULT[] = {
    {.opcode = bytecode::opcode_t::address_of, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0},  {.opcode = bytecode::opcode_t::zero, .a = 0, .b = 0, .c = 0, .d = 0, .word = 1u << 8},
    {.opcode = bytecode::opcode_t::address_field, .a = 1, .b = 0, .c = 0, .d = 0, .word = 0}, {.opcode = bytecode::opcode_t::address_of, .a = 2, .b = 0, .c = 0, .d = 0, .word = 24},
    {.opcode = bytecode::opcode_t::call, .a = 2, .b = 1, .c = 0, .d = 0, .word = 0},          {.opcode = bytecode::opcode_t::zero, .a = 1, .b = 0, .c = 0, .d = 0, .word = 0},
    {.opcode = bytecode::opcode_t::return_values, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0},
};
static const hand_function_t _MAKER[] = {
    {.name = "made", .parameters = {_ONE_ADDRESS, 1}, .results = {}, .write_back_count = 0, .frame_size = 1, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {_MADE, 2}, .name_range = {}, .modes = {}, .slots = {_ONE_RESULT, 1},
     .memory_size = 0},
    {.name = "maker", .parameters = {}, .results = {}, .write_back_count = 0, .frame_size = 3, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {_WHOLE_FOR_A_RESULT, 7}, .name_range = {}, .modes = {},
     .slots = {_PAIR_AND_POINT, 2}, .memory_size = 32},
};
static const instruction_t _ONE_TARGET_TWICE[] = {
    {.opcode = bytecode::opcode_t::address_of, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0},  {.opcode = bytecode::opcode_t::zero, .a = 0, .b = 0, .c = 0, .d = 0, .word = 3u << 8},
    {.opcode = bytecode::opcode_t::address_field, .a = 1, .b = 0, .c = 0, .d = 0, .word = 0}, {.opcode = bytecode::opcode_t::address_field, .a = 2, .b = 0, .c = 0, .d = 0, .word = 0},
    {.opcode = bytecode::opcode_t::zero, .a = 1, .b = 0, .c = 0, .d = 0, .word = 0},          {.opcode = bytecode::opcode_t::zero, .a = 2, .b = 0, .c = 0, .d = 0, .word = 0},
    {.opcode = bytecode::opcode_t::return_values, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0},
};
static bytecode::slot_t _capped_slots[bytecode::SLOTS_MAXIMUM - 1];

static bool _add_seed(core::array_t<_corpus_block_t> *blocks, const hand_function_t *functions, uint32_t count, const hand_memory_t *memory)
{
    for (uint32_t debug = 0; debug < 2; debug++)
    {
        bytecode::program_t built = {};
        bytecode::verified_program_t verified = {};
        bytecode::rejection_t rejection = {};
        if (!build_unverified(HEAP, functions, count, debug == 1, &built, memory) || bytecode::verify(HEAP, &built, &rejection, &verified) != bytecode::verified_t::accepted)
        {
            bytecode::destroy(&built);
            return false;
        }
        if (!core::push(blocks, _corpus_block_t{.example = _STRUCT_SEED, .optimized = debug == 1, .program = verified}))
        {
            bytecode::destroy(&verified);
            return false;
        }
    }
    return true;
}

static bool _add_struct_seeds(core::array_t<_corpus_block_t> *blocks)
{
    // The deep records: record 0 an int32, each next the one before, the last of the 64 nested 64 deep; then the wide
    // one, each field the 63rd.
    for (uint32_t index = 0; index < bytecode::RECORD_DEPTH_MAXIMUM; index++)
    {
        _deep_fields[index] = index == 0 ? static_cast<uint32_t>(bytecode::type_t::int32) : bytecode::RECORD_BASE + index - 1;
        _deep_records[index] = {{_deep_fields + index, 1}};
    }
    for (uint32_t field = 0; field < _WIDE_DEPTH_FIELDS; field++)
    {
        _deep_fields[bytecode::RECORD_DEPTH_MAXIMUM + field] = bytecode::RECORD_BASE + bytecode::RECORD_DEPTH_MAXIMUM - 2;
    }
    _deep_records[bytecode::RECORD_DEPTH_MAXIMUM] = {{_deep_fields + bytecode::RECORD_DEPTH_MAXIMUM, _WIDE_DEPTH_FIELDS}};
    const hand_memory_t deep = {{_deep_records, bytecode::RECORD_DEPTH_MAXIMUM + 1}, {}};
    // The doubling records: record 0 a uint8, record k two of record k - 1, 2^k bytes; then one of each, the largest
    // first, 2^31 - 1 bytes, aligned to 1.
    for (uint32_t index = 0; index < _DOUBLINGS; index++)
    {
        uint32_t held = index == 0 ? static_cast<uint32_t>(bytecode::type_t::uint8) : bytecode::RECORD_BASE + index - 1;
        _doubling_fields[2 * index] = held;
        _doubling_fields[2 * index + 1] = held;
        _doubling_records[index] = {{_doubling_fields + 2 * index, index == 0 ? 1u : 2u}};
        _doubling_fields[2 * _DOUBLINGS + index] = bytecode::RECORD_BASE + _DOUBLINGS - 1 - index;
    }
    _doubling_records[_DOUBLINGS] = {{_doubling_fields + 2 * _DOUBLINGS, _DOUBLINGS}};
    const hand_memory_t doubling = {{_doubling_records, _DOUBLINGS + 1}, {}};
    const hand_memory_t point = {{_POINT, 1}, {}};
    // The field targets' edges: a duo at 0, 20 bytes, then points, SLOTS_MAXIMUM - 1 slots in all.
    const hand_memory_t fields = {{_FIELD_RECORDS, 4}, {}};
    _capped_slots[0] = {bytecode::slot_kind_t::memory, 3, 0};
    for (uint32_t slot = 1; slot < bytecode::SLOTS_MAXIMUM - 1; slot++)
    {
        _capped_slots[slot] = {bytecode::slot_kind_t::memory, 0, 20 + 8 * (slot - 1)};
    }
    const hand_function_t capped = {.name = "capped", .parameters = {}, .results = {}, .write_back_count = 0, .frame_size = 3, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {_ONE_TARGET_TWICE, 7}, .name_range = {},
                                    .modes = {}, .slots = {_capped_slots, bytecode::SLOTS_MAXIMUM - 1}, .memory_size = 20 + 8 * (bytecode::SLOTS_MAXIMUM - 2)};
    return _add_seed(blocks, STRUCT_FUNCTIONS, 2, &STRUCT_MEMORY) && _add_seed(blocks, &_LONE, 1, &deep) && _add_seed(blocks, &_LONE, 1, &doubling) && _add_seed(blocks, &_RESULTS, 1, &point) &&
           _add_seed(blocks, _MAKER, 2, &fields) && _add_seed(blocks, &capped, 1, &fields) && _add_seed(blocks, ENUM_FUNCTIONS, 1, &ENUM_MEMORY) && _add_seed(blocks, OPTIONAL_FUNCTIONS, 1, &OPTIONAL_MEMORY) &&
           _add_seed(blocks, STRING_FUNCTIONS, 2, &STRING_MEMORY) && _add_seed(blocks, TEXT_FUNCTIONS, 1, &TEXT_MEMORY) && _add_seed(blocks, ARRAY_FUNCTIONS, 1, &ARRAY_MEMORY) &&
           _add_seed(blocks, ARRAY_BOUNDS_FUNCTIONS, 1, &ARRAY_MEMORY) && _add_seed(blocks, FIXED_PINNED_FUNCTIONS, 1, &FIXED_PINNED_MEMORY) &&
           _add_seed(blocks, CASE_PINNED_FUNCTIONS, 1, &CASE_PINNED_MEMORY) && _add_seed(blocks, FUNCTION_FUNCTIONS, 4, &FUNCTION_MEMORY) && _add_seed(blocks, SORT_BY_FUNCTIONS, 1, &SORT_BY_MEMORY) && _add_seed(blocks, WALKED_FUNCTIONS, 3, &WALKED_MEMORY) &&
           _add_seed(blocks, INTERFACE_FUNCTIONS, 5, &INTERFACE_MEMORY) && _add_seed(blocks, HOST_FUNCTIONS, 1, &HOST_MEMORY) &&
           _add_seed(blocks, HOST_CALL_FUNCTIONS, 1, &HOST_CALL_MEMORY);
}

// `--corpus=<directory>` (005/11 R7), or none.
static const char *_corpus_directory = nullptr;

void set_corpus_directory(const char *directory)
{
    _corpus_directory = directory;
}

// The corpus directory's programs (R7): every `*.md` file there read whole into `text`, then each ```pyco block's
// lines, its fence lines left out, a program of its own in `programs`, a view into `text`. False when the directory or
// a file can't be read, or an allocator refused.
static bool _directory_programs(test::context_t *context, const char *directory, core::array_t<char> *text, core::array_t<core::string_view_t> *programs, uint32_t *chapters)
{
    test::file_names_t names = {};
    if (!test::list_files(context->allocator, directory, ".md", &names))
    {
        return false;
    }
    bool kept = true;
    const char *name = names.bytes;
    for (uint32_t file = 0; file < names.count && kept; file++, name += strlen(name) + 1)
    {
        char path[1024];
        snprintf(path, sizeof(path), "%s/%s", directory, name);
        FILE *opened = test::open_input(path, "rb");
        kept = opened != nullptr;
        for (int byte = opened ? fgetc(opened) : EOF; byte != EOF && kept; byte = fgetc(opened))
        {
            kept = core::push(text, static_cast<char>(byte));
        }
        kept = kept && core::push(text, '\n');
        if (opened)
        {
            fclose(opened);
        }
    }
    *chapters = names.count;
    test::destroy(&names);
    // The blocks, once every file is read, so no view moves with the text.
    uint32_t first = UINT32_MAX;
    for (uint32_t at = 0; at < text->count && kept;)
    {
        uint32_t end = at;
        while (end < text->count && text->data[end] != '\n')
        {
            end++;
        }
        core::string_view_t line = {.data = text->data + at, .length = end - at};
        bool opening = line.length == 7 && memcmp(line.data, "```pyco", 7) == 0;
        bool closing = line.length == 3 && memcmp(line.data, "```", 3) == 0;
        if (first == UINT32_MAX && opening)
        {
            first = end + 1;
        }
        else if (first != UINT32_MAX && closing)
        {
            kept = core::push(programs, core::string_view_t{.data = text->data + first, .length = at - first});
            first = UINT32_MAX;
        }
        at = end + 1;
    }
    return kept;
}

static bool _corpus(test::context_t *context, spec::specification_t *specification, core::array_t<_corpus_block_t> *blocks, core::string_builder_t *spread, core::array_t<char> *directory_text)
{
    if (!read_docs(context, specification) || specification->examples.count <= 400 || !_write_spread(spread))
    {
        return false;
    }
    // The corpus directory's programs, the bytecode fuzz's alone (`directory_text` given), before the fuzz's own, so
    // those are counted as before.
    uint32_t first_directory = specification->examples.count;
    uint32_t drawn = directory_text != nullptr ? first_directory : 0; // the bytecode fuzz's alone
    uint32_t directory_programs = 0;
    if (_corpus_directory != nullptr && directory_text != nullptr)
    {
        core::array_t<core::string_view_t> programs = {.allocator = context->allocator};
        uint32_t chapters = 0;
        bool read = _directory_programs(context, _corpus_directory, directory_text, &programs, &chapters) && _add_own(specification, programs.data, programs.count);
        directory_programs = programs.count;
        printf("pyco-script-spec-tests: the bytecode fuzz's corpus directory %s: %u chapters, %u programs%s\n", _corpus_directory, chapters, programs.count, read ? "" : ", NOT READ");
        core::destroy(&programs);
        PYCO_SCRIPT_CHECK(context, read);
        if (!read)
        {
            return false;
        }
    }
    constexpr uint32_t own_count = PYCO_SCRIPT_COUNT_OF(_OWN_PROGRAMS) + 1;
    core::string_view_t own[own_count] = {};
    for (uint32_t index = 0; index + 1 < own_count; index++)
    {
        own[index] = core::text(_OWN_PROGRAMS[index]);
    }
    own[own_count - 1] = {.data = spread->bytes.data, .length = spread->bytes.count};
    uint32_t first_own = specification->examples.count;
    if (!_add_own(specification, own, own_count) || !_gather(context, specification, drawn, blocks) || blocks->count <= 100 || !_add_struct_seeds(blocks))
    {
        return false;
    }
    // Each of the fuzz's own programs compiled, at both levels, and each struct seed (six, the enum's, 005/03 R11, the
    // optional's, 005/04 R10, the string's, 005/05 R10, the text forms', R27, the two array programs, 06 R15, and the
    // fixed array's pinned place, 06 R43, the case of a pinned payload, AQ214, 006/01's function value and `sort_by`
    // programs, Q11, 006/02's interface value program, 007/01's host program and 02's that calls its host, 008/04's
    // that walks an array) at both, so
    // a seed left out is seen whatever the mutants find (01-3b's table, FQ1).
    uint32_t own_blocks = 0;
    uint32_t seed_blocks = 0;
    for (uint32_t index = 0; index < blocks->count; index++)
    {
        own_blocks += blocks->data[index].example >= first_own && blocks->data[index].example != _STRUCT_SEED ? 1 : 0;
        seed_blocks += blocks->data[index].example == _STRUCT_SEED ? 1 : 0;
    }
    PYCO_SCRIPT_CHECK(context, own_blocks == 2 * own_count && seed_blocks == 40);
    // The directory's programs that gave a block at each level, and each that gave none, named by its first line.
    if (directory_programs > 0)
    {
        uint32_t given = 0;
        for (uint32_t index = 0; index < blocks->count; index++)
        {
            uint32_t example = blocks->data[index].example;
            given += example >= first_directory && example < first_directory + directory_programs && example != _STRUCT_SEED ? 1 : 0;
        }
        printf("pyco-script-spec-tests: the corpus directory's %u programs gave %u blocks at the two levels\n", directory_programs, given);
        for (uint32_t example = first_directory; example < first_directory + directory_programs; example++)
        {
            bool blocked = false;
            for (uint32_t index = 0; index < blocks->count && !blocked; index++)
            {
                blocked = blocks->data[index].example == example;
            }
            if (!blocked)
            {
                spec::compiled_t compiled = {.allocator = context->allocator};
                bool compiles = spec::compile(specification, example, &compiled);
                const char *why = !compiles ? "an allocator refused" : bytecode::program(&compiled.bytecode)->block == nullptr ? "no block: the compile refused it" : "an internal error";
                core::string_view_t text = specification->examples.data[example].text;
                uint32_t line = 0;
                while (line < text.length && text.data[line] != '\n' && line < 80)
                {
                    line++;
                }
                uint32_t reported = compiles ? diagnostics::count(&compiled.diagnostics) : 0;
                core::string_view_t first = core::text("none");
                for (uint32_t at = reported; at > 0; at--)
                {
                    diagnostics::diagnostic_t each = diagnostics::diagnostic(&compiled.diagnostics, at - 1);
                    first = each.severity == diagnostics::severity_t::error ? diagnostics::code_text(each.code) : first;
                }
                core::string_view_t internal = compiles ? core::view(&compiled.internal) : core::text("");
                printf("pyco-script-spec-tests: the corpus directory's program %u gave no block (%s; %u diagnostics, the first error %.*s; unsupported %.*s; ran %d; %.*s): %.*s\n",
                       example - first_directory, why, reported, static_cast<int>(first.length), first.data, static_cast<int>(compiled.unsupported.length), compiled.unsupported.data, compiled.ran ? 1 : 0,
                       static_cast<int>(internal.length < 160 ? internal.length : 160), internal.data, static_cast<int>(line), text.data);
                spec::destroy(&compiled);
            }
        }
    }
    return true;
}

// 005/11 R7, AQ336's write planted: the fuzz's own `?holder` program (its optional's payload a node past
// CONSTANT_INLINE_BYTES) compiled at O0, and each optional constant whose stored bytes hold a reference before its
// presence: the presence byte by the record offset, where AQ336's mutations wrote, lies outside the constant's stored
// bytes, which _within_constant refuses, while _constant_place gives a stored byte holding the presence, 0 or 1.
void a_constant_byte_is_placed_by_its_stored_form(test::context_t *context)
{
    spec::specification_t specification = {};
    PYCO_SCRIPT_REQUIRE(context, read_docs(context, &specification));
    core::string_view_t held = {};
    for (uint32_t index = 0; index < PYCO_SCRIPT_COUNT_OF(_OWN_PROGRAMS); index++)
    {
        held = strstr(_OWN_PROGRAMS[index], "wrapped :: struct { maybe ?holder") != nullptr ? core::text(_OWN_PROGRAMS[index]) : held;
    }
    PYCO_SCRIPT_REQUIRE(context, held.length > 0);
    uint32_t example = specification.examples.count;
    PYCO_SCRIPT_REQUIRE(context, _add_own(&specification, &held, 1));
    spec::compiled_t compiled = {.allocator = context->allocator};
    PYCO_SCRIPT_REQUIRE(context, spec::compile(&specification, example, &compiled) && bytecode::program(&compiled.bytecode)->block != nullptr);
    const bytecode::verified_program_t *verified = &compiled.bytecode;
    const bytecode::program_t *program = bytecode::program(verified);
    uint32_t planted = 0;
    for (uint32_t index = 0; index < bytecode::memory_constant_count(program); index++)
    {
        bytecode::memory_constant_t constant = bytecode::memory_constant(program, index);
        uint32_t presence = _is_optional_record(program, constant.record) ? bytecode::presence_offset(verified, constant.record) : 0;
        bool referenced = false;
        for (uint32_t at = 0; at + 2 < constant.references.count; at += 3)
        {
            referenced = referenced || constant.references.data[at] < presence;
        }
        if (!referenced)
        {
            continue;
        }
        uint32_t by_record = static_cast<uint32_t>(constant.bytes.data - program->block) + presence;
        uint32_t placed = _constant_place(verified, constant, presence);
        PYCO_SCRIPT_CHECK(context, !_within_constant(program, constant, by_record));
        PYCO_SCRIPT_CHECK(context, placed != UINT32_MAX && _within_constant(program, constant, placed) && program->block[placed] <= 1);
        planted++;
    }
    printf("pyco-script-spec-tests: a constant's byte by its record offset refused on %u optional constants with a node before their presence\n", planted);
    PYCO_SCRIPT_CHECK(context, planted > 0);
    spec::destroy(&compiled);
    spec::destroy(&specification);
}

// `draws` renames of `program`'s registers, each a mutant that must be accepted and keep the mutation's own contract,
// whatever the verifier says: both registers below every call's window in the function renamed, a call through a
// value's included. The renames made are added to `*renamed`.
static void _renames_hold(test::context_t *context, const bytecode::program_t *program, test::random_t *random, uint32_t draws, const char *label, uint32_t *renamed)
{
    for (uint32_t draw = 0; draw < draws; draw++)
    {
        _copy_t mutant = {};
        _change_t change = {};
        PYCO_SCRIPT_REQUIRE(context, _copy(program->block, program->size, 0, &mutant));
        if (!_rename_register(program, mutant.allocation, random, &change))
        {
            _free_copy(&mutant);
            continue;
        }
        bytecode::rejection_t rejection = {};
        bool accepted = bytecode::verify(nullptr, &mutant.program, &rejection) == bytecode::verified_t::accepted;
        if (!accepted)
        {
            core::string_view_t rule = bytecode::rule_name(rejection.rule);
            printf("a rename at byte %u, r%u to r%u, %s, rejected by %.*s\n", change.offset, static_cast<uint32_t>(change.before), static_cast<uint32_t>(change.after), label, static_cast<int>(rule.length), rule.data);
        }
        PYCO_SCRIPT_CHECK(context, accepted);
        for (uint32_t function = 0; function < bytecode::function_count(program); function++)
        {
            bytecode::function_t shown = bytecode::function(program, function);
            uint32_t start = static_cast<uint32_t>(reinterpret_cast<const uint8_t *>(shown.code.data) - program->block);
            core::array_t<uint32_t> offsets = {.allocator = HEAP};
            if (change.offset >= start && change.offset < start + 4 * shown.code.count && _offsets(shown, &offsets))
            {
                uint32_t below = shown.frame_size;
                for (uint32_t index = 0; index < offsets.count; index++)
                {
                    bytecode::instruction_t instruction = {};
                    uint32_t words = 0;
                    PYCO_SCRIPT_UNUSED(bytecode::decode(shown.code.data, shown.code.count, offsets.data[index], &instruction, &words));
                    bytecode::format_t format = bytecode::opcode_info(instruction.opcode).format;
                    bool call = format == bytecode::format_t::call || format == bytecode::format_t::call_function || format == bytecode::format_t::member_call;
                    below = call && instruction.a < below ? instruction.a : below;
                }
                if (!(change.before < below && change.after < below))
                {
                    printf("a rename at byte %u, r%u to r%u, %s, past a call's window at r%u\n", change.offset, static_cast<uint32_t>(change.before), static_cast<uint32_t>(change.after), label, below);
                }
                PYCO_SCRIPT_CHECK(context, change.before < below && change.after < below);
            }
            core::destroy(&offsets);
        }
        (*renamed)++;
        _free_copy(&mutant);
    }
}

void an_aimed_mutation_is_asked_by_the_codes_paths(test::context_t *context)
{
    // AQ680: a store of the base's word (the element mutations' kind 5) is refused only where the element's reference
    // is live. In the first program the write stands in one arm and the reference's last read in the other, later in
    // the code: no store there is a candidate, since the retargeted one is a valid program. In the second the arm that
    // writes reads the reference after it: each draw is one, and refused by its rule.
    static const char *const PROGRAMS[] = {
        "main :: function() int {\n    held := [1: [1, 2], 2: [3]]\n    other := [5: [9]]\n    total := 0\n    for key, &mutable cell in held {\n        if key == 1 {\n            other = [int: []int]{}\n            total += other.length()\n"
        "        } else {\n            total += cell.length()\n        }\n    }\n    return total\n}\n",
        "main :: function() int {\n    held := [1: [1, 2], 2: [3]]\n    other := [5: [9]]\n    total := 0\n    for key, &mutable cell in held {\n        if key == 1 {\n            other = [int: []int]{}\n            total += cell.length()\n"
        "        } else {\n            total += other.length()\n        }\n    }\n    return total\n}\n",
    };
    constexpr uint32_t DRAWS = 20;
    spec::specification_t specification = {};
    PYCO_SCRIPT_REQUIRE(context, read_docs(context, &specification));
    core::string_view_t own[] = {core::text(PROGRAMS[0]), core::text(PROGRAMS[1])};
    uint32_t example = specification.examples.count;
    PYCO_SCRIPT_REQUIRE(context, _add_own(&specification, own, 2));
    test::random_t random = {.state = test::seed(context)};
    for (uint32_t which = 0; which < 2; which++)
    {
        spec::compiled_t compiled = {.allocator = context->allocator};
        PYCO_SCRIPT_REQUIRE(context, spec::compile(&specification, example + which, &compiled) && bytecode::program(&compiled.bytecode)->block != nullptr);
        const bytecode::program_t *program = bytecode::program(&compiled.bytecode);
        uint32_t made = 0;
        uint32_t refused = 0;
        for (uint32_t draw = 0; draw < DRAWS; draw++)
        {
            _copy_t copy = {};
            _change_t change = {};
            change.element_kind = 5 + 1;
            PYCO_SCRIPT_REQUIRE(context, _copy(program->block, program->size, 0, &copy) && _mutate_copy(&compiled.bytecode, _mutation_t::element, &copy, &random, &change));
            bytecode::rejection_t rejection = {};
            bool rejected = bytecode::verify(nullptr, &copy.program, &rejection) == bytecode::verified_t::rejected;
            made += change.mutation == _mutation_t::element ? 1 : 0;
            refused += change.mutation == _mutation_t::element && rejected && rejection.rule == bytecode::rule_t::element_pinned ? 1 : 0;
            _free_copy(&copy);
        }
        PYCO_SCRIPT_CHECK(context, made == (which == 0 ? 0 : DRAWS));
        PYCO_SCRIPT_CHECK(context, refused == made);
        spec::destroy(&compiled);
    }
    spec::destroy(&specification);

    // The walk itself, on rows no compiled program lays so: r1 made of the slot at 0, an arm that makes it of the slot
    // at 8 and jumps over the other arm's read, and a read where the two meet.
    using bytecode::opcode_t;
    constexpr uint8_t INT32 = static_cast<uint8_t>(bytecode::type_t::int32);
    const bytecode::type_t chosen[] = {bytecode::type_t::boolean};
    const bytecode::type_t one_int[] = {bytecode::type_t::int32};
    const bytecode::parameter_mode_t value[] = {bytecode::parameter_mode_t::value};
    const instruction_t code[] = {
        {.opcode = opcode_t::address_of, .a = 1, .b = 0, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::branch_false, .a = 0, .b = 0, .c = 0, .d = 0, .word = 4},
        {.opcode = opcode_t::address_of, .a = 1, .b = 0, .c = 0, .d = 0, .word = 8},
        {.opcode = opcode_t::jump, .a = 0, .b = 0, .c = 0, .d = 0, .word = 2},
        {.opcode = opcode_t::load_through, .a = 2, .b = 1, .c = INT32, .d = 0, .word = 0},
        {.opcode = opcode_t::load_through, .a = 2, .b = 1, .c = INT32, .d = 0, .word = 0},
        {.opcode = opcode_t::return_values, .a = 2, .b = 1, .c = 0, .d = 0, .word = 0},
    };
    const bytecode::slot_t slots[] = {{bytecode::slot_kind_t::memory, 0, 0}, {bytecode::slot_kind_t::memory, 0, 8}};
    const hand_memory_t memory = {{_POINT, 1}, {}};
    const hand_function_t function = {.name = "main", .parameters = {chosen, 1}, .results = {one_int, 1}, .write_back_count = 0, .frame_size = 3, .constants = {}, .table = {}, .table_low = 0, .table_default = 0,
                                      .code = {code, PYCO_SCRIPT_COUNT_OF(code)}, .name_range = {}, .modes = {value, 1}, .slots = {slots, 2}, .memory_size = 16, .counted_first = 0, .counted_count = 0};
    bytecode::program_t built = {};
    PYCO_SCRIPT_REQUIRE(context, build_unverified(context->allocator, &function, 1, false, &built, &memory) && _walk_flow(&built, 0, &_flow) && _flow.count == PYCO_SCRIPT_COUNT_OF(code));
    PYCO_SCRIPT_CHECK(context, _trace(&_flow, 4, 1).place == 0 && !_trace(&_flow, 4, 1).apart);
    PYCO_SCRIPT_CHECK(context, _trace(&_flow, 5, 1).place == _NONE && _trace(&_flow, 5, 1).apart);
    static bool live[_AIMED_ROWS];
    _live_rows(&built, &_flow, 1, live);
    static const bool LIVE[] = {false, true, false, true, true, true, false};
    for (uint32_t row = 0; row < _flow.count; row++)
    {
        PYCO_SCRIPT_CHECK(context, live[row] == LIVE[row]);
    }
    bytecode::destroy(&built);
}

void a_rename_keeps_a_call_through_a_value_valid(test::context_t *context)
{
    // AQ391: a register renamed over a function is below every call's window, a call through a value's included,
    // whose captures' register a + b the call writes: so every rename of a program that makes and calls function
    // values, at O0 and optimized as the corpus holds it (09's `sort_by` example met the rename optimized), keeps the
    // program valid and the mutation's own contract, drawn by the suite's seed. AQ395: no compiled program has a free
    // register above a call through a value's window, so a hand-built block holds two: `apply`'s r4 and r5 above
    // `call_function`'s window at r2, and `main` an exchange of its own; a rename taking only `call` for a call
    // exchanges r4 and r5 within a few draws, past the window.
    static const char PROGRAM[] = "player :: struct { name string, score int }\n\nby_score :: function(entry player) int {\n    return entry.score\n}\n\n"
                                  "apply :: function(value int, change function(int) int) int {\n    a := value ^ 3\n    b := a + 1\n    c := b * 2\n    d := c ^ a\n"
                                  "    return change(a + b) + change(c + d) + a + b + c + d\n}\n\n"
                                  "main :: function() int {\n    players := [player { .name = \"ana\", .score = 3 }, player { .name = \"bo\", .score = 1 }, player { .name = \"cy\", .score = 3 }]\n"
                                  "    players.sort_by(by_score)\n    total := 0\n    for entry in players {\n        total = total * 7 + entry.score\n    }\n"
                                  "    base := total & 15\n    keep := base * 2\n    first := apply(keep, function(value int) int { return value + base })\n"
                                  "    second := apply(first, function(value int) int { return value ^ keep })\n    return total + first + second\n}\n";
    spec::specification_t specification = {};
    PYCO_SCRIPT_REQUIRE(context, read_docs(context, &specification));
    core::string_view_t own = core::text(PROGRAM);
    uint32_t example = specification.examples.count;
    PYCO_SCRIPT_REQUIRE(context, _add_own(&specification, &own, 1));
    spec::compiled_t compiled = {.allocator = context->allocator};
    PYCO_SCRIPT_REQUIRE(context, spec::compile(&specification, example, &compiled) && bytecode::program(&compiled.bytecode)->block != nullptr && compiled.internal.bytes.count == 0);
    diagnostics::list_t list = {.allocator = context->allocator};
    core::string_builder_t message = {.bytes = {.allocator = context->allocator}};
    bytecode::verified_program_t levels[2] = {compiled.bytecode, {}};
    compiled.bytecode = {};
    PYCO_SCRIPT_REQUIRE(context, codegen::generate(context->allocator, &compiled.ir, &compiled.registry, &list, &levels[1], &message,
                                                   {.debug = true, .function_words_maximum = 0, .program_bytes_maximum = 0, .map_seed = 0,
                                                    .unoptimized = {.data = compiled.plain.data, .count = compiled.plain_count == compiled.ir.functions.count ? compiled.plain_count : 0}}) == codegen::generated_t::generated);
    test::random_t random = {.state = test::seed(context)};
    uint32_t renamed = 0;
    _renames_hold(context, bytecode::program(&levels[0]), &random, 400, "at O0", &renamed);
    _renames_hold(context, bytecode::program(&levels[1]), &random, 400, "optimized", &renamed);
    printf("pyco-script-spec-tests: %u renames of a program calling through function values, each accepted\n", renamed);
    PYCO_SCRIPT_CHECK(context, renamed > 0);
    bytecode::destroy(&levels[0]);
    bytecode::destroy(&levels[1]);
    core::destroy(&message.bytes);
    diagnostics::destroy(&list);
    spec::destroy(&compiled);
    spec::destroy(&specification);

    // The hand-built block: record 0 a function value of signature 0, `function(int32) int32`; main(): r1 = 5, r2 = 6,
    // r0 = r1 + r2, its r1 and r2 free to exchange; apply(v, &f): r4 = 7, r5 = 1, r4 += r5, r2 = v + r4, r2 = f(r2),
    // the call's window at r2 and its captures' register r3, r4 and r5 named and free above it, the frame exact (6);
    // hole(): r1 = 5, r3 = 6, r0 = r1 + r3, whose r3 alone makes its frame 4, and which never names r2 (AQ822).
    using bytecode::opcode_t;
    using bytecode::type_t;
    const type_t one_int[] = {type_t::int32};
    const type_t int_and_address[] = {type_t::int32, type_t::address};
    const bytecode::parameter_mode_t value[] = {bytecode::parameter_mode_t::value};
    const bytecode::parameter_mode_t value_and_read[] = {bytecode::parameter_mode_t::value, bytecode::parameter_mode_t::reference};
    const hand_record_t records[] = {{{}, bytecode::record_kind_t::function, 0}};
    const bytecode::signature_t signatures[] = {{.parameters = {one_int, 1}, .modes = {value, 1}, .results = {one_int, 1}, .write_back_count = 0, .slots = {}}};
    const hand_memory_t memory = {.records = {records, 1}, .constants = {}, .strings = {}, .text_forms = {}, .text_formats = {}, .arrays = {}, .maps = {}, .signatures = {signatures, 1}};
    constexpr uint8_t INT32 = static_cast<uint8_t>(type_t::int32);
    const instruction_t main_code[] = {{.opcode = opcode_t::load_immediate, .a = 1, .b = INT32, .c = 0, .d = 0, .word = 5}, {.opcode = opcode_t::load_immediate, .a = 2, .b = INT32, .c = 0, .d = 0, .word = 6},
                                       {.opcode = opcode_t::add_int32, .a = 0, .b = 1, .c = 2, .d = 0, .word = 0}, {.opcode = opcode_t::return_values, .a = 0, .b = 1, .c = 0, .d = 0, .word = 0}};
    const instruction_t apply_code[] = {{.opcode = opcode_t::load_immediate, .a = 4, .b = INT32, .c = 0, .d = 0, .word = 7}, {.opcode = opcode_t::load_immediate, .a = 5, .b = INT32, .c = 0, .d = 0, .word = 1},
                                        {.opcode = opcode_t::add_int32, .a = 4, .b = 4, .c = 5, .d = 0, .word = 0},           {.opcode = opcode_t::add_int32, .a = 2, .b = 0, .c = 4, .d = 0, .word = 0},
                                        {.opcode = opcode_t::call_function, .a = 2, .b = 1, .c = 1, .d = 1, .word = 0 << 8}, {.opcode = opcode_t::return_values, .a = 2, .b = 1, .c = 0, .d = 0, .word = 0}};
    const instruction_t hole_code[] = {{.opcode = opcode_t::load_immediate, .a = 1, .b = INT32, .c = 0, .d = 0, .word = 5}, {.opcode = opcode_t::load_immediate, .a = 3, .b = INT32, .c = 0, .d = 0, .word = 6},
                                       {.opcode = opcode_t::add_int32, .a = 0, .b = 1, .c = 3, .d = 0, .word = 0}, {.opcode = opcode_t::return_values, .a = 0, .b = 1, .c = 0, .d = 0, .word = 0}};
    const bytecode::slot_t apply_slots[] = {{bytecode::slot_kind_t::parameter, 0, 0}};
    const hand_function_t functions[] = {
        {.name = "main", .parameters = {}, .results = {one_int, 1}, .write_back_count = 0, .frame_size = 3, .constants = {}, .table = {}, .table_low = 0, .table_default = 0,
         .code = {main_code, 4}, .name_range = {}, .modes = {}, .slots = {}, .memory_size = 0, .counted_first = 0, .counted_count = 0},
        {.name = "apply", .parameters = {int_and_address, 2}, .results = {one_int, 1}, .write_back_count = 0, .frame_size = 6, .constants = {}, .table = {}, .table_low = 0, .table_default = 0,
         .code = {apply_code, 6}, .name_range = {}, .modes = {value_and_read, 2}, .slots = {apply_slots, 1}, .memory_size = 0, .counted_first = 0, .counted_count = 0},
        {.name = "hole", .parameters = {}, .results = {one_int, 1}, .write_back_count = 0, .frame_size = 4, .constants = {}, .table = {}, .table_low = 0, .table_default = 0,
         .code = {hole_code, 4}, .name_range = {}, .modes = {}, .slots = {}, .memory_size = 0, .counted_first = 0, .counted_count = 0},
    };
    bytecode::program_t built = {};
    PYCO_SCRIPT_REQUIRE(context, build_unverified(context->allocator, functions, PYCO_SCRIPT_COUNT_OF(functions), false, &built, &memory));
    bytecode::rejection_t rejection = {};
    if (bytecode::verify(nullptr, &built, &rejection) != bytecode::verified_t::accepted)
    {
        core::string_view_t rule = bytecode::rule_name(rejection.rule);
        printf("the hand-built block rejected by %.*s at function %u, offset %u\n", static_cast<int>(rule.length), rule.data, rejection.function, rejection.offset);
        PYCO_SCRIPT_CHECK(context, false);
        bytecode::destroy(&built);
        return;
    }
    uint32_t hand_renamed = 0;
    _renames_hold(context, &built, &random, 200, "hand-built", &hand_renamed);
    printf("pyco-script-spec-tests: %u renames of a hand-built block with a free register above a call through a value's window, each accepted\n", hand_renamed);
    PYCO_SCRIPT_CHECK(context, hand_renamed > 0);
    bytecode::destroy(&built);
}

void bytecode_survives_mutated_programs(test::context_t *context)
{
    spec::specification_t specification = {};
    core::array_t<_corpus_block_t> blocks = {.allocator = context->allocator};
    core::string_builder_t spread = {.bytes = {.allocator = context->allocator}};
    core::array_t<char> directory_text = {.allocator = context->allocator};
    PYCO_SCRIPT_REQUIRE(context, _corpus(context, &specification, &blocks, &spread, &directory_text));
    _print_census(&blocks);
    // The blocks a duplicate is drawn from, so it is made rather than falling back to a bit.
    core::array_t<uint32_t> calling = {.allocator = context->allocator};
    for (uint32_t index = 0; index < blocks.count; index++)
    {
        PYCO_SCRIPT_REQUIRE(context, !_has_bare_call(bytecode::program(&blocks.data[index].program)) || core::push(&calling, index));
    }
    PYCO_SCRIPT_CHECK(context, calling.count > 0);
    // And those the mutations of a table and of a trap are drawn from, so each is aimed at what it changes rather than
    // falling back to a bit in the many blocks without one (AQ39).
    core::array_t<uint32_t> tabled = {.allocator = context->allocator};
    core::array_t<uint32_t> trapping = {.allocator = context->allocator};
    uint32_t messaged = 0; // the blocks with a trap's message, which trap_code then reaches
    // And the blocks with records (plans/005-data 01 R20), which the memory mutations are drawn from, and a quarter of
    // the others, so the memory rules are reached among a corpus of blocks without structs; and the blocks with an
    // address_field, which a field reference's mutation is drawn from (R22a).
    core::array_t<uint32_t> structured = {.allocator = context->allocator};
    core::array_t<uint32_t> fielded = {.allocator = context->allocator};
    // And the blocks with a case's payload whose fields a vector's rule takes (AQ295), which a record kind's mutation
    // is drawn from, so a payload made a vector is reached in a run of the debug suite.
    core::array_t<uint32_t> kinded = {.allocator = context->allocator};
    // And the blocks with an enum's record, which an enum's mutation is drawn from (005/03 C10).
    core::array_t<uint32_t> enumerated = {.allocator = context->allocator};
    // And those with an optional's record, which an optional's mutation is drawn from (005/04 R10).
    core::array_t<uint32_t> optionaled = {.allocator = context->allocator};
    core::array_t<uint32_t> enumerated_by[_ENUM_KINDS] = {};
    core::array_t<uint32_t> optionaled_by[_OPTIONAL_KINDS] = {};
    uint32_t noded = 0; // the probes' optional mutations made on a constant with a reference (AQ336)
    // And those with a string's record, and each string kind's (005/05 R10).
    core::array_t<uint32_t> stringed = {.allocator = context->allocator};
    core::array_t<uint32_t> stringed_by[_STRING_KINDS] = {};
    // And each text kind's, the blocks where a probe makes it (005/05 R27).
    core::array_t<uint32_t> texted_by[_TEXT_KINDS] = {};
    for (core::array_t<uint32_t> &list : texted_by)
    {
        list.allocator = context->allocator;
    }
    // And each array kind's (005/06 R15).
    core::array_t<uint32_t> elemented_by[_ELEMENT_KINDS] = {};
    for (core::array_t<uint32_t> &list : elemented_by)
    {
        list.allocator = context->allocator;
    }
    core::array_t<uint32_t> arrayed_by[_ARRAY_KINDS] = {};
    for (core::array_t<uint32_t> &list : arrayed_by)
    {
        list.allocator = context->allocator;
    }
    // And each map kind's (005/07 Q18).
    core::array_t<uint32_t> spanned_by[_SPAN_KINDS] = {};
    for (core::array_t<uint32_t> &list : spanned_by)
    {
        list.allocator = context->allocator;
    }
    core::array_t<uint32_t> vectored_by[_VECTOR_KINDS] = {};
    for (core::array_t<uint32_t> &list : vectored_by)
    {
        list.allocator = context->allocator;
    }
    core::array_t<uint32_t> functioned_by[_FUNCTION_KINDS] = {};
    for (core::array_t<uint32_t> &list : functioned_by)
    {
        list.allocator = context->allocator;
    }
    core::array_t<uint32_t> interfaced_by[_INTERFACE_KINDS] = {};
    core::array_t<uint32_t> constanted_by[_CONSTANT_KINDS] = {};
    core::array_t<uint32_t> hosted_by[_HOST_KINDS] = {};
    for (core::array_t<uint32_t> &list : hosted_by)
    {
        list.allocator = context->allocator;
    }
    for (core::array_t<uint32_t> &list : interfaced_by)
    {
        list.allocator = context->allocator;
    }
    for (core::array_t<uint32_t> &list : constanted_by)
    {
        list.allocator = context->allocator;
    }
    core::array_t<uint32_t> mapped_by[_MAP_KINDS] = {};
    for (core::array_t<uint32_t> &list : mapped_by)
    {
        list.allocator = context->allocator;
    }
    for (core::array_t<uint32_t> &list : enumerated_by)
    {
        list.allocator = context->allocator;
    }
    for (core::array_t<uint32_t> &list : optionaled_by)
    {
        list.allocator = context->allocator;
    }
    for (core::array_t<uint32_t> &list : stringed_by)
    {
        list.allocator = context->allocator;
    }
    // And the blocks with an independent pair one of whose instructions has a debug entry, which a swap is drawn
    // from (BF1).
    core::array_t<uint32_t> entried = {.allocator = context->allocator};
    for (uint32_t index = 0; index < blocks.count; index++)
    {
        test::random_t probe = {.state = index + 1};
        uint32_t found = 0;
        bytecode::instruction_t field = {};
        PYCO_SCRIPT_REQUIRE(context, !_pick_of_format(bytecode::program(&blocks.data[index].program), &probe, _is_field, &found, &field) || core::push(&fielded, index));
        const bytecode::program_t *shown = bytecode::program(&blocks.data[index].program);
        _copy_t scratch = {};
        _change_t swapped = {};
        PYCO_SCRIPT_REQUIRE(context, _copy(shown->block, shown->size, 0, &scratch));
        PYCO_SCRIPT_REQUIRE(context, !_swap_independent(shown, scratch.program.block, &probe, &swapped, true) || core::push(&entried, index));
        _free_copy(&scratch);
        PYCO_SCRIPT_REQUIRE(context, !_has_tables(bytecode::program(&blocks.data[index].program)) || core::push(&tabled, index));
        PYCO_SCRIPT_REQUIRE(context, !_has_trap(bytecode::program(&blocks.data[index].program)) || core::push(&trapping, index));
        messaged += _has_format(bytecode::program(&blocks.data[index].program), _is_trap_message) ? 1 : 0;
        PYCO_SCRIPT_REQUIRE(context, bytecode::record_count(bytecode::program(&blocks.data[index].program)) == 0 || core::push(&structured, index));
        PYCO_SCRIPT_REQUIRE(context, !_has_enumeration(bytecode::program(&blocks.data[index].program)) || core::push(&enumerated, index));
        PYCO_SCRIPT_REQUIRE(context, !_has_optional(bytecode::program(&blocks.data[index].program)) || core::push(&optionaled, index));
        PYCO_SCRIPT_REQUIRE(context, !_has_string(bytecode::program(&blocks.data[index].program)) || core::push(&stringed, index));
        for (uint32_t kind = 0; kind < _STRING_KINDS && _has_string(shown); kind++)
        {
            bool made = false;
            for (uint32_t attempt = 0; attempt < 4 && !made; attempt++)
            {
                test::random_t tried = {.state = 7919u * (index + 1) + 31u * (kind + _ENUM_KINDS + _OPTIONAL_KINDS) + attempt};
                _change_t probed = {.mutation = _mutation_t::string};
                probed.string_kind = kind + 1;
                PYCO_SCRIPT_REQUIRE(context, _copy(shown->block, shown->size, 0, &scratch));
                made = _mutate_string(&blocks.data[index].program, scratch.program.block, &tried, &probed);
                _free_copy(&scratch);
            }
            PYCO_SCRIPT_REQUIRE(context, !made || core::push(&stringed_by[kind], index));
        }
        for (uint32_t kind = 0; kind < _TEXT_KINDS; kind++)
        {
            bool made = false;
            for (uint32_t attempt = 0; attempt < 4 && !made && bytecode::text_form_count(shown) > 0; attempt++)
            {
                test::random_t tried = {.state = 7919u * (index + 1) + 31u * (kind + _ENUM_KINDS + _OPTIONAL_KINDS + _STRING_KINDS) + attempt};
                _change_t probed = {.mutation = _mutation_t::text};
                probed.text_kind = kind + 1;
                PYCO_SCRIPT_REQUIRE(context, _copy(shown->block, shown->size, 0, &scratch));
                made = _mutate_text(shown, scratch.program.block, &tried, &probed);
                _free_copy(&scratch);
            }
            PYCO_SCRIPT_REQUIRE(context, !made || core::push(&texted_by[kind], index));
        }
        for (uint32_t kind = 0; kind < _ARRAY_KINDS && _has_array(shown); kind++)
        {
            bool made = false;
            for (uint32_t attempt = 0; attempt < 4 && !made; attempt++)
            {
                test::random_t tried = {.state = 7919u * (index + 1) + 31u * (kind + _ENUM_KINDS + _OPTIONAL_KINDS + _STRING_KINDS + _TEXT_KINDS) + attempt};
                _change_t probed = {.mutation = _mutation_t::array};
                probed.array_kind = kind + 1;
                PYCO_SCRIPT_REQUIRE(context, _copy(shown->block, shown->size, 0, &scratch));
                made = _mutate_array(shown, scratch.program.block, &tried, &probed);
                _free_copy(&scratch);
            }
            PYCO_SCRIPT_REQUIRE(context, !made || core::push(&arrayed_by[kind], index));
        }
        for (uint32_t kind = 0; kind < _ELEMENT_KINDS && _has_element(shown); kind++)
        {
            bool made = false;
            for (uint32_t attempt = 0; attempt < 4 && !made; attempt++)
            {
                test::random_t tried = {.state = 7919u * (index + 1) + 31u * (kind + _ENUM_KINDS + _OPTIONAL_KINDS + _STRING_KINDS + _TEXT_KINDS + _ARRAY_KINDS) + attempt};
                _change_t probed = {.mutation = _mutation_t::element};
                probed.element_kind = kind + 1;
                PYCO_SCRIPT_REQUIRE(context, _copy(shown->block, shown->size, 0, &scratch));
                made = _mutate_element(&blocks.data[index].program, scratch.program.block, &tried, &probed);
                _free_copy(&scratch);
            }
            PYCO_SCRIPT_REQUIRE(context, !made || core::push(&elemented_by[kind], index));
        }
        for (uint32_t kind = 0; kind < _MAP_KINDS && _has_map(shown); kind++)
        {
            bool made = false;
            for (uint32_t attempt = 0; attempt < 4 && !made; attempt++)
            {
                test::random_t tried = {.state = 7919u * (index + 1) + 31u * (kind + _ENUM_KINDS + _OPTIONAL_KINDS + _STRING_KINDS + _TEXT_KINDS + _ARRAY_KINDS + _ELEMENT_KINDS) + attempt};
                _change_t probed = {.mutation = _mutation_t::map};
                probed.map_kind = kind + 1;
                PYCO_SCRIPT_REQUIRE(context, _copy(shown->block, shown->size, 0, &scratch));
                made = _mutate_map(&blocks.data[index].program, scratch.program.block, &tried, &probed);
                _free_copy(&scratch);
            }
            PYCO_SCRIPT_REQUIRE(context, !made || core::push(&mapped_by[kind], index));
        }
        for (uint32_t kind = 0; kind < _SPAN_KINDS && _has_span(shown); kind++)
        {
            bool made = false;
            for (uint32_t attempt = 0; attempt < 4 && !made; attempt++)
            {
                test::random_t tried = {.state = 7919u * (index + 1) + 31u * (kind + _ENUM_KINDS + _OPTIONAL_KINDS + _STRING_KINDS + _TEXT_KINDS + _ARRAY_KINDS + _ELEMENT_KINDS + _MAP_KINDS) + attempt};
                _change_t probed = {.mutation = _mutation_t::span};
                probed.span_kind = kind + 1;
                PYCO_SCRIPT_REQUIRE(context, _copy(shown->block, shown->size, 0, &scratch));
                made = _mutate_span(shown, scratch.program.block, &tried, &probed);
                _free_copy(&scratch);
            }
            PYCO_SCRIPT_REQUIRE(context, !made || core::push(&spanned_by[kind], index));
        }
        for (uint32_t kind = 0; kind < _VECTOR_KINDS && _has_vector(shown); kind++)
        {
            bool made = false;
            for (uint32_t attempt = 0; attempt < 4 && !made; attempt++)
            {
                test::random_t tried = {.state = 7919u * (index + 1) + 31u * (kind + _ENUM_KINDS + _OPTIONAL_KINDS + _STRING_KINDS + _TEXT_KINDS + _ARRAY_KINDS + _ELEMENT_KINDS + _MAP_KINDS + _SPAN_KINDS) + attempt};
                _change_t probed = {.mutation = _mutation_t::vector};
                probed.vector_kind = kind + 1;
                PYCO_SCRIPT_REQUIRE(context, _copy(shown->block, shown->size, 0, &scratch));
                made = _mutate_vector(shown, scratch.program.block, &tried, &probed);
                _free_copy(&scratch);
            }
            PYCO_SCRIPT_REQUIRE(context, !made || core::push(&vectored_by[kind], index));
        }
        for (uint32_t kind = 0; kind < _FUNCTION_KINDS && _has_function_value(shown); kind++)
        {
            bool made = false;
            for (uint32_t attempt = 0; attempt < 4 && !made; attempt++)
            {
                test::random_t tried = {.state = 7919u * (index + 1) + 31u * (kind + _ENUM_KINDS + _OPTIONAL_KINDS + _STRING_KINDS + _TEXT_KINDS + _ARRAY_KINDS + _ELEMENT_KINDS + _MAP_KINDS + _SPAN_KINDS + _VECTOR_KINDS) + attempt};
                _change_t probed = {.mutation = _mutation_t::function_value};
                probed.function_kind = kind + 1;
                PYCO_SCRIPT_REQUIRE(context, _copy(shown->block, shown->size, 0, &scratch));
                made = _mutate_function_value(shown, scratch.program.block, &tried, &probed);
                _free_copy(&scratch);
            }
            PYCO_SCRIPT_REQUIRE(context, !made || core::push(&functioned_by[kind], index));
        }
        for (uint32_t kind = 0; kind < _INTERFACE_KINDS && _has_interface(shown); kind++)
        {
            bool made = false;
            for (uint32_t attempt = 0; attempt < 4 && !made; attempt++)
            {
                test::random_t tried = {.state = 7919u * (index + 1) + 31u * (kind + _ENUM_KINDS + _OPTIONAL_KINDS + _STRING_KINDS + _TEXT_KINDS + _ARRAY_KINDS + _ELEMENT_KINDS + _MAP_KINDS + _SPAN_KINDS + _VECTOR_KINDS + _FUNCTION_KINDS) + attempt};
                _change_t probed = {.mutation = _mutation_t::interface};
                probed.interface_kind = kind + 1;
                PYCO_SCRIPT_REQUIRE(context, _copy(shown->block, shown->size, 0, &scratch));
                made = _mutate_interface(shown, scratch.program.block, &tried, &probed);
                _free_copy(&scratch);
            }
            PYCO_SCRIPT_REQUIRE(context, !made || core::push(&interfaced_by[kind], index));
        }
        for (uint32_t kind = 0; kind < _CONSTANT_KINDS && bytecode::memory_constant_count(shown) > 0; kind++)
        {
            bool made = false;
            for (uint32_t attempt = 0; attempt < 4 && !made; attempt++)
            {
                test::random_t tried = {.state = 7919u * (index + 1) + 31u * (kind + _ENUM_KINDS + _OPTIONAL_KINDS + _STRING_KINDS + _TEXT_KINDS + _ARRAY_KINDS + _ELEMENT_KINDS + _MAP_KINDS + _SPAN_KINDS + _VECTOR_KINDS + _FUNCTION_KINDS + _INTERFACE_KINDS) + attempt};
                _change_t probed = {.mutation = _mutation_t::constant};
                probed.constant_kind = kind + 1;
                PYCO_SCRIPT_REQUIRE(context, _copy(shown->block, shown->size, 0, &scratch));
                made = _mutate_constant(shown, scratch.program.block, &tried, &probed);
                _free_copy(&scratch);
            }
            PYCO_SCRIPT_REQUIRE(context, !made || core::push(&constanted_by[kind], index));
        }
        for (uint32_t kind = 0; kind < _HOST_KINDS && _has_host(shown); kind++)
        {
            bool made = false;
            for (uint32_t attempt = 0; attempt < 4 && !made; attempt++)
            {
                test::random_t tried = {.state = core::mix64(7919u * (index + 1) + kind) + attempt};
                _change_t probed = {.mutation = _mutation_t::host};
                probed.host_kind = kind + 1;
                PYCO_SCRIPT_REQUIRE(context, _copy(shown->block, shown->size, 0, &scratch));
                made = _mutate_host(&blocks.data[index].program, scratch.program.block, &tried, &probed);
                _free_copy(&scratch);
            }
            PYCO_SCRIPT_REQUIRE(context, !made || core::push(&hosted_by[kind], index));
        }
        PYCO_SCRIPT_REQUIRE(context, !_has_fitting_payload(shown) || core::push(&kinded, index));
        // AQ123: each enum and optional kind's blocks, those where a probe makes it, four tries each, since a kind's
        // own draw may pass over its candidates; a kind is then drawn first and its block from these, so every run
        // makes each kind, where a draw of the block first left one unmade one run in five.
        for (uint32_t kind = 0; kind < _ENUM_KINDS + _OPTIONAL_KINDS; kind++)
        {
            bool enumeration = kind < _ENUM_KINDS;
            bool made = false;
            for (uint32_t attempt = 0; attempt < 4 && !made && (enumeration ? _has_enumeration(shown) : _has_optional(shown)); attempt++)
            {
                test::random_t tried = {.state = 7919u * (index + 1) + 31u * kind + attempt};
                _change_t probed = {.mutation = enumeration ? _mutation_t::enumeration : _mutation_t::optional};
                probed.enum_kind = enumeration ? kind + 1 : 0;
                probed.optional_kind = enumeration ? 0 : kind - _ENUM_KINDS + 1;
                PYCO_SCRIPT_REQUIRE(context, _copy(shown->block, shown->size, 0, &scratch));
                made = enumeration ? _mutate_enumeration(&blocks.data[index].program, scratch.program.block, &tried, &probed) : _mutate_optional(&blocks.data[index].program, scratch.program.block, &tried, &probed);
                noded += made && probed.on_node ? 1 : 0;
                _free_copy(&scratch);
            }
            core::array_t<uint32_t> *by_kind = enumeration ? &enumerated_by[kind] : &optionaled_by[kind - _ENUM_KINDS];
            PYCO_SCRIPT_REQUIRE(context, !made || core::push(by_kind, index));
        }
    }
    for (uint32_t kind = 0; kind < _ENUM_KINDS; kind++)
    {
        PYCO_SCRIPT_CHECK(context, enumerated_by[kind].count > 0);
    }
    for (uint32_t kind = 0; kind < _OPTIONAL_KINDS; kind++)
    {
        PYCO_SCRIPT_CHECK(context, optionaled_by[kind].count > 0);
    }
    for (uint32_t kind = 0; kind < _STRING_KINDS; kind++)
    {
        PYCO_SCRIPT_CHECK(context, stringed_by[kind].count > 0);
    }
    for (uint32_t kind = 0; kind < _TEXT_KINDS; kind++)
    {
        PYCO_SCRIPT_CHECK(context, texted_by[kind].count > 0);
    }
    for (uint32_t kind = 0; kind < _ARRAY_KINDS; kind++)
    {
        PYCO_SCRIPT_CHECK(context, arrayed_by[kind].count > 0);
    }
    for (uint32_t kind = 0; kind < _ELEMENT_KINDS; kind++)
    {
        PYCO_SCRIPT_CHECK(context, elemented_by[kind].count > 0);
    }
    for (uint32_t kind = 0; kind < _MAP_KINDS; kind++)
    {
        PYCO_SCRIPT_CHECK(context, mapped_by[kind].count > 0);
    }
    for (uint32_t kind = 0; kind < _CONSTANT_KINDS; kind++)
    {
        PYCO_SCRIPT_CHECK(context, constanted_by[kind].count > 0);
    }
    for (uint32_t kind = 0; kind < _HOST_KINDS; kind++)
    {
        PYCO_SCRIPT_CHECK(context, hosted_by[kind].count > 0);
    }
    PYCO_SCRIPT_CHECK(context, tabled.count > 0 && trapping.count > 0 && messaged > 0 && structured.count > 0 && fielded.count > 0 && entried.count > 0 && enumerated.count > 0 && optionaled.count > 0 && stringed.count > 0);
    uint64_t seed = test::seed(context);
    test::random_t random = {.state = seed};
    uint32_t count = test::iterations(context, 2000);
    core::array_t<uint32_t> rejected = {.allocator = context->allocator};
    PYCO_SCRIPT_REQUIRE(context, core::resize(&rejected, bytecode::rule_count()));
    uint32_t accepted = 0;
    _tally_t tally = {};
    uint32_t kept_valid = 0;     // the mutants that keep a program valid, each accepted
    uint64_t trapping_pairs = 0; // the independent pairs the swaps turned away, both able to trap
    uint32_t entries_moved = 0;  // the swaps that moved a debug entry with its instruction (BF1)
    uint32_t far_entries = 0;    // the table directory's entries moved far past the tables
    uint32_t moved_indices = 0;  // the switches' indices moved past their functions' tables
    uint32_t enum_kinds[_ENUM_KINDS] = {}; // an enum's mutations by kind (005/03 C10)
    uint32_t optional_kinds[_OPTIONAL_KINDS] = {}; // an optional's by kind (005/04 R10)
    uint32_t optional_on_nodes = 0;                // of those, made on a constant with a reference (AQ336)
    uint32_t string_kinds[_STRING_KINDS] = {};     // a string's by kind (005/05 R10)
    uint32_t text_kinds[_TEXT_KINDS] = {};         // a text form's by kind (005/05 R27)
    uint32_t array_kinds[_ARRAY_KINDS] = {};       // an array's by kind (005/06 R15)
    uint32_t element_kinds[_ELEMENT_KINDS] = {};   // an element reference's by kind (005/06 R43)
    uint32_t map_kinds[_MAP_KINDS] = {};           // a map's by kind (005/07 Q18)
    uint32_t span_kinds[_SPAN_KINDS] = {};         // a span's by kind (005/07 R27)
    uint32_t vector_kinds[_VECTOR_KINDS] = {};     // a vector's by kind (005/08 R11, R12)
    uint32_t function_kinds[_FUNCTION_KINDS] = {}; // a function value's by kind (006/01 Q11)
    uint32_t interface_kinds[_INTERFACE_KINDS] = {}; // an interface value's by kind (006/02 R13)
    uint32_t constant_kinds[_CONSTANT_KINDS] = {};   // a constant's read in place by kind (006/05 R16)
    uint32_t host_kinds[_HOST_KINDS] = {};           // a declared layout's or a host's by kind (007/01)
    // Each mutation as made, a structured one finding nothing to change counted as the bit it fell back to.
    uint32_t applied[static_cast<uint32_t>(_mutation_t::count)] = {};
    uint32_t drawings[static_cast<uint32_t>(_mutation_t::count)] = {}; // each mutation's drawings so far
    bool sound = true;
    // Each block that calls its host first as it stands, over hosts drawn anew, since few of its mutants are accepted.
    constexpr uint32_t HOSTS = 50;
    for (uint32_t index = 0; index < blocks.count && sound; index++)
    {
        for (uint32_t host = 0; host < HOSTS && sound && bytecode::host_function_count(bytecode::program(&blocks.data[index].program)) > 0; host++)
        {
            core::string_builder_t difference = {.bytes = {.allocator = context->allocator}};
            const char *what = _run_accepted(context->allocator, &blocks.data[index].program, nullptr, BLOCK_MOST_STEPS, &random, &tally, &difference);
            if (what != nullptr)
            {
                printf("the bytecode fuzz, seed %llu, block %u as it stands, host %u: %s\n", static_cast<unsigned long long>(seed), index, host, what);
                sound = false;
            }
            core::destroy(&difference.bytes);
        }
    }
    for (uint32_t step = 0; step < count && sound; step++)
    {
        _mutation_t mutation = static_cast<_mutation_t>(test::below(&random, static_cast<uint32_t>(_mutation_t::count)));
        bool tabling = mutation == _mutation_t::table_word || mutation == _mutation_t::table_use || mutation == _mutation_t::directory_entry;
        bool memory = mutation == _mutation_t::memory_section || mutation == _mutation_t::memory_operand || test::below(&random, 4) == 0;
        // A structured mutation's kind first, then a block where it is made (AQ123). Its kinds are taken in turn, a
        // kind's turn passing once it is made (below), so a run that draws the mutation often enough makes each: a kind
        // drawn from the same generator right after the mutation was not, and with an array's sixth kind (06 R41) one
        // of the six went undrawn in 57 drawings of a run (seed 9728082269926566998); a turn passed at every drawing,
        // made or not, left a map's fifth kind unmade where its blocks fell back each time it came (AQ488: seeds
        // 4841935643621043597 and 7390383591944035830, 2 of 100).
        uint32_t turn = drawings[static_cast<uint32_t>(mutation)];
        uint32_t kind_drawn = mutation == _mutation_t::enumeration ? turn % _ENUM_KINDS
                              : mutation == _mutation_t::optional  ? turn % _OPTIONAL_KINDS
                              : mutation == _mutation_t::string    ? turn % _STRING_KINDS
                              : mutation == _mutation_t::text      ? turn % _TEXT_KINDS
                              : mutation == _mutation_t::array     ? turn % _ARRAY_KINDS
                              : mutation == _mutation_t::element   ? turn % _ELEMENT_KINDS
                              : mutation == _mutation_t::map       ? turn % _MAP_KINDS
                              : mutation == _mutation_t::span      ? turn % _SPAN_KINDS
                              : mutation == _mutation_t::vector    ? turn % _VECTOR_KINDS
                              : mutation == _mutation_t::function_value ? turn % _FUNCTION_KINDS
                              : mutation == _mutation_t::interface      ? turn % _INTERFACE_KINDS
                              : mutation == _mutation_t::constant       ? turn % _CONSTANT_KINDS
                              : mutation == _mutation_t::host           ? turn % _HOST_KINDS
                                                                   : 0;
        const core::array_t<uint32_t> *drawn = mutation == _mutation_t::call_duplicated ? &calling
                                               : tabling                                ? &tabled
                                               : mutation == _mutation_t::trap_code     ? &trapping
                                               : mutation == _mutation_t::field_reference ? &fielded
                                               : mutation == _mutation_t::enumeration     ? &enumerated_by[kind_drawn]
                                               : mutation == _mutation_t::optional        ? &optionaled_by[kind_drawn]
                                               : mutation == _mutation_t::string          ? &stringed_by[kind_drawn]
                                               : mutation == _mutation_t::text            ? &texted_by[kind_drawn]
                                               : mutation == _mutation_t::array           ? &arrayed_by[kind_drawn]
                                               : mutation == _mutation_t::element         ? &elemented_by[kind_drawn]
                                               : mutation == _mutation_t::map             ? &mapped_by[kind_drawn]
                                               : mutation == _mutation_t::span            ? &spanned_by[kind_drawn]
                                               : mutation == _mutation_t::vector          ? &vectored_by[kind_drawn]
                                               : mutation == _mutation_t::function_value  ? &functioned_by[kind_drawn]
                                               : mutation == _mutation_t::interface       ? &interfaced_by[kind_drawn]
                                               : mutation == _mutation_t::constant        ? &constanted_by[kind_drawn]
                                               : mutation == _mutation_t::host            ? &hosted_by[kind_drawn]
                                               : mutation == _mutation_t::record_kind     ? &kinded
                                               : mutation == _mutation_t::swapped       ? &entried
                                               : memory                                 ? &structured
                                                                                        : nullptr;
        bool aimed = drawn != nullptr && drawn->count > 0;
        _corpus_block_t &chosen = blocks.data[aimed ? drawn->data[test::below(&random, drawn->count)] : test::below(&random, blocks.count)];
        // A copy of exactly the block's size, so a read past it is ASan's to see.
        _copy_t copy = {};
        const bytecode::program_t *original = bytecode::program(&chosen.program);
        PYCO_SCRIPT_REQUIRE(context, _copy(original->block, original->size, 0, &copy));
        _change_t change = {};
        change.enum_kind = mutation == _mutation_t::enumeration && aimed ? kind_drawn + 1 : 0;
        change.optional_kind = mutation == _mutation_t::optional && aimed ? kind_drawn + 1 : 0;
        change.string_kind = mutation == _mutation_t::string && aimed ? kind_drawn + 1 : 0;
        change.text_kind = mutation == _mutation_t::text && aimed ? kind_drawn + 1 : 0;
        change.array_kind = mutation == _mutation_t::array && aimed ? kind_drawn + 1 : 0;
        change.element_kind = mutation == _mutation_t::element && aimed ? kind_drawn + 1 : 0;
        change.map_kind = mutation == _mutation_t::map && aimed ? kind_drawn + 1 : 0;
        change.span_kind = mutation == _mutation_t::span && aimed ? kind_drawn + 1 : 0;
        change.vector_kind = mutation == _mutation_t::vector && aimed ? kind_drawn + 1 : 0;
        change.function_kind = mutation == _mutation_t::function_value && aimed ? kind_drawn + 1 : 0;
        change.interface_kind = mutation == _mutation_t::interface && aimed ? kind_drawn + 1 : 0;
        change.constant_kind = mutation == _mutation_t::constant && aimed ? kind_drawn + 1 : 0;
        change.host_kind = mutation == _mutation_t::host && aimed ? kind_drawn + 1 : 0;
        PYCO_SCRIPT_REQUIRE(context, _mutate_copy(&chosen.program, mutation, &copy, &random, &change));
        applied[static_cast<uint32_t>(change.mutation)]++;
        // The kind's turn passes once it is made, or where no block holds it (not aimed), so each kind is the case's
        // own to reach, whatever its seed (AQ488).
        bool kind_made = change.mutation == mutation && (change.enum_kind | change.optional_kind | change.string_kind | change.text_kind | change.array_kind | change.element_kind | change.map_kind | change.span_kind |
                                                         change.vector_kind | change.function_kind | change.interface_kind | change.constant_kind | change.host_kind) != 0;
        drawings[static_cast<uint32_t>(mutation)] += kind_made || !aimed ? 1 : 0;
        trapping_pairs += change.trapping_pairs;
        enum_kinds[change.enum_kind > 0 ? change.enum_kind - 1 : 0] += change.mutation == _mutation_t::enumeration && change.enum_kind > 0 ? 1 : 0;
        optional_kinds[change.optional_kind > 0 ? change.optional_kind - 1 : 0] += change.mutation == _mutation_t::optional && change.optional_kind > 0 ? 1 : 0;
        optional_on_nodes += change.mutation == _mutation_t::optional && change.on_node ? 1 : 0;
        string_kinds[change.string_kind > 0 ? change.string_kind - 1 : 0] += change.mutation == _mutation_t::string && change.string_kind > 0 ? 1 : 0;
        text_kinds[change.text_kind > 0 ? change.text_kind - 1 : 0] += change.mutation == _mutation_t::text && change.text_kind > 0 ? 1 : 0;
        array_kinds[change.array_kind > 0 ? change.array_kind - 1 : 0] += change.mutation == _mutation_t::array && change.array_kind > 0 ? 1 : 0;
        element_kinds[change.element_kind > 0 ? change.element_kind - 1 : 0] += change.mutation == _mutation_t::element && change.element_kind > 0 ? 1 : 0;
        map_kinds[change.map_kind > 0 ? change.map_kind - 1 : 0] += change.mutation == _mutation_t::map && change.map_kind > 0 ? 1 : 0;
        span_kinds[change.span_kind > 0 ? change.span_kind - 1 : 0] += change.mutation == _mutation_t::span && change.span_kind > 0 ? 1 : 0;
        vector_kinds[change.vector_kind > 0 ? change.vector_kind - 1 : 0] += change.mutation == _mutation_t::vector && change.vector_kind > 0 ? 1 : 0;
        function_kinds[change.function_kind > 0 ? change.function_kind - 1 : 0] += change.mutation == _mutation_t::function_value && change.function_kind > 0 ? 1 : 0;
        interface_kinds[change.interface_kind > 0 ? change.interface_kind - 1 : 0] += change.mutation == _mutation_t::interface && change.interface_kind > 0 ? 1 : 0;
        constant_kinds[change.constant_kind > 0 ? change.constant_kind - 1 : 0] += change.mutation == _mutation_t::constant && change.constant_kind > 0 ? 1 : 0;
        host_kinds[change.host_kind > 0 ? change.host_kind - 1 : 0] += change.mutation == _mutation_t::host && change.host_kind > 0 ? 1 : 0;
        entries_moved += change.entry_moved ? 1 : 0;
        far_entries += change.mutation == _mutation_t::directory_entry && change.after >= _FAR_ENTRY ? 1 : 0;
        moved_indices += change.expects && change.expected == bytecode::rule_t::table_index ? 1 : 0;
        // An accepted mutant's block moves into `verified_program`, which then owns the copy's allocation: no
        // misaligned copy is accepted (block_size), so the block is the allocation, exactly its size.
        bytecode::verified_program_t verified_program = {};
        bytecode::rejection_t rejection = {};
        // R22's one verdict: the check-only verifier's, run first since the loading one takes the block it accepts, is
        // the loading one's, a constant map's equal keys among the rules both hold (plans/005-data 07).
        bytecode::rejection_t checked_rejection = {};
        bytecode::verified_t checked = bytecode::verify(nullptr, &copy.program, &checked_rejection);
        bytecode::verified_t verified = bytecode::verify(nullptr, &copy.program, &rejection, &verified_program, bytecode::verify_options_t{.audit_pins = true, .stretches = true}); // the pins' counts held to their walk (06 R43)
        const char *what = nullptr;
        core::string_builder_t difference = {.bytes = {.allocator = context->allocator}};
        if (verified == bytecode::verified_t::accepted)
        {
            PYCO_SCRIPT_REQUIRE(context, bytecode::program(&verified_program)->block == copy.allocation);
            copy = {};
        }
        if (verified == bytecode::verified_t::refused || checked == bytecode::verified_t::refused)
        {
            what = "verifying it was refused on the heap";
        }
        else if (checked != verified || (verified == bytecode::verified_t::rejected && (checked_rejection.rule != rejection.rule || checked_rejection.function != rejection.function || checked_rejection.offset != rejection.offset)))
        {
            what = "the check-only verifier and the loading one gave two verdicts (R22)";
        }
        else if (_keeps_valid(change.mutation) && verified != bytecode::verified_t::accepted)
        {
            core::string_view_t rule = bytecode::rule_name(rejection.rule);
            printf("a mutation that keeps the program valid was rejected by %.*s\n", static_cast<int>(rule.length), rule.data);
            what = "a mutant that keeps the program valid was rejected";
        }
        else if (change.rejects && verified != bytecode::verified_t::rejected)
        {
            what = "an aimed mutation that only a rejection fits was accepted";
        }
        else if (change.expects && (verified != bytecode::verified_t::rejected || rejection.rule != change.expected ||
                                    (change.expects_here && (rejection.function != change.expected_function || rejection.offset != change.expected_offset))))
        {
            core::string_view_t rule = verified == bytecode::verified_t::rejected ? bytecode::rule_name(rejection.rule) : core::text("nothing, accepted");
            core::string_view_t expected = bytecode::rule_name(change.expected);
            printf("an aimed mutation, which %.*s must reject, was rejected by %.*s\n", static_cast<int>(expected.length), expected.data, static_cast<int>(rule.length), rule.data);
            what = "an aimed mutation was not rejected by its rule";
        }
        else if (verified == bytecode::verified_t::rejected)
        {
            rejected.data[static_cast<uint32_t>(rejection.rule)]++;
        }
        else
        {
            accepted++;
            kept_valid += _keeps_valid(change.mutation) ? 1 : 0;
            what = _run_accepted(context->allocator, &verified_program, _keeps_valid(change.mutation) ? &chosen.program : nullptr, BLOCK_MOST_STEPS, &random, &tally, &difference);
        }
        if (what != nullptr)
        {
            core::string_view_t anchor = chosen.example == _STRUCT_SEED ? core::text("a hand-built struct program") : specification.examples.data[chosen.example].anchor;
            printf("the bytecode fuzz, seed %llu, iteration %u: example %u (#%.*s), %s, %s at byte %u, 0x%llx to 0x%llx: %s\n", static_cast<unsigned long long>(seed), step, chosen.example, static_cast<int>(anchor.length), anchor.data,
                   chosen.optimized ? "optimized" : "at O0", _MUTATION_NAMES[static_cast<uint32_t>(change.mutation)], change.offset, static_cast<unsigned long long>(change.before), static_cast<unsigned long long>(change.after), what);
            // The mutant as it stands when it was accepted, so a finding's block is read from the log, not rebuilt from
            // its seed; a rejected one was never loaded, so its unverified block is no listing's, and the original's is
            // shown, the change at the byte above (AQ262: listing the rejected mutant's empty program read past null).
            core::string_builder_t listing = {.bytes = {.allocator = context->allocator}};
            bool loaded = verified == bytecode::verified_t::accepted;
            if (!loaded)
            {
                printf("the mutant was not loaded; the original block, the change at the byte above:\n");
            }
            if (bytecode::disassemble(loaded ? bytecode::program(&verified_program) : original, nullptr, &listing))
            {
                printf("%.*s\n", static_cast<int>(listing.bytes.count), reinterpret_cast<const char *>(listing.bytes.data));
            }
            core::destroy(&listing.bytes);
            sound = false;
        }
        core::destroy(&difference.bytes);
        bytecode::destroy(&verified_program);
        _free_copy(&copy);
    }
    printf("pyco-script-spec-tests: the bytecode fuzz: %u mutants of %u blocks, %u accepted and run, %llu runs, %llu on the VM, %llu ended by the run's cap and passed over, %llu at the work cap, %llu at the unpaid work cap, %llu functions taking a span, a function value or captures passed over, %llu calls of a host's functions\n",
           count, blocks.count, accepted, static_cast<unsigned long long>(tally.runs), static_cast<unsigned long long>(tally.vm_runs), static_cast<unsigned long long>(tally.capped), static_cast<unsigned long long>(tally.work_capped),
           static_cast<unsigned long long>(tally.unpaid), static_cast<unsigned long long>(tally.unhosted_entries), static_cast<unsigned long long>(tally.host_calls));
    PYCO_SCRIPT_CHECK(context, tally.host_calls > 0 || count < 2000);
    printf("pyco-script-spec-tests: the bytecode fuzz: %u mutants that keep their programs valid, each accepted, their runs %llu held to the original's and %llu not, the original out of budget; %u trapping runs' positions and paths read as the API reads them (%llu)\n", kept_valid, static_cast<unsigned long long>(tally.held),
           static_cast<unsigned long long>(tally.unheld), tally.traps_read, static_cast<unsigned long long>(tally.api_reads % 1000));
    PYCO_SCRIPT_CHECK(context, entries_moved > 0);
    printf("pyco-script-spec-tests: the bytecode fuzz's swaps: %u made, %u of them a debug entry with its instruction, drawn from the %u blocks with such a pair, %llu independent pairs turned away as both able to trap; its duplicates: %u made, from the %u blocks with a call without arguments\n", applied[static_cast<uint32_t>(_mutation_t::swapped)], entries_moved, entried.count, static_cast<unsigned long long>(trapping_pairs),
           applied[static_cast<uint32_t>(_mutation_t::call_duplicated)], calling.count);
    printf("pyco-script-spec-tests: the bytecode fuzz's aimed mutations: table directory entries %u moved, %u of them far past the tables, each rejected by table_extent; switches' indices %u moved past their functions' tables, each rejected by table_index; drawn from the %u blocks with a table, a trap's code from the %u with a trap, and a field reference's from the %u with an address_field\n",
           applied[static_cast<uint32_t>(_mutation_t::directory_entry)], far_entries, moved_indices, tabled.count, trapping.count, fielded.count);
    printf("pyco-script-spec-tests: the bytecode fuzz's enum mutations (005/03 C10): a constant's tag past its case count %u, a load moved into a union or made a store %u, a case row naming another case %u, a jump table's entries swapped %u, a case list changed %u, drawn from the %u blocks with an enum's record\n",
           enum_kinds[0], enum_kinds[1], enum_kinds[2], enum_kinds[3], enum_kinds[4], enumerated.count);
    for (uint32_t kind = 0; kind < _ENUM_KINDS && count >= 2000; kind++)
    {
        PYCO_SCRIPT_CHECK(context, enum_kinds[kind] > 0);
    }
    printf("pyco-script-spec-tests: the bytecode fuzz's optional mutations (005/04 R10): a constant's presence 2 %u, an empty constant given a value or a present one emptied %u, a presence's load made a store %u, a `some` naming another payload %u, a load through a reference into a value made a store %u, drawn from the %u blocks with an optional's record; on a constant with a reference %u, and the probes made one on %u (AQ336)\n",
           optional_kinds[0], optional_kinds[1], optional_kinds[2], optional_kinds[3], optional_kinds[4], optionaled.count, optional_on_nodes, noded);
    // AQ336: the corpus holds an optional constant whose payload is a node, and its mutations reach it.
    PYCO_SCRIPT_CHECK(context, noded > 0);
    for (uint32_t kind = 0; kind < _OPTIONAL_KINDS && count >= 2000; kind++)
    {
        PYCO_SCRIPT_CHECK(context, optional_kinds[kind] > 0);
    }
    printf("pyco-script-spec-tests: the bytecode fuzz's string mutations (005/05 R10): a word loaded as a scalar %u, a scalar stored into one %u, a string's bytes no UTF-8 %u, a copy made a move %u, a counted slot onto the one before %u, an address made a constant's %u, drawn from the %u blocks with a string's record\n",
           string_kinds[0], string_kinds[1], string_kinds[2], string_kinds[3], string_kinds[4], string_kinds[5], stringed.count);
    for (uint32_t kind = 0; kind < _STRING_KINDS && count >= 2000; kind++)
    {
        PYCO_SCRIPT_CHECK(context, string_kinds[kind] > 0);
    }
    printf("pyco-script-spec-tests: the bytecode fuzz's text mutations (005/05 R27): a form's kind %u, a name's byte %u, a form's operand %u, a form's children %u, a child's form %u, a format's flags %u, a text write's built-in %u, its format %u, a method's stray bit %u, a parser's T of no kind %u, a parser's T not its destination's %u\n",
           text_kinds[0], text_kinds[1], text_kinds[2], text_kinds[3], text_kinds[4], text_kinds[5], text_kinds[6], text_kinds[7], text_kinds[8], text_kinds[9], text_kinds[10]);
    for (uint32_t kind = 0; kind < _TEXT_KINDS && count >= 2000; kind++)
    {
        PYCO_SCRIPT_CHECK(context, text_kinds[kind] > 0);
    }
    printf("pyco-script-spec-tests: the bytecode fuzz's array mutations (005/06 R15): an array's length %u, a row's element type %u, a record row's record %u, a word loaded as a scalar %u, a pushed value its array's reference %u, an address made a constant's %u, a record pushed from its array's holder %u\n",
           array_kinds[0], array_kinds[1], array_kinds[2], array_kinds[3], array_kinds[4], array_kinds[5], array_kinds[6]);
    printf("pyco-script-spec-tests: the bytecode fuzz's element mutations (005/06 R43): a place retargeted %u, a mode flipped %u, a record one past %u, an index made its array's %u; aimed: a push on the base %u, a store "
           "of its word %u, a copy of it under a writable reference %u, a call passing it `&mutable` %u, a pop %u, a push on the outer array %u, a writable reference under a read one %u, the base `&mutable` beside its "
           "element %u, a store of the struct holding it %u, a result's address on an argument's %u, a write inside a fixed array under its element's reference %u, a case of the payload holding it %u, an element of a constant %u, a map write under a map value's reference %u, a writable map value reference under a read one %u, its holder made an unwritten result's (AQ265) %u, a call's argument made another reference (AQ623) %u, an optional's value where it holds none (AQ626) %u, an optional's value bound for writing in a constant %u\n",
           element_kinds[0], element_kinds[1], element_kinds[2], element_kinds[3], element_kinds[4], element_kinds[5], element_kinds[6], element_kinds[7], element_kinds[8], element_kinds[9], element_kinds[10],
           element_kinds[11], element_kinds[12], element_kinds[13], element_kinds[14], element_kinds[15], element_kinds[16], element_kinds[17], element_kinds[18], element_kinds[19], element_kinds[20], element_kinds[21], element_kinds[22]);
    for (uint32_t kind = 0; kind < _ELEMENT_KINDS && count >= 2000; kind++)
    {
        PYCO_SCRIPT_CHECK(context, element_kinds[kind] > 0);
    }
    for (uint32_t kind = 0; kind < _ARRAY_KINDS && count >= 2000; kind++)
    {
        PYCO_SCRIPT_CHECK(context, array_kinds[kind] > 0);
    }
    printf("pyco-script-spec-tests: the bytecode fuzz's map mutations (005/07 Q18): a map's length %u, two keys made equal %u, a row's record %u, a word loaded as a scalar %u, an address made a constant's %u, an "
           "inserted value its map's reference %u, a position crafted %u; aimed at its word (AQ262): a scalar loaded at 0 %u, stored at 0 %u, a field referenced at 0 %u\n",
           map_kinds[0], map_kinds[1], map_kinds[2], map_kinds[3], map_kinds[4], map_kinds[5], map_kinds[6], map_kinds[7], map_kinds[8], map_kinds[9]);
    for (uint32_t kind = 0; kind < _MAP_KINDS && count >= 2000; kind++)
    {
        PYCO_SCRIPT_CHECK(context, map_kinds[kind] > 0);
    }
    printf("pyco-script-spec-tests: the bytecode fuzz's span mutations (005/07 R27): a make undone %u, its block ended before its call %u, made twice %u, made from a made span %u, a writable one made read %u, a "
           "make's record %u, a scalar element read past its bytes %u, written through a read span %u, a struct's field a span %u\n",
           span_kinds[0], span_kinds[1], span_kinds[2], span_kinds[3], span_kinds[4], span_kinds[5], span_kinds[6], span_kinds[7], span_kinds[8]);
    for (uint32_t kind = 0; kind < _SPAN_KINDS && count >= 2000; kind++)
    {
        PYCO_SCRIPT_CHECK(context, span_kinds[kind] > 0);
    }
    printf("pyco-script-spec-tests: the bytecode fuzz's vector mutations (005/08 R11, R12): a destination moved onto a source %u, a count %u, a component %u, a swizzle's other a scalar (AQ276) %u, a quat's or a matrix's row made another's (08-2) %u; "
           "21's coded rows (005/09 R17): a code past the routine's %u, a code of fewer operands %u, an unused operand nonzero %u; 21's matrix rows (09-4): a code past the routine's %u, "
           "a count %u\n",
           vector_kinds[0], vector_kinds[1], vector_kinds[2], vector_kinds[3], vector_kinds[4], vector_kinds[5], vector_kinds[6], vector_kinds[7], vector_kinds[8], vector_kinds[9]);
    for (uint32_t kind = 0; kind < _VECTOR_KINDS && count >= 2000; kind++)
    {
        PYCO_SCRIPT_CHECK(context, vector_kinds[kind] > 0);
    }
    printf("pyco-script-spec-tests: the bytecode fuzz's function value mutations (006/01 Q11): a signature's type %u, mode %u, count %u, slot's record %u; a record's signature %u; a make's function %u, "
           "captures %u; a call's signature %u, value %u\n",
           function_kinds[0], function_kinds[1], function_kinds[2], function_kinds[3], function_kinds[4], function_kinds[5], function_kinds[6], function_kinds[7], function_kinds[8]);
    for (uint32_t kind = 0; kind < _FUNCTION_KINDS && count >= 2000; kind++)
    {
        PYCO_SCRIPT_CHECK(context, function_kinds[kind] > 0);
    }
    printf("pyco-script-spec-tests: the bytecode fuzz's interface value mutations (006/02 R13): a table's function %u, held type %u, interface %u, run %u; a member's signature %u, `mutable` bit %u; "
           "a make's table %u; a member call's signature %u, row %u, value %u; a slot compared %u (AQ435), read as a scalar %u (AQ437)\n",
           interface_kinds[0], interface_kinds[1], interface_kinds[2], interface_kinds[3], interface_kinds[4], interface_kinds[5], interface_kinds[6], interface_kinds[7], interface_kinds[8], interface_kinds[9],
           interface_kinds[10], interface_kinds[11]);
    for (uint32_t kind = 0; kind < _INTERFACE_KINDS && count >= 2000; kind++)
    {
        PYCO_SCRIPT_CHECK(context, interface_kinds[kind] > 0);
    }
    printf("pyco-script-spec-tests: the bytecode fuzz's mutations of a constant read in place (006/05 R16): a slot's address made one's %u; one made another of its record %u, of another record %u, one held apart %u, "
           "none %u\n",
           constant_kinds[0], constant_kinds[1], constant_kinds[2], constant_kinds[3], constant_kinds[4]);
    for (uint32_t kind = 0; kind < _CONSTANT_KINDS && count >= 2000; kind++)
    {
        PYCO_SCRIPT_CHECK(context, constant_kinds[kind] > 0);
    }
    printf("pyco-script-spec-tests: the bytecode fuzz's mutations of a declared layout or a host's record (007/01): its size %u, its alignment %u, a field onto another %u, past the size %u, its record's place %u, a word moved %u; "
           "a type past the forms %u, one twice %u; a constant's form %u, value %u, name %u; "
           "a function's effect %u, signature %u, type %u, form %u, trap %u, a name of theirs %u, a call's past the last %u, a word moved %u, a call of another %u, an effect made another %u\n",
           host_kinds[0], host_kinds[1], host_kinds[2], host_kinds[3], host_kinds[4], host_kinds[5], host_kinds[6], host_kinds[7], host_kinds[8], host_kinds[9], host_kinds[10], host_kinds[11], host_kinds[12],
           host_kinds[13], host_kinds[15], host_kinds[16], host_kinds[14], host_kinds[17], host_kinds[18], host_kinds[19], host_kinds[20]);
    for (uint32_t kind = 0; kind < _HOST_KINDS && count >= 2000; kind++)
    {
        PYCO_SCRIPT_CHECK(context, host_kinds[kind] > 0);
    }
    printf("pyco-script-spec-tests: the bytecode fuzz's mutations as made:");
    for (uint32_t mutation = 0; mutation < static_cast<uint32_t>(_mutation_t::count); mutation++)
    {
        printf("%s %s %u", mutation > 0 ? "," : "", _MUTATION_NAMES[mutation], applied[mutation]);
    }
    printf("\n");
    core::string_builder_t line = {.bytes = {.allocator = context->allocator}};
    bool written = core::append(&line, core::text("pyco-script-spec-tests: the bytecode fuzz's rejections by rule:"));
    for (uint32_t rule = 0; rule < bytecode::rule_count() && written; rule++)
    {
        if (rejected.data[rule] > 0)
        {
            written = core::append(&line, core::text(" ")) && core::append(&line, bytecode::rule_name(static_cast<bytecode::rule_t>(rule))) && core::append(&line, core::text(" ")) && core::append_unsigned(&line, rejected.data[rule]);
        }
    }
    printf("%.*s\n", static_cast<int>(line.bytes.count), line.bytes.data);
    // The rules no mutant broke, named, which the coverage run reports as the verifier's unreached rules (R5).
    core::clear(&line.bytes);
    uint32_t unbroken = 0;
    written = written && core::append(&line, core::text("pyco-script-spec-tests: the bytecode fuzz's rules no mutant broke:"));
    for (uint32_t rule = 0; rule < bytecode::rule_count() && written; rule++)
    {
        if (rejected.data[rule] == 0)
        {
            written = core::append(&line, core::text(unbroken > 0 ? ", " : " ")) && core::append(&line, bytecode::rule_name(static_cast<bytecode::rule_t>(rule)));
            unbroken++;
        }
    }
    written = written && core::append(&line, core::text(unbroken == 0 ? " none" : ""));
    printf("%.*s\n", static_cast<int>(line.bytes.count), line.bytes.data);
    PYCO_SCRIPT_CHECK(context, sound && written);
    // The memory mutations made, each having found a word or an operand to change (plans/005-data 01 R20).
    PYCO_SCRIPT_CHECK(context, applied[static_cast<uint32_t>(_mutation_t::memory_section)] > 0 && applied[static_cast<uint32_t>(_mutation_t::memory_operand)] > 0);
    // AQ295: a record's kind made another, held above none in a run of any size worth a census.
    PYCO_SCRIPT_CHECK(context, count < 2000 || applied[static_cast<uint32_t>(_mutation_t::record_kind)] > 0);
    // The passes that keep a block's length (005/11 R7), each made in a run of the default's size.
    PYCO_SCRIPT_CHECK(context, count < 2000 || (applied[static_cast<uint32_t>(_mutation_t::zeroed)] > 0 && applied[static_cast<uint32_t>(_mutation_t::replaced)] > 0));
    core::destroy(&line.bytes);
    core::destroy(&spread.bytes);
    core::destroy(&rejected);
    core::destroy(&calling);
    core::destroy(&tabled);
    core::destroy(&fielded);
    core::destroy(&enumerated);
    core::destroy(&optionaled);
    core::destroy(&stringed);
    for (core::array_t<uint32_t> &list : enumerated_by)
    {
        core::destroy(&list);
    }
    for (core::array_t<uint32_t> &list : optionaled_by)
    {
        core::destroy(&list);
    }
    for (core::array_t<uint32_t> &list : stringed_by)
    {
        core::destroy(&list);
    }
    for (core::array_t<uint32_t> &list : texted_by)
    {
        core::destroy(&list);
    }
    for (core::array_t<uint32_t> &list : arrayed_by)
    {
        core::destroy(&list);
    }
    for (core::array_t<uint32_t> &list : elemented_by)
    {
        core::destroy(&list);
    }
    for (core::array_t<uint32_t> &list : mapped_by)
    {
        core::destroy(&list);
    }
    for (core::array_t<uint32_t> &list : spanned_by)
    {
        core::destroy(&list);
    }
    for (core::array_t<uint32_t> &list : vectored_by)
    {
        core::destroy(&list);
    }
    for (core::array_t<uint32_t> &list : functioned_by)
    {
        core::destroy(&list);
    }
    for (core::array_t<uint32_t> &list : interfaced_by)
    {
        core::destroy(&list);
    }
    for (core::array_t<uint32_t> &list : constanted_by)
    {
        core::destroy(&list);
    }
    for (core::array_t<uint32_t> &list : hosted_by)
    {
        core::destroy(&list);
    }
    core::destroy(&entried);
    core::destroy(&trapping);
    core::destroy(&structured);
    core::destroy(&kinded);
    for (uint32_t index = 0; index < blocks.count; index++)
    {
        bytecode::destroy(&blocks.data[index].program);
    }
    core::destroy(&blocks);
    spec::destroy(&specification);
    core::destroy(&directory_text);
}

// ---- the block target (plans/003 10 R18, R20) -----------------------------------------------------------------------

bool block_verdict(const uint8_t *data, size_t size, bytecode::verified_t *verified, bytecode::rule_t *rule)
{
    // The verifier's verdict on a block's bytes, copied to an allocation of exactly their size as fuzz_block copies
    // them, so a corpus block is held to the verdict its file records (AQ73). False when the copy was refused.
    _copy_t copy = {};
    if (size == 0 || !_copy(data, static_cast<uint32_t>(size), 0, &copy))
    {
        return false;
    }
    bytecode::rejection_t rejection = {};
    *verified = bytecode::verify(nullptr, &copy.program, &rejection);
    *rule = rejection.rule;
    _free_copy(&copy);
    return true;
}

// The block target's inputs a run's cap ended (AQ161), which blocks_fuzzed_by_coverage's last line counts.
static uint64_t _capped_blocks = 0;
// And those a run of which the input's work ended (AQ200), and its unpaid work (AQ201).
static uint64_t _work_capped_blocks = 0;
static uint64_t _unpaid_blocks = 0;

bool fuzz_block(void *user_data, const uint8_t *data, size_t size)
{
    // The bytes are the block, copied to an allocation of exactly their size and verified on the heap, whose verdict
    // is accepted or rejected and never refused; an accepted block is run as the fuzz runs an accepted mutant
    // (_run_accepted), its arguments drawn from a generator seeded by the block's own bytes, so an input runs alike
    // every time. False with the failure printed.
    test::context_t *context = static_cast<test::context_t *>(user_data);
    _copy_t copy = {};
    const char *what = nullptr;
    bytecode::verified_program_t verified_program = {};
    core::string_builder_t difference = {.bytes = {.allocator = context->allocator}};
    if (size == 0 || !_copy(data, static_cast<uint32_t>(size), 0, &copy))
    {
        what = size == 0 ? nullptr : "its copy was refused on the heap";
    }
    else
    {
        bytecode::rejection_t rejection = {};
        bytecode::verified_t verified = bytecode::verify(nullptr, &copy.program, &rejection, &verified_program);
        if (verified == bytecode::verified_t::refused)
        {
            what = "verifying it was refused on the heap";
        }
        else if (verified == bytecode::verified_t::accepted)
        {
            copy = {}; // the block is the verified program's now
            uint64_t hash = 0xCBF29CE484222325ull;
            for (size_t at = 0; at < size; at++)
            {
                hash = (hash ^ data[at]) * 0x100000001B3ull;
            }
            test::random_t random = {.state = hash};
            _tally_t tally = {};
            what = _run_accepted(context->allocator, &verified_program, nullptr, block_step_budget(size, _block_work), &random, &tally, &difference);
            _capped_blocks += tally.capped > 0 ? 1 : 0;
            _work_capped_blocks += tally.work_capped > 0 ? 1 : 0;
            _unpaid_blocks += tally.unpaid > 0 ? 1 : 0;
        }
    }
    if (what != nullptr)
    {
        // The input itself, so a finding needs no rerun to be read (AQ153's kind, AQ161).
        printf("fuzz failure: the block target: %s\nthe block, %u bytes:", what, static_cast<uint32_t>(size));
        for (size_t at = 0; at < size; at++)
        {
            printf("%s%02x", at % 32 == 0 ? "\n" : "", data[at]);
        }
        printf("\n");
    }
    core::destroy(&difference.bytes);
    bytecode::destroy(&verified_program);
    _free_copy(&copy);
    return what == nullptr;
}

// `--fuzz-block-cost` (AQ178's question of the block target): blocks that run to their budget, compiled from shapes
// of many functions, each run by the target as an accepted block's functions are (_run_accepted), at four sizes up to
// the target's maximum, the processor time of each printed with its block's bytes and the budget its size gives. A
// loop function's body is `per` statements in a `while` to 2^31; a calling shape's loop calls a function of that body.
// The cost is the functions run times the budget times a body, so for a block of a given size every split into
// functions costs alike, and the loops shape, a full body a step, is the worst; the large bodies' shape (2,000
// statements a function) shows that. A function's argument is drawn at random, so it is masked before any arithmetic,
// or most runs would trap at their first statement. A shape whose functions did not end at their budget fails the
// calibration, as a shape that made no run fails the source target's (AQ178). `--fuzz-block-work=<n>` measures under
// another WORK.
//
// AQ200's shapes, which make bytes, measured under the input's work (`--fuzz-work-bytes=<n>` for another bound):
// a wide `text`, AQ200's own, appended to a growing string each step and that whole string `per` times into an
// emptied one, to the budget; many functions of no loop, each doubling a 65,535-wide `text` 8 times, to 16 MB, and
// appending it `per` times into an emptied string, to the block's largest size, which make their bytes with no step,
// the first function's past the bound and the rest refused at once; and, making none, two fixed arrays of half the
// run's cap together copied and compared each step, to the unpaid cap (AQ201's class; AQ251). A shape that makes bytes,
// or does work no step pays, must end at the input's work, else it measured something else.
enum class _block_kind_t : uint32_t
{
    arithmetic, // a loop of `per` statements, or a loop calling a function of them
    returns,    // the self-test's plant: functions that return at once
    wide_text,  // AQ200: a wide text grown and appended whole into an emptied string `per` times a step
    straight,   // AQ200: `per` wide texts appended into an emptied string, no loop
    frame,      // AQ200: two fixed arrays of `_frame_bytes`, one copied and the two compared each step
    unpaid,     // AQ201: `head`, then `body` `per` times a step, to the budget
    element,    // R43: arrays nested to the record depth's most, a reference loop at each level, `per` writes inside
};

struct _block_shape_t
{
    const char *name;
    bool calls;
    uint32_t per;
    _block_kind_t kind;
    const char *head; // an `unpaid` shape's statements before its loop, `x` its result
    const char *body; // and its loop's body
    const char *declarations; // what the block declares before its functions, or none
};

// AQ201's shapes' two long equal strings, `s` and `t`: a 65,535-wide `text` doubled 8 times, 16 MB, and a copy.
#define PYCO_SCRIPT_LONG_STRINGS "    s := \"{n:65535}\"\n    s += s\n    s += s\n    s += s\n    s += s\n    s += s\n    s += s\n    s += s\n    s += s\n    t := \"\"\n    t += s\n"

// The frame shape's fixed arrays' bytes in all, two `[N]int`s: half the run's cap (differential::RUN_BYTES_MOST), the
// rest left to the evaluator's own needs, unless `--fuzz-frame-bytes=<n>` measures another first. The frame is made at
// the call, so a frame past the cap ends every run at the cap and none at the unpaid work the shape is there to
// measure (AQ251: 2^30, half the frame memory a function may hold, E9916, since 06-2g).
static uint64_t _frame_bytes = differential::RUN_BYTES_MOST / 2;

void set_frame_bytes(uint64_t bytes)
{
    _frame_bytes = bytes;
}

// The cost shapes' filter (`--fuzz-cost-shape=<text>`): a part of a shape's name, or null for every shape.
static const char *_cost_shape = nullptr;

void set_cost_shape(const char *text)
{
    _cost_shape = text;
}

bool cost_shape_chosen(const char *name)
{
    return _cost_shape == nullptr || strstr(name, _cost_shape) != nullptr;
}

// R43's shape: an array of arrays nested to the record depth's most around a `cell`, a `for &mutable` loop at each
// level inside the budget's loop, so as many element references are live at once as the nesting is deep, each chain
// as long, and `per` writes through the innermost one: the block's time is the verifier's pins and the runs' steps.
static bool _element_shape_function(uint32_t function, uint32_t per, core::string_builder_t *built)
{
    constexpr uint32_t LEVELS = bytecode::RECORD_DEPTH_MAXIMUM - 1;
    char line[128];
    snprintf(line, sizeof(line), "f%u :: function(n int) int {\n    x := 0\n    g := ", function);
    bool made = core::append(built, core::text(line));
    for (uint32_t level = 0; level < LEVELS && made; level++)
    {
        made = core::append(built, core::text("["));
    }
    made = made && core::append(built, core::text("cell{ .x = n & 1023 }")); // so `x * 3` never overflows, as the loops' `x` is
    for (uint32_t level = 0; level < LEVELS && made; level++)
    {
        made = core::append(built, core::text("]"));
    }
    made = made && core::append(built, core::text("\n    i := 0\n    while i < 2147483647 {\n        i += 1\n"));
    for (uint32_t level = 1; level <= LEVELS && made; level++)
    {
        if (level == 1)
        {
            snprintf(line, sizeof(line), "        for &mutable a1 in g {\n");
        }
        else
        {
            snprintf(line, sizeof(line), "        for &mutable a%u in a%u {\n", level, level - 1);
        }
        made = core::append(built, core::text(line));
    }
    snprintf(line, sizeof(line), "            a%u.x = (a%u.x * 3 + i) & 1023\n", LEVELS, LEVELS);
    for (uint32_t statement = 0; statement < per && made; statement++)
    {
        made = core::append(built, core::text(line));
    }
    snprintf(line, sizeof(line), "            x = a%u.x\n", LEVELS);
    made = made && core::append(built, core::text(line));
    for (uint32_t level = 0; level < LEVELS && made; level++)
    {
        made = core::append(built, core::text("        }\n"));
    }
    return made && core::append(built, core::text("    }\n    return x\n}\n\n"));
}

static bool _block_shape_text(const _block_shape_t &shape, uint32_t functions, core::string_builder_t *built)
{
    core::clear(&built->bytes);
    char line[256];
    bool made = shape.declarations == nullptr || core::append(built, core::text(shape.declarations));
    for (uint32_t function = 0; function < functions && made; function++)
    {
        if (shape.kind == _block_kind_t::element)
        {
            made = _element_shape_function(function, shape.per, built);
            continue;
        }
        const char *body = "        x = (x * 3 + i) & 1023\n";
        if (shape.kind == _block_kind_t::wide_text)
        {
            snprintf(line, sizeof(line), "f%u :: function(n int) int {\n    s := \"\"\n    t := \"\"\n    i := 0\n    while i < 2147483647 {\n        i += 1\n        s += \"{i:65535}\"\n", function);
            body = "        t = \"\"\n        t += s\n";
        }
        else if (shape.kind == _block_kind_t::straight)
        {
            snprintf(line, sizeof(line), "f%u :: function(n int) int {\n    s := \"{n:65535}\"\n    s += s\n    s += s\n    s += s\n    s += s\n    s += s\n    s += s\n    s += s\n    s += s\n    t := \"\"\n", function);
            body = "    t = \"\"\n    t += s\n";
        }
        else if (shape.kind == _block_kind_t::unpaid)
        {
            snprintf(line, sizeof(line), "f%u :: function(n int) int {\n    x := 0\n", function);
            made = core::append(built, core::text(line)) && core::append(built, core::text(shape.head));
            snprintf(line, sizeof(line), "    i := 0\n    while i < 2147483647 {\n        i += 1\n");
            body = shape.body;
        }
        else if (shape.kind == _block_kind_t::frame)
        {
            uint32_t elements = static_cast<uint32_t>(_frame_bytes / 2 / 4);
            snprintf(line, sizeof(line), "f%u :: function(n int) int {\n    a := [%u]int{}\n    b := [%u]int{}\n    x := 0\n    i := 0\n    while i < 2147483647 {\n        i += 1\n", function, elements, elements);
            body = "        b = a\n        x += if a == b then 1 else 0\n";
        }
        else if (shape.calls)
        {
            snprintf(line, sizeof(line), "g%u :: function(n int) int {\n    x := n & 1023\n", function);
            body = "    x = (x * 3 + n) & 1023\n";
        }
        else
        {
            snprintf(line, sizeof(line), shape.kind == _block_kind_t::arithmetic ? "f%u :: function(n int) int {\n    x := n & 1023\n    i := 0\n    while i < 2147483647 {\n        i += 1\n" : "f%u :: function(n int) int {\n    x := n & 1023\n    i := 0\n", function);
        }
        made = made && core::append(built, core::text(line));
        for (uint32_t statement = 0; statement < shape.per && made; statement++)
        {
            made = core::append(built, core::text(body));
        }
        if (shape.kind == _block_kind_t::wide_text)
        {
            snprintf(line, sizeof(line), "    }\n    return t.length()\n}\n\n");
        }
        else if (shape.kind == _block_kind_t::straight)
        {
            snprintf(line, sizeof(line), "    return t.length()\n}\n\n");
        }
        else if (shape.kind == _block_kind_t::frame || shape.kind == _block_kind_t::unpaid)
        {
            snprintf(line, sizeof(line), "    }\n    return x\n}\n\n");
        }
        else if (shape.calls)
        {
            snprintf(line, sizeof(line), "    return x\n}\n\nh%u :: function(n int) int {\n    total := n & 1023\n    for i in 0 ..< 2147483647 {\n        total = (total + g%u(i)) & 1023\n    }\n    return total\n}\n\n", function, function);
        }
        else
        {
            snprintf(line, sizeof(line), shape.kind == _block_kind_t::arithmetic ? "    }\n    return x\n}\n\n" : "    return x\n}\n\n");
        }
        made = made && core::append(built, core::text(line));
    }
    return made && core::append(built, core::text("main :: function() int {\n    return 0\n}\n"));
}

// One shape of `functions` functions compiled and run through the target: false when it was not generated or passed
// `maximum_size`; else `*passed`, its time, its block's bytes, the runs its functions ended at their budget, and
// whether the input's work ended a run of it (AQ200).
static bool _block_shape_cost(test::context_t *context, spec::specification_t *specification, const _block_shape_t &shape, uint32_t functions, uint32_t maximum_size, core::string_builder_t *built, bool *passed, double *nanoseconds,
                              uint32_t *bytes, uint64_t *budget_runs, bool *worked)
{
    bool fits = false;
    if (_block_shape_text(shape, functions, built))
    {
        core::string_view_t text = {.data = built->bytes.data, .length = built->bytes.count};
        uint32_t example = specification->examples.count;
        if (_add_own(specification, &text, 1))
        {
            spec::compiled_t compiled = {.allocator = context->allocator};
            const bytecode::program_t *program = spec::compile(specification, example, &compiled) ? bytecode::program(&compiled.bytecode) : nullptr;
            fits = program != nullptr && program->block != nullptr && program->size <= maximum_size;
            if (fits)
            {
                uint64_t before = _budget_runs;
                uint64_t worked_before = _work_capped_blocks + _unpaid_blocks;
                test::thread_clock_t clock = test::this_thread_clock();
                uint64_t started = test::thread_nanoseconds(clock);
                *passed = fuzz_block(context, program->block, program->size);
                *nanoseconds = static_cast<double>(test::thread_nanoseconds(clock) - started);
                test::release_thread_clock(clock);
                *bytes = program->size;
                *budget_runs = _budget_runs - before;
                *worked = _work_capped_blocks + _unpaid_blocks > worked_before;
            }
            spec::destroy(&compiled);
            specification->examples.count--;
            specification->files.count--;
        }
    }
    return fits;
}

void block_cost(test::context_t *context, uint32_t maximum_size)
{
    spec::specification_t specification = {};
    PYCO_SCRIPT_REQUIRE(context, read_docs(context, &specification));
    core::string_builder_t built = {.bytes = {.allocator = context->allocator}};
    const _block_shape_t shapes[] = {{"loops to the budget", false, 200, _block_kind_t::arithmetic},
                                     {"calls to the budget", true, 200, _block_kind_t::arithmetic},
                                     {"large bodies to the budget", false, 2000, _block_kind_t::arithmetic},
                                     {"element writes under reference loops nested to the record depth's most (R43)", false, 200, _block_kind_t::element, nullptr, nullptr, "cell :: struct { x int, y int }\n\n"},
                                     {"a wide text appended whole to the budget (AQ200)", false, 16, _block_kind_t::wide_text},
                                     {"wide texts appended with no step, to the largest size (AQ200)", false, 200, _block_kind_t::straight},
                                     {"two fixed arrays of half the run's cap copied and compared to the unpaid cap (AQ200, AQ251)", false, 1, _block_kind_t::frame},
                                     {"two long equal strings compared (AQ201)", false, 4, _block_kind_t::unpaid, PYCO_SCRIPT_LONG_STRINGS, "        x += if s == t then 1 else 0\n"},
                                     {"a long text searched for an absent pattern (AQ201)", false, 4, _block_kind_t::unpaid, PYCO_SCRIPT_LONG_STRINGS, "        x += if s.contains(\"      z\") then 1 else 0\n"},
                                     {"an insert and a remove at a large array's front (AQ201)", false, 4, _block_kind_t::unpaid, "    f := [1000000]int{}\n    a := f[0 ..< 1000000]\n",
                                      "        a.insert(0, i)\n        _ = a.remove(0)\n"},
                                     {"a large fixed array searched for an absent value (AQ201)", false, 4, _block_kind_t::unpaid, "    f := [4000000]int{}\n", "        x += if f.contains(-1) then 1 else 0\n"},
                                     {"long equal strings' array searched for a longer one (AQ201)", false, 4, _block_kind_t::unpaid, PYCO_SCRIPT_LONG_STRINGS "    u := t\n    u += \"!\"\n    a := [s, s, s, s]\n",
                                      "        x += if a.contains(u) then 1 else 0\n"},
                                     {"large fixed arrays' array searched for another (AQ201)", false, 4, _block_kind_t::unpaid, "    g := [100000]int{}\n    a := [g, g, g, g]\n    h := g\n    h[99999] = 1\n",
                                      "        x += if a.contains(h) then 1 else 0\n"},
                                     {"long equal strings sorted (AQ201)", false, 1, _block_kind_t::unpaid, PYCO_SCRIPT_LONG_STRINGS "    a := [s, t, s, t, s, t, s, t]\n", "        a.sort()\n"},
                                     {"empty strings' fixed array copied and zeroed (AQ204)", false, 4, _block_kind_t::unpaid, "    a := [100000]string{}\n    b := [100000]string{}\n",
                                      "        b = a\n        b = [100000]string{}\n"},
                                     // 005/07 R13's, as the source target's (coverage_runs.cpp)
                                     {"a long string key looked up (R13)", false, 4, _block_kind_t::unpaid, PYCO_SCRIPT_LONG_STRINGS "    m := [s: 1]\n", "        x += m[t] ?? 0\n"},
                                     {"a map grown at its back and emptied at its front (R13)", false, 4, _block_kind_t::unpaid, "    m := [0: 0]\n    j := 1\n    k := 0\n",
                                      "        m[j] = j\n        m[j + 1] = j\n        j += 2\n        _ = m.remove(k)\n        k += 1\n"},
                                     {"a growing map looked up for an absent key (R13)", false, 4, _block_kind_t::unpaid, "    m := [0: 0]\n    j := 1\n", "        m[j] = j\n        j += 1\n        x += m[-1] ?? 0\n"},
                                     {"a struct of strings' fixed array copied and zeroed (AQ204)", false, 4, _block_kind_t::unpaid, "    a := [50000]w{}\n    b := [50000]w{}\n",
                                      "        b = a\n        b = [50000]w{}\n", "w :: struct { a string = \"ab\", b string = \"cd\" }\n\n"},
                                     // AQ354's, as the source target's (coverage_runs.cpp)
                                     {"a text padded a character at a time (AQ354)", false, 4, _block_kind_t::unpaid, "", "        x += strings.pad_left(\"\", 1000000, ' ').length()\n", "import strings\n\n"},
                                     {"a long digit text parsed (AQ354)", false, 4, _block_kind_t::unpaid, "    d := strings.pad_left(\"1\", 1000000, '0')\n", "        x += strings.parse_int[int](d) ?? 0\n", "import strings\n\n"},
                                     {"a one-byte text repeated (AQ354)", false, 4, _block_kind_t::unpaid, "", "        x += strings.repeat(\"a\", 1000000).length()\n", "import strings\n\n"},
                                     {"many empty parts joined (AQ354)", false, 4, _block_kind_t::unpaid, "    e := [1000000]string{}\n    p := e[0 ..< 1000000]\n", "        x += strings.join(p, \"\").length()\n", "import strings\n\n"},
                                     {"a long text's case changed (AQ354)", false, 4, _block_kind_t::unpaid, "    t := strings.pad_left(\"\", 1000000, 'a')\n", "        x += strings.to_upper(t).length()\n", "import strings\n\n"},
                                     {"a long text to bytes and back (AQ354)", false, 4, _block_kind_t::unpaid, "    t := strings.pad_left(\"\", 1000000, 'a')\n", "        x += (strings.from_bytes(strings.to_bytes(t)) ?? \"\").length()\n", "import strings\n\n"}};
    double most = 0;
    for (const _block_shape_t &shape : shapes)
    {
        if (!cost_shape_chosen(shape.name))
        {
            continue;
        }
        // One function's bytes, then four sizes aimed at an eighth, a quarter, a half and all of the maximum; the
        // shapes that make bytes, and the frame's, one size each: one function to its budget, or the largest block.
        bool passed = false;
        double taken = 0;
        uint32_t bytes = 0;
        uint64_t ended = 0;
        bool worked = false;
        PYCO_SCRIPT_REQUIRE(context, _block_shape_cost(context, &specification, shape, 1, maximum_size, &built, &passed, &taken, &bytes, &ended, &worked));
        const uint32_t one = bytes;
        const uint32_t EIGHTHS[] = {1, 2, 4, 8};
        bool makes = shape.kind == _block_kind_t::wide_text || shape.kind == _block_kind_t::straight || shape.kind == _block_kind_t::unpaid || shape.kind == _block_kind_t::frame;
        for (uint32_t eighths : EIGHTHS)
        {
            bool once = shape.kind == _block_kind_t::wide_text || shape.kind == _block_kind_t::frame || shape.kind == _block_kind_t::unpaid;
            if ((once && eighths != 1) || (shape.kind == _block_kind_t::straight && eighths != 8))
            {
                continue;
            }
            uint32_t functions = once ? 1 : static_cast<uint32_t>(static_cast<uint64_t>(maximum_size) * eighths / 8 * 97 / 100 / one);
            functions = functions > 0 ? functions : 1;
            bool fits = false;
            while (functions > 0 && !(fits = _block_shape_cost(context, &specification, shape, functions, maximum_size, &built, &passed, &taken, &bytes, &ended, &worked)))
            {
                functions = functions * 95 / 100;
            }
            PYCO_SCRIPT_CHECK(context, fits && passed);
            // Every loop function, or every calling one, ends at its budget; fewer means a run that trapped or
            // returned, which times something else. A shape that makes bytes ends at the input's work instead.
            bool reached = makes ? worked : ended >= functions;
            PYCO_SCRIPT_CHECK(context, reached);
            printf("pyco-script-spec-tests: the block target's cost: %s, %u functions of %u statements, %u bytes of block, budget %llu steps, work %llu bytes: %.1f ms%s\n", shape.name, functions, shape.per, bytes,
                   static_cast<unsigned long long>(block_step_budget(bytes, _block_work)), static_cast<unsigned long long>(differential::work_bytes()), taken / 1e6,
                   reached ? "" : makes ? ", THE INPUT'S WORK ENDED NO RUN" : ", NOT EVERY FUNCTION RAN TO ITS BUDGET");
            if (!reached && !makes)
            {
                printf("pyco-script-spec-tests:   %llu of its %u functions' runs ended at the budget; the input's work or unpaid work ended one: %u\n", static_cast<unsigned long long>(ended), functions, worked ? 1u : 0u);
            }
            most = taken > most ? taken : most;
        }
    }
    printf("pyco-script-spec-tests: the block target's cost under WORK %llu and a work of %llu bytes at %u bytes: at most %.1f ms\n", static_cast<unsigned long long>(_block_work), static_cast<unsigned long long>(differential::work_bytes()), maximum_size, most / 1e6);
    core::destroy(&built.bytes);
    spec::destroy(&specification);
}

void a_block_shape_not_run_to_its_budget_is_caught(test::context_t *context)
{
    // A planted shape whose functions return at once ends no run at its budget, so the calibration would refuse it;
    // a loop shape of the same functions ends every one there; and a shape that makes bytes ends at the input's work
    // (AQ200), tallied apart from the live cap's.
    spec::specification_t specification = {};
    PYCO_SCRIPT_REQUIRE(context, read_docs(context, &specification));
    core::string_builder_t built = {.bytes = {.allocator = context->allocator}};
    const _block_shape_t planted = {"planted", false, 10, _block_kind_t::returns};
    const _block_shape_t looping = {"looping", false, 10, _block_kind_t::arithmetic};
    bool passed = false;
    double taken = 0;
    uint32_t bytes = 0;
    uint64_t ended = 0;
    bool worked = false;
    PYCO_SCRIPT_CHECK(context, _block_shape_cost(context, &specification, planted, 3, 1u << 20, &built, &passed, &taken, &bytes, &ended, &worked) && passed);
    PYCO_SCRIPT_CHECK(context, ended == 0 && !worked);
    PYCO_SCRIPT_CHECK(context, _block_shape_cost(context, &specification, looping, 3, 1u << 20, &built, &passed, &taken, &bytes, &ended, &worked) && passed);
    PYCO_SCRIPT_CHECK(context, ended >= 3 && !worked);
    // AQ200: AQ200's own shape, one function, passes, its run passed over at the input's work and tallied there.
    const _block_shape_t wide = {"wide", false, 16, _block_kind_t::wide_text};
    PYCO_SCRIPT_CHECK(context, _block_shape_cost(context, &specification, wide, 1, 1u << 20, &built, &passed, &taken, &bytes, &ended, &worked) && passed);
    PYCO_SCRIPT_CHECK(context, worked);
    // AQ201's: two long equal strings compared each step, passed over at the unpaid work's cap, tallied there.
    const _block_shape_t compared = {"compared", false, 4, _block_kind_t::unpaid, PYCO_SCRIPT_LONG_STRINGS, "        x += if s == t then 1 else 0\n"};
    uint64_t unpaid_before = _unpaid_blocks;
    PYCO_SCRIPT_CHECK(context, _block_shape_cost(context, &specification, compared, 1, 1u << 20, &built, &passed, &taken, &bytes, &ended, &worked) && passed);
    PYCO_SCRIPT_CHECK(context, worked && _unpaid_blocks > unpaid_before);
    core::destroy(&built.bytes);
    spec::destroy(&specification);
}

void the_block_budget_falls_with_size(test::context_t *context)
{
    PYCO_SCRIPT_CHECK(context, block_step_budget(0, 1000000) == BLOCK_MOST_STEPS);
    PYCO_SCRIPT_CHECK(context, block_step_budget(500, 1000000) == BLOCK_MOST_STEPS);
    PYCO_SCRIPT_CHECK(context, block_step_budget(501, 1000000) == 1996);
    PYCO_SCRIPT_CHECK(context, block_step_budget(4000, 1000000) == 250);
    PYCO_SCRIPT_CHECK(context, block_step_budget(15625, 1000000) == 64);
    PYCO_SCRIPT_CHECK(context, block_step_budget(62500, 1000000) == BLOCK_FLOOR_STEPS);
    PYCO_SCRIPT_CHECK(context, block_step_budget(787296, 1000000) == BLOCK_FLOOR_STEPS);
}

size_t mutate_block(void *user_data, test::random_t *random, uint8_t *data, size_t size, size_t capacity)
{
    // One of the fuzz's mutations (_mutate_copy), drawn by the engine's generator, of a block the verifier accepts,
    // since the structured ones read its header and functions as valid; 0 for any other block, and for a mutant that
    // does not fit. The block misaligned is no mutation of bytes, which the target copies to an allocation of their
    // own, so it is cut short instead.
    PYCO_SCRIPT_UNUSED(user_data);
    _copy_t copy = {};
    if (size == 0 || !_copy(data, static_cast<uint32_t>(size), 0, &copy))
    {
        return 0;
    }
    bytecode::verified_program_t verified_program = {};
    bytecode::rejection_t rejection = {};
    if (bytecode::verify(nullptr, &copy.program, &rejection, &verified_program) != bytecode::verified_t::accepted)
    {
        _free_copy(&copy);
        return 0;
    }
    copy = {};
    const bytecode::program_t *original = bytecode::program(&verified_program);
    _copy_t mutant = {};
    size_t made = 0;
    if (_copy(original->block, original->size, 0, &mutant))
    {
        _mutation_t mutation = static_cast<_mutation_t>(test::below(random, static_cast<uint32_t>(_mutation_t::count)));
        mutation = mutation == _mutation_t::misaligned ? _mutation_t::cut : mutation;
        _change_t change = {};
        if (_mutate_copy(&verified_program, mutation, &mutant, random, &change) && mutant.program.size <= capacity)
        {
            memcpy(data, mutant.program.block, mutant.program.size);
            made = mutant.program.size;
        }
    }
    _free_copy(&mutant);
    bytecode::destroy(&verified_program);
    return made;
}

void blocks_fuzzed_by_coverage(test::context_t *context)
{
    // R20: the block target run by the coverage-guided engine (tests/fuzzer), its corpus grown from the fuzz's own,
    // every block at O0 and optimized, with feedback, the compares and the structured mutator, for a fixed number of
    // inputs on the case's seed: no input may fail. Without the instrumentation the engine runs as a plain mutator
    // (R23).
    spec::specification_t specification = {};
    core::array_t<_corpus_block_t> blocks = {.allocator = context->allocator};
    core::string_builder_t spread = {.bytes = {.allocator = context->allocator}};
    PYCO_SCRIPT_REQUIRE(context, _corpus(context, &specification, &blocks, &spread, nullptr));
    core::array_t<fuzzer::seed_t> seeds = {.allocator = context->allocator};
    uint32_t largest = 0;
    uint32_t mapped = 0; // the seeds holding a map's record, 09's examples' (005/07 Q18)
    for (uint32_t index = 0; index < blocks.count; index++)
    {
        const bytecode::program_t *program = bytecode::program(&blocks.data[index].program);
        largest = program->size > largest ? program->size : largest;
        mapped += _has_map(program) ? 1 : 0;
        PYCO_SCRIPT_REQUIRE(context, core::push(&seeds, {.data = program->block, .size = program->size}));
    }
    printf("pyco-script-spec-tests: the block target's seeds: %u blocks, %u of them with a map, the largest %u bytes\n", seeds.count, mapped, largest);
    PYCO_SCRIPT_CHECK(context, mapped > 0);
    fuzzer::options_t options = {.seed = test::seed(context),
                                 .inputs = test::iterations(context, fuzzer::instrumented() ? 20000 : 2000),
                                 .maximum_size = 2 * largest,
                                 .feedback = true,
                                 .compares = true,
                                 .dictionary = nullptr,
                                 .dictionary_count = 0,
                                 .structured = mutate_block,
                                 .mapped_path = nullptr,
                                 .input_milliseconds = BLOCK_INPUT_MILLISECONDS,
                                 .progress_every = 0,
                                 .name = "the block target",
                                 .corpus_path = nullptr};
    _capped_blocks = 0;
    _work_capped_blocks = 0;
    _unpaid_blocks = 0;
    run_coverage_target(context, "blocks_fuzzed_by_coverage", fuzz_block, options, {seeds.data, seeds.count});
    printf("pyco-script-spec-tests: the block target: %llu inputs ended by the run's cap and passed over (N16, AQ161), %llu at the work cap (AQ200), %llu at the unpaid work cap (AQ201)\n",
           static_cast<unsigned long long>(_capped_blocks), static_cast<unsigned long long>(_work_capped_blocks), static_cast<unsigned long long>(_unpaid_blocks));
    core::destroy(&seeds);
    core::destroy(&spread.bytes);
    for (uint32_t index = 0; index < blocks.count; index++)
    {
        bytecode::destroy(&blocks.data[index].program);
    }
    core::destroy(&blocks);
    spec::destroy(&specification);
}
