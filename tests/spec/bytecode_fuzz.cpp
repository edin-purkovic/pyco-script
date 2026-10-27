// tests/spec/bytecode_fuzz.cpp - the bytecode fuzz (plans/003 08 R8, R22, R24, V12): every example of docs/language
// that compiles, generated at O0 and optimized, its block copied to an allocation of exactly its size and mutated one
// way, then verified on the heap, whose verdict is accepted or rejected and never refused. A rejection is counted by
// its rule. An accepted mutant runs each of its functions in the evaluator's trusting mode, where a broken assumption
// is the verifier's gap, then on the VM, held to the evaluator's run (plans/003 09 R8), whose debug net asserts what
// the verifier proved; on `sanitize` ASan and UBSan watch the verifier and the runs alike. The mutations are
// blind (a bit, a byte, a word) and structured, each found in the unmutated block, so the structured ones reach the
// code's rules: an instruction's register, opcode or second word, a record's field, a section's extent, a table's word,
// a debug entry, a switch's table named by a second switch or by none (AQ14), a load's type, a trap's code and a
// parameter's mode (plans/003 09 R14); and the block itself cut short or misaligned, each copied to an allocation of
// exactly its bytes (R23).

#include "cases.h"

#include "differential/differential.h"
#include "evaluator/evaluator.h"

#include <pyco/src/bytecode/block.h>
#include <pyco/src/codegen/codegen.h>

#include <stdio.h>
#include <string.h>

using namespace pyco;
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
    debug_entry,
    table_use,
    load_type,
    trap_code,
    parameter_mode,
    cut,
    misaligned,
    count,
};

static const char *const _MUTATION_NAMES[] = {"a bit", "a byte", "a word", "a register", "an opcode of its format", "an opcode byte", "a target", "a second word", "a record's field", "a section's extent", "a table's word", "a debug entry", "a table's switch", "a load's type", "a trap's code", "a parameter's mode", "the block cut short", "the block misaligned"};
static_assert(PYCO_COUNT_OF(_MUTATION_NAMES) == static_cast<uint32_t>(_mutation_t::count), "a name for each mutation");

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
    copy->allocation = static_cast<uint8_t *>(core::allocate(HEAP, copy->allocated, 8));
    copy->program = {.allocator = nullptr, .block = copy->allocation == nullptr ? nullptr : copy->allocation + offset, .size = size};
    if (copy->allocation != nullptr)
    {
        memcpy(copy->program.block, block, size);
    }
    return copy->allocation != nullptr;
}

static void _free_copy(_copy_t *copy)
{
    core::free(HEAP, copy->allocation, copy->allocated, 8);
    *copy = {};
}

// What a mutation changed, for a failure to name.
struct _change_t
{
    _mutation_t mutation;
    uint32_t offset; // in the block, in bytes
    uint64_t before; // the word, or an instruction's two, the second in the high half
    uint64_t after;
};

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
    PYCO_UNUSED(bytecode::encode(instruction, encoded));
    change->offset = offset;
    change->before = _word_at(block, offset) | static_cast<uint64_t>(_word_at(block, offset + 4)) << 32;
    change->after = encoded[0] | static_cast<uint64_t>(encoded[1]) << 32;
    memcpy(block + offset, encoded, sizeof(encoded));
}

// A switch of the unmutated block, at random, its table named by a second switch, another two-word instruction of its
// function made one, or by none, the switch made a jump to its default (AQ14), so table_use is reached whether or not
// any function has two switches. False when the block has no switch.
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
    bool twice = test::below(random, 2) == 0;
    for (uint32_t function = 0; function < bytecode::function_count(program); function++)
    {
        bytecode::function_t chosen = bytecode::function(program, function);
        for (uint32_t at = 0; at < chosen.code.count && bytecode::decode(chosen.code.data, chosen.code.count, at, &instruction, &words); at += words)
        {
            if (bytecode::opcode_info(instruction.opcode).format != format_t::switch_table || pick-- != 0)
            {
                continue;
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

static bool _is_trap(format_t format)
{
    return format == format_t::trap;
}

// The first word at byte `offset` with its byte `index` set to `value`.
static void _set_byte(uint8_t *block, uint32_t offset, uint32_t index, uint32_t value, _change_t *change)
{
    _set_word(block, offset, (_word_at(block, offset) & ~(0xFFu << (8 * index))) | ((value & 0xFFu) << (8 * index)), change);
}

// The mutation `change` names, of `block`, the unmutated `program`'s copy, in place.
static void _mutate(const bytecode::program_t *program, uint8_t *block, test::random_t *random, _change_t *change)
{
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
            PYCO_UNUSED(bytecode::encode(instruction, encoded));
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
    default:
        break;
    }
    // The blind ones, and a structured one that found nothing to change.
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
static bool _mutate_copy(const bytecode::program_t *program, _copy_t *mutant, test::random_t *random, _change_t *change)
{
    change->mutation = static_cast<_mutation_t>(test::below(random, static_cast<uint32_t>(_mutation_t::count)));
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
    _mutate(program, mutant->program.block, random, change);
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
// there rises around the loop through both to that read, and, written by _write_spread, values past the first 64
// registers.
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
    printf("pyco-spec-tests: the bytecode fuzz's corpus: %u blocks: %llu traps, %llu loads, %llu switches, %llu calls, %llu short branches, %llu debug entries, parameters %llu by value, %llu &, %llu &mutable\n", blocks->count,
           static_cast<unsigned long long>(traps), static_cast<unsigned long long>(loads), static_cast<unsigned long long>(switches), static_cast<unsigned long long>(calls), static_cast<unsigned long long>(short_branches),
           static_cast<unsigned long long>(entries), static_cast<unsigned long long>(modes[0]), static_cast<unsigned long long>(modes[1]), static_cast<unsigned long long>(modes[2]));
    printf("pyco-spec-tests: the bytecode fuzz's corpus: %llu bytes of blocks, the debug info's %llu in entries, %llu in name positions, %llu in paths\n", static_cast<unsigned long long>(block_bytes), static_cast<unsigned long long>(entry_bytes),
           static_cast<unsigned long long>(name_position_bytes), static_cast<unsigned long long>(path_bytes));
}

// The corpus: each example that compiles, its bytecode at O0 as the spec's run made it, and at the optimized level,
// generated again from the IR the run optimized in place. False when an allocator refused.
static bool _gather(test::context_t *context, const spec::specification_t *specification, core::array_t<_corpus_block_t> *blocks)
{
    bool kept = true;
    for (uint32_t example = 0; example < specification->examples.count && kept; example++)
    {
        spec::compiled_t compiled = {.allocator = context->allocator};
        kept = spec::compile(specification, example, &compiled);
        if (kept && bytecode::program(&compiled.bytecode)->block != nullptr && compiled.internal.bytes.count == 0)
        {
            kept = core::push(blocks, _corpus_block_t{.example = example, .optimized = false, .program = compiled.bytecode});
            compiled.bytecode = {};
            diagnostics::list_t list = {.allocator = context->allocator};
            core::string_builder_t message = {.bytes = {.allocator = context->allocator}};
            bytecode::verified_program_t optimized = {};
            if (kept && codegen::generate(context->allocator, &compiled.ir, &compiled.registry, &list, &optimized, &message, {.debug = true, .function_words_maximum = 0, .program_bytes_maximum = 0}) == codegen::generated_t::generated)
            {
                kept = core::push(blocks, _corpus_block_t{.example = example, .optimized = true, .program = optimized});
                optimized = {};
            }
            bytecode::destroy(&optimized);
            core::destroy(&message.bytes);
            diagnostics::destroy(&list);
        }
        spec::destroy(&compiled);
    }
    return kept;
}

void bytecode_survives_mutated_programs(test::context_t *context)
{
    spec::specification_t specification = {};
    PYCO_REQUIRE(context, read_docs(context, &specification) && specification.examples.count > 400);
    core::array_t<_corpus_block_t> blocks = {.allocator = context->allocator};
    core::string_builder_t spread = {.bytes = {.allocator = context->allocator}};
    PYCO_REQUIRE(context, _write_spread(&spread));
    constexpr uint32_t own_count = PYCO_COUNT_OF(_OWN_PROGRAMS) + 1;
    core::string_view_t own[own_count] = {};
    for (uint32_t index = 0; index + 1 < own_count; index++)
    {
        own[index] = core::text(_OWN_PROGRAMS[index]);
    }
    own[own_count - 1] = {.data = spread.bytes.data, .length = spread.bytes.count};
    uint32_t first_own = specification.examples.count;
    PYCO_REQUIRE(context, _add_own(&specification, own, own_count));
    PYCO_REQUIRE(context, _gather(context, &specification, &blocks) && blocks.count > 100);
    // Each of the fuzz's own programs compiled, at both levels.
    uint32_t own_blocks = 0;
    for (uint32_t index = 0; index < blocks.count; index++)
    {
        own_blocks += blocks.data[index].example >= first_own ? 1 : 0;
    }
    PYCO_CHECK(context, own_blocks == 2 * own_count);
    _print_census(&blocks);
    uint64_t seed = test::seed(context);
    test::random_t random = {.state = seed};
    uint32_t count = test::iterations(context, 2000);
    core::array_t<uint32_t> rejected = {.allocator = context->allocator};
    PYCO_REQUIRE(context, core::resize(&rejected, bytecode::rule_count()));
    uint32_t accepted = 0;
    uint64_t runs = 0;
    uint64_t vm_runs = 0;
    bool sound = true;
    for (uint32_t step = 0; step < count && sound; step++)
    {
        const _corpus_block_t &chosen = blocks.data[test::below(&random, blocks.count)];
        // A copy of exactly the block's size, so a read past it is ASan's to see.
        _copy_t copy = {};
        const bytecode::program_t *original = bytecode::program(&chosen.program);
        PYCO_REQUIRE(context, _copy(original->block, original->size, 0, &copy));
        _change_t change = {};
        PYCO_REQUIRE(context, _mutate_copy(original, &copy, &random, &change));
        // An accepted mutant's block moves into `verified_program`, which then owns the copy's allocation: no
        // misaligned copy is accepted (block_size), so the block is the allocation, exactly its size.
        bytecode::verified_program_t verified_program = {};
        bytecode::rejection_t rejection = {};
        bytecode::verified_t verified = bytecode::verify(nullptr, &copy.program, &rejection, &verified_program);
        const char *what = nullptr;
        core::string_builder_t difference = {.bytes = {.allocator = context->allocator}};
        if (verified == bytecode::verified_t::accepted)
        {
            PYCO_REQUIRE(context, bytecode::program(&verified_program)->block == copy.allocation);
            copy = {};
        }
        if (verified == bytecode::verified_t::refused)
        {
            what = "verifying it was refused on the heap";
        }
        else if (verified == bytecode::verified_t::rejected)
        {
            rejected.data[static_cast<uint32_t>(rejection.rule)]++;
        }
        else
        {
            accepted++;
            const bytecode::program_t *mutant = bytecode::program(&verified_program);
            for (uint32_t function = 0; function < bytecode::function_count(mutant) && what == nullptr; function++)
            {
                bytecode::function_t running = bytecode::function(mutant, function);
                uint64_t arguments[bytecode::PARAMETERS_MAXIMUM] = {};
                for (uint32_t parameter = 0; parameter < running.parameters.count; parameter++)
                {
                    arguments[parameter] = _canonical(running.parameters.data[parameter], &random);
                }
                evaluator::outcome_t outcome = {.allocator = context->allocator};
                const evaluator::limits_t limits = {.recursion_limit = 16, .step_budget = 2000};
                evaluator::ran_t ran = evaluator::run(mutant, function, {arguments, running.parameters.count}, limits, &outcome, evaluator::mode_t::trusting);
                runs++;
                if (ran == evaluator::ran_t::gap)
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
                    differential::compared_t compared = differential::vm_alike(context->allocator, &verified_program, function, {arguments, running.parameters.count}, limits, &outcome, &difference);
                    vm_runs++;
                    if (compared == differential::compared_t::refused)
                    {
                        what = "an accepted mutant's VM run was refused";
                    }
                    else if (compared != differential::compared_t::alike)
                    {
                        printf("the VM's run of function %u: %.*s\n", function, static_cast<int>(difference.bytes.count), difference.bytes.data);
                        what = "an accepted mutant ran on the VM unlike the evaluator";
                    }
                }
                evaluator::destroy(&outcome);
            }
        }
        if (what != nullptr)
        {
            const spec::example_t &example = specification.examples.data[chosen.example];
            printf("the bytecode fuzz, seed %llu, iteration %u: example %u (#%.*s), %s, %s at byte %u, 0x%llx to 0x%llx: %s\n", static_cast<unsigned long long>(seed), step, chosen.example, static_cast<int>(example.anchor.length), example.anchor.data,
                   chosen.optimized ? "optimized" : "at O0", _MUTATION_NAMES[static_cast<uint32_t>(change.mutation)], change.offset, static_cast<unsigned long long>(change.before), static_cast<unsigned long long>(change.after), what);
            sound = false;
        }
        core::destroy(&difference.bytes);
        bytecode::destroy(&verified_program);
        _free_copy(&copy);
    }
    printf("pyco-spec-tests: the bytecode fuzz: %u mutants of %u blocks, %u accepted and run, %llu runs, %llu on the VM\n", count, blocks.count, accepted, static_cast<unsigned long long>(runs), static_cast<unsigned long long>(vm_runs));
    core::string_builder_t line = {.bytes = {.allocator = context->allocator}};
    bool written = core::append(&line, core::text("pyco-spec-tests: the bytecode fuzz's rejections by rule:"));
    for (uint32_t rule = 0; rule < bytecode::rule_count() && written; rule++)
    {
        if (rejected.data[rule] > 0)
        {
            written = core::append(&line, core::text(" ")) && core::append(&line, bytecode::rule_name(static_cast<bytecode::rule_t>(rule))) && core::append(&line, core::text(" ")) && core::append_unsigned(&line, rejected.data[rule]);
        }
    }
    printf("%.*s\n", static_cast<int>(line.bytes.count), line.bytes.data);
    PYCO_CHECK(context, sound && written);
    core::destroy(&line.bytes);
    core::destroy(&spread.bytes);
    core::destroy(&rejected);
    for (uint32_t index = 0; index < blocks.count; index++)
    {
        bytecode::destroy(&blocks.data[index].program);
    }
    core::destroy(&blocks);
    spec::destroy(&specification);
}
