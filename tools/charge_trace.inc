// tools/charge_trace.inc - what the charging VM charges, counted: the definitions behind the calls that
// tools/verification/charge_measure.py's `trace` puts into a copy of vm.cpp and bytecode/charges.h, included there by
// the copy of constant_measure.cpp. For each kind, at 2 iterations and at 3, it prints:
// - every row its constant's run executes, with the operand that selects its fixed charge
//   ("COUNT <kind> <iterations> <opcode> <operand or -> <times>");
// - every fixed charge a routine pays itself ("FIXED <kind> <iterations> <opcode> <times>");
// - every charge of a unit ("UNITS <kind> <iterations> <rate's name> <units> <blocks> <times>"). One operation's
//   running count of a unit is one charge at its total, and what an operation owes is one, its turns and its blocks.
// So a kind's statement in constant_kinds.inc is read off its run. The copy gives every rate a value of its own, by
// which a charge is named: TRACE_RATES and its type, which the copy defines above this file.

struct trace_t
{
    uint64_t rate;
    uint64_t units;
    uint64_t blocks;
    uint64_t times;
};

constexpr uint32_t TRACE_OPCODES = 512;
constexpr uint32_t TRACE_NO_OPERAND = 256;
constexpr uint32_t TRACE_KEPT = 1 << 16;

static uint64_t trace_counts[TRACE_OPCODES][TRACE_NO_OPERAND + 1];

static uint64_t trace_fixed[TRACE_OPCODES];
static trace_t trace_kept[TRACE_KEPT];
static bool trace_on = false;
static trace_t *trace_groups = nullptr;
static uint32_t trace_group_count = 0;
static uint32_t trace_group_room = 0;
static uint32_t trace_operation = 0; // the group of `steps_added`'s operation in hand
static uint64_t trace_turns = 0;
static uint64_t trace_blocks = 0;

static void trace_keep(uint64_t rate, uint64_t units, uint64_t blocks)
{
    if (units == 0 && blocks == 0)
    {
        return;
    }
    uint64_t hash = rate * 0x9E3779B97F4A7C15ull ^ units * 0xC2B2AE3D27D4EB4Full ^ blocks * 0x165667B19E3779F9ull;
    for (uint32_t at = static_cast<uint32_t>(hash >> 48);; at = (at + 1) % TRACE_KEPT)
    {
        trace_t &kept = trace_kept[at];
        if (kept.times == 0 || (kept.rate == rate && kept.units == units && kept.blocks == blocks))
        {
            kept = {rate, units, blocks, kept.times + 1};
            return;
        }
    }
}

// A row executed, by the entry of CHARGES its fixed charge is: none for the `extended` row, which is no instruction.
void pyco_script_trace_row(uint32_t opcode, const uint32_t *entry)
{
    using pyco_script::bytecode::CHARGES;
    if (!trace_on || entry == nullptr)
    {
        return;
    }
    const uint32_t *const tables[] = {CHARGES.narrow, CHARGES.math_float32, CHARGES.math_float64, CHARGES.vector_math, CHARGES.matrix, CHARGES.strings, CHARGES.array};
    const uint32_t counts[] = {PYCO_SCRIPT_COUNT_OF(CHARGES.narrow), PYCO_SCRIPT_COUNT_OF(CHARGES.math_float32), PYCO_SCRIPT_COUNT_OF(CHARGES.math_float64), PYCO_SCRIPT_COUNT_OF(CHARGES.vector_math), PYCO_SCRIPT_COUNT_OF(CHARGES.matrix), PYCO_SCRIPT_COUNT_OF(CHARGES.strings), PYCO_SCRIPT_COUNT_OF(CHARGES.array)};
    uint32_t at = TRACE_NO_OPERAND;
    for (uint32_t table = 0; table < PYCO_SCRIPT_COUNT_OF(tables); table++)
    {
        const uintptr_t first = reinterpret_cast<uintptr_t>(tables[table]);
        const uintptr_t place = reinterpret_cast<uintptr_t>(entry);
        at = place >= first && place < first + counts[table] * sizeof(uint32_t) ? static_cast<uint32_t>((place - first) / sizeof(uint32_t)) : at;
    }
    trace_counts[opcode][at]++;
}

void pyco_script_trace_charge(uint64_t units, uint64_t per_1024)
{
    if (trace_on)
    {
        trace_keep(per_1024, units, 0);
    }
}

uint32_t pyco_script_trace_group()
{
    if (!trace_on)
    {
        return 0;
    }
    if (trace_group_count == trace_group_room)
    {
        trace_group_room = trace_group_room == 0 ? TRACE_KEPT : trace_group_room * 2;
        trace_groups = static_cast<trace_t *>(realloc(trace_groups, trace_group_room * sizeof(trace_t)));
        if (trace_groups == nullptr)
        {
            printf("trace: no memory for %u groups\n", trace_group_room);
            exit(1);
        }
    }
    trace_groups[trace_group_count] = {};
    return trace_group_count++;
}

void pyco_script_trace_grouped(uint32_t group, uint64_t units, uint64_t per_1024)
{
    if (trace_on)
    {
        trace_groups[group].units += units;
        trace_groups[group].rate = per_1024;
    }
}

void pyco_script_trace_added(uint64_t before, uint64_t units, uint64_t per_1024)
{
    if (before == 0)
    {
        trace_operation = pyco_script_trace_group();
    }
    pyco_script_trace_grouped(trace_operation, units, per_1024);
}

// What is owed at no rate, as a page read far away is until its own is recorded, is nothing.
void pyco_script_trace_owe(uint64_t units, uint64_t per_1024)
{
    if (!trace_on)
    {
        return;
    }
    if (per_1024 == constant_rates::BLOCK_MADE.per_1024)
    {
        trace_blocks += units;
    }
    else if (per_1024 == constant_rates::COUNTED_VISIT.per_1024)
    {
        trace_turns += units;
    }
    else
    {
        // A page far away, a call of the host's: whole steps each (charge_measure.py), so one sum with the others' or
        // its own, it rounds the same. The bytes that cross a call come to less than a step beside it.
        trace_keep(per_1024, units, 0);
    }
}

// Counts of elements charged by their number, whose owed turns the copy takes back.
void pyco_script_trace_owed_back(uint64_t units)
{
    if (trace_on)
    {
        trace_turns -= units;
    }
}

void pyco_script_trace_settle()
{
    if (trace_on && trace_turns == 0)
    {
        trace_keep(constant_rates::BLOCK_MADE.per_1024, trace_blocks, 0);
    }
    else if (trace_on)
    {
        trace_keep(constant_rates::COUNTED_VISIT.per_1024, trace_turns, trace_blocks);
    }
    trace_turns = 0;
    trace_blocks = 0;
}

uint64_t pyco_script_trace_fixed(uint32_t opcode)
{
    trace_fixed[opcode] += trace_on ? 1 : 0;
    return 0;
}

// A run counted: its rows and its charges from none, and at its end printed, as the kind's at `steps` iterations. What
// else the run holds, another constant's work or an entry's own, is in each count alike, so in no difference of two.
static void trace_begin()
{
    memset(trace_counts, 0, sizeof(trace_counts));
    memset(trace_fixed, 0, sizeof(trace_fixed));
    memset(trace_kept, 0, sizeof(trace_kept));
    trace_group_count = 0;
    trace_turns = 0;
    trace_blocks = 0;
    trace_on = true;
}

static void trace_end(const char *name, uint32_t steps)
{
    trace_on = false;
    for (uint32_t opcode = 0; opcode < TRACE_OPCODES; opcode++)
    {
        for (uint32_t at = 0; at <= TRACE_NO_OPERAND; at++)
        {
            unsigned long long times = trace_counts[opcode][at];
            if (times != 0 && at == TRACE_NO_OPERAND)
            {
                printf("COUNT %s %u %u - %llu\n", name, steps, opcode, times);
            }
            else if (times != 0)
            {
                printf("COUNT %s %u %u %u %llu\n", name, steps, opcode, at, times);
            }
        }
        if (trace_fixed[opcode] != 0)
        {
            printf("FIXED %s %u %u %llu\n", name, steps, opcode, static_cast<unsigned long long>(trace_fixed[opcode]));
        }
    }
    for (uint32_t group = 0; group < trace_group_count; group++)
    {
        trace_keep(trace_groups[group].rate, trace_groups[group].units, 0);
    }
    for (const trace_t &kept : trace_kept)
    {
        for (const trace_rate_t &known : TRACE_RATES)
        {
            if (kept.times != 0 && known.rate == kept.rate)
            {
                printf("UNITS %s %u %s %llu %llu %llu\n", name, steps, known.name, static_cast<unsigned long long>(kept.units), static_cast<unsigned long long>(kept.blocks),
                       static_cast<unsigned long long>(kept.times));
            }
        }
    }
}
