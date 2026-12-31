#pragma once
// semantic/checker.h - the seams between the checker's files, which no other module sees: the checker's state, and the
// functions each file gives the others.
//
//   declarations.cpp      check(): the module-level pass, its collection of definitions and of each file's imports,
//                         names, the shadowing ban, qualified names, module-level statements (E0213), signatures and
//                         the entry point (E2006, E2007)
//   bodies.cpp            function bodies: their scopes and blocks, locals and local constants, every statement, and
//                         their flow: what can never run (W0401) and a function that can reach its end (E0501)
//   uses.cpp              what needs every use, once every body is checked: the warnings, and the fixes made from every
//                         use (E0206's and E0207's renames, E1706's for an import under a name of its own)
//   constants.cpp         constants resolved in dependency order on the resolution's own stack, E0210's cycles, typed
//                         definitions (E0211), and untyped float constants nothing uses
//   expressions.cpp       the expression checker: every form a constant or a body holds, typed by 03's rules and folded
//   semantic_calls.cpp    the postfix forms: calls of script functions, conversions, limits, built-in functions and
//                         deliberate conversions, and an enum's cases through its name
//   patterns.cpp          `match` and `is`: patterns, the cover of a subject's values (E0704, W0701), and `match` as
//                         an expression
//   waiting.cpp           constants that wait for a type: what an arm, a shift, an operation or a literal of untyped
//                         constants alone takes where it is used
//   folding.cpp           values: making them, and 03's operations on them through core/scalars.h
//   universe.cpp          the universe scope
//   types.cpp             the type table
//   semantic_program.cpp  programs, models and the feature list
//   semantic_dump.cpp     the model as text
//
// resolver.cpp, which finds a program from its root file, is public API of its own and needs none of these seams.

#include "semantic.h"

#include "../bytecode/bytecode.h"

namespace pyco_script
{
    namespace semantic
    {
        // An untyped float's error in one float type (04 C4, AI1). A computation's error (E0306, E0307, E0309, E9902)
        // stands at its operation, and an operand's that does not fit the type (E0304) at that operand: each is a
        // record, reported once however many types and uses give it. A fit error of the value itself (E0304) stands at
        // the use that takes the type.
        struct _float_error_t
        {
            diagnostics::code_t code; // none: the value is good in this type
            uint32_t computation;     // the record plus 1; 0 for a fit error of the value itself
        };

        struct _computation_t
        {
            diagnostics::code_t code;
            uint32_t file;
            source::range_t range;
            bool reported;
        };

        // What the checker keeps of each value beyond the model's constant_t, for untyped floats.
        struct _float_detail_t
        {
            _float_error_t errors[2]; // in float32, then float64
            // The exact decimal of a float literal, a constant naming one, or their negation, which a conversion to an
            // integer type truncates exactly (04 C1); 0 for any other value.
            const core::decimal_number_t *decimal;
            bool negated;
        };

        enum class _definition_class_t : uint32_t
        {
            unknown = 0,
            classifying, // on the path being followed
            constant,
            alias,
        };

        enum class _resolution_state_t : uint32_t
        {
            unresolved = 0,
            visiting, // on the resolution's stack
            resolved,
        };

        // What the checker keeps of each symbol while it works.
        struct _declared_t
        {
            _definition_class_t definition_class; // a `NAME :: right` definition's, once its right side is classified
            _resolution_state_t state;            // a constant's
            uint32_t index;                       // Tarjan's: the order of visit, from 1
            uint32_t lowlink;
            uint32_t first_dependency; // into the checker's `dependencies`
            uint32_t dependency_count;
            bool on_stack;
            bool self_dependent;
            _resolution_state_t type_state; // an alias's or a distinct type's, resolved on demand (005/02 R4, R5)
            bool run_owed; // a constant whose value is its run's, once its component ends (04 R4, R16)
            uint32_t run_file;
            source::range_t run_range; // its first call's place
            // A value or body node's check, made at its visit once its syntax's edges are visited, before the edges
            // the check resolved are (006/04 R14, R16); a type or signature node finds none, and is checked at its
            // component's end as before.
            bool checked;
            // A body checked at the walk's root by phase 13 whose check found an edge to a body no need had resolved,
            // recorded and not walked (006/04 R20): checked, its closure open. A walk that meets it visits it again
            // over its recorded edges, once, as a run's closure asks (R2, R14), and the flag clears; phase 13 keeps
            // its own order for the bodies it opens.
            bool closure_open;
            // Its syntax names a generic type's instance (AQ540): gathered again before its check, by types, once.
            bool names_instance;
        };

        struct _module_scope_t
        {
            core::hash_map_t<core::name_t, symbol_t> names;
            core::hash_map_t<core::name_t, bool> undefined; // names whose E0202 the module level has reported (V3)
        };

        // A file's imports (17): between its module's scope and its functions', one file's never reaching another's.
        struct _file_scope_t
        {
            core::hash_map_t<core::name_t, symbol_t> names; // a module name or an imported name
        };

        // One frame of the resolution's stack: a constant, and the next of its dependencies to visit.
        // Where a check stands (plans/006-abstraction 04 R15): the node being checked, its file, and its nesting level
        // (grammar.md "Nesting", as the parser counted it), kept by the checker's expression, statement and type
        // entries, so a need met there knows its level exactly.
        struct _at_t
        {
            uint32_t file;
            uint32_t node;
            uint32_t level;
        };

        // The walk's own frames between a need and the check it opens, in levels of nesting (R15): one figure on every
        // preset, set from the worst preset's measure and held by K3's case on each (the auditor's condition).
        constexpr uint32_t _NEED_FRAMES = 16;

        struct _resolution_frame_t
        {
            symbol_t symbol;
            uint32_t next;
            // A body phase 13 opened at the walk's root (006/04 R20): it records every edge its check found and
            // visits none it has not met resolved or on the walk's stack, leaving those to phase 13's own order; its
            // closure stays open until a walk meets it.
            bool at_root;
        };

        // An open block of a body: where its names start on the body's stack, and the statement being checked, from
        // which E0203's search looks further down (05 R1).
        struct _block_t
        {
            uint32_t node;
            uint32_t first_name; // in the body's `declared`
            uint32_t statement;  // the index of the child being checked
        };

        // Where a block first declares a name directly: the statement's index among the block's children, and the
        // name's node.
        struct _declaration_t
        {
            uint32_t statement;
            uint32_t name_node;
        };

        // A loop a `break` or `continue` may act on: its statement, its label's symbol, the deferred blocks around it,
        // so a jump out of a deferred block is seen (E0416), and whether a `break` leaves it, which an endless loop
        // needs to end (04 "Unreachable code").
        struct _loop_t
        {
            uint32_t node;
            symbol_t label; // 0 for a loop without one
            uint32_t defers;
            bool left;
        };

        // A by-value loop over a fixed array open around the statement being checked (005/06 R6, AQ188): the variable
        // its subject's path starts at, and whether its body has written that variable in place, so its array is
        // copied.
        struct _fixed_walk_t
        {
            symbol_t root;
            bool written;
        };

        // A reference loop's hold (09, 11 "Exclusivity", E1101): its subject's path, a variable and then each step
        // after it, a field's index or _ELEMENT_STEP for an element, so two element steps of one array always match.
        constexpr uint32_t _ELEMENT_STEP = UINT32_MAX - 1;

        struct _loop_hold_t
        {
            symbol_t variable;
            uint32_t first_step; // in the body's `loop_steps`
            uint32_t step_count;
            uint32_t subject; // the loop's subject, where E1101 labels it
            symbol_t element; // its variable, the element itself: a write of it is read by the array (no W0202)
            bool binding;     // an `if`'s reference binding's (07 R20), which E1101's label names
            bool writes_only; // a by-value loop over a span's (07 R24): its reads are allowed, its writes E1101 (`_wrote_in_place`)
        };

        // A function body's scope (05 R1): one map from name to symbol, since the shadowing ban lets at most one
        // symbol of a name be visible, with the names each open block declared, which its end removes. Labels have a
        // namespace of their own, the loops' (04).
        struct _body_t
        {
            symbol_t function;
            uint32_t depth; // its place among the body states: 0 the checker's `body`, else `bodies` at depth - 1
            // The body around this one when this is an inline function's (12, plans/006-abstraction 01 R8), whose
            // names a lookup reaches past its own, each a capture; null for a function's own body.
            _body_t *parent;
            // Whether this inline function is written in a constant's expression, where what a lookup reaches past its
            // names is declared outside that constant (18, AQ601).
            bool in_constant;
            core::hash_map_t<core::name_t, symbol_t> names;
            core::array_t<symbol_t> declared;
            core::array_t<_block_t> blocks;
            core::array_t<_loop_t> loops;
            core::array_t<_fixed_walk_t> fixed_walks; // innermost last
            core::array_t<_loop_hold_t> loop_holds;  // the open reference loops' subjects, innermost last (E1101)
            core::array_t<uint32_t> loop_steps;
            uint32_t path_checked; // a postfix's base, its whole path checked at the postfix's end
            // The arguments of the call after an `emit`, until that call is found an event's (20); and those of a call
            // that is the whole statement being checked, before which E2003's fix writes `emit`. 0 for neither.
            uint32_t emitted;
            uint32_t stated;
            uint32_t defers;                                // the deferred blocks around the statement being checked
            core::hash_map_t<core::name_t, bool> undefined; // E0202 and E0203, once per name of a body (V3)
            bool dead;                                      // the statement being checked can never run, which a block's W0401 has said already
            uint32_t set_alone;                             // the suffix a plain `=` writes, whose property's getter it doesn't call (20), or 0
            bool writing_target;                            // an assignment's target is being checked: a write through a map's element is E0905 (005/07 R4)
            bool map_insert;                                // the target just checked is a map's index, `scores[key]`, an insert (R4)
            uint32_t span_argument;                         // the argument bound to a span parameter being checked, or 0 (AQ266)
            // An expression whose place is taken, not its value: a target's, a reference argument's or loop's; and
            // where the index of the span's element being read writes the span, or 0 (AQ635).
            uint32_t in_place;
            uint32_t index_wrote;
            // E0203's search (05 R1) by lookup: each block's declarations, read at its first failed lookup, by the
            // block's node and a name, to the first statement declaring the name there (003-05-2's AL2 sweep).
            core::hash_map_t<uint32_t, bool> indexed;
            core::hash_map_t<uint64_t, _declaration_t> declarations;
            // An inline function's captures so far, in the order of their first use (006/01 R6); none in a function's
            // own body.
            core::array_t<symbol_t> captures;
        };

        // A path an argument of a call whose arguments are still being checked passes by reference, for E0511 (05 and
        // 11 "Exclusivity", AQ60): its variable, then the fields after it. Held until its call's arguments are checked,
        // so a later argument of the call, or of a call around it, is compared with it. A variable's held paths are a
        // chain from the last, so an argument compares only paths of its own variable (003-05-2's AL2 sweep).
        struct _held_t
        {
            symbol_t variable;
            uint32_t first_field; // in the checker's `held_fields`
            uint32_t field_count;
            uint32_t node;   // the argument, where a label names it
            uint32_t serial; // its call's
            bool mutable_reference;
            uint32_t previous; // the variable's held path before it, plus 1; 0 for none
            bool indexed;      // a span while its element's index is checked, whose write is no error yet (AQ635)
            uint32_t written;  // the first path in that index which writes it, or 0
        };

        // A name a parameter of the function whose signature is being checked took, for E0201 between two of its
        // parameters: an entry of another function's is no clash, so the map is never cleared.
        struct _parameter_name_t
        {
            symbol_t function;
            symbol_t parameter;
        };

        // A statement that can never run, W0401's, kept until the warnings are known to be wanted.
        struct _unreachable_t
        {
            uint32_t file;
            uint32_t node;
        };

        // A use of a module-level definition from another, or from none (0) outside every definition: W0203 follows
        // these from the roots (05 R5).
        struct _use_t
        {
            symbol_t from;
            symbol_t to;
        };

        // A declared name in the wrong case, E0206 or E0207, reported with its rename once every use is known.
        // `node` records the symbol whose name it is.
        struct _rename_t
        {
            diagnostics::code_t code;
            uint32_t file;
            uint32_t node;
            source::range_t range;
        };

        // A second qualified import of a module under a name of its own (E1706), whose fix writes the first's name at
        // each use, so it is reported once every use is known.
        struct _repetition_t
        {
            uint32_t file;
            uint32_t node;  // the second import
            uint32_t first; // the first import
            uint32_t bound; // the second's bound name
        };

        // A map's key type written at `range`, its E0904 check waiting for the structs' fields (005/07 R3).
        struct _pending_key_t
        {
            type_t key;
            source::range_t range;
        };

        // An instance (plans/006-abstraction 03 R3, R12): its generic, its function, its arguments' run in
        // `instance_arguments`, how deep it was asked for, and the use its chain began at, the code in no instance that
        // asked for the chain's first (E9923's label).
        // A binding of an arm open in a constant expression's `match` (R23), and the body it was declared in (a body's
        // constant's, or none), which an inline function in the arm captures it from.
        struct _arm_binding_t
        {
            symbol_t symbol;
            _body_t *body;
        };

        // How far a record's layout is, asked for by need or made by containment.
        enum class _laid_t : uint8_t
        {
            none,
            started, // asked for again meanwhile, the record holds itself
            done,    // of no bytes when it holds an error or itself
            limited, // an instance past E9918 or E9915, said once
        };

        struct _instance_t
        {
            symbol_t generic;
            symbol_t function;
            uint32_t first_argument;
            uint32_t depth;
            source::range_t asked; // the call or type that asked for it, where a limit it alone passes is reported (AQ453)
            source::range_t origin;
            bool limited; // a type written in it, judged once the records were laid out, was reported past a limit
        };

        // A written `?T`, `[N]T` or result met before the records are laid out, whose size and depth nobody can know
        // yet: held to E9918 and E9915 once they are, or at the end of its constant's check when a run is owed for it.
        // What wrote it, and the instance it was written in by its place in `instances` plus 1, 0 for none.
        struct _limit_owed_t
        {
            type_t type;
            source::range_t range;
            symbol_t owner;
            uint32_t instance;
        };

        // The state an instance's check sets (03 R3, AQ453), kept by a check that may interrupt another's.
        struct _instance_state_t
        {
            symbol_t binding;
            core::array_t<type_t> bound;
            uint32_t depth;
            source::range_t origin;
            uint32_t index;
            bool limited;
            file_model_t *table;
            diagnostics::list_t *reported;
        };

        // What a type instance's types are resolved in (R3): its generic's parameters bound to its arguments, its
        // reports hidden (a fault unless a limit's), itself as deep as it was asked for, its fields' nodes in their
        // file's table; each kept here for `_leave_type_instance`.
        struct _instance_scope_t
        {
            symbol_t binding;
            core::array_t<type_t> bound;
            diagnostics::list_t *diagnostics;
            diagnostics::list_t *reported;
            diagnostics::list_t hidden;
            uint32_t depth;
            uint32_t index;
            source::range_t origin;
            bool limited;
            file_model_t *table;
        };

        // What checking an expression gives: its type where it stands, and its value when it is constant.
        struct _operand_t
        {
            type_t type;
            value_t value; // 0 when it is not constant
        };

        constexpr _operand_t ERROR_OPERAND = {.type = TYPE_ERROR, .value = {0}};

        struct _checker_t
        {
            const program_t *program;
            const source::registry_t *registry;
            core::interner_t *interner;
            diagnostics::list_t *diagnostics;
            model_t *model;
            const check_options_t *options;
            const allocator_t *allocator;
            // An allocation was refused, so the model is incomplete. From then on what the checker does need only be
            // safe, not right: check() stops at the next phase and returns false, and the compile discards the model.
            // Within a phase, a result a refused call left unmade is never read as made (plans/003 10, AQ32).
            bool refused;
            // The user's list closed (AQ595): nothing found from then on is seen, so the check ends as a refusal ends
            // it, `refused` set with this, and check() returns true with the errors it has. A refusal after it is a
            // refusal still, and clears this.
            bool ended;
            // A parameter's own type is being resolved, so `span[T]` may be it (005/07 R11); `_resolve_type` takes and
            // clears it, so any type inside another is not one, and a span there escapes (E1103).
            bool span_parameter;
            // `sort_by`'s key is being checked (plans/006-abstraction 01 R18): a built-in named there takes its form by
            // the expected type's parameters alone, its result the key's, open.
            bool key_result_open;
            // What each parameter of the host's annotations that may be left out holds then, by its place among them
            // all.
            core::array_t<value_t> annotation_defaults;
            // A construct the checker checks whole while the layers below it do not build it yet (plans/006-abstraction
            // 02: interfaces, until 02-2's IR builder), the earliest in program order: it ends the compilation
            // `unsupported` only where no error was reported, so an error example of it is judged by its codes.
            feature_t unbuilt;
            uint32_t unbuilt_file;
            source::range_t unbuilt_range;
            core::hash_map_t<core::name_t, symbol_t> universe;
            core::array_t<_module_scope_t> scopes;    // per module
            core::array_t<_file_scope_t> file_scopes; // per file
            core::array_t<uint32_t> file_modules;     // each file's module
            core::array_t<_declared_t> declared;      // per symbol
            // Per symbol, its type node's (005/06 R34): a field's type, an alias's target, a distinct type's base, a
            // node of the constants' walk beside the value nodes, named by its symbol with _TYPE_NODE set.
            core::array_t<_declared_t> type_declared;
            core::array_t<_declared_t> signature_declared; // each function's signature node's (006/04 R1)
            core::array_t<_declared_t> body_declared;      // each function's body node's (006/04 R1, R14)
            core::array_t<symbol_t> dependencies;
            core::array_t<_resolution_frame_t> frames;
            core::array_t<symbol_t> components; // Tarjan's stack
            // The edges the checks being made at their visits resolved (006/04 R14): a method by its owner, a pair's
            // methods, an instance; each check's a run from where it began, the innermost's last.
            core::array_t<symbol_t> found;
            bool finding; // the innermost check open is a node's at its visit, whose edges `found` keeps
            // The next visit is of a body phase 13 opens at the walk's root (006/04 R20): it gathers nothing first,
            // every node its names give being resolved by then. Read and cleared by that visit.
            bool opening_at_root;
            // A body's own constant being walked (006/04 R15, Q10): its body's context, which its check takes in place
            // of its file's and a body state of its own, so its expression reads the body's earlier constants. Null
            // otherwise.
            const struct _context_t *local_context;
            // A generic's own constant being checked (006/04 U5, R21): that generic, whose type parameters a name of
            // its expression may find, and the first it found. A constant that names one is no constant expression in
            // its generic (E0209). Reset to none for every node checked inside it, so a nested check counts its own.
            symbol_t parameters_watched;
            symbol_t parameter_named;
            // The constant being checked calls (18, plans/006-abstraction 04 R4, R9): its value is its run's, and the
            // first call's place, where the run is reported until the run is built.
            bool run_owed;
            uint32_t run_file;
            source::range_t run_range;
            uint32_t runs_asked; // the calls met so far, so an expression knows whether one stands in it (AQ613)
            // A module constant's own expression is being checked, the one place 04-1 runs (its other places, a
            // default, a case's value, a local constant and a length, are 04-2's): elsewhere a call is `unsupported`.
            bool run_capable;
            bool run_faulted; // a run ended with a fault of ours (04 R18): the compile ends `faulted`
            // What the compile's runs have sent the runner (plans/006-abstraction 04 R3 (b), R19): each function, each
            // type a reach met, each conversion's pair and each built-in value, so a run sends only what is new, and
            // the checker's part of a run does not grow with the program.
            core::hash_map_t<uint32_t, bool> run_sent;
            core::hash_map_t<uint32_t, bool> run_types;
            core::hash_map_t<uint32_t, bool> run_pairs;
            core::hash_map_t<uint32_t, bool> run_built_ins;
            // Each function whose body's check reported an error (R1, AQ89): a run's closure holding one ends its
            // constant in error quietly, as a node typed in error does, since the builder takes a compiled body alone
            // and an error such as E0316 leaves no error type behind.
            core::hash_map_t<uint32_t, bool> bodies_in_error;
            // Each function's inline functions as they are made, a chain: the enclosing's first, each one's next (a
            // symbol, 0 for none), so a run finds a function's own without a pass over every symbol.
            core::hash_map_t<uint32_t, uint32_t> inline_first;
            core::hash_map_t<uint32_t, uint32_t> inline_next;
            // What each definition's code makes that a run of it sends (`_owned`): the conversions' pairs, the built-in
            // values and the optionals its steps take apart, a chain of (item, next) in `owned_items` for each owner
            // and kind, its head in `owned_first` (1 plus a place, 0 for none), each item once an owner (`owned_seen`).
            core::hash_map_t<uint64_t, uint32_t> owned_first;
            core::array_t<uint32_t> owned_items;
            core::hash_map_t<uint64_t, bool> owned_seen;
            // A check nested at a need shares E9907's levels (R15): where the innermost check stands, the level it
            // started at (0 for one no need opened), and how many checks are open, so a walk entered with one open is a
            // need's, its checks starting at `check_base` + `at.level` + _NEED_FRAMES.
            _at_t at;
            uint32_t check_base;
            uint32_t checks_open;
            uint32_t visits;
            core::array_t<_float_detail_t> floats; // per value
            core::array_t<_computation_t> computations;
            core::string_builder_t text;           // scratch for diagnostics' arguments, notes and fixes
            _body_t body;                          // a function's body being checked, reused for each
            // The body being checked (006/01 R8): `body`, or one of `bodies`, the states past it by depth, each made
            // once and reused. An inline function's is the one past its enclosing body's; a function's body checked
            // while another's check waits on a constant (006/04 R1, R14: a body node of the constants' walk) the one
            // past the waiting check's innermost. So each body's state is its own, and a waiting one's kept as it was.
            _body_t *current;
            core::array_t<_body_t *> bodies;
            uint32_t body_checks; // the function bodies whose checks are open, the innermost `current`'s (R14)
            // Each built-in value's place in the model's `built_in_values`, by its symbol and form (R22).
            core::hash_map_t<uint64_t, uint32_t> built_in_values;
            // Each conversion's pair's place in the model's `conversions`, by its held type and its interface (02 R3).
            core::hash_map_t<uint64_t, uint32_t> conversions;
            // A `match` whose arms wait for a type (AQ685): the arm its constant subject takes, UINT32_MAX for none, by
            // its file and its node.
            core::hash_map_t<uint64_t, uint32_t> arms_taken;
            core::array_t<symbol_t> misplaced;     // functions defined in a body (E0212), whose bodies wait their turn
            // The bindings of the arms open in constant expressions' matches (R23), innermost last. `_lookup` finds
            // those from `arms_from` on, so a check a need opens inside an arm (a callee's body) sees none of them. A
            // length or a constant written inside an arm sees them, those before `arms_own` of a constant around it: no
            // constants for it, known when that one is evaluated (AQ602).
            core::array_t<_arm_binding_t> arm_bindings;
            uint32_t arms_from;
            uint32_t arms_own;
            // While an instance is checked (plans/006-abstraction 03 R3): its generic, whose type parameters a type
            // names as their arguments, `bound` by each parameter's place from the generic's first; 0 elsewhere.
            symbol_t binding;
            core::array_t<type_t> bound;
            // The constraint a type parameter needs where R20's walk meets one (03 R2): its caller sets it.
            uint32_t held_needs;
            // The instances (03 R3), each once a program by its generic and arguments, checked in the order they are
            // first asked for, from a queue, never inside the body that asked; `instance_table` and `instance_depth`
            // the one being checked (null and 0 outside one), whose reports go to `instance_reports` in place of the
            // user's list, `reported`, and end the compile `faulted` (`instance_failed`).
            core::array_t<_instance_t> instances;
            core::array_t<type_t> instance_arguments;
            core::hash_map_t<uint64_t, uint32_t> instance_by_hash; // its hash to the last instance with it, plus 1
            core::array_t<uint32_t> instance_same_hash;            // each instance's previous with its hash, plus 1
            core::hash_map_t<uint32_t, uint32_t> instance_places;  // a type instance's symbol to its place in `instances`, plus 1
            // By its file and its node, each constant of a generic's body as the generic's own check got it, before
            // what it stands in gave it a type: what an instance's check gets for that node (006/04 R22, AQ682).
            core::hash_map_t<uint64_t, _operand_t> generic_constants;
            core::array_t<_laid_t> laid;                    // by symbol, a record's: how far its layout is
            // The type instances whose completion is owed (plans/006-abstraction 04 AQ472): each a place in
            // `instances`, drained in post-order by the outermost `_type_instance`, so a chain of them costs no stack;
            // each place's state in `instance_completed` (`_completion_t`), and how many drains are open.
            core::array_t<uint32_t> instance_completions;
            core::array_t<uint8_t> instance_completed;
            uint32_t instance_draining;
            // An instance's field's type node is being checked: an instance it asks for is pushed for the open drain,
            // not made at once (AQ472). Any other check makes the instance it asks for complete before reading it.
            bool deferring_instances;
            bool instances_laid_out;                               // containment has laid out the records, so an instance is laid out as it is made (AQ468)
            // The module's walk is done: every enum's cases and every instance's defaults have their values, so none is
            // asked for by need (AQ521), and an instance made after makes its own at its completion (AQ540).
            bool cases_resolved;
            // Before containment's end, a check other than a type node's lays a record out by need (006/04 R17): each
            // field typed through the walk, so the type nodes it reaches are the checking node's edges; `checking_type`
            // while a type node is checked, whose field or alias containment judges at its own end, as before.
            bool checking_type;
            uint32_t laying_depth; // the by-need layouts open, bounded past E9918's depth
            uint32_t measuring_depth; // the records open by the types alone, bounded by it (AQ583)
            core::array_t<_limit_owed_t> limits_owed;      // the written types to judge once the records are laid out
            core::array_t<source::range_t> limits_passed;  // where an instance past a limit was reported, asked for there
            uint64_t instance_bytes;                               // E9924's charge so far
            uint64_t instance_budget;                              // E9924's bound for this program
            uint32_t instance_depth;
            source::range_t instance_origin; // the use the one being checked's chain began at
            source::range_t substituting_at; // where a type a substitution makes is asked for, R12's place (R8)
            uint32_t instance_index;         // the one being checked, in `instances`
            bool instance_limited;           // it passed a limit of the language, reported at its call (AQ453)
            file_model_t *instance_table;
            // Each instance's table by its index while the check runs, each boxed so it never moves while a context
            // holds it, since one instance may be checked inside another's (006/04 R14); moved to the model's
            // `instance_tables` at the check's end.
            core::array_t<file_model_t *> instance_boxes;
            diagnostics::list_t *reported;
            bool instance_failed;
            type_t no_results;                     // a call that returns nothing, interned once it is needed
            symbol_t owner;                        // the definition whose body or value is being checked, or 0
            core::array_t<_use_t> definition_uses; // between module-level definitions, for W0203
            core::array_t<_unreachable_t> unreachable;
            core::array_t<_rename_t> renames;
            core::array_t<_repetition_t> repetitions;
            core::array_t<bool> siblings_read;                             // each sibling directory's, once its files are read
            core::hash_map_t<uint64_t, core::string_view_t> sibling_names; // a directory and a name to the first file defining it
            core::hash_map_t<core::name_t, _parameter_name_t> parameter_names;
            uint32_t calls;                                 // the calls checked so far, each one's serial
            uint32_t binding_test;                          // the `is` that is the whole condition of the `if` or `while` being checked, whose names bind (005/03 R7); 0 for none
            core::array_t<_held_t> held;                    // the open calls' paths passed by reference, in argument order
            core::array_t<uint32_t> held_fields;            // their fields, each path's a run
            core::hash_map_t<uint32_t, uint32_t> held_last; // a variable's last held path, plus 1
            core::hash_map_t<uint64_t, symbol_t> lengths;   // a fixed array's length that calls, by its file and node (04-2)
            core::hash_map_t<uint64_t, symbol_t> members;   // a type's symbol and a member's name to the field or method (005/01 R1, 02 R1)
            core::array_t<uint64_t> method_items;           // each method definition, its file and its node, in path and source order
            core::hash_map_t<uint32_t, uint32_t> last_method; // a type's symbol to its last method's, for E0604's nearest member
            core::hash_map_t<uint32_t, uint32_t> earlier_method; // a method's symbol to its type's method before it
            core::hash_map_t<uint32_t, uint32_t> zero_values;    // a type to its zero value, once (AQ181)
            core::hash_map_t<uint32_t, uint32_t> default_values; // a type to its default, a struct's kept in its row
            core::hash_map_t<uint32_t, bytecode::layout_t> type_layouts; // an optional's, a result's or a fixed array's, once
            core::hash_map_t<uint32_t, bytecode::layout_t> measured;     // a record's by the types alone, within the limits (AQ583)
            core::array_t<symbol_t> private_names; // by type, the first name in it its module does not export, or none
            core::hash_map_t<uint64_t, bool> cycles_met;         // each E0210's place in the program: a copy's cycle stands at its generic's
            core::array_t<symbol_t> definitions_path;            // the aliases and distinct types being resolved, outermost first
            symbol_t gathered_enumeration;                       // the enum whose case's value the constants' walk is gathering
            bool instance_met;                                   // the gathering met a generic type's instance's name
            bool types_resolved;                                 // the module's types and signatures are: no reach is asked for (AQ548)
            bool gathering_by_type;                              // a node gathered again, its instances known by their types (AQ540)
            // Each record's layout by its symbol, once containment has laid them out, so a written optional type is
            // held to E9918 and E9915 (005/04 R17); empty before.
            core::array_t<bytecode::layout_t> layouts;
            // Containment by the types' shapes (005/06 R34), before any length is evaluated: a mark on each alias and
            // distinct type a shape walk has followed, the walk's number, so an alias cycle ends; and each record's
            // depth by its shape, plus 1 once found (0 before, and for a record in error), UINT32_MAX past E9918's,
            // which the layouts are held to once the types are laid out.
            core::array_t<uint32_t> shape_marks;
            uint32_t shape_walks;
            core::array_t<uint32_t> shape_depths;
            // A walk over every type a value of one holds, an interface value's (plans/006-abstraction 02 R20) or a
            // text form's (AQ521): a mark on each type it has met, the walk's number, by the type's row, so a type that
            // holds itself ends it and one held twice is opened once.
            core::array_t<uint32_t> type_marks;
            uint32_t type_walks;
            // A field's shape walk's roads through an alias or a distinct type (AQ189): for each symbol, the walk's
            // number and the most levels above it the walk has followed it at, so a deeper road is followed again and
            // a cycle or a diamond of names ends.
            core::array_t<uint32_t> shape_road_walks;
            core::array_t<uint32_t> shape_road_added;
            // By a generic type's parameter's symbol (03 R8): the levels its instance adds above the argument at that
            // place when it holds the argument by value, UINT32_MAX when it holds it in no field by value, so a written
            // instance's shape reaches its arguments as its fields hold them.
            core::array_t<uint32_t> shape_offsets;
            // A map's key type held to E0904 (005/07 R3) where it is written: those written before the structs' fields
            // are typed, queued until containment; and the key walk's mark on each record, its walk's number, so a
            // record met twice in one walk is walked once.
            core::array_t<_pending_key_t> pending_keys;
            core::array_t<uint32_t> key_marks;
            uint32_t key_walks;
            // A string constant's hash by its bits, its run in the pool, made once a compile for E0906's order, so a
            // long string named by many keys is read once (005/07 AQ250).
            core::hash_map_t<uint64_t, uint64_t> key_string_hashes;
            bool keys_at_once; // set once the queue is checked: every key written later is checked where it is written
            bool methods_collected; // the methods' collection made, at its phase or at the first check before it (006/04 R17)
            // Compile-time evaluation's limits on folding (18, R38, AQ182): the bytes of strings and the elements of
            // arrays every constant expression has made, and the pairs of elements its comparisons have compared,
            // summed over the compile; and whether E9903 is reported, once a compile, after which no fold makes more.
            uint64_t folded_bytes;
            uint64_t folded_pairs;
            bool fold_limited;
            // The bytes the folds' comparisons have read (plans/006-abstraction 04 R24, the reading's ruling), summed
            // over the compile, charged to `folded_pairs` at the VM's rate for a byte compared, so the steps are the
            // whole's (R26); and a map literal's keys' bytes its sort compares, charged once the sort ends (R28).
            uint64_t folded_compared;
            uint64_t keys_compared;
        };

        // Where an expression is checked: its file, with its tree and side arrays, whether a constant expression is
        // required there (18's five places; at the module level, every expression), and the body it stands in, if any.
        struct _context_t
        {
            uint32_t file;
            uint32_t module;
            const syntax::tree_t *tree;
            file_model_t *side;
            bool requires_constant;
            _body_t *body;
            // The generic whose signature or body is being checked, whose type parameters a name finds after the body's
            // names (14, plans/006-abstraction 03 R2); 0 elsewhere, so a context made for any other declaration sees
            // none of them.
            symbol_t generic;
        };

        // A node's place in the table a context records into: its own index in a file's, less the first node of an
        // instance's (plans/006-abstraction 03 R3), whose nodes are its generic's definition alone.
        inline uint32_t _place(const _context_t &context, uint32_t node)
        {
            PYCO_SCRIPT_ASSERT(node >= context.side->first_node && node - context.side->first_node < context.side->symbols.count, "a node of the table's");
            return node - context.side->first_node;
        }

        // One side of a binary operator, or a ternary's arm: its operand, its node (0 for a chain's prefix), and its
        // range.
        struct _side_t
        {
            _operand_t operand;
            uint32_t node;
            source::range_t range;
            uint32_t chain;    // a chain's prefix's, two operands or more: the chain's node, where its value is recorded; or 0
            uint32_t operands; // how many of the chain's operands it is
        };

        enum class _operator_t : uint32_t
        {
            none = 0,
            add,
            subtract,
            multiply,
            divide,
            remainder,
            bit_and,
            bit_or,
            bit_xor,
            shift_left,
            shift_right,
            logic_and,
            logic_or,
            equal,
            not_equal,
            less,
            less_equal,
            greater,
            greater_equal,
        };

        // ---- annotations.cpp ----------------------------------------------------------------------------------------

        // The nearest of the names a misspelled one may have meant: the one with the least edits, at most a third of
        // its letters, two of them exchanged counting as one, and none where two are as near (05-2, T12).
        struct _nearest_t
        {
            core::array_t<uint32_t> rows; // the walk's scratch
            uint32_t least = UINT32_MAX;
            uint32_t place = UINT32_MAX; // the last met at `least`
            bool tied = false;
        };
        // One known name met, by its place among them. False when the allocator refuses.
        bool _nearer(_checker_t *checker, core::string_view_t name, core::string_view_t known, uint32_t place, _nearest_t *nearest);
        void _check_annotations(_checker_t *checker);
        // Whether a function's definition carries the annotation of this name.
        bool _carries(_checker_t *checker, const _context_t &context, uint32_t definition, core::string_view_t name);

        // ---- declarations.cpp ---------------------------------------------------------------------------------------

        _context_t _context(_checker_t *checker, uint32_t file);
        source::range_t _range(const _context_t &context, uint32_t node);
        source::range_t _token_range(const _context_t &context, uint32_t token);
        // E1203 (12, plans/006-abstraction 01 R25): a parameter of a function type, `type`, marked `&` or `&mutable`
        // before the token `next`, is passed by value alone. At the marker, with the machine fix that removes it;
        // false for any other parameter.
        bool _function_by_reference(_checker_t *checker, const _context_t &context, type_t type, parameter_mode_t mode, uint32_t next);
        source::range_t _span(source::range_t first, source::range_t last); // from one's start to the other's end
        core::string_view_t _text(const _checker_t *checker, source::range_t range);
        core::name_t _name(const _context_t &context, uint32_t name_node);
        const syntax::node_t &_node(const _context_t &context, uint32_t node);
        syntax::node_kind_t _kind(const _context_t &context, uint32_t node);
        // The symbol a scope holds for a name where `context` sees it: its body's names, the file's imports, the
        // module's scope, then the universe.
        symbol_t _lookup(_checker_t *checker, const _context_t &context, core::name_t name);
        // Whether `binding` is an arm's of a constant around the constant or the length being checked, which is written
        // inside that arm (AQ602).
        bool _outside_constant(const _checker_t *checker, symbol_t binding);
        // The receiver `this` names in the body being checked, or 0 outside a method's body or in a constant there.
        symbol_t _receiver(_checker_t *checker, const _context_t &context);
        // `this` as an expression (06): the receiver, E0613 outside a method, E0209 in a constant inside one (02 R13).
        _operand_t _this(_checker_t *checker, const _context_t &context, uint32_t node);
        // The variable a path's base names: a name's symbol, past an import, or `this`'s receiver; 0 for anything else.
        symbol_t _base_variable(_checker_t *checker, const _context_t &context, uint32_t node);
        // A write of `variable` in place (an assignment, a compound one, `++`, a `&mutable` argument, a mutable
        // method's or a writing array method's receiver): each open fixed walk from it is written (005/06 R6, AQ188).
        void _wrote_in_place(_checker_t *checker, const _context_t &context, uint32_t node, symbol_t variable);
        // What a symbol a scope holds means: an imported name the definition it names; anything else, an imported name
        // in error among them, itself.
        symbol_t _meaning(const _checker_t *checker, symbol_t symbol);
        // The export a qualified name reaches, `shapes.area`: `postfix`'s operand is a name of the module name
        // `module`, and its first suffix a `.` selector. 0 when the module has no such export, which is E1713 at the
        // use when `report`, or when the module name is in error, quietly.
        symbol_t _export(_checker_t *checker, const _context_t &context, uint32_t postfix, symbol_t module, bool report);
        // Whether `postfix` is a qualified name: a name of a module name, then a `.` selector.
        bool _is_qualified(_checker_t *checker, const _context_t &context, uint32_t postfix, symbol_t *module);
        // E1715: a module's name where a value or a type goes.
        void _module_used(_checker_t *checker, const _context_t &context, uint32_t name_node);
        // An alias's or a distinct type's type, its right side resolved the first time it is asked (005/02 R4, R5):
        // E1601 for a definition that depends on itself, at the cycle's first in path and source order, E1602 for a
        // `distinct` before something that is not a type. The error type for any of them.
        type_t _definition_type(_checker_t *checker, symbol_t definition);
        // An alias's or a distinct type's type, through the constants' walk first (R34), so a length its type holds
        // names a constant resolved before it and a cycle through one is E0210.
        type_t _definition_type_walked(_checker_t *checker, symbol_t definition);
        // A field's type, a struct's or a payload's, through the walk (R34).
        type_t _field_type_walked(_checker_t *checker, symbol_t field);
        // A type node of the walk (R34): a symbol's, with this bit set; the value nodes are the symbols themselves. A
        // struct's or an enum's symbol has no written type, so with this bit it is the record's layout: every field and
        // payload of it typed, and the layout of each record they hold by value. A length asks for it, being checked
        // while the module's types are still being resolved.
        constexpr uint32_t _TYPE_NODE = 1u << 31;
        // A function's signature as a node of the walk (006/04 R1): made once, by need, after the constants its
        // parameters' and results' types name. A struct, an enum and an interface have none, so with this bit each is
        // the record's reach (AQ548): every field, payload and member of it, and of each record they reach through any
        // type, an array's element's too, typed. A run at compile time is sent every record its code reaches, whole, so
        // what is run depends on each one's reach while the module's types are still being resolved.
        constexpr uint32_t _SIGNATURE_NODE = 1u << 30;
        // A function's body as a node of the walk (006/04 R1, R14): checked once, by need, its edges what its check
        // resolved. Both bits, so a node's kind is its top two bits and every symbol's id stays below 2^30, as the
        // signature node's needs already.
        constexpr uint32_t _BODY_NODE = _TYPE_NODE | _SIGNATURE_NODE;
        // The body state at `depth` (006/01 R8, 006/04 R14), made once and reused, emptied for a body of `function`
        // inside `parent`; null when it could not be made.
        _body_t *_body_at(_checker_t *checker, uint32_t depth, symbol_t function, _body_t *parent);
        // An interface member's signature (13, plans/006-abstraction 02 R8), made once, as its signature node's check.
        void _member_signature(_checker_t *checker, symbol_t member, core::array_t<type_t> *types, core::array_t<parameter_mode_t> *modes);
        // A function made while another is checked, whose signature its maker makes, never the walk or the module's
        // pass over its signatures (AQ547: a pass that met one made it twice, its parameters declared twice): an
        // instance's, by its own check, and an inline function's and a misplaced one's, where they stand.
        void _signed_apart(_checker_t *checker, symbol_t function);
        // A function's, a method's or an interface member's signature, made by need where a check reads it (006/04
        // R15, R17): resolved nested when no walk has made it. False while it is not made, its node in the cycle of
        // the node being checked, where its reader is quietly in error.
        bool _signature_needed(_checker_t *checker, symbol_t function);
        // The methods collected, once (006/04 R17): at their phase, or at the first check a walk makes before it, so a
        // body checked early finds its receivers' methods.
        void _methods_needed(_checker_t *checker);
        // The instance state kept, `kept->bound` a copy; false when it could not be. And given back, `kept` destroyed.
        bool _instance_state_kept(_checker_t *checker, _instance_state_t *kept);
        void _instance_state_given_back(_checker_t *checker, _instance_state_t *kept);
        // A type instance's completion (AQ472): its fields typed in its scope, then its layout, made first by need
        // where a reader asks for them during another's (a drain of its own); its defaults are the module's walk's, by
        // their own need (AQ540). False when it is being typed further down the stack, the cycle's (AQ473), and its
        // reader is quietly in error.
        bool _instance_completed(_checker_t *checker, symbol_t instance);
        // The scope of a type instance entered, its generic's parameters bound, for a type node of one of its members a
        // walk visits from anywhere: from another's code, a body's instance's check or outside any (a member is typed
        // in the scope it is a member's of, whoever needs it first). False when the check is in it already, as its
        // completion's is, or `instance` is none, a generic's own among them; left with `_leave_type_instance`.
        bool _type_instance_entered(_checker_t *checker, symbol_t instance, _instance_scope_t *scope);
        void _leave_type_instance(_checker_t *checker, _instance_scope_t *scope);
        // The members' types of every type instance named by then, at the end of the fields' phase.
        void _instances_typed(_checker_t *checker);
        // Every type instance's defaults and cases' values made, at the module's walk's end, as the declared types' are
        // (AQ540): those nothing needed by then.
        void _instances_defaulted(_checker_t *checker);
        // Every type instance a type reaches completed by need, through its fields, payloads and operands (AQ472's
        // condition a, AQ475): what a constraint, a default or a layout reads of it is made before it is read. False
        // when one is in a cycle, its own fields being typed beneath (AQ473's E0210 the report), or when refused.
        bool _instances_completed(_checker_t *checker, type_t type);
        // The instances' boxes lent to the model for a run (04 R18), read in place through `instance_table`, so a run
        // costs nothing for the instances before it; and taken back after it.
        void _instance_tables_lent(_checker_t *checker);
        void _instance_tables_taken_back(_checker_t *checker);
        // The instances' tables moved from their boxes to the model, in their order, at the check's end (R14).
        void _instance_tables_moved(_checker_t *checker);
        // A function's body as a node of the walk (006/04 R14): checked once, at its visit, unless phase 13 has.
        void _check_body_node(_checker_t *checker, symbol_t function);
        // A call met in a constant expression (04 R4, R9): the constant's value is its run's, the first call's place
        // kept for its report.
        void _run_owed(_checker_t *checker, uint32_t file, source::range_t range);
        // An edge a check made at a node's visit resolved (006/04 R14), visited after the check; none elsewhere.
        void _found(_checker_t *checker, symbol_t node);
        // The type node's resolution, run by the walk once its dependencies are resolved.
        void _resolve_node_type(_checker_t *checker, symbol_t symbol);
        uint32_t _field_type_node(const _context_t &context, uint32_t field);
        uint32_t _right_of(_checker_t *checker, const symbol_row_t &row);
        // An enum's type, its underlying type resolved the first time it is asked (005/03 R1): E0710 for one that is no
        // integer type, which leaves the enum `int`'s; E1601 for an underlying type that names the enum.
        type_t _enumeration_type(_checker_t *checker, symbol_t enumeration);
        // `?T` of `value`, interned (005/04 R1); the error type for an error's optional.
        type_t _optional_type(_checker_t *checker, type_t value);
        type_t _array_type(_checker_t *checker, type_t element); // `[]element` interned, or TYPE_ERROR (refused, or an error element)
        // A span's or a function value's where it would be kept, a local's, a container's element or a whole
        // assignment's, a constant, a return, a capture (11, 005/07 R11, 006/01 R10): E1103 at `node`, labelled with
        // `escape`, and the operand made the error's, true; false for any other value.
        bool _escapes(_checker_t *checker, const _context_t &context, uint32_t node, _operand_t *operand, const char *escape);
        // An inline function's body (12, plans/006-abstraction 01 R8): checked as a function's, `parameters` its own,
        // in a body of its own by depth, the enclosing one waiting as it was; its captures then the model's, its
        // symbol's run of them (R6).
        void _check_inline_body(_checker_t *checker, const _context_t &context, symbol_t function, core::view_t<const symbol_t> parameters);
        // An inline function written at `node` (12, R6 to R9), its type its written signature: E1103 at it unless a
        // function type is expected there (U2, R20).
        _operand_t _inline_function(_checker_t *checker, const _context_t &context, uint32_t node, bool function_expected);
        // A write of a capture (R9): E1201 at `range` with its note, true; false for any other variable.
        bool _capture_written(_checker_t *checker, symbol_t variable, source::range_t range);
        // `[N]T` written at `node` (09, 005/06 R2, R34): its element's type, then its length checked as a constant, of
        // any integer type and 0 or more (E0913), interned; TYPE_ERROR when either is in error or refused.
        type_t _fixed_type(_checker_t *checker, const _context_t &context, uint32_t node);
        // `[K: V]` written at `node` (09, 005/07 R1): its key's and its value's types, interned; its key held to E0904
        // (R3) at the key's type, at once or, before the structs' fields are typed, once containment has run.
        // TYPE_ERROR when either type is in error or refused.
        type_t _map_type(_checker_t *checker, const _context_t &context, uint32_t node);
        // E0904 at `range` when `key` holds a part that is not hashable, its note naming the part and why (R3): false
        // then, true when every part is hashable.
        bool _key_is_hashable(_checker_t *checker, type_t key, source::range_t range);
        // Whether two constants of one type are equal (11 "Equality"), each pair of an array's elements a step of
        // compile-time evaluation (R38), past its limit E9903 at `range` and `*within` false.
        bool _equal_values(_checker_t *checker, value_t first, value_t second, source::range_t range, bool *within);
        // The first suffix of `postfix` before suffix `end` that indexes a map (005/07 R4), by the map's type the
        // checker recorded at it, so read once the suffixes before `end` are checked; 0 when none does, or `postfix` is
        // none.
        uint32_t _map_index_suffix(const _checker_t *checker, const _context_t &context, uint32_t postfix, uint32_t end);
        // E0905 at `range` for a write through a map's element (R4: `scores[key].x = 1`, `scores[key][0] = 1`,
        // `scores[key].push(1)`, `&mutable scores[key]`), its note writing the fix: the value read out, changed and
        // assigned back.
        void _written_through_map(_checker_t *checker, source::range_t range);
        // A written optional, result or fixed array type held to E9918 and E9915 (005/04 R17, 06 R2), reported at
        // `range`: TYPE_ERROR then, else the type itself. Before containment has laid the records out, one a body or a
        // signature writes is judged by need, and any other is owed (`_limit_owed_t`): asking for its layout there
        // would make writing `?T` depend on `T`'s size, a cycle where nothing holds one by value.
        type_t _held_optional(_checker_t *checker, type_t optional, source::range_t range);
        // The types owed from `first` on judged, `owner`'s alone when it is one, each once; an instance past a limit
        // they are written in was reported from `first_passed` of `limits_passed` on. False when one is past a limit,
        // which is reported.
        bool _limits_judged(_checker_t *checker, uint32_t first, uint32_t first_passed, symbol_t owner);
        // Whether an optional type is within those limits, with nothing said; false for TYPE_ERROR. Before containment
        // each written one is owed, so none is past them yet.
        bool _optional_fits(_checker_t *checker, type_t optional);
        // Whether a field is in error by its type, or by being declared twice, whatever its default. One in error by
        // its default alone keeps its type, so what holds it, lays it out or reads it asks this and never the flag:
        // whether the default was judged by then turns on the order (AQ584).
        bool _field_in_error(const symbol_row_t &field);
        // Whether a value of a type a run reaches can be laid out, every part of it typed (AQ583): false for one past
        // E9918 or E9915, or that holds one. That is said where it stands, so the run isn't made and says nothing.
        bool _lays_out(_checker_t *checker, type_t type);
        symbol_t _add_symbol(_checker_t *checker, const symbol_row_t &row);
        symbol_row_t &_row(_checker_t *checker, symbol_t symbol);

        // Whether a symbol is one of the host's modules' (20), which stand between the built-in ones and the declared.
        inline bool _is_host(const _checker_t *checker, symbol_t symbol)
        {
            return symbol._value >= checker->model->first_host && symbol._value < checker->model->first_declared;
        }
        void _record(const _context_t &context, uint32_t node, type_t type, value_t value);
        void _record_symbol(const _context_t &context, uint32_t node, symbol_t symbol);
        void _record_resolution(const _context_t &context, uint32_t node, resolution_t resolution);
        // A chain's folded untyped prefix: as it is where an operand that waits meets it (AQ685), and in its type where
        // the chain's first typed operand does.
        void _record_prefix(_checker_t *checker, const _context_t &context, uint32_t chain, value_t value);
        // A node's `T` wrapped into the `?T` recorded as its type (005/04 R2), `value` its own type.
        void _record_wrap(_checker_t *checker, const _context_t &context, uint32_t node, type_t value);
        // A node's number computed in `own` and then converted to the type recorded at it (AQ685).
        void _record_cast(_checker_t *checker, const _context_t &context, uint32_t node, type_t own);
        // The first construct beyond M3's subset decides the status; checking goes on past every one (R5).
        void _unsupported(_checker_t *checker, feature_t feature, uint32_t file, source::range_t range);
        // A construct checked whole but not yet built below the checker (`unbuilt`, above), the earliest kept.
        void _unbuilt(_checker_t *checker, feature_t feature, uint32_t file, source::range_t range);
        // A node's value converted to an interface (02 R19), `held` its own type, and the pair's methods kept once.
        void _record_conversion(_checker_t *checker, const _context_t &context, uint32_t node, _operand_t held, type_t interface);
        // What a definition's code makes that a run sends with it (04 R3 (b)): a conversion's pair, by its index in the
        // model's `conversions`; a built-in value, by its index in the model's `built_in_values`; or the optional a
        // `?.` takes apart, by its type: `names["a"]?.length()`'s `?string`, which no node records (AQ608).
        enum class _owned_t : uint32_t
        {
            conversion = 0,
            built_in_value = 1,
            stepped = 2,
        };
        void _owned(_checker_t *checker, symbol_t owner, _owned_t kind, uint32_t item);
        // What a value where an interface is expected became (13, plans/006-abstraction 02 R19).
        enum class _converted_t : uint32_t
        {
            none,      // no conversion: the target no interface, or the value of it or in error
            converted, // the value is the interface's, its conversion recorded at the node
            failed,    // E1301, or a conversion not yet built: the value in error
        };
        // A value where an interface is expected, of another type (13): judged for satisfaction by a script's or a
        // built-in type's methods (E1301, R16), a span's and a function value's store E1103, then converted and
        // recorded at `node` (expressions.cpp).
        _converted_t _converted(_checker_t *checker, const _context_t &context, uint32_t node, source::range_t range, _operand_t *operand, type_t target);
        // `code` at `range` when a value of `type` holds an interface value by value (plans/006-abstraction 02 R20):
        // through a struct's fields, an enum's payloads, an array's, a fixed array's and a map's elements and keys, an
        // optional's value, a result's values and a distinct type's base, the first such place in that order. Its note
        // names the place and says an interface value has no `lacking` (`` `==` ``, "text form"). True when reported
        // (expressions.cpp).
        bool _interface_held(_checker_t *checker, type_t type, diagnostics::code_t code, source::range_t range, core::string_view_t lacking);
        // Its report for a value of `type` that holds an interface value of `found` at `path`, empty for the value
        // itself; and one step of such a path, `.field` for a field, `.case.field` for a payload's, then `place`, `[_]`
        // for an element or a map's value, `{key}` for a map's key: false when refused.
        void _report_interface_held(_checker_t *checker, type_t type, type_t found, core::string_view_t path, diagnostics::code_t code, source::range_t range, core::string_view_t lacking);
        bool _held_step_written(_checker_t *checker, symbol_t one, symbol_t field, core::string_view_t place, core::string_builder_t *path);
        // E1301 at `node`, a value written as `target`'s conversion that converts to nothing, an optional, a result or
        // an untyped constant (AQ433): labelled with its type, an untyped constant's the one it takes with none
        // expected, its notes the members it lacks (expressions.cpp).
        void _converts_to_nothing(_checker_t *checker, const _context_t &context, uint32_t node, _operand_t operand, type_t target);
        // How a built-in type's method meets an interface's member (plans/006-abstraction 02 R16, U1).
        enum class _built_in_met_t : uint32_t
        {
            meets,     // its signature the member's, by the form the member's types choose, and its needs met
            differs,   // another signature, or `mutable` where the member is not, or the other way
            unordered, // `sort` of elements no order holds, or `sort_by` of a key no order holds
            unequal,   // `contains` or `index_of` of elements that have no `==` (R20)
            unadded,   // `sum` of elements that `+` doesn't add (09, plans/008-speed 06 V7)
            unbounded, // `min` or `max` of elements that `min(a, b)` doesn't take
        };
        // The built-in method of `held`'s type named `name` (09, 10; R16): a string's, a distinct string's, an array's,
        // a fixed array's or a map's, by the table semantic_calls.cpp holds, which their calls are checked by too.
        // resolution_t::none for any other type, a distinct array's and a span's included, or another name.
        resolution_t _built_in_method_of(const _checker_t *checker, type_t held, core::name_t name);
        // Whether built-in method `resolution` of `held` meets `member`: each parameter's type by the method's part, an
        // index or a count of any integer type, `sort_by`'s key of `function(T) K` or `function(&T) K`; its result;
        // `mutable` exactly where the method writes its receiver; then what it needs of its elements. A `sort_by` that
        // meets has its keys' array `[]K` interned, which its made function builds.
        _built_in_met_t _built_in_meets(_checker_t *checker, type_t held, resolution_t resolution, symbol_t member);
        // The method's signature as written, its types `held`'s: `mutable function(int, T)`, for E1301's notes.
        [[nodiscard]] bool _append_built_in_method(_checker_t *checker, core::string_builder_t *out, type_t held, resolution_t resolution);
        // Whether a value of `type` has `==`, holding no interface value by any path R20 walks (expressions.cpp).
        bool _has_equality(_checker_t *checker, type_t type);
        // Whether a value of `type` has a text form (10, plans/006-abstraction 03 R15): R20's walk, as `==`'s, a
        // parameter it meets asked for `printable` (AQ450).
        bool _has_text_form(_checker_t *checker, type_t type);
        // Whether `given`'s visible methods satisfy the interface `target` (13), each member they do not meet a note of
        // the one diagnostic `code` at `range`: E1301 where a value converts, E1403 where a type argument is given
        // under an interface constraint (14, plans/006-abstraction 03 R6).
        bool _satisfies(_checker_t *checker, const _context_t &context, source::range_t range, type_t given, type_t target, diagnostics::code_t code);
        // Whether a type may be a map's key (09 R3), quietly: the routine E0904 and `hashable` share (03 R6).
        bool _is_hashable(_checker_t *checker, type_t key);
        // A built-in type's name used: `unsupported` by its feature while the type is checked but not yet built below
        // the checker (the vectors until 005/08's rows, R13); nothing otherwise.
        void _built_in_type_used(_checker_t *checker, const _context_t &context, const symbol_row_t &row, source::range_t range);
        // E0202 at a name nothing declares, once per name at the module level and once per name of a body (V3); in a
        // body, E0203 when the name is declared further down (bodies.cpp).
        void _undefined(_checker_t *checker, const _context_t &context, uint32_t name_node);
        // Records a refusal on the checker. Its helpers are void and record their refusals here, so none returns a
        // result to drop: the flag is the result, which check() reads at each phase (`refused`'s comment).
        void _refused(_checker_t *checker);
        // Ends the check once the user's list has closed (`ended`'s comment); whether it has ended, so a statement or
        // an expression met after it is not checked.
        bool _ended(_checker_t *checker);
        // The scratch text, cleared, for building one argument.
        core::string_builder_t *_scratch(_checker_t *checker);
        // A declared name's case and `__` (02 "Names"): E0208 at once, and E0206 or E0207 once every use is known,
        // with the rename of the symbol `node` records (uses.cpp). The name is the node's first token.
        void _check_name(_checker_t *checker, const _context_t &context, uint32_t node, bool constant);
        // The same for a name that is no symbol's, a module path's, which no edit of the source can rename: at once,
        // and with no fix (05 R11).
        void _check_spelling(_checker_t *checker, source::range_t range, bool constant);
        // A use of `symbol`: a read, and for a module-level definition, a use from the definition being checked.
        void _use(_checker_t *checker, symbol_t symbol);
        // What removing an import takes: its lines when it stands on lines of its own, its text otherwise.
        source::range_t _removal(_checker_t *checker, const _context_t &context, uint32_t node);
        // An import's forms: its `as` name and its list of names, each 0 when it has none.
        void _import_forms(const _context_t &context, uint32_t import, uint32_t *alias, uint32_t *names);
        // The name a qualified import binds: its `as` name, or its path's last.
        uint32_t _bound_name(const _context_t &context, uint32_t import, uint32_t alias);
        // How `context`'s file writes a module-level definition: its name where that name means it there, or a
        // qualified import's name and its own, `shapes.kind`. `*written` false when the file reaches it neither way.
        // False when the builder refuses.
        [[nodiscard]] bool _append_written(_checker_t *checker, const _context_t &context, symbol_t definition, core::string_builder_t *out, bool *written);
        // The first child of a definition that is not an annotation: its name.
        uint32_t _past_annotations(const _context_t &context, uint32_t node);
        // A function's signature, its parameters' symbols recorded at their nodes; `parameters`, `types` and `modes`
        // are scratch.
        void _signature(_checker_t *checker, symbol_t function, core::array_t<symbol_t> *parameters, core::array_t<type_t> *types, core::array_t<parameter_mode_t> *modes);
        // Whether `name :: right` names a type, which makes it an alias (02 R8), every module-level one classified.
        bool _denotes_type(_checker_t *checker, const _context_t &context, uint32_t right);
        // Whether what a side of an `or` starts with is declared: its name, or the export a qualified name reaches.
        bool _side_declared(_checker_t *checker, const _context_t &context, uint32_t side);
        // Whether a result type read where an expression stands (NODE_JOINED) has a side that names a value, so its
        // `or` is the operator other languages write (E0313, AQ539). Asked once every definition is classified.
        bool _joins_values(_checker_t *checker, const _context_t &context, uint32_t node);
        // The type of a call that returns nothing: no results.
        type_t _no_results(_checker_t *checker);
        // A type's member of `name`, a field or a method, or 0: one lookup (005/01 R1, 02 R1).
        symbol_t _member(const _checker_t *checker, symbol_t type, core::name_t name);
        // A struct's field of `name`, or 0: one lookup (005/01 R1).
        symbol_t _field(_checker_t *checker, symbol_t structure, core::name_t name);
        // The member a value of `type` has under `name` (06, 16): a method of its own type, a struct's or a distinct
        // type's, else a field of its representation's struct, so a distinct struct has its base's fields and only its
        // own methods (005/02 R4); 0 for any other type.
        symbol_t _type_member(_checker_t *checker, type_t type, core::name_t name);
        // The struct a struct type's symbol is.
        symbol_t _structure_of(const _checker_t *checker, type_t type);
        // E0604 at `range` for `name`, which `type` does not have, with a note naming its nearest member, if any.
        void _no_member(_checker_t *checker, uint32_t file, type_t type, core::string_view_t name, source::range_t range);
        // R39: for a distinct type over an array or a fixed array, which keeps none of its base's elements or methods,
        // the note on the diagnostic just reported that writes the conversion, `base(written)` where the type is
        // defined over a name, else an alias of its written base; false for any other type. A distinct string keeps
        // its base's operations (`is_string` reads the representation), so it never comes here.
        bool _distinct_conversion_note(_checker_t *checker, type_t type, core::string_view_t written);
        // A field's default's node, or 0 when it has none.
        uint32_t _default_node(const _checker_t *checker, symbol_t field);

        // ---- bodies.cpp ---------------------------------------------------------------------------------------------

        // Every function body of the program, in program order, then those defined where they may not be (E0212).
        void _check_bodies(_checker_t *checker);
        // A match arm's own block, its pattern's names declared in it in error, so their uses are quiet; nothing
        // outside a body, where a constant's match declares nothing (005/03 R5, R14).
        // An arm's scope (07): in a body, a block of its own holding its pattern's bindings; in a constant expression,
        // its bindings as typed constants (R23), each the part of `subject` it names when `taken`, the pattern the
        // constant subject matched in this arm, else 0. Its mark is what `_close_arm` ends it at.
        uint32_t _open_arm(_checker_t *checker, const _context_t &context, uint32_t arm, value_t subject, uint32_t taken);
        void _close_arm(_checker_t *checker, const _context_t &context, uint32_t mark);
        // A body's name nothing visible declares: E0203 when an open block declares it further down, labelled there,
        // else E0202, with `:=`'s note and fix for a lone target of the assignment whose `=` is `assignment` (0 for
        // any other); once per name of the body.
        void _body_undefined(_checker_t *checker, const _context_t &context, uint32_t name_node, uint32_t assignment);
        // E0202's note for a name a file beside a directory's file module defines (17, 05 R11), when one does. The
        // directory's files are read at its first such E0202, once per compilation (003-05-2's AL1).
        void _sibling_note(_checker_t *checker, const _context_t &context, core::name_t name);

        // An untyped constant where nothing gives it a type, given its default one, `int` or `float` (03), recorded at
        // `node`; any other operand as it is.
        _operand_t _defaulted(_checker_t *checker, const _context_t &context, uint32_t node, _operand_t operand);

        // ---- uses.cpp -----------------------------------------------------------------------------------------------

        // Once every body is checked: E0206's and E0207's renames and E1706's late fixes, then, unless the compilation
        // is `unsupported`, every warning (V13's symbol order; `finish` drops a module's when it has an error).
        void _check_uses(_checker_t *checker);

        // ---- universe.cpp -------------------------------------------------------------------------------------------

        [[nodiscard]] bool _build_universe(_checker_t *checker);
        // `math`'s names (math.inc) and `strings`' (strings.inc), each into its module's scope, built after the
        // universe's and before the first declared symbol, and only for a program that imports it, so no other
        // program's symbols are numbered otherwise (09 Q1).
        [[nodiscard]] bool _build_math(_checker_t *checker, uint32_t module);
        [[nodiscard]] bool _build_strings(_checker_t *checker, uint32_t module);

        // ---- host_modules.cpp ---------------------------------------------------------------------------------------

        // The names of the host's modules that the program has rows for (20, plans/007-boundary 01): each type,
        // constant and member whole, with no place, into its module's scope. False when the allocator refuses.
        [[nodiscard]] bool _build_host(_checker_t *checker);
        // A label at a member's declaration, a field's or a case's; for a host's, which stands in no file, a note that
        // writes its type's declaration out: "`test.level` is the host's: `enum uint8 { low, high }`" (H3).
        void _label_declared(_checker_t *checker, const symbol_row_t &row, core::string_view_t text);
        // A postfix's range from its start to its suffix `last`, and whether a suffix is a `?.` step's selector (08).
        source::range_t _through(const _context_t &context, uint32_t node, uint32_t last);
        bool _is_step(const _context_t &context, uint32_t suffix);
        // The last suffix of `node`, checked already, before suffix `end` that names a property of the host's (20), or
        // 0: what stands past it is a part of a value the host gave, and no variable's.
        uint32_t _property_before(const _checker_t *checker, const _context_t &context, uint32_t node, uint32_t end);
        // E2002 at `range`: a part of the property at suffix `at` of `node` lent for writing.
        void _property_lent(_checker_t *checker, const _context_t &context, uint32_t node, uint32_t at, source::range_t range);
        // A function of the host's named as a value (12): made a function of the program's own, as a built-in is
        // (`built_in_value_t`), its body the call.
        void _host_function_value(_checker_t *checker, symbol_t function);
        // The use of a property's getter, or its setter (`written`), a host's function as any it calls.
        void _use_property(_checker_t *checker, symbol_t property, bool written);
        // Every type of the host's that a constant or a type marked SYMBOL_HOST_USED is made of, marked too, at the
        // check's end (01 Q6). False when the allocator refuses.
        [[nodiscard]] bool _mark_host_uses(_checker_t *checker);

        // ---- constants.cpp ------------------------------------------------------------------------------------------

        // The model's value of a tree of nodes of `type`, `values`' first (run_values_t), as a run's is made: what the
        // host declares goes the same way. 0 when the allocator refuses.
        value_t _value_of_run(_checker_t *checker, type_t type, const run_values_t &values);

        // Resolves a constant and, first, every constant it depends on, as one walk on the resolution's own stack (K3).
        void _resolve_constant(_checker_t *checker, symbol_t constant);
        // A constant definition's type and value, `NAME :: value` or E0211's `NAME :: T = value`, at the module level
        // or in a body; the error type when its expression is in error or not constant (E0209).
        _operand_t _constant_value(_checker_t *checker, const _context_t &context, uint32_t definition);
        // A fixed array's length's type and value (09), a constant expression in its type's context. In a generic one
        // that names a type parameter is E0209 with U5's note, whether or not it calls, its value differing by
        // instance (006/04 U5, AQ542).
        _operand_t _length_operand(_checker_t *checker, const _context_t &context, uint32_t node);
        // Gives every untyped float constant that nothing uses its default type, which stands in for a use (C4).
        void _finish_untyped_floats(_checker_t *checker);
        // E0703 at each case of an enum whose value an earlier case has (07), every case resolved.
        void _check_case_values(_checker_t *checker, symbol_t enumeration);
        // `T{}`'s value (06 "Default values"): a scalar's zero, and a struct's every field at its default, each field
        // resolved already; 0 for a type in error, or one of whose fields is.
        // Whether a value of `type` has no default (plans/006-abstraction 02 R10): an interface value, or a type that
        // holds one by value, through a field without a default of its own, a fixed array's element, an enum's first
        // case's payload, a result's success values or a distinct type's base (constants.cpp).
        bool _lacks_default(_checker_t *checker, type_t type);
        // Whether a type node is `T or E`, which no expression writes, so E0205's and E0211's fixes can't use it; its
        // note then stands in the fix's place.
        bool _written_as_type_alone(_checker_t *checker, const _context_t &context, uint32_t type_node);
        // E0615 at `range`, where a default of `type` is needed and it has none, labelled so, its note naming the
        // place that holds the interface; with `fields`, a literal's left out, a note for each that has none. True
        // when reported.
        bool _no_default(_checker_t *checker, type_t type, source::range_t range, core::view_t<const symbol_t> fields);
        value_t _default_value(_checker_t *checker, type_t type);
        // A field's value, its default, resolved by need where a literal leaves it out (06, AQ494), as a constant's
        // expression depends on it. False when it is still being visited, in the cycle of the node being checked, or
        // a resolution refused: read quietly as not known, its E0210 reported at the cycle's end.
        bool _field_needed(_checker_t *checker, symbol_t field);
        // One past an enum's last payload field, the last symbol of its own.
        uint32_t _payload_end(_checker_t *checker, symbol_t enumeration);
        // What `_default_value` of `type` reads, resolved by need the same way (constants.cpp): a struct's every
        // field, through fixed arrays and a result's success values, or an enum's cases by the enum.
        bool _default_needed(_checker_t *checker, type_t type);
        // An enum's every case resolved by need the same way, for what reads their values with no name of the enum
        // before it: a `match`'s or an `is`'s patterns, `.low` (AQ521). One with payloads needs none, its cases told
        // apart by their positions.
        bool _cases_needed(_checker_t *checker, symbol_t enumeration);
        // The own value of a case of an enum with payloads (005/03 R9), made from its position and kept on the case by
        // the first that asks, resolved or not: its tag, a uint32, for a case with a payload, which is no value until
        // it is given one; for one without, the enum's value, a record of its tag alone. It is never in error itself:
        // a value written after `=` is E0703, at the case's check. Every reader of such a case's value asks here, since
        // a type node asks for no case (AQ521, AQ528), but one that named the case and so resolved it
        // (`_enum_postfix`).
        [[nodiscard]] value_t _payload_case_value(_checker_t *checker, symbol_t member);
        // The same of every enum a value of `type` may hold, through each part of it, for a text form.
        bool _held_cases_needed(_checker_t *checker, type_t type);
        // A walk over the types a value holds, begun: a mark for every type there is. False when it is refused.
        bool _type_walk(_checker_t *checker);
        // Whether the walk has met `type`, which it has from here on. No other walk begins before this one ends.
        bool _type_met(_checker_t *checker, type_t type);
        // `none` of an optional type (08), its value all zero, then its presence false (005/04 R5, R8); 0 for an
        // optional around a type in error.
        value_t _none_value(_checker_t *checker, type_t optional);

        // ---- expressions.cpp ----------------------------------------------------------------------------------------

        // Checks an expression and folds it when its operands are constant. `expected` is the type its context gives
        // an untyped constant (03's five rules), or TYPE_NONE; the caller adapts the result. A call that gives several
        // results or none is no value (E0514). An array or a map literal of untyped constants takes its default type,
        // unless `waits`, where the caller gives it one as it gives a constant one (AQ685): a comparison's side, an
        // arm, another literal's element, an argument a type parameter is inferred from, and what stands in
        // parentheses.
        _operand_t _expression(_checker_t *checker, const _context_t &context, uint32_t node, type_t expected, bool waits = false);
        // An expression where a call's several results or none are allowed: a call statement, a discard, a
        // destructuring, a forwarding `return` and a ternary's arm, each of which says what it does with them.
        _operand_t _results_or_value(_checker_t *checker, const _context_t &context, uint32_t node, type_t expected, bool waits = false);
        // Whether a type is a call's several results or none, which is no value.
        bool _is_results(const _checker_t *checker, type_t type);
        // What `??`, `try` and `must` take out of an optional or a result (08, 005/04 R3): its value's type, a result's
        // success, a `results` type for several; TYPE_NONE for any other type. With `constant` a constant of that
        // type, `*value` is what it holds, zero when it holds nothing.
        type_t _held_value(const _checker_t *checker, type_t type, value_t constant, value_t *value);
        // 03's binary operators on two checked sides: arithmetic, bitwise and shifts, as a compound assignment applies
        // them (bodies.cpp).
        _operand_t _binary(_checker_t *checker, const _context_t &context, _operator_t operation, const _side_t &left, const _side_t &right, source::range_t range);
        // E0301, labelled with each side's type.
        void _different_types(_checker_t *checker, const _side_t &left, const _side_t &right, source::range_t range);
        // Two bounds by 04's rule for a range, a `for` range's and a slice's (005/06 R24): one integer type, any of
        // them, untyped bounds adapting and two untyped ones `int`; E0301 for two types, E0409 at `range` for a bound
        // that is no integer. Gives the bounds' type and each bound adapted into `bounds`, TYPE_ERROR when either
        // failed.
        type_t _integer_bounds(_checker_t *checker, const _context_t &context, uint32_t first, uint32_t last, source::range_t range, _operand_t *bounds);
        // What a value of `given` where `wanted` is required is: E0802 for an optional where its own value's type is
        // wanted (08), `otherwise` for anything else.
        diagnostics::code_t _mismatch_code(const _checker_t *checker, type_t given, type_t wanted, diagnostics::code_t otherwise);
        // An optional or a result where its value is needed, by an operator, a condition or a conversion (08): E0802 at
        // its node, with its manual fix, `?? T{}` for one value, and the error operand then; any other operand as it
        // is.
        _operand_t _valued(_checker_t *checker, const _context_t &context, uint32_t node, _operand_t operand);
        // Whether a ternary's or a `match`'s arm is a `none` that nothing expected gives a type: checked after the
        // other arms, with the type they give (005/04 R2).
        bool _defers_none(const _checker_t *checker, const _context_t &context, uint32_t arm, type_t expected);
        // E0401 at a condition that is not a `bool`, with the fix that compares an integer with zero.
        void _not_a_condition(_checker_t *checker, const _context_t &context, uint32_t part, _operand_t operand);
        // What a use of `symbol` at `node` gives as a value, `symbol` being what the name or qualified name means: a
        // constant's value, resolved first if it is not yet, or the error type, reported where the symbol is no value.
        _operand_t _symbol_operand(_checker_t *checker, const _context_t &context, uint32_t node, symbol_t symbol, type_t expected = TYPE_NONE);
        // E1101 (11 "Exclusivity"): a use of the path `node` names, a name or a postfix's variable and the field and
        // element steps after it, inside a reference loop whose subject it overlaps, reads included.
        void _loop_use(_checker_t *checker, const _context_t &context, uint32_t node);
        void _loop_write(_checker_t *checker, const _context_t &context, uint32_t node, bool shares);
        // A write of `symbol`: a reference loop's element variable's is the element's, read by its array, so a use.
        void _element_written(_checker_t *checker, symbol_t symbol);
        symbol_t _use_path(_checker_t *checker, const _context_t &context, uint32_t node, core::array_t<uint32_t> *steps, uint32_t *last);

        enum class _adapted_t : uint32_t
        {
            adapted = 0, // the operand has the target type
            mismatch,    // an untyped constant that can't take it, such as an integer for a `bool`: the caller's code
            failed,      // reported, and the operand is the error
        };

        // Gives an untyped operand the type `target` where it is used, recording the type and value at `node` (0 for
        // a chain's prefix, which has none), with any error at `range`; one that waits (waiting.cpp) gives it to its
        // parts, each error at the part. A literal that waits takes `target` where it is of its form and its default
        // elsewhere, so it is never left waiting. A typed operand is left as it is.
        _adapted_t _adapt(_checker_t *checker, const _context_t &context, uint32_t node, source::range_t range, _operand_t *operand, type_t target);
        // Whether a place of `type` takes untyped constants (03): a number, a distinct one's too, and a type parameter
        // by its constraint, which gives it no float constant (14, AQ683); one of an optional, or of a result with one
        // success value, takes what the value it wraps does (08). `floating` for a float constant among them.
        bool _takes_constants(const _checker_t *checker, type_t type, bool floating);
        // What a constant given to a place of `type` becomes before it is wrapped: an optional's value, a result's one
        // success (08), else `type`. One layer, as `_wrap` wraps once.
        type_t _unwrapped(const type_table_t *types, type_t type);

        // ---- constants that wait for a type (waiting.cpp) -----------------------------------------------------------

        // Whether a type is a literal's that waits: an array's, whose length waits whatever its elements are (AQ691),
        // or a map's with a part that waits.
        bool _literal_waits(const type_table_t *types, type_t type);
        // An array literal's type of these elements while its length waits (AQ691), or TYPE_ERROR, as `_array_type`.
        type_t _literal_type(_checker_t *checker, type_t element);
        // Whether a place of `target` takes what waits with type `waiting`: by its form alone, a number for a constant,
        // an array or a fixed array for an array's, a map for a map's, or, when `kinds`, by its kinds too, no float
        // constant for an integer.
        bool _takes_waiting(const _checker_t *checker, type_t target, type_t waiting, bool kinds);
        // The type two parts take together where one waits or both do: the typed one's when it takes the other, a float
        // constant's for one of each kind, a literal's part by part; TYPE_ERROR when they have none.
        type_t _joined_waiting(_checker_t *checker, type_t first, type_t second);
        // The type what waits takes where nothing gives it one (03): `int`, `float`, and a literal's of them.
        type_t _default_type(_checker_t *checker, type_t type);
        // What waits where nothing gives it a type, in its default (03); a constant, and any other operand, as it is.
        _operand_t _settled(_checker_t *checker, const _context_t &context, uint32_t node, _operand_t operand);
        // A node's type and value as recorded, in the table of what is being checked.
        _operand_t _recorded(const _context_t &context, uint32_t node);
        // Whether an operation on integers that wait, at `range`, can be given `target`: E0302 for a float, `division`
        // in its note, and E1404 for a type parameter without `integer` (AQ686).
        bool _integers_taken(_checker_t *checker, type_t target, source::range_t range, bool division);

        // How a type reaches the parts of what waits: given to each, or by the conversion written around the whole.
        enum class _giving_t : uint32_t
        {
            given = 0,
            converted,
        };

        // What is recorded at `node`, a part of what waits, once it has the type `target`; ERROR_OPERAND when that is
        // reported.
        _operand_t _typed_part(_checker_t *checker, const _context_t &context, uint32_t node, type_t target, _giving_t taken);
        // What waits at `node` once each of its parts has `target`, recorded there.
        _operand_t _typed_waiting(_checker_t *checker, const _context_t &context, uint32_t node, type_t target, _giving_t taken);
        // The argument of a conversion to `target`, when it waits: each arm of a ternary's or a `match`'s converted as
        // it stands, and an operation in `target` where that is of its kind, else in its default type. Any other
        // operand is left as it is.
        _operand_t _converted_waiting(_checker_t *checker, const _context_t &context, uint32_t node, type_t target, _operand_t operand);
        // An arm of a ternary or a `match` whose type `arm` waits, met after those of `*waiting`: the type they wait
        // with together, or, where they have none, `*type` the default of the literal among them, when no arm has given
        // one.
        void _arm_waits(_checker_t *checker, type_t arm, type_t *waiting, type_t *type);
        // One form's part of `_typed_waiting`: a ternary's and a `match`'s arms, an operation's operands, a literal's
        // elements.
        _operand_t _typed_ternary(_checker_t *checker, const _context_t &context, uint32_t node, type_t target, _giving_t taken);
        _operand_t _typed_match(_checker_t *checker, const _context_t &context, uint32_t node, type_t target, _giving_t taken);
        _operand_t _typed_operation(_checker_t *checker, const _context_t &context, uint32_t node, type_t target);
        _operand_t _typed_array(_checker_t *checker, const _context_t &context, uint32_t node, type_t target);
        _operand_t _typed_map(_checker_t *checker, const _context_t &context, uint32_t node, type_t target);

        // An untyped constant given to a distinct type `target`, or a literal that waits (AQ693), takes its root's
        // type, as an assignment's value would, and is never converted through the base (16, R30): `operand` then of
        // the base's type; one of a kind the root takes none of left as it is, a literal in its default type, for the
        // conversion's E0310; false when the root can't hold it (03's error reported at `node`). Anything else is left
        // as it is.
        bool _constant_to_distinct(_checker_t *checker, const _context_t &context, uint32_t node, type_t target, _operand_t *operand);
        // A type written in a type's place: a name of a scalar type, E0315 for one that is not, and `unsupported` for
        // the types beyond M3's subset.
        type_t _resolve_type(_checker_t *checker, const _context_t &context, uint32_t node);
        // A type parameter's type where it is named: its argument while its generic's instance is checked, else its own
        // parameter type (14, plans/006-abstraction 03 R3).
        type_t _bound_type(const _checker_t *checker, symbol_t parameter);
        // The parts of a function's or a method's definition before its signature, past its annotations: a function's
        // name; a method's type name, its type's parameters where it restates them (14, 03 R8), and its own name.
        uint32_t _head_parts(const _context_t &context, uint32_t definition, bool method);
        // A function's or a method's `parameters` node, after its name (a method's after its type's too) and, for a
        // generic, after its type parameters (14).
        uint32_t _parameters_node(const _context_t &context, uint32_t definition, bool method);

        // ---- generics.cpp (14, plans/006-abstraction 03)
        // ----------------------------------------------------------------

        // E1408 for two interface constraints of one type parameter with a member of one name and different
        // signatures (03 R6), checked where the generic's body is, once every member's signature is made.
        void _constraints_agree(_checker_t *checker, symbol_t generic);
        // E1401 at `range` for a generic's parameter `place`, its fix writing the type arguments after `callee_node`
        // (14, plans/006-abstraction 03 R5, R17).
        void _not_inferred(_checker_t *checker, const _context_t &context, symbol_t generic, uint32_t place, uint32_t callee_node, source::range_t range);
        // A built-in constraint's name by its bit.
        core::string_view_t constraint_name(uint32_t bit);
        // Whether a type parameter's built-in constraints give every bit of `needed`.
        bool _parameter_has(const _checker_t *checker, type_t parameter, uint32_t needed);
        // E1404 at `range` for a parameter that lacks `needed` (one bit), its note the parameter and the constraint,
        // its fix adding it (03 R2).
        void _parameter_lacks(_checker_t *checker, type_t parameter, uint32_t needed, source::range_t range);
        // The same for a constraint named as written, an interface's name.
        void _parameter_lacks_named(_checker_t *checker, type_t parameter, core::string_view_t name, source::range_t range);
        // Whether `interface` is one of a type parameter's interface constraints.
        bool _parameter_has_interface(const _checker_t *checker, type_t parameter, type_t interface);
        // True for any type but a parameter; for one, whether it has `needed`, reporting E1404 where it does not.
        bool _parameter_allows(_checker_t *checker, type_t type, uint32_t needed, source::range_t range);
        // A type with a generic's parameters replaced by what `bound` binds them to (TYPE_NONE leaves one as it is),
        // interned (03 R3). False when the allocator refuses.
        bool _substitute(_checker_t *checker, symbol_t generic, core::view_t<const type_t> bound, type_t type, type_t *out);
        // Whether `type` names a parameter of `generic` that `bound` leaves open. Any other it names is that of the
        // generic whose body the call stands in, a type known there, which `mentions_parameter` can't tell from the
        // callee's own (AQ611).
        bool _names_open(_checker_t *checker, symbol_t generic, core::view_t<const type_t> bound, type_t type);
        // How an argument's type met its parameter's (R5): nothing new, a parameter bound now, or one bound before to
        // another type (E1402's), `*place` naming the parameter.
        // A call's type parameters as its arguments bind them (14, R5): each one's type, TYPE_NONE before, and the node
        // it came from, where its constraint's E1403 is.
        struct _inference_t
        {
            symbol_t generic;
            type_t *bound;
            uint32_t *origins;
            uint32_t count;
            uint32_t argument; // the argument being matched
            // Where a match disagreed (E1402): the parameter, by its place, and the other type it has there.
            uint32_t place;
            type_t here;
        };
        // An argument's type matched against its parameter's, structurally and exactly (14, R5): each parameter in it
        // binds, each operand of a shape its own, and nothing converts or wraps. False at the first that disagrees.
        bool _match(_checker_t *checker, _inference_t *inference, type_t pattern, type_t actual);
        // What waits in `actual` where the generic's parameter at `place` stands in `pattern`, added to `*waiting` and
        // `*type` as `_arm_waits` adds an arm's (AQ685): `count([1, 2], x)` gives a `[]T`'s `T` an integer.
        void _match_waiting(_checker_t *checker, symbol_t generic, uint32_t place, type_t pattern, type_t actual, type_t *waiting, type_t *type);
        // The instance of `generic` at `arguments` (03 R3, R12): the one the program has, or a new one, its function's
        // row made and queued to be checked; `asked` the call that asked, through its arguments, or a value's name
        // through its type arguments. Either way a use of it by the definition being checked, so what the instance
        // calls is reached from where it is used (W0203, AQ448). False, with nothing made, past E9923's depth or
        // E9924's bytes (reported to the user's list) or when the allocator refused.
        bool _instance_of(_checker_t *checker, source::range_t asked, symbol_t generic, core::view_t<const type_t> arguments, symbol_t *instance);
        // A generic struct's or enum's own instance (03 R8), at its own parameters, made at collection right after
        // them: its row, its record and, for a struct, its type; its fields or cases are the definition's, collected
        // after.
        bool _own_instance(_checker_t *checker, symbol_t generic, core::view_t<const type_t> parameters, symbol_t *instance);
        // The type of a generic struct's or enum's instance at `arguments` (03 R8): the program's, or a new one, its
        // rows copied from the own instance's and its fields' types resolved from the definition with the parameters
        // bound, their reports hidden as an instance's are (R3); `asked` the type or the call that asked, where R12's
        // limits are reported. False, the type in error, past them, for a generic in error, or when the allocator
        // refused.
        bool _type_instance(_checker_t *checker, source::range_t asked, symbol_t generic, core::view_t<const type_t> arguments, type_t *type);
        // Whether the program has that instance already.
        bool _type_instance_made(_checker_t *checker, symbol_t generic, core::view_t<const type_t> arguments);
        // A type instance laid out, E9918 and E9915 where it was asked for, once containment has laid out the records
        // (AQ468); before, containment lays out every instance made so far.
        void _lay_out_instance(_checker_t *checker, symbol_t instance);
        // A member's key in `members`: its type's symbol and its name.
        uint64_t _member_key(symbol_t type, core::name_t name);
        // A generic enum's instance's type, named for its arguments (03 R8). False when the allocator refused.
        bool _intern_enumeration_instance(_checker_t *checker, symbol_t instance, type_t underlying, core::view_t<const type_t> arguments, type_t *type);
        // A generic struct's or enum's instance written as a type, `stack[int]` (14, 03 R8): E1405 at `range`, the name
        // with its arguments, for a wrong number of them; each argument resolved and held to its parameter's
        // constraints (E1403 at it); the instance's type, or the error type.
        type_t _instance_type(_checker_t *checker, const _context_t &context, symbol_t generic, uint32_t bracket, source::range_t range);
        // Whether a type argument meets one type parameter's constraints (14, R6), E1403 at `range` where it does not.
        bool _meets_constraints(_checker_t *checker, const _context_t &context, type_t argument, symbol_t parameter, source::range_t range);
        // A generic type's own instance, at its own parameters (R8), made at collection; 0 when the allocator refused.
        symbol_t _own_instance_of(_checker_t *checker, symbol_t generic);
        // The method a call on a value of `type` reaches through `member` (03 R8): a generic type's method instantiated
        // at the value's instance's arguments, `asked` the call, an open instance's in its generic's own code, whose
        // signature names that code's parameters; any other member as it is. 0 past R12's limits, reported.
        symbol_t _instance_member(_checker_t *checker, type_t type, symbol_t member, source::range_t asked);
        // A limit a type instance's layout passes (E9915, E9918, 03 R8, AQ453): at the type or the call that asked for
        // it, its note naming it, once.
        void _instance_limit(_checker_t *checker, symbol_t instance, diagnostics::code_t code);
        // A type instance's arguments, `field_count` of its generic's, or none for any other symbol.
        core::view_t<const type_t> _instance_arguments(const _checker_t *checker, symbol_t instance);
        // A generic type's type parameters (03 R8): their symbols at collection; their names' and constraints' checks
        // once every module's names are bound (`_type_parameter_constraints`).
        bool _type_parameter_symbols(_checker_t *checker, const _context_t &context, symbol_t generic, uint32_t list);
        void _type_parameter_constraints(_checker_t *checker, const _context_t &context, symbol_t generic, uint32_t list);
        // Whether a fix may write `type` (type_name_fits); false once refused, the checker's own refusal then.
        bool _type_name_fits(_checker_t *checker, type_t type);
        // An instance's name (append_instance_name), `grow[[]int]`: `whole` for the one it keeps.
        bool _append_instance_name(_checker_t *checker, core::string_builder_t *out, symbol_t generic, core::view_t<const type_t> arguments, bool whole);
        // A limit of the language passed (E9903, E9915, E9918): at `range`, `argument` the report's. While an instance
        // is checked, where its arguments alone can pass one, it is reported to the user at the call or type that
        // asked for the instance, its note naming the instance and `what` passed, once an instance, whose check then
        // ends quietly, since no limit is a check its generic failed (R4, AQ453).
        void _limit_passed(_checker_t *checker, diagnostics::code_t code, source::range_t range, core::string_view_t argument, core::string_view_t what);
        // E1404 with no fix, for an operation no constraint gives; `why` its note.
        void _no_constraint_allows(_checker_t *checker, source::range_t range, const char *why);

        // ---- text_forms.cpp -----------------------------------------------------------------------------------------

        // An interpolated string (10, 005/05 R7, R26): each interpolation's value checked with no expected type, an
        // untyped constant given its default type; E1004 for a function's value; its specifier held to 10's grammar
        // (E1002), to 65,535 (E9921) and to the value's type (E1003). Folded when every part is constant (R9), each
        // piece held to a string's limit (E9920 at the string); else each literal piece recorded at its part, a
        // constant the IR's builder appends.
        _operand_t _interpolated_string(_checker_t *checker, const _context_t &context, uint32_t node);

        // ---- semantic_calls.cpp -------------------------------------------------------------------------------------

        _operand_t _postfix(_checker_t *checker, const _context_t &context, uint32_t node, type_t expected);
        // `emit` and its call (20): a statement, or where a value is expected, which is E2005.
        void _emit(_checker_t *checker, const _context_t &context, uint32_t node, bool statement);
        // A built-in function named at `node` as a value (12, plans/006-abstraction 01 R18): only where a function type
        // is `expected`, its form chosen by that type's parameters, each by value, `argument` its written type
        // argument or TYPE_NONE; E1103 anywhere else, E0506 where no form fits, its note the forms. The form's
        // signature is its type, recorded with the symbol at `node`, and the model's `built_in_values` hold it once.
        _operand_t _built_in_function_value(_checker_t *checker, const _context_t &context, uint32_t node, symbol_t symbol, type_t argument, type_t expected);
        // `T(x)` of an operand already checked (03 "Conversions"), each error at `call`: E0310 for a number to `bool`,
        // E0304 where a constant's conversion would trap, E0309 for a float64 constant beyond float32 (C2). Given
        // `trapped`, a constant's conversion that would trap is no error: `*trapped` is set and the operand is of
        // `target` with no value, as `checked_convert` takes it (005/04 R7).
        _operand_t _convert(_checker_t *checker, type_t target, _operand_t operand, source::range_t argument, source::range_t call, bool *trapped = nullptr);

        // ---- patterns.cpp -------------------------------------------------------------------------------------------

        // What a `match`'s or an `is`'s subject is to its patterns (07): an enum's cases, a result's `ok` and `failed`
        // (08), a `bool`'s two values, an integer type's range, or any other type, which only `_` matches; or in error.
        enum class _subject_kind_t : uint32_t
        {
            error = 0,
            enumeration,
            result,
            boolean,
            integer,
            string, // each distinct constant a point by its first arm's place, the space past them every other string
            other,
            // A type parameter's value under `integer` (plans/006-abstraction 03 R19): the constants every admitted
            // type holds, 0 to 127, each its own point, and 128 every other value, which only `_` covers.
            parameter,
        };

        // What one arm's pattern covers of its subject's ordered space: a closed interval (patterns.cpp).
        struct _cover_t
        {
            uint64_t low;
            uint64_t high;
            uint32_t arm;     // the arm's place among the match's children
            uint32_t pattern; // its node
        };

        // A `match` or an `is` being checked: its subject, its space, and its patterns' covers in arm order.
        struct _match_t
        {
            uint32_t node;
            _operand_t subject;
            type_t type;   // the subject's, as written
            type_t scalar; // an integer subject's representation
            _subject_kind_t kind;
            symbol_t enumeration; // an enum subject's, a distinct enum's base
            uint64_t lowest;      // the space's first point and last
            uint64_t highest;
            bool signed_integer;
            bool empty;  // an enum of no cases
            bool failed; // a pattern or the subject in error, which claims nothing
            core::array_t<_cover_t> covers;
            core::array_t<value_t> strings; // a string subject's constants, each distinct by bytes, a point each (005/05 R23)
        };

        // The subject `subject`, checked already, of the match or `is` at `node`.
        void _match_open(_checker_t *checker, const _context_t &context, uint32_t node, _match_t *match, _operand_t subject);
        // An arm's pattern (07, 005/03 R4): E0706 for one that can't match the subject, E0705 for a case's bindings it
        // has not, E0304 for a constant outside the subject's type, W0701 for an empty range; its cover kept.
        void _match_pattern(_checker_t *checker, const _context_t &context, _match_t *match, uint32_t arm, uint32_t pattern);
        // A result's case pattern's binding at `index` (08, 005/04 R3): its success value there or its error, from the
        // case recorded at the pattern; TYPE_NONE when the pattern is no result's case, TYPE_ERROR past its values.
        type_t _result_field(_checker_t *checker, const _context_t &context, uint32_t pattern, uint32_t index);
        // The arms' cover once every pattern is checked: W0701 for each arm no value reaches, and E0704 with its fix
        // for the values none matches, its added arms' bodies `T{}` of `type` or, for a `statement`, `{}`. False when
        // the match is in error, which then claims nothing (005/03 R6). It frees the covers.
        // `exhaustive` false for an `is`'s alternatives, which need not cover every value (005/04 R15).
        bool _match_close(_checker_t *checker, const _context_t &context, _match_t *match, type_t type, bool statement, bool exhaustive);
        // `match` as an expression, and `value is pattern` (005/03 R5, R7).
        _operand_t _match_expression(_checker_t *checker, const _context_t &context, uint32_t node, type_t expected);
        _operand_t _is_test(_checker_t *checker, const _context_t &context, uint32_t node);

        // ---- folding.cpp --------------------------------------------------------------------------------------------

        _operator_t _operator_of(syntax::token_kind_t kind);

        value_t _typed_value(_checker_t *checker, type_t type, uint64_t bits);
        // A struct's value, its fields' values in declaration order, each typed already (06, 005/01 R2).
        value_t _structure_value(_checker_t *checker, type_t type, core::view_t<const value_t> fields);
        // An array constant (005/06): its elements in the model's members, its first in its bits' low 32 bits, so
        // `member` reads it as a struct's, its length in their high 32.
        value_t _array_value(_checker_t *checker, type_t type, core::view_t<const value_t> elements);
        // A map's constant (005/07 R10): its entries in their order, each its key's value then its value's, a run of
        // members.
        value_t _map_value(_checker_t *checker, type_t type, core::view_t<const value_t> entries);
        // A string constant of `text`'s bytes (005/05 R1), below 2^31 of them.
        value_t _string_value(_checker_t *checker, core::string_view_t text);

        // Compile-time evaluation's limits on folding (18, R38): what the strings and arrays that a compile's constant
        // expressions make count together, held to the runs' own limit (vm::charging::MEMORY, AQ664), and the
        // pairs of elements their comparisons compare.
        constexpr uint64_t FOLD_STEPS_MOST = uint64_t{1} << 20;

        enum class _fold_limit_t : uint8_t
        {
            memory,
            steps,
        };

        // Whether a fold may make what counts `count` more bytes (memory), or compare `count` more pairs (steps),
        // within compile-time evaluation's limits, asked before it makes or compares anything: counted when it may;
        // past a limit E9903 at `range`, naming the limit, once a compile, and false. Once E9903 is reported every
        // later ask is false and reports nothing, so the compile's memory stops at the limit (R38, AQ182).
        bool _fold_within(_checker_t *checker, _fold_limit_t limit, uint64_t count, source::range_t range);
        // The same of a string of `length` bytes and of an array of `count` values, each by what 18 counts for it
        // (AQ664), and the longest string the memory left holds.
        bool _fold_text_within(_checker_t *checker, uint64_t length, source::range_t range);
        bool _fold_values_within(_checker_t *checker, uint64_t count, source::range_t range);
        uint64_t _fold_text_room(const _checker_t *checker);
        // A fold's `bytes` compared, its steps those the compile's running count of compared bytes makes whole at the
        // charging VM's byte rate (R24, R26), asked as `_fold_within` asks; none asked when they make none.
        bool _fold_compared(_checker_t *checker, uint64_t bytes, source::range_t range);
        value_t _integer_value(_checker_t *checker, const core::exact_integer_t &integer);
        value_t _float_value(_checker_t *checker, float32_t as_float32, float64_t as_float64, const _float_detail_t &detail);
        const constant_t &_constant(const _checker_t *checker, value_t value);
        const _float_detail_t &_float_detail(const _checker_t *checker, value_t value);
        // A record of an untyped float's error, for both float types when both give it at one place.
        uint32_t _computation(_checker_t *checker, diagnostics::code_t code, uint32_t file, source::range_t range);
        // An untyped float's value in a float type, or false, its error reported: a record's at its place, once, and a
        // fit error of the value itself at `use`. An operand's E0304 is labelled at `use` with the type when `given`,
        // a use having given it (AI1); a constant nothing uses takes its default type, which no use gives.
        bool _take_float(_checker_t *checker, value_t value, type_t type, source::range_t use, bool given, uint64_t *bits);

        // 03's typed operations on constant bits, through core/evaluate.h. Each gives core's trap, or none.
        core::scalar_trap_t _fold_binary(type_t type, _operator_t operation, uint64_t left, uint64_t right, uint64_t *result);
        core::scalar_trap_t _fold_shift(type_t type, _operator_t operation, uint64_t value, type_t count_type, uint64_t count, uint64_t *result);
        bool _fold_comparison(type_t type, _operator_t operation, uint64_t left, uint64_t right);
        core::scalar_trap_t _fold_negate(type_t type, uint64_t value, uint64_t *result);
        uint64_t _fold_bit_not(type_t type, uint64_t value);
        core::scalar_trap_t _fold_convert(type_t to, type_t from, uint64_t value, uint64_t *result);
        bool _is_finite(type_t type, uint64_t bits); // for a float type; any other value is finite

        // The built-in functions on constant bits of one type.
        core::scalar_trap_t _fold_built_in(built_in_t built_in, type_t type, core::view_t<const uint64_t> arguments, type_t second_type, uint64_t *result);
        uint64_t _fold_saturating_convert(type_t to, type_t from, uint64_t value);
        uint64_t _fold_wrapping_convert(type_t to, type_t from, uint64_t value);
        uint64_t _fold_bit_cast(type_t to, type_t from, uint64_t value);
    } // namespace semantic
} // namespace pyco_script
