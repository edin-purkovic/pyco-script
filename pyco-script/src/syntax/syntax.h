#pragma once
// syntax/syntax.h - tokens and the lexer (docs/language 01), the syntax tree and its parser (docs/language grammar.md),
// the first stages of the compiler. It builds on source/ and diagnostics/ (plans/003 V1).
//
// A file is lexed whole into an array of tokens (plans/003 01 R6). Each lexical error gives one diagnostic and a token
// the parser accepts where it stands, so nothing cascades (R7): an unterminated string is a string, a malformed number
// a number, both with TOKEN_ERROR. Line endings are not tokens: each token says whether one came before it, and the
// parser applies 01's "How statements end" from that and the token table (R4).

#include "../diagnostics/diagnostics.h"

namespace pyco_script
{
    namespace syntax
    {
        // ---- tokens (tokens.inc) ------------------------------------------------------------------------------------

        constexpr uint32_t TOKEN_ENDS_LINE = 1u << 0; // a line ending after it ends a statement (01 rule 2)
        constexpr uint32_t TOKEN_BINARY = 1u << 1;    // a binary operator, which a line can't start with (rule 3)
        constexpr uint32_t TOKEN_KEYWORD = 1u << 2;   // a reserved word, which can't name anything (E0119)

        enum class token_kind_t : uint32_t
        {
#define PYCO_SCRIPT_TOKEN(name, spelling, flags) name,
#include "tokens.inc"
#undef PYCO_SCRIPT_TOKEN
        };

        // The token's text, or how a diagnostic names a token whose text varies: "`)`", "a name".
        core::string_view_t token_spelling(token_kind_t kind);
        uint32_t token_flags(token_kind_t kind); // TOKEN_*
        uint32_t token_kind_count();

        // What a token says about itself, beyond its kind.
        constexpr uint8_t TOKEN_LINE_BREAK_BEFORE = 1u << 0; // a line ending came between it and the token before
        constexpr uint8_t TOKEN_BLANK_LINE_BEFORE = 1u << 1; // a line of whitespace alone came between them
        constexpr uint8_t TOKEN_ERROR = 1u << 2;             // a literal with a lexical error, already reported
        constexpr uint8_t TOKEN_DOCUMENTED = 1u << 3;        // a documentation run stands directly above it

        // A token: 16 bytes (R6). The payload is the token's value:
        // - an identifier's name in the compilation's interner, and a keyword's directly after `@`, where it is an
        //   annotation's name (19);
        // - an integer's, a float's or a string part's index in its file's literal table;
        // - a character literal's Unicode scalar value itself.
        struct token_t
        {
            uint8_t _kind; // a token_kind_t, kept in one byte
            uint8_t flags; // TOKEN_LINE_BREAK_BEFORE and the rest
            uint16_t _reserved;
            source::location_t start;
            uint32_t length;
            uint32_t payload;
        };

        inline token_kind_t kind(const token_t &token)
        {
            return static_cast<token_kind_t>(token._kind);
        }

        inline source::range_t range(const token_t &token)
        {
            return {.start = token.start, .end = {._value = token.start._value + token.length}};
        }

        // A run of comment lines directly above a token, with no blank line between (01 "Comments"): the parser gives
        // it to the declaration that token begins, past its annotations (19).
        struct documentation_t
        {
            uint32_t token; // the token's index
            source::range_t range;
        };

        // One file's tokens, its literals' values and its documentation. Literal text lives in the arena; the source
        // text a float's digits point into is the registry's, which outlives this.
        struct tokens_t
        {
            const allocator_t *allocator;  // 0 = the heap
            core::array_t<token_t> tokens; // ends with one `end` token, at the file's end
            core::array_t<core::uint128_t> integers;
            core::array_t<core::decimal_number_t> floats; // rounded once, to the type they take, by the checker
            core::array_t<core::string_view_t> strings;   // each string part's decoded text, valid UTF-8
            core::array_t<documentation_t> documentation; // in token order
            core::array_t<uint32_t> errors;               // the tokens a lexical error was reported in or just before, in order
            core::arena_t _text;
        };

        // Interpolations nested deeper than this, `"{ "{ ... }" }"`, are E9906, so the lexer's mode stack is bounded
        // whatever its input (plans/003 01 K9).
        constexpr uint32_t INTERPOLATION_MAXIMUM_DEPTH = 16;

        // ---- the lexer (lexer.cpp) ----------------------------------------------------------------------------------

        // Lexes one file of `registry` into `tokens`, names into `interner`, and its lexical errors into `diagnostics`:
        // E0101 to E0105, E0107 to E0118, E0120, E9901 and E9906. A `;` is a token: E0106 is the parser's, since in a
        // C-style `for` header the error is E0411 instead. False when an allocator refuses, with `tokens` incomplete;
        // the diagnostics list then says it is out of memory too, or the lexer's own allocation failed.
        [[nodiscard]] bool lex(const source::registry_t *registry, uint32_t file, core::interner_t *interner, diagnostics::list_t *diagnostics, tokens_t *tokens);
        void destroy(tokens_t *tokens);

        // ---- the syntax tree (nodes.inc) ----------------------------------------------------------------------------

        enum class node_kind_t : uint32_t
        {
#define PYCO_SCRIPT_NODE(name, dump_name, layout) name,
#include "nodes.inc"
#undef PYCO_SCRIPT_NODE
        };

        // The node kinds' count, for a table indexed by kind (the checker's forms, AQ427).
        constexpr uint32_t NODE_KIND_COUNT = 0
#define PYCO_SCRIPT_NODE(name, dump_name, layout) +1
#include "nodes.inc"
#undef PYCO_SCRIPT_NODE
            ;

        // Where a node keeps its children.
        enum class node_layout_t : uint32_t
        {
            leaf = 0,  // none
            one,       // `first`
            two,       // `first`, then `second`
            list,      // `second` of them, from `first` on in the tree's `extra`
            operators, // a list, then the operator token before each child after the first (operator_token)
        };

        core::string_view_t node_name(node_kind_t kind); // as the dump writes it
        node_layout_t node_layout(node_kind_t kind);
        uint32_t node_kind_count();

        // What a node says about itself, beyond its kind; nodes.inc says which kinds have which.
        constexpr uint8_t NODE_INCLUSIVE = 1u << 0; // a slice written `..=`
        constexpr uint8_t NODE_ASYNC = 1u << 1;     // a function type written `async function`
        constexpr uint8_t NODE_REFERENCE = 1u << 2; // a parameter type passed by `&`
        constexpr uint8_t NODE_MUTABLE = 1u << 3;   // a parameter type passed by `&mutable`, with NODE_REFERENCE
        constexpr uint8_t NODE_FORMATTED = 1u << 4; // an interpolation with a format specifier
        constexpr uint8_t NODE_EXPORTED = 1u << 5;  // a definition written after `export`
        constexpr uint8_t NODE_JOINED = 1u << 6;    // a result type in an expression, whose sides may be values
        // An item of the module, a statement, a match's arm, a field, a case or a fixed array's length whose text holds
        // an error the lexer or the parser reported, whether it is an error node, holds one, or was read as if written
        // right (AQ566): what runs none of a program in error asks this, since no type says it.
        constexpr uint8_t NODE_IN_ERROR = 1u << 7;

        // A node: 20 bytes (plans/003 02 R2). Its range runs from its first token's start to its last token's end, so
        // diagnostics and the dump get its exact text from the tokens.
        struct node_t
        {
            uint8_t _kind; // a node_kind_t, kept in one byte
            uint8_t flags; // NODE_*
            // Its nesting level (grammar.md "Nesting"), the parser's count where it made it: at most
            // NESTING_MAXIMUM_DEPTH. A check nested at a need starts from it (plans/006-abstraction 04 R15).
            uint16_t level;
            uint32_t first_token;
            uint32_t last_token;
            uint32_t first;  // a child, or where a list starts in the tree's `extra`
            uint32_t second; // a child, or how long a list is
        };

        inline node_kind_t kind(const node_t &node)
        {
            return static_cast<node_kind_t>(node._kind);
        }

        // One file's syntax tree (R6): its tokens, its nodes and their child lists. Node 0 is the module, which is no
        // node's child, so no child index is ever 0. A later stage keeps what it learns of a node in an array of its
        // own, indexed by the node.
        struct tree_t
        {
            const allocator_t *allocator; // 0 = the heap
            uint32_t file;
            tokens_t tokens;
            core::array_t<node_t> nodes;
            core::array_t<uint32_t> extra;
            bool annotated; // whether an annotation stands in it (19)
        };

        // A node's children, in source order, as its layout keeps them.
        uint32_t child_count(const tree_t *tree, uint32_t node);
        uint32_t child(const tree_t *tree, uint32_t node, uint32_t index);
        // The index of a declaration's first child past its annotations (19): its name, a mode's type, a method's type.
        uint32_t past_annotations(const tree_t *tree, uint32_t node);
        // The token of the operator written before child `index` of a node of the `operators` layout, 0 < index < its
        // child count: what the parser read there, never the token beside the child (AQ27).
        uint32_t operator_token(const tree_t *tree, uint32_t node, uint32_t index);
        source::range_t range(const tree_t *tree, uint32_t node);
        // Whether a node could be a type (grammar.md `type`): a name, maybe through a module's name, maybe with type
        // arguments that could be types, or a type form. A map literal of one entry whose key and value could each be a
        // type is one: `[int: int]` fits both, and what stands around it decides. Its recursion follows brackets, which
        // nest.
        bool type_shaped(const tree_t *tree, uint32_t node);
        // A node's kind read where a type is required: its own, but for such a map literal, which is a map type there.
        // The parser makes it one where only a type can stand; after a generic's name one bracket is a type argument or
        // an index by what the name denotes (14 "Type arguments"), so the literal stays and the checker reads it by
        // this (AQ529). `map_type_part` is a map type's key, index 0, or its value, 1, written either way.
        node_kind_t type_kind(const tree_t *tree, uint32_t node);
        uint32_t map_type_part(const tree_t *tree, uint32_t node, uint32_t index);
        // A declaration's documentation (01 "Comments", 19): the run directly above its first token, which is its first
        // annotation's `@` when it has annotations (plans/003 02 R5). False when it has none.
        bool documentation(const tree_t *tree, uint32_t node, documentation_t *out);
        // Whether the tree keeps what every walk over it relies on: each node of a known kind, with its tokens in order
        // and in range and its list of children inside `extra`, and each child a node that is not the module and was
        // made before its parent, so no walk meets a cycle. The parser asserts these as it builds a tree; this checks a
        // finished one, as the fuzz smokes do in every build.
        bool well_formed(const tree_t *tree);

        // The parts of a program nest at most this deep (docs/language grammar.md "Nesting"): a part deeper is E9907,
        // and its definition is skipped. The parser recurses once per level, so this bounds its stack too.
        constexpr uint32_t NESTING_MAXIMUM_DEPTH = 256;

        // ---- the parser (parser.cpp) --------------------------------------------------------------------------------

        // Lexes one file of `registry` into `tree->tokens`, as `lex` does, then parses it into `tree`, reporting each
        // syntax error once (R3). False when an allocator refuses, with the tree incomplete.
        [[nodiscard]] bool parse(const source::registry_t *registry, uint32_t file, core::interner_t *interner, diagnostics::list_t *diagnostics, tree_t *tree);
        void destroy(tree_t *tree);

        // ---- the dump (syntax_dump.cpp) -----------------------------------------------------------------------------

        // What a later stage adds to each node's line: called after the node's range, before its children, with the
        // builder to append to. False when it can't append.
        using annotate_function_t = bool (*)(void *user_data, uint32_t node, core::string_builder_t *out);

        struct dump_options_t
        {
            annotate_function_t annotate; // 0 = the tree alone
            void *user_data;
        };

        // The tree as text, one node per line indented by its depth: its kind, its text for a name, a literal, an
        // operator or a member, and its range as `line:column-line:column` (K5). The format is stable: golden tests
        // compare it byte for byte. False when `out` can't grow.
        [[nodiscard]] bool dump(const tree_t *tree, const source::registry_t *registry, core::string_builder_t *out, const dump_options_t &options = {});
    } // namespace syntax
} // namespace pyco_script
