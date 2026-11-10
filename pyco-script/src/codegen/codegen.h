#pragma once
// codegen/codegen.h - from the IR to bytecode (plans/003 07): instruction selection, register allocation and emission,
// on ir/'s and bytecode/'s public APIs. It is on the compiler's side of the boundary (V1): bytecode/ owns the program
// and its builder, and codegen only calls the builder.
//
// Each function is laid out in a reverse postorder of its own with each loop's blocks contiguous, its instructions
// selected by a lookup the opcode table's columns give (R1, R4), its values given registers by a linear scan over live
// ranges with holes on SSA (R5, R15) with block arguments as parallel moves coalesced by hints (L10), and its code
// emitted with R7's debug entries. After emission a structural check reads the emitted code (R5, 07-2's AQ3): a
// forward pass over its instructions, its edges' moves and stubs as emitted, that holds every register read to the IR
// value the read must see. Nothing recurses (R11).

#include "../bytecode/bytecode.h"
#include "../ir/ir.h"

namespace pyco_script
{
    namespace codegen
    {
        // What generating a program gave.
        enum class generated_t : uint32_t
        {
            generated = 0,
            refused, // an allocator refused, which is no fault of the input (D8)
            limited, // a function passes one of the encoding's limits, reported into the diagnostics at its name:
                     // E9909, E9910, E9912, or E9913 at the entry's name
            faulted, // the compiler's own fault: a function not built, a capability bytecode does not declare
                     // (ir::CAPABILITIES_BYTECODE, every one since 005/03-2), the structural check found a violation,
                     // or the bytecode verifier rejected the program (plans/003 08 R6), its text in `message`; a caller
                     // makes it an internal error, never a diagnostic
        };

        struct options_t
        {
            bool debug;                      // keep debug info (R7), which changes no code word
            uint32_t function_words_maximum; // 0, or a lower limit than the encoding's for E9912 (R14)
            uint64_t program_bytes_maximum;  // 0, or a lower limit than the encoding's for E9913 (R14)
            uint64_t map_seed;               // every map codegen makes, the builder's pool's included (V13, plans/003 10 R8)
            // At the optimized level, every function's form before its passes, by index: each limit is decided on that
            // form, as at O0, and a function past one its plain form fits is generated in that form (005/05 AQ136, D6).
            // Empty at O0.
            core::view_t<const ir::function_t> unoptimized;
        };

        // Generates every function of `ir`, each built, into `program`, in the IR's order, so an IR call's callee index
        // is the bytecode call's, and verifies it once, so `program` is the proof the VM runs (plans/003 09 R6). Its
        // scratch, and the program's block, come from `allocator`. Diagnostics go into `diagnostics`, and a fault's
        // text is appended to `message`. On anything but `generated`, `program` holds nothing.
        [[nodiscard]] generated_t generate(const allocator_t *allocator, const ir::program_t *ir, const source::registry_t *registry, diagnostics::list_t *diagnostics, bytecode::verified_program_t *program, core::string_builder_t *message,
                                           const options_t &options = {});

        // Upper bounds, from its IR alone, of what codegen's form of a function needs, its tests expanded (005/05
        // AQ136): its registers at once, its code's words, and its share of the program's bytes; and the program's own
        // bytes beside its functions'. Codegen allocates a plain form's registers only when their bound passes the
        // frame, and emits it only when its words' or the program's bytes' bound reaches its limit, so every limit is
        // still decided exactly where it can be reached. Each is derived in codegen.cpp and held by the codegen suite.
        struct bounds_t
        {
            uint64_t registers; // at once, the frame's
            uint64_t words;     // of its code
            uint64_t bytes;     // its share of the program's block
        };

        // A function's bounds, its tests expanded first as codegen lays it out; false when the allocator refused.
        [[nodiscard]] bool function_bounds(const allocator_t *allocator, const ir::program_t *ir, const ir::function_t *function, bounds_t *bounds);
        // The block's bytes beside its functions' shares, with debug info or without.
        uint64_t program_bytes_bound(const ir::program_t *ir, const source::registry_t *registry, bool debug);

        // The bytecode type of an IR scalar type.
        bytecode::type_t type_of(ir::type_t type);
        // Whether an IR conversion from `from` to `to` is free (R1): its result's canonical bits are its operand's for
        // every value of `from`, so it selects no instruction.
        bool conversion_is_free(ir::opcode_t opcode, ir::type_t from, ir::type_t to);
        // The opcode row that computes an IR operation of an operand type and a result type (R1, R4), as the lookup
        // selection uses: false for a free conversion and for an operation no row computes. `swapped` says the row
        // takes the operands the other way round (`>` as a swapped `<`).
        bool row_of(ir::opcode_t opcode, ir::type_t operand, ir::type_t result, bytecode::opcode_t *row, bool *swapped);
    } // namespace codegen
} // namespace pyco_script
