#pragma once
// tests/bytecode/pairs.h - the IR's operations at their types (plans/003 07 R1), each sampled against the table: the
// rows that compute it, bit for bit and trap for trap, or that it is a conversion whose canonical bits are its source's
// for every sample, which is free. The bytecode suite's table case holds the table to the IR's by them, and the codegen
// suite holds its selection to them, so neither derives the free set or a row by a list of its own (pairs.cpp).

#include "test/test.h"

#include <pyco-script/src/bytecode/bytecode.h>
#include <pyco-script/src/ir/ir.h>

constexpr uint32_t SAMPLES = 48; // the edges, at most 28, and the random ones

// A type's samples, canonical: its edges, the shift counts about its width, values about every narrower type's range
// and an integer's about a float's, then random bits. Their count.
uint32_t sample_values(pyco_script::bytecode::type_t type, pyco_script::test::random_t *random, uint64_t *samples);

// One operation of the IR at its types, sampled.
struct ir_pair_t
{
    const pyco_script::ir::operation_info_t *operation;
    pyco_script::ir::opcode_t opcode;
    pyco_script::ir::type_t operand;     // a conversion's source; a shift's value
    pyco_script::bytecode::type_t count; // a shift's count
    pyco_script::ir::type_t result;      // a conversion's target, bool for a comparison, else the operand's
    bool swapped;                        // `>` and `>=`, which bytecode computes as `<` and `<=` swapped
    bool free;                           // a conversion that is no instruction: it has no row
    uint32_t rows;                       // the rows that compute it, of its evaluation and types by their columns
    pyco_script::bytecode::opcode_t row; // the last of them
};

using visit_pair_t = void (*)(void *user_data, const ir_pair_t &pair);

// Every operation the IR evaluates, of every type it takes (each shift's of every count type, each conversion's of
// every source it converts), in the IR's order and then the types', sampled from `random`.
void visit_ir_pairs(pyco_script::test::random_t *random, visit_pair_t visit, void *user_data);
