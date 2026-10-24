// syntax/nodes.inc - every kind of syntax tree node, defined once (plans/003 02 R2, K10): the parser builds them, the
// dump names them, and every stage that walks a tree reads their children through the layout given here.
//
//     PYCO_NODE(name, dump name, layout)
//
// The layout says where a node keeps its children (syntax.h): `leaf` has none, `one` and `two` keep one or two node
// indices, and `list` a run of the tree's extra array. A node's own tokens are its first and last token; the comment
// says which token holds what. A chain (a sum, an `and`, a postfix, a ternary) is one node however long it is, so no
// stage recurses per element of flat code (R2, 001/05's AD1): the operator before each operand after the first is the
// token before that operand. An operator adds no nesting level; a bracket, a prefix and a keyword's construct do (R11).

// The file and its definitions.
PYCO_NODE(module, "module", list)                    // its definitions, in source order
PYCO_NODE(error, "error", leaf)                      // tokens that fit no rule, already reported; skipped quietly
PYCO_NODE(definition, "definition", one)             // `name :: right`, a constant or an alias by what `right` denotes (R8)
PYCO_NODE(distinct_definition, "distinct", one)      // `name :: distinct right`; `right` that is not a type is E1602, the checker's
PYCO_NODE(typed_definition, "typed_definition", two) // `NAME :: T = value`: the type, the value; E0211 is the checker's (R12)

// Names and literals. A name's or a literal's token is its first token.
PYCO_NODE(name, "name", leaf)
PYCO_NODE(blank, "blank", leaf)                 // `_` where a value goes, which E0404 refuses (the checker's)
PYCO_NODE(implicit_case, "implicit_case", leaf) // `.name` where a value goes, which E0702 refuses (the checker's)
PYCO_NODE(receiver, "this", leaf)
PYCO_NODE(integer, "integer", leaf)
PYCO_NODE(floating, "float", leaf)
PYCO_NODE(string, "string", leaf)                           // a string with no interpolation
PYCO_NODE(interpolated_string, "interpolated_string", list) // its parts and interpolations, alternating, a part first and last
PYCO_NODE(string_part, "part", leaf)                        // a head, middle or tail token
PYCO_NODE(interpolation, "interpolation", one)              // its expression; with NODE_FORMATTED, its last token is the format specifier
PYCO_NODE(character, "character", leaf)
PYCO_NODE(boolean, "boolean", leaf) // `true` or `false`, as its token says
PYCO_NODE(none, "none", leaf)

// Literals with parts.
PYCO_NODE(parenthesized, "parenthesized", one)
PYCO_NODE(array_literal, "array", list)                // its elements; none is E0912, the checker's
PYCO_NODE(map_literal, "map", list)                    // its entries
PYCO_NODE(map_entry, "entry", two)                     // key, value
PYCO_NODE(struct_literal, "struct_literal", list)      // its type, then its field values
PYCO_NODE(field_value, "field", one)                   // `.name = value`: its value; the name is its second token
PYCO_NODE(undotted_field_value, "undotted_field", one) // `name = value`, its value; E0606 is the checker's (R12)
PYCO_NODE(unnamed_field_value, "unnamed_field", one)   // a value with no field name; E0606 too

// Operators. A unary operator, `await` and `async` are their node's first token.
PYCO_NODE(unary, "unary", one)
PYCO_NODE(await, "await", one)
PYCO_NODE(start, "async", one)      // `async` and the call it starts
PYCO_NODE(sum, "sum", list)         // `+` and `-`
PYCO_NODE(product, "product", list) // `*`, `/` and `%`
PYCO_NODE(bit_and, "bit_and", list)
PYCO_NODE(bit_or, "bit_or", list)
PYCO_NODE(bit_xor, "bit_xor", list)
PYCO_NODE(logic_and, "and", list)
PYCO_NODE(logic_or, "or", list)
PYCO_NODE(fallback, "fallback", list)    // `??`, which groups to the right
PYCO_NODE(comparison, "comparison", two) // its operator is the token after the first's last
PYCO_NODE(shift, "shift", list)          // two operands; more is E0312, and the chain is read left to right as C does
PYCO_NODE(ternary, "ternary", list)      // condition, arm, then each `else if`'s condition and arm, then the else arm

// A postfix chain: its operand, then its suffixes.
PYCO_NODE(postfix, "postfix", list)
PYCO_NODE(selector, "selector", leaf) // `.` or `?.`, then the member's name
PYCO_NODE(bracket, "bracket", list)   // an index or type arguments, which the checker tells apart (R8)
PYCO_NODE(slice, "slice", two)        // first, last; NODE_INCLUSIVE for `..=`
PYCO_NODE(arguments, "arguments", list)
PYCO_NODE(mutable_argument, "mutable_argument", one)     // `&mutable` and the variable
PYCO_NODE(reference_argument, "reference_argument", one) // a bare `&` and the argument; E0522 is the checker's (R12)

// Types. A named type is a name, or a postfix of a selector and brackets: `test.object`, `stack[int]`.
PYCO_NODE(array_type, "array_type", one)             // `[]` and the element type
PYCO_NODE(fixed_array_type, "fixed_array_type", two) // length, element type
PYCO_NODE(map_type, "map_type", two)                 // key type, value type
PYCO_NODE(optional_type, "optional_type", one)
PYCO_NODE(function_type, "function_type", list)  // its parameter types, then its results when written; NODE_ASYNC is E2311
PYCO_NODE(parameter_type, "parameter_type", one) // a parameter type with a mode: NODE_REFERENCE for `&`, and NODE_MUTABLE too for `&mutable`; without one, the type alone
PYCO_NODE(results, "results", list)              // one result type, or several written in parentheses
PYCO_NODE(task_type, "task_type", list)          // its results when written
