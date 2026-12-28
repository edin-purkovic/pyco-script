#pragma once
// spec/spec.h - what the spec suite's files share (plans/003 03): docs/language read into a model (reader.cpp), each
// example compiled as far as the compiler goes and compared with its tags (expectations.cpp), and the manifest of the
// examples the compiler does not support yet (manifest.cpp). The suite is the one reader of docs/language (R6), and
// everything is read from text, so a case gives the reader a fixture in memory; only read_directory opens files.

#include "test/test.h"

#include "differential/tested_host.h"
#include "interpreter/interpreter.h"
#include "semantic/accounting.h"

#include <pyco-script/src/bytecode/bytecode.h>
#include <pyco-script/src/semantic/semantic.h>

namespace pyco_script
{
    namespace spec
    {
        // ---- the specification (reader.cpp) -------------------------------------------------------------------------

        // One file of docs/language, as the directory or a case gives it.
        struct document_source_t
        {
            core::string_view_t name; // "04-statements.md"
            core::string_view_t text;
        };

        struct document_t
        {
            core::string_view_t name;
            core::string_view_t path; // "docs/language/04-statements.md", as failures name it (R1)
            core::string_view_t text;
            bool listed; // README.md itself, or a file its chapter table lists
        };

        // A fenced block, whatever its info string.
        struct fence_t
        {
            uint32_t document;
            uint32_t line;            // the opening fence's, from 1
            core::string_view_t info; // empty for a fence without one
            core::string_view_t body; // from the start of the line after the opening fence to the closing fence's line
        };

        enum class tag_kind_t : uint32_t
        {
            none = 0,
            value,   // `# expect: <value>`
            error,   // `# expect error <code> at <place>`
            warning, // `# expect warning <code> at <place>`
            trap,    // `# expect trap <name>`
            emitted, // `# expect emitted: <events>`
            log,     // `# expect log: "<line>"`
        };

        // One expectation (docs/language README "Examples"). A diagnostic tag's place is resolved to the range it
        // names: the quoted text's occurrence, the one character at `column N`, or the empty range after its file's
        // last byte for `at end`.
        struct tag_t
        {
            tag_kind_t kind;
            uint32_t file;            // in `files`
            uint32_t at;              // where its `# expect` stands, a byte offset in its file
            diagnostics::code_t code; // a diagnostic tag's
            uint32_t start;           // a diagnostic tag's range, byte offsets in its file
            uint32_t end;
            core::string_view_t text; // what follows the kind: the value, the trap, the events, or the quoted log line
            // A trap tag's message after its `: `, quoted as a string result is written (005/05 R28); empty for none.
            core::string_view_t message;
        };

        // One file of an example (README "Programs of several files"): the text before the first `# file:` line is
        // main.pyco, and each marker line starts the next file, the marker in none of them.
        struct example_file_t
        {
            uint32_t example;
            core::string_view_t path;
            core::string_view_t text; // its lines, each with its line feed
            uint32_t offset;          // where it starts in its example's text
        };

        struct example_t
        {
            uint32_t fence;
            bool bytes;                 // a `pyco-bytes` block
            core::string_view_t anchor; // of the heading it sits under; empty above a file's first heading
            core::string_view_t text;   // what is compiled: the body, a `pyco-bytes` block's escapes made bytes
            uint64_t hash;              // of the body as written, as the manifest keys it (manifest_hash)
            uint32_t first_file;
            uint32_t file_count;
            uint32_t first_tag;
            uint32_t tag_count;
            uint32_t first_line_start; // in `line_starts`: where each line of the body starts in `text`
            uint32_t line_start_count;
        };

        struct heading_t
        {
            uint32_t document;
            uint32_t line;
            core::string_view_t anchor; // as GitHub makes it: lower case, letters, digits, `_` and `-`, spaces as `-`
        };

        // A row of diagnostics.md's tables, `| E0201 | meaning | ... |`, outside any fence.
        struct catalogue_row_t
        {
            uint32_t line;
            core::string_view_t code;    // its text, "E0201"
            bool retired;                // its meaning begins "Retired"
            bool shown_by_library_tests; // its meaning ends "Shown by the library's tests, not by an example"
        };

        // A row of diagnostics.md's trap table, `| `name` | meaning | ... |`, under its `## Traps` heading.
        struct catalogue_trap_t
        {
            uint32_t line;
            core::string_view_t name;
        };

        // What could not be read, at its file and line. `example` is the example's index + 1, or 0.
        struct problem_t
        {
            core::string_view_t path;
            uint32_t line;
            uint32_t example;
            core::string_view_t message;
        };

        // A whole file, appended to `bytes`; false when it can't be opened or read, or `bytes` can't grow.
        bool read_file(const char *path, core::array_t<char> *bytes);
        // A copy of `text` in `arena`, which never moves it; the empty text is kept as the empty view.
        bool keep(core::arena_t *arena, core::string_view_t text, core::string_view_t *kept);
        // A problem at `line` of `path`, a view that outlives the list, with its message kept in `arena`.
        bool add_problem(core::array_t<problem_t> *problems, core::arena_t *arena, core::string_view_t path, uint32_t line, uint32_t example, core::string_view_t message);

        // docs/language, read. The arrays come from `allocator` (0 = the heap), and every text, path and message lives
        // in an arena of it, so each view stays valid until destroy.
        struct specification_t
        {
            const allocator_t *allocator;
            core::array_t<document_t> documents; // the specification's order: README.md, the chapter table's files in
                                                 // its order, then any other by name, byte by byte
            core::array_t<fence_t> fences;
            core::array_t<example_t> examples; // in the specification's order
            core::array_t<example_file_t> files;
            core::array_t<tag_t> tags;
            core::array_t<uint32_t> line_starts;
            core::array_t<heading_t> headings;
            core::array_t<catalogue_row_t> catalogue;
            core::array_t<catalogue_trap_t> traps;
            core::array_t<problem_t> problems;
            core::arena_t _text;
        };

        // Reads the files of docs/language, given in any order: puts them in the specification's order by the README's
        // chapter table, and reads each. What the text gets wrong is a problem; false only when an allocator refuses.
        bool read(specification_t *specification, core::view_t<const document_source_t> sources);
        // Reads the files `names` (separated by spaces: the CMake glob's list, R1) from `directory`, then as `read`.
        // False when a file can't be read, too.
        bool read_directory(specification_t *specification, const char *directory, core::string_view_t names);
        void destroy(specification_t *specification);
        // The line of the Markdown file that byte `offset` of an example's text came from.
        uint32_t markdown_line(const specification_t *specification, uint32_t example, uint32_t offset);
        // The `ordinal`-th example (from 0) under the heading `anchor` of the file `document`; false when there is
        // none.
        bool find_example(const specification_t *specification, core::string_view_t document, core::string_view_t anchor, uint32_t ordinal, uint32_t *example);

        // ---- comparing an example with its tags (expectations.cpp) --------------------------------------------------

        // What an expectation belongs to, in the order the compiler runs (R3).
        enum class phase_t : uint32_t
        {
            none = 0,
            lexer,
            parser,
            checker, // its table, stage 04's, and every code no table holds yet, which stage 05's will
            run,     // the outcome, trap, log and emitted tags, which `main`'s run is judged by (R10)
        };

        // The runner's limits on every entry (README "The runner's limits"), the one definition the interpreter and,
        // from stage 09, the VM run each example under, so both meet `stack_overflow` and `budget_exhausted` alike.
        constexpr uint32_t RUNNER_RECURSION_LIMIT = 1000;
        constexpr uint64_t RUNNER_STEP_BUDGET = 1000000;

        // Whether `phase`'s table holds `code`. The tables are the reach: each stage that adds a phase adds its table,
        // and a code joins it only once every place it can arise is checked (plans/003 04 K1).
        bool reports(phase_t phase, diagnostics::code_t code);
        phase_t phase_of(diagnostics::code_t code);
        bool built(phase_t phase); // the lexer, the parser and the checker, from stage 04; a run's, from 06
        // Whether a built phase's table holds `code`: within the reach, it is compared exactly.
        bool reached(diagnostics::code_t code);

        // A diagnostic as the comparison sees it.
        struct reported_t
        {
            uint32_t file; // in the specification's `files`
            uint32_t start;
            uint32_t end;
            diagnostics::code_t code;
            diagnostics::severity_t severity;
        };

        // An example compiled as far as the compiler goes: its program found by the standard resolver from main.pyco
        // over the example's files (17, R8), each file it reads lexed and parsed, then checked with `main` the required
        // entry point (plans/003 04 K5), and the diagnostics finished into the list's order. A file nothing imports is
        // never read.
        struct compiled_t
        {
            const allocator_t *allocator; // 0 = the heap
            source::registry_t registry;  // the files the resolver read, in its order
            core::interner_t interner;
            diagnostics::list_t diagnostics;
            semantic::program_t program;
            semantic::model_t model;
            core::array_t<uint32_t> example_files; // each registry file's, in the specification's `files`
            core::array_t<reported_t> reported;
            core::string_view_t unsupported; // the feature, when the compilation ended `unsupported` (02 R1)
            // A compilation that ended `compiled` with no error is built into the IR, each function verified, and its
            // entry run by the interpreter under the runner's limits (R10); then optimized in place and run again, the
            // two runs ending alike (V5).
            ir::program_t ir;
            bool ran; // the entry ran, as `outcome` says
            interpreter::outcome_t outcome;
            // The run the tags are judged by (plans/003 09): the entry's bytecode at O0 on the VM as a host runs it,
            // its results' bits, in `outcome`'s types, or its trap at its range. The IR interpreter's run and the
            // evaluator's are held to it, through differential::run_alike. A program that uses a capability the
            // bytecode target lacks is `internal`: bytecode declares every one since 005/03-2 (C7).
            core::array_t<uint64_t> vm_results;
            core::array_t<uint8_t> vm_text; // its strings' bytes, each string leaf of vm_results their place (005/05)
            core::array_t<uint64_t> vm_elements; // its arrays' elements' leaves, each array leaf their place (005/06)
            bytecode::trap_t vm_trap;
            source::range_t vm_range;
            core::array_t<uint8_t> vm_message; // its trap's message's bytes (005/05 R28), when vm_has_message
            bool vm_has_message;
            uint32_t vm_host_trap; // the host's own, by its number in the program, when that is what its trap was
            uint64_t map_seed; // the seed the VM's run hashes its maps' keys under (005/07 R21): 0, the judge's
            // The test host of the runs the engines make, and what it held in the VM's as a host runs it, its log the
            // one the tags are judged by.
            differential::tested_host_t host;
            test_host::run_t held;
            semantic::layout_giver_t layouts; // what gives the program's structs their layouts (plans/007-boundary 01): none, the judge's
            interpreter::outcome_t optimized;      // the optimized run's, which is `outcome` when nothing is `internal`
            bytecode::verified_program_t bytecode; // the entry's program's at O0, which the optimized one names alike (AQ10)
            // Each function's form as built, copied before the passes, as the compiler keeps it, `plain_count` of them:
            // the optimized program's bytecode is generated with them, the bytecode a host gets (AQ286).
            core::array_t<ir::function_t> plain;
            uint32_t plain_count;
            core::string_builder_t internal;       // why it could not run, or ran unlike itself: the verifier's first violation,
                                                   // a pass's, the IR's flaw, or how the optimized run differs
        };

        // False when an allocator refused.
        bool compile(const specification_t *specification, uint32_t example, compiled_t *compiled);
        // The VM's run of a compiled example made again under `map_seed` (plans/005-data 07 R3, R21), into its `vm_`
        // fields. False when an allocator refused.
        bool rerun_vm(compiled_t *compiled, uint64_t map_seed);
        // A run's results in 10's text form, as an `# expect:` line writes them: `1, 2.5, true`, and a struct as
        // `point { .x = 1, .y = 2 }`, its type's module's path before it when that is not the root (`geometry.point`).
        // The runner's own writer, from the IR's types and the model's names, which the library's text form (stage
        // 05's) is held to: two writers by design, each the other's test (005/01 R9).
        bool append_results(core::string_builder_t *out, const compiled_t *compiled, const interpreter::outcome_t *outcome);
        // The same of a run's results' bits in their IR types, the VM's: a struct's scalars consecutive, in field
        // order, a string's leaf its bytes' place in `text` (005/05), an array's its elements' place in
        // `elements`, written `[1, 2]` (005/06).
        bool append_results(core::string_builder_t *out, const compiled_t *compiled, core::view_t<const uint64_t> results, core::view_t<const ir::type_t> types, core::view_t<const uint8_t> text,
                            core::view_t<const uint64_t> elements);
        void destroy(compiled_t *compiled);


        enum class mismatch_kind_t : uint32_t
        {
            none = 0,
            unreported, // a tag within the reach that no diagnostic matches
            untagged,   // a diagnostic within the reach that no tag matches
            unreached,  // a diagnostic beyond the reach that no tag matches exactly (plans/003 04, on 003-04-2's Q1)
            unmet,      // a value, trap, log or emitted tag the run does not meet (R10)
            unlogged,   // a line the run logged past those tagged, `index` its place in the log
            unemitted,  // the run emitted events, and the example has no tag that lists any
            internal,   // the IR built or optimized breaks one of its rules, or its two runs differ: `internal` says why
        };

        struct mismatch_t
        {
            mismatch_kind_t kind;
            uint32_t index; // the tag's, in the specification's `tags`, or the diagnostic's, in `reported`
        };

        struct comparison_t
        {
            core::array_t<mismatch_t> mismatches;
            phase_t waits_for; // the first phase not built that one of its expectations belongs to; none = nothing pending
        };

        // Within the reach, exactly: each tag of a reached code matches one diagnostic of the same code, severity, file
        // and whole range, and each diagnostic one tag (R7). Beyond the reach, a diagnostic must still match a tag
        // exactly, so nothing the compiler says is false, and a tag may go unmet: both are pending (plans/003 04, on
        // 003-04-2's Q1). In a compilation that ended `unsupported`, a tag of the checker's table may go unmet too,
        // since it may stand in what was not checked (04 R5); the syntax phases always finish, so theirs stay exact.
        // False when an allocator refused.
        bool compare(const specification_t *specification, uint32_t example, core::view_t<const reported_t> reported, bool unsupported, comparison_t *comparison);
        // The run's tags, after `compare`: each value tag met by what the entry returned, in its text form, and each
        // trap tag by the trap it raised, on the tag's line of the tag's file, at O0. A run that broke the IR's rules,
        // or ran unlike itself optimized, is one `internal` mismatch. False when an allocator refused.
        bool compare_run(const specification_t *specification, uint32_t example, const compiled_t *compiled, comparison_t *comparison);
        void destroy(comparison_t *comparison);

        // ---- the manifest (manifest.cpp) ----------------------------------------------------------------------------

        // The manifest's hash: 64-bit FNV-1a, as tests/spec/unsupported.txt's header defines it.
        uint64_t manifest_hash(core::string_view_t bytes);

        // A line of the manifest: `<file>#<anchor> <hash> <feature>`.
        struct manifest_entry_t
        {
            uint32_t line;
            core::string_view_t file;
            core::string_view_t anchor;
            uint64_t hash;
            core::string_view_t feature;
            uint32_t example; // the example it names, + 1; 0 when it names none
        };

        struct manifest_t
        {
            const allocator_t *allocator; // 0 = the heap
            core::array_t<manifest_entry_t> entries;
            core::array_t<problem_t> problems; // at the manifest's lines
            core::arena_t _text;               // the entries' and the problems' text, so the manifest's own may go
        };

        // Reads the manifest `text`, found at `path`, against the specification: each line well formed and naming an
        // example of its file and section, the lines in the specification's order, no example twice. False only when
        // an allocator refuses.
        bool read_manifest(manifest_t *manifest, const specification_t *specification, core::string_view_t path, core::string_view_t text);
        void destroy(manifest_t *manifest);
        // The manifest's entry for `example`, or 0.
        const manifest_entry_t *entry_for(const manifest_t *manifest, uint32_t example);
        // The line that lists `example` with `feature`.
        bool append_manifest_line(core::string_builder_t *out, const specification_t *specification, uint32_t example, core::string_view_t feature);

        // ---- the structural checks (structure.cpp) ------------------------------------------------------------------

        // What the structural checks find (plans/003 03 R5), each a problem at its file and line. They read only the
        // model, so a case gives each a fixture. `findings_t findings = {.allocator = a}` is ready to use.
        struct findings_t
        {
            const allocator_t *allocator; // 0 = the heap
            core::array_t<problem_t> problems;
            core::arena_t _text;
            bool _ready;
        };

        // Every fence has an info string, and a known one: pyco, pyco-bytes, grammar, json or notation.
        bool check_fences(const specification_t *specification, findings_t *findings);
        // Each example has a tag; a value, emitted or log tag stands on a line of its own, and a trap tag on the line
        // that traps; an example with error tags has no outcome, emitted, log or warning tag, and any other has one
        // outcome; and no example has two emitted tags.
        bool check_outcomes(const specification_t *specification, findings_t *findings);
        // Every catalogue code is tagged by an example, except a retired code and one the library's tests show, which
        // none tags; every tagged code, and every code the docs mention, is in the catalogue.
        bool check_codes(const specification_t *specification, findings_t *findings);
        // Every catalogue trap is tagged and every tagged trap is in the catalogue; a host trap is one the README's
        // test host defines.
        bool check_traps(const specification_t *specification, findings_t *findings);
        // grammar.md holds the whole grammar (001/05): each production defined once, every name it uses defined, each
        // reached from `module`, each named by one bullet linking a chapter that writes it; every other file's grammar
        // blocks show its productions, token for token.
        bool check_grammar(const specification_t *specification, findings_t *findings);
        // Each link to a file of docs/language, and to an anchor in one, resolves.
        bool check_links(const specification_t *specification, findings_t *findings);
        // No two headings of a file make the same anchor, since a link could not tell them apart (K5).
        bool check_anchors(const specification_t *specification, findings_t *findings);
        // Prose stays within 120 columns, counted in code points: every line outside fences and table rows.
        bool check_prose(const specification_t *specification, findings_t *findings);
        // Every check above, in that order.
        bool check_structure(const specification_t *specification, findings_t *findings);
        void destroy(findings_t *findings);

        // What check_spec.py printed (R5's agreement row), which the structural checks' case prints.
        struct structure_counts_t
        {
            uint32_t pyco_blocks;
            uint32_t bytes_blocks;
            uint32_t grammar_blocks;
            uint32_t other_blocks;
            uint32_t example_files;
            uint32_t file_markers;
            uint32_t grammar_productions; // grammar.md's
            uint32_t other_productions;   // every other file's
            uint32_t codes;               // the catalogue's
            uint32_t retired_codes;
            uint32_t library_codes; // shown by the library's tests
            uint32_t traps;
            uint32_t tagged_codes; // distinct
            uint32_t tagged_traps; // distinct, the host's not counted
        };

        bool count_structure(const specification_t *specification, structure_counts_t *counts);

        // ---- the verdict (expectations.cpp) -------------------------------------------------------------------------

        enum class verdict_t : uint32_t
        {
            none = 0,
            passed,           // every expectation checked, and each held
            pending,          // each expectation within the reach held, and some wait beyond it (R3)
            listed,           // ended `unsupported` naming its line's feature, with every expectation before that held
            failed,           // a mismatch, or an example the reader could not read: listed or not
            unlisted,         // ended `unsupported` and is not in the manifest: its line is to be added
            listed_supported, // in the manifest, and did not end `unsupported`: its line is to be removed
            other_feature,    // ended `unsupported` naming another feature than its line's: the line is to be corrected
            unaccounted,      // ended `compiled` with no error reported, and its model holds one (errors_accounted_for)
        };

        // V16's verdict for an example, from what the reader made of it, whether its model's errors are accounted for
        // (errors_accounted_for), its comparison, the feature its compilation ended `unsupported` with (empty when it
        // did not), and its manifest entry (0 when unlisted).
        verdict_t verdict(bool read, bool accounted, const comparison_t *comparison, core::string_view_t unsupported, const manifest_entry_t *entry);
        // Whether a verdict fails the suite.
        bool fails(verdict_t verdict);

        // One example compiled, compared and given its verdict, with what a failure's message needs.
        struct judgement_t
        {
            compiled_t compiled;
            comparison_t comparison;
            const manifest_entry_t *entry; // the example's line in the manifest, or 0
            bool read;                     // no problem of the reader's names the example
            verdict_t verdict;
        };

        // Judges `example` against `manifest`, allocating from `allocator`. False when an allocator refused.
        bool judge(const allocator_t *allocator, const specification_t *specification, const manifest_t *manifest, uint32_t example, judgement_t *judgement);
        void destroy(judgement_t *judgement);
    } // namespace spec
} // namespace pyco_script
