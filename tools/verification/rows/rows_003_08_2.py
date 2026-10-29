# 003-08-2's rows: 003-08-1b's carried (rows_003_08_1b.py), of which the bytecode, codegen and spec suites' rerun, the
# measured swap having changed those three binaries alone, then 08-2's own: the generated rows, a rejection site of the
# verifier's each and an assumption of the evaluator's each (rows_generated_08_2.py), the two partial
# conditions, the dataflow's internals, the scratch bound, and AQ9's frame.

CARRYING = True
exec(open(os.path.join(os.path.dirname(ROWS_FILE), "rows_003_08_1b.py"), encoding="utf-8").read(), globals())
CARRYING = False

VF = "pyco-script/src/bytecode/verifier.cpp"
EVF = "tests/evaluator/evaluator.cpp"
BCH = "pyco-script/src/bytecode/bytecode.h"
EMI = "pyco-script/src/codegen/emission.cpp"

exec(open(os.path.join(os.path.dirname(ROWS_FILE), "rows_generated_08_2.py"), encoding="utf-8").read(), globals())

# ---- the partial conditions: a rule's newer part dropped alone ----
row("VP1 a return of none naming another register than r0", VF,
    "                if (instruction.b != record.result_count || (instruction.b == 0 && instruction.a != 0))\n",
    "                if (instruction.b != record.result_count)\n", suite_name="bytecode")
row("VP2 record_frame's AQ9 part dropped, a frame below its counts", VF,
    "                if (record.frame_size > FRAME_REGISTERS_MAXIMUM || record.frame_size < record.parameter_count || record.frame_size < record.result_count)\n",
    "                if (record.frame_size > FRAME_REGISTERS_MAXIMUM)\n", suite_name="bytecode")

# ---- the dataflow (R18, R19, R25) ----
row("DV1 unset not winning the join", VF,
    "            return first == _UNSET || second == _UNSET ? _UNSET : _state_of(join_sets(_set_of(first), _set_of(second)));\n",
    "            return first == _UNSET ? second : second == _UNSET ? first : _state_of(join_sets(_set_of(first), _set_of(second)));\n", suite_name="bytecode")
row("DV2 a call's registers past its results taken as set", VF,
    "            return slot < call.c ? _state_of(type_set(static_cast<type_t>(verifier->types[callee.types_first + callee.parameter_count + slot]))) : _UNSET;\n",
    "            return slot < call.c ? _state_of(type_set(static_cast<type_t>(verifier->types[callee.types_first + callee.parameter_count + slot]))) : _state_of(type_set_t::all);\n", suite_name="bytecode")
row("DV3 a call's range not carried to its block's successors", VF,
    "                        _carry(verifier, block, register_index, _called(verifier, call, register_index), frame_size);\n",
    "                        PYCO_SCRIPT_UNUSED(_called(verifier, call, register_index));\n", suite_name="bytecode")
row("DV4 the entry's registers past its parameters taken as set", VF,
    "register_index < record.parameter_count ? _state_of(type_set(static_cast<type_t>(verifier->types[record.types_first + register_index]))) : _UNSET;\n",
    "register_index < record.parameter_count ? _state_of(type_set(static_cast<type_t>(verifier->types[record.types_first + register_index]))) : _state_of(type_set_t::all);\n", suite_name="bytecode")
row("DV5 a node's reads taken as their registers on entering, an earlier write of the block passed over", VF,
    "                        uint32_t definition = read < joined ? definitions[registers.reads[read]] : _NO_READ;\n",
    "                        uint32_t definition = read < joined ? (_ENTERING | registers.reads[read]) : _NO_READ;\n", suite_name="bytecode")
row("DV6 a rise past the first 64 registers dropped", VF,
    "                for (uint32_t word = 0; word < words_64; word++)\n                {\n                    uint64_t risen",
    "                for (uint32_t word = 0; word < words_64 && word < 1; word++)\n                {\n                    uint64_t risen", suite_name="bytecode")
row("DV7 a register a block leaves as it entered not carried on", VF,
    "                        if (kept && register_index < window)\n",
    "                        if (kept && register_index < window && !_reversion)\n", flagged=True, suite_name="bytecode")
row("DV8 a rise not reaching the block's nodes that read it", VF,
    "                            _push_node(verifier, verifier->entering.data[from].node);\n",
    "                            PYCO_SCRIPT_UNUSED(verifier->entering.data[from].node);\n", suite_name="bytecode")
row("DV9 a node's rise not reaching its users", VF,
    "                    _push_node(verifier, verifier->users.data[user]);\n",
    "                    PYCO_SCRIPT_UNUSED(verifier->users.data[user]);\n", suite_name="bytecode")
row("DV10 a class row's result the join itself, R25's lift dropped", VF,
    "            *lifted = _greatest_below(candidates);\n",
    "            PYCO_SCRIPT_UNUSED(_greatest_below(candidates));\n            *lifted = set;\n", suite_name="bytecode")
row("DV11 each block walked whole at every visit, a plain worklist (R20's cost row)", VF,
    "                if ((*leader & _PROCESSED) == 0)\n",
    "                if (true)\n", suite_name="bytecode")
# DV12, a read not reached yet taken as unset, went with the code it edited: `_written` asserts every read has a state.
row("DV13 a call's window taken as its block's last writes too", VF,
    "                        verifier->block_call.data[block] = at;\n                        window = instruction.a;\n",
    "                        verifier->block_call.data[block] = at;\n", suite_name="codegen")
row("DV14 the check pass's walk applying no write", VF,
    "                    _walk(instruction, frame);\n",
    "                    PYCO_SCRIPT_UNUSED(&_walk);\n", suite_name="bytecode")
row("DV15 a block's last writes carried only from its first walk, a node's rise never", VF,
    "                if ((verifier->node_flags.data[at] & _FINAL) != 0 && state != verifier->node_carried.data[at])\n",
    "                if ((verifier->node_flags.data[at] & _FINAL) != 0 && state != verifier->node_carried.data[at] && !_reversion)\n", flagged=True, suite_name="bytecode")
row("DV16 a successor's state not joined, the last carried taken", VF,
    "                uint8_t joined = _join(*held, state);\n",
    "                uint8_t joined = _reversion ? state : _join(*held, state);\n", flagged=True, suite_name="bytecode")
row("DV17 the entry's parameters unset", VF,
    "register_index < record.parameter_count ? _state_of(type_set(static_cast<type_t>(verifier->types[record.types_first + register_index]))) : _UNSET;\n",
    "register_index < record.parameter_count && !_reversion ? _state_of(type_set(static_cast<type_t>(verifier->types[record.types_first + register_index]))) : _UNSET;\n", flagged=True, suite_name="bytecode")
row("DV18 a node reading the definition of the register it writes, not its operand's", VF,
    "                        uint32_t definition = read < joined ? definitions[registers.reads[read]] : _NO_READ;\n",
    "                        uint32_t definition = read < joined ? definitions[instruction.a] : _NO_READ;\n", suite_name="bytecode")

# ---- the scratch bound (R19): the peak case holds it from above and within 5% below ----
row("VB1 the scratch bound 3% low, 400 bytes a word", BCH,
    "        constexpr uint64_t VERIFY_SCRATCH_PER_WORD = 413;\n", "        constexpr uint64_t VERIFY_SCRATCH_PER_WORD = 400;\n", suite_name="bytecode")
row("VB2 the scratch bound 7% high, 440 bytes a word", BCH,
    "        constexpr uint64_t VERIFY_SCRATCH_PER_WORD = 413;\n", "        constexpr uint64_t VERIFY_SCRATCH_PER_WORD = 440;\n", suite_name="bytecode")

# ---- the evaluator's modes (R21) ----
row("EVM a broken assumption malformed in trusting mode too, never a gap", EVF,
    "mode == mode_t::trusting ? ran_t::gap : ran_t::malformed", "mode == mode_t::trusting && !_reversion ? ran_t::gap : ran_t::malformed", flagged=True, suite_name="bytecode")

# ---- the evaluator's code views (the review's defect): 08-2's first _mark_starts put back, which decoded every function's
# code before any view was held inside the block, from function 0's start. It runs on sanitize alone, after pass 2, where
# ASan sees the read past the block and the write before the starts: on debug both land where nothing guards them, as
# C6's MIN % -1 hides on arm64, so a debug twin could never be caught.
row("EVSs every function's code decoded from function 0's, inside the block or not, on sanitize", EVF,
    "        // Every function's instructions' first words, decoded from each function's start until a word does not decode,\n        // which decoding meets again when it runs there (R1's 4), indexed from the lowest function's code. A function\n        // whose code is not inside the block is passed over: it is never run (R1's 1). False when the allocator\n        // refused.\n        static bool _mark_starts(_machine_t *machine)\n        {\n            uint32_t count = bytecode::function_count(machine->program);\n            const uint32_t *end = nullptr;\n            for (uint32_t index = 0; index < count; index++)\n            {\n                bytecode::function_t function = bytecode::function(machine->program, index);\n                if (_code_inside(machine, function))\n                {\n                    machine->code = machine->code == nullptr || function.code.data < machine->code ? function.code.data : machine->code;\n                    end = end == nullptr || function.code.data + function.code.count > end ? function.code.data + function.code.count : end;\n                }\n            }\n            if (machine->code == nullptr)\n            {\n                return true;\n            }\n            if (!core::resize(&machine->starts, static_cast<uint32_t>(end - machine->code)))\n            {\n                return false;\n            }\n            for (uint32_t index = 0; index < count; index++)\n            {\n                bytecode::function_t function = bytecode::function(machine->program, index);\n                if (!_code_inside(machine, function))\n                {\n                    continue;\n                }\n",
    "        // Every function's instructions' first words, decoded from each function's start until a word does not decode,\n        // which decoding meets again when it runs there (R1's 4). False when the allocator refused.\n        static bool _mark_starts(_machine_t *machine)\n        {\n            uint32_t count = bytecode::function_count(machine->program);\n            if (count == 0)\n            {\n                return true;\n            }\n            machine->code = bytecode::function(machine->program, 0).code.data;\n            uint64_t words = 0;\n            for (uint32_t index = 0; index < count; index++)\n            {\n                bytecode::function_t function = bytecode::function(machine->program, index);\n                uint64_t end = static_cast<uint64_t>(function.code.data - machine->code) + function.code.count;\n                words = end > words ? end : words;\n            }\n            if (words > core::CONTAINER_MAXIMUM_COUNT || !core::resize(&machine->starts, static_cast<uint32_t>(words)))\n            {\n                return false;\n            }\n            for (uint32_t index = 0; index < count; index++)\n            {\n                bytecode::function_t function = bytecode::function(machine->program, index);\n", suite_name="bytecode", preset="sanitize")

# ---- AQ9: a frame holds its parameters and results ----
row("AQ9 the frame its registers' alone, below its results when it never returns", EMI,
    "            state->frame_size = used > window ? used : window;\n",
    "            PYCO_SCRIPT_UNUSED(window);\n            state->frame_size = used;\n", suite_name="codegen")

# ---- 07-1's evaluator rows, rewritten for 08-2's evaluator, whose return and step their edits changed ----
row("AP2 a return's values copied last first", EVF,
    "                    for (uint32_t index = 0; index < instruction.b; index++)\n                    {\n                        window[index] = window[instruction.a + index];\n",
    "                    for (uint32_t index = 0; index < instruction.b; index++)\n                    {\n                        window[instruction.b - 1 - index] = window[instruction.a + instruction.b - 1 - index];\n", suite_name="bytecode", rewritten=True)
row("AP4 the step's budget met one step early", EVF,
    "                case format_t::step:\n                    frame->since = 0;\n                    if (++outcome->steps > limits.step_budget)",
    "                case format_t::step:\n                    frame->since = 0;\n                    if (++outcome->steps >= limits.step_budget)", suite_name="bytecode", rewritten=True)
