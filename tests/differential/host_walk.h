#pragma once
// differential/host_walk.h - a host that calls everything a compiled program lets it (plans/007-boundary 07-5), through
// pyco_script.h alone. It reads what the program declares, draws a value for each parameter of each entry by what is
// said of its type, and calls the program compiled at both levels with the same values: they must end alike, give the
// same results, write the same into what they were lent, and tell the test host the same. It asks nothing of who wrote
// the program, so generated programs and the specification's examples are walked alike.
//
// A value of each type the program declares is drawn too, copied, written over and carried across to the other level's
// program, which must keep all of it; so a program with nothing to call is walked as well. Besides a call, an entry is
// run as a batch, held to as many calls of it, one after the other, at the other level; a value an entry gave is kept
// past it, given to another that takes its type, by value, by `&` and lent as the host's own, and let go at the end;
// and one call in eight has a value spoiled, which must be refused in the same words with nothing written, and is then
// made again whole.
//
// What is spoiled is a byte its type has no value for, a text that is no UTF-8, one that stands in the other level's
// program, the size or the address. **No array of the other level's is given for one of another program's:** the two
// levels number their types alike, so nothing tells it from the program's own (20, "State"), and it is taken.

#include "differential/differential.h"

#include <pyco-script/pyco_script.h>

namespace pyco_script
{
    namespace differential
    {
        struct walk_report_t
        {
            uint32_t entries;     // the program's
            uint32_t undrawn;     // of them, those that take an interface's value alone, which no host can make
            uint32_t calls;       // pairs of calls
            uint32_t trapped;     // of those, the ones that ended by a trap
            uint32_t charged;     // the calls, one of a pair or both, whose work was counted
            uint32_t batches;     // batches held to their calls
            uint32_t elements;    // and what they ran
            uint32_t limited;     // batches, or their calls, that a budget ended, which are not compared
            uint32_t kept;        // values kept past their entry
            uint32_t given_again; // and given to a later one
            uint32_t spoiled;     // values spoiled and refused
            uint32_t anothers;    // of those, the ones that held a text of the other level's program
            uint32_t past_room;   // calls whose values pass the walk's room
            uint32_t echoed;      // values given back as they were given, on both sides
            uint32_t carried;     // values of declared types copied, written over, and made anew as the other side's
            core::string_builder_t difference; // what the first difference was, empty for none; the caller destroys it
        };

        // Walks a program compiled by the caller with the test host's module, `optimized` and `unoptimized`
        // from one source, `rounds` calls or batches of each entry, drawn by `seed`. Everything it makes is
        // `allocator`'s and given back. False when something differed, said in the report, or when it was refused.
        bool walk(const allocator_t *allocator, const program_t *unoptimized, const program_t *optimized, uint32_t rounds, uint64_t seed, walk_report_t *report);
        // The same of a program's files, compiled here at both levels, the root first, with two functions added to it
        // for each of its types, one that gives back what it is given and one that writes it to what it is lent, whose
        // answers are known without the program. True for a program that doesn't compile, which is for others to judge.
        bool walk_files(const allocator_t *allocator, core::view_t<const hosted_file_t> files, uint32_t rounds, uint64_t seed, walk_report_t *report);
        void destroy(walk_report_t *report);
        // One report's counts added to another's, and what `walked` programs came to, in one line after `who`.
        void add(walk_report_t *all, const walk_report_t &report);
        void print(const char *who, uint32_t walked, const walk_report_t &all);
    } // namespace differential
} // namespace pyco_script
