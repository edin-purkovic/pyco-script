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

        // Which of its two ways the first allocation of an optimized function takes (plans/008-speed 01 L20): the one
        // whose moves cost less, or, for a test, one of them alone.
        enum class placing_t : uint32_t
        {
            cheaper = 0,
            in_one, // every value in one scan, as the plain form's
            in_two, // what lives over a call first, then the rest
        };

        // Which form of an optimized function was generated (plans/008-speed 03 T8): the first of these that passes
        // none of the encoding's limits, each made from the function as it was built.
        enum class generated_form_t : uint8_t
        {
            whole = 0,       // small functions taken into it, and every pass
            calls_standing,  // every pass
            memory_standing, // and without those that make values live longer
            plain,           // as at O0, which each limit is measured on
        };

        struct options_t
        {
            bool debug;                      // keep debug info (R7), which changes no code word
            uint32_t function_words_maximum; // 0, or a lower limit than the encoding's for E9912 (R14)
            uint64_t program_bytes_maximum;  // 0, or a lower limit than the encoding's for E9913 (R14)
            uint64_t map_seed;               // every map codegen makes, the builder's pool's included (V13, plans/003 10 R8)
            uint32_t slots_maximum;          // 0, or a lower limit than the encoding's for E9917 (006/05 AQ622)
            uint32_t *places;                // null, or where each function's count for E9917 goes, by its index (AQ622)
            generated_form_t *forms;                   // null, or where the form that each function took goes, by its index (008/03 T8)
            placing_t placing;               // `cheaper`, or a test's: one way of allocating alone (008/01 L20)
            bool stretches;                  // each stretch of its code summed (bytecode::verify_options_t), for a run that charges
            // At the optimized level, every function's form before its passes, by index: each limit is decided on that
            // form, as at O0, and a function past one its plain form fits is generated in the first lesser form that
            // fits too (`generated_form_t`), the plain one the last (005/05 AQ136, D6; 008/03 T8).
            // Empty at O0.
            core::view_t<const ir::function_t> unoptimized;
        };

        // Generates every function of `ir`, each built, into `program`, in the IR's order, so an IR call's callee index
        // is the bytecode call's, and verifies it once, so `program` is the proof the VM runs (plans/003 09 R6). Its
        // scratch, and the program's block, come from `allocator`. Diagnostics go into `diagnostics`, and a fault's
        // text is appended to `message`. On anything but `generated`, `program` holds nothing.
        [[nodiscard]] generated_t generate(const allocator_t *allocator, const ir::program_t *ir, const source::registry_t *registry, diagnostics::list_t *diagnostics, bytecode::verified_program_t *program, core::string_builder_t *message,
                                           const options_t &options = {});

        // The compile-time program's generation (plans/006-abstraction 04 R3 (b), R19), kept open over a compile's
        // growths of one IR program, which must not move: `generate_grown` generates the functions the IR has added
        // since, each once, into the one builder, with the records, constants, strings, arrays, maps, text forms and
        // tables they use, an interface's as it comes; then writes them into the program's block, laid out with room
        // (bytecode::finish_room), in its room (bytecode::extend), verifying what they add (bytecode::verify_more), or,
        // when a section's room runs out, lays the whole block out anew with room grown with its size and verifies it
        // from nothing; a limit of the program's whole reported at the IR's entry. `*program` is then the verified
        // program, the generation's own, valid until its next growth. On anything but `generated` the generation is
        // spent. Its options are `generate`'s at O0, and `grown_options_t`'s for the tests.
        struct grown_options_t
        {
            bool anew_every_growth;  // a test mode: the block laid out anew at every growth, as no growth needs
            bool equal_after_growth; // every growth's verification held equal to one from nothing, every table compared
            uint32_t member_signatures_maximum; // 0, or a test's bound below the member call's figure for a growth's
            uint32_t fault_at_growth;           // 0, or a test's plant: that growth (1 the first) ends `faulted`
        };
        struct open_generation_t;
        [[nodiscard]] generated_t open_generation(const allocator_t *allocator, const ir::program_t *ir, const source::registry_t *registry, const options_t &options, const grown_options_t &grown, open_generation_t **generation);
        [[nodiscard]] generated_t generate_grown(open_generation_t *generation, diagnostics::list_t *diagnostics, const bytecode::verified_program_t **program, core::string_builder_t *message);
        // Growths of the program's block so far: laid out anew, and written into its room (the growth cases' counts).
        void growths(const open_generation_t *generation, uint32_t *laid_out, uint32_t *extended);
        void close_generation(open_generation_t *generation);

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
