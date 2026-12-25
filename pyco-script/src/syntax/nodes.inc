// syntax/nodes.inc - every kind of syntax tree node, defined once (plans/003 02 R2, K10): the parser builds them, the
// dump names them, and every stage that walks a tree reads their children through the layout given here.
//
//     PYCO_SCRIPT_NODE(name, dump name, layout)
//
// The layout says where a node keeps its children (syntax.h): `leaf` has none, `one` and `two` keep one or two node
// indices, `list` a run of the tree's extra array, and `operators` a list followed by the token of the operator before
// each child after the first (syntax::operator_token), which no stage reads from the tokens around a child: a
// recovery such as E0414's, which reads `--x` as `x`, leaves another token before it (AQ27). A node's own tokens are
// its first and last token; the comment says which token holds what. A chain (a sum, an `and`, a postfix, a ternary)
// is one node however long it is, so no stage recurses per element of flat code (R2, 001/05's AD1). An operator adds
// no nesting level; a bracket, a prefix and a keyword's construct do (R11).

// The file: its imports, its definitions and, which E0213 refuses (the checker's, R16), its statements. A definition's
// children begin with its annotations, in source order, then its name; NODE_EXPORTED says `export` came before it.
// Its first token is its first annotation's `@`, its `export` or its name, and the documentation run directly above
// that token is the definition's (R5).
PYCO_SCRIPT_NODE(module, "module", list)                     // its items, in source order
PYCO_SCRIPT_NODE(error, "error", leaf)                       // tokens that fit no rule, already reported; skipped quietly
PYCO_SCRIPT_NODE(import, "import", list)                     // module_path, then `as`'s name, then import_names; both is E1714
PYCO_SCRIPT_NODE(module_path, "module_path", list)           // its names
PYCO_SCRIPT_NODE(import_names, "import_names", list)         // `{ a, b }`: its names
PYCO_SCRIPT_NODE(annotation, "annotation", list)             // its name, then its arguments: expressions, then named_arguments
PYCO_SCRIPT_NODE(named_argument, "named", one)               // `name = value`: the value; the name is its first token
PYCO_SCRIPT_NODE(definition, "definition", list)             // name, right: a constant or an alias by what `right` denotes (R8)
PYCO_SCRIPT_NODE(distinct_definition, "distinct", list)      // name, right; `right` that is not a type is E1602, the checker's
PYCO_SCRIPT_NODE(typed_definition, "typed_definition", list) // `NAME :: T = value`: name, type, value; E0211 is the checker's (R12)
PYCO_SCRIPT_NODE(function_definition, "function", list)      // name, [type_parameters], parameters, [results], block; NODE_ASYNC
PYCO_SCRIPT_NODE(method_definition, "method", list)          // the type's name, [type_parameters], name, parameters, [results], block; NODE_MUTABLE, NODE_ASYNC
PYCO_SCRIPT_NODE(struct_definition, "struct", list)          // name, [type_parameters], its struct_fields
PYCO_SCRIPT_NODE(struct_field, "struct_field", list)         // name, type, [default]
PYCO_SCRIPT_NODE(enum_definition, "enum", list)              // name, [type_parameters], [the underlying type's name], its enum_cases
PYCO_SCRIPT_NODE(enum_case, "case", list)                    // name, its payload_fields, [value]
PYCO_SCRIPT_NODE(payload_field, "payload_field", two)        // name, type
PYCO_SCRIPT_NODE(interface_definition, "interface", list)    // name, its interface_members and interface_fields
PYCO_SCRIPT_NODE(interface_member, "member", list)           // name, parameters, [results]; NODE_MUTABLE; NODE_ASYNC is E2312, the checker's
PYCO_SCRIPT_NODE(interface_field, "interface_field", list)   // name, type: no method, which E1303 refuses (the checker's)
PYCO_SCRIPT_NODE(type_parameters, "type_parameters", list)   // its type_parameters
PYCO_SCRIPT_NODE(type_parameter, "type_parameter", list)     // name, then its constraints: names, or postfixes of a module's name
PYCO_SCRIPT_NODE(parameters, "parameters", list)             // its parameters
PYCO_SCRIPT_NODE(parameter, "parameter", list)               // name, type, or (E0513) name alone; NODE_REFERENCE, NODE_MUTABLE

// Statements. The parts of a statement are one level below it (R11), and its blocks too.
PYCO_SCRIPT_NODE(block, "block", list)                                  // its statements
PYCO_SCRIPT_NODE(declaration, "declaration", two)                       // bindings, expressions
PYCO_SCRIPT_NODE(guard_declaration, "guard", two)                       // `names := value else { }` (08): its declaration, then its block
PYCO_SCRIPT_NODE(bindings, "bindings", list)                            // names and blanks
PYCO_SCRIPT_NODE(expressions, "expressions", list)                      // the values of a declaration or an assignment
PYCO_SCRIPT_NODE(typed_declaration, "typed_declaration", list)          // `name: T = value` or `name: T`: name, type, [value]; E0205 is the checker's (R12)
PYCO_SCRIPT_NODE(assignment, "assignment", two)                         // targets, expressions
PYCO_SCRIPT_NODE(targets, "targets", list)                              // expressions and blanks
PYCO_SCRIPT_NODE(compound_assignment, "compound_assignment", operators) // target, value, and its operator
PYCO_SCRIPT_NODE(increment, "increment", one)                           // its target; `++` or `--` is its last token
PYCO_SCRIPT_NODE(expression_statement, "expression", one)               // an expression standing alone, E0402 when it does nothing (the checker's)
PYCO_SCRIPT_NODE(if_statement, "if", list)                              // condition, block, each `else if`'s condition and block, then the `else`'s block
PYCO_SCRIPT_NODE(binding_condition, "binding", two)                     // `names := value` as a condition (08): bindings, the value
PYCO_SCRIPT_NODE(while_statement, "while", list)                        // [label], [condition], block
PYCO_SCRIPT_NODE(for_statement, "for", list)                            // [label], bindings, iterable, block; NODE_REFERENCE, NODE_MUTABLE for `&item`
PYCO_SCRIPT_NODE(range, "range", list)                                  // first, last, [step]; NODE_INCLUSIVE for `..=`
PYCO_SCRIPT_NODE(c_style_for, "c_style_for", list)                      // [label], init, condition, step, block: E0411's loop as the checker reads it
PYCO_SCRIPT_NODE(label, "label", leaf)                                  // `name:` before a loop; the name is its first token
PYCO_SCRIPT_NODE(break_statement, "break", list)                        // [the label's name]
PYCO_SCRIPT_NODE(continue_statement, "continue", list)                  // [the label's name]
PYCO_SCRIPT_NODE(return_statement, "return", list)                      // its values
PYCO_SCRIPT_NODE(fail_statement, "fail", one)                           // its error
PYCO_SCRIPT_NODE(defer_statement, "defer", one)                         // its block
PYCO_SCRIPT_NODE(emit, "emit", one)                                     // its call; where a value is expected, E2005 (the checker's)

// Names and literals. A name's or a literal's token is its first token.
PYCO_SCRIPT_NODE(name, "name", leaf)
PYCO_SCRIPT_NODE(blank, "blank", leaf)                 // `_` where a value goes, which E0404 refuses (the checker's)
PYCO_SCRIPT_NODE(implicit_case, "implicit_case", leaf) // `.name` where a value goes, which E0702 refuses (the checker's)
PYCO_SCRIPT_NODE(receiver, "this", leaf)
PYCO_SCRIPT_NODE(integer, "integer", leaf)
PYCO_SCRIPT_NODE(floating, "float", leaf)
PYCO_SCRIPT_NODE(string, "string", leaf)                           // a string with no interpolation
PYCO_SCRIPT_NODE(interpolated_string, "interpolated_string", list) // its parts and interpolations, alternating, a part first and last
PYCO_SCRIPT_NODE(string_part, "part", leaf)                        // a head, middle or tail token
PYCO_SCRIPT_NODE(interpolation, "interpolation", one)              // its expression; with NODE_FORMATTED, its last token is the format specifier
PYCO_SCRIPT_NODE(character, "character", leaf)
PYCO_SCRIPT_NODE(boolean, "boolean", leaf) // `true` or `false`, as its token says
PYCO_SCRIPT_NODE(none, "none", leaf)

// Literals with parts.
PYCO_SCRIPT_NODE(parenthesized, "parenthesized", one)
PYCO_SCRIPT_NODE(array_literal, "array", list)                // its elements; none is E0912, the checker's
PYCO_SCRIPT_NODE(map_literal, "map", list)                    // its entries
PYCO_SCRIPT_NODE(map_entry, "entry", two)                     // key, value
PYCO_SCRIPT_NODE(struct_literal, "struct_literal", list)      // its type, then its field values
PYCO_SCRIPT_NODE(field_value, "field", one)                   // `.name = value`: its value; the name is its second token
PYCO_SCRIPT_NODE(undotted_field_value, "undotted_field", one) // `name = value`, its value; E0606 is the checker's (R12)
PYCO_SCRIPT_NODE(unnamed_field_value, "unnamed_field", one)   // a value with no field name; E0606 too

// Operators. A unary operator, `await`, `try` and `async` are their node's first token.
PYCO_SCRIPT_NODE(unary, "unary", one)
PYCO_SCRIPT_NODE(await, "await", one)
PYCO_SCRIPT_NODE(try_expression, "try", one)    // its operand: a result's or an optional's value, or its failure returned (08)
PYCO_SCRIPT_NODE(start, "async", one)           // `async` and the call it starts
PYCO_SCRIPT_NODE(sum, "sum", operators)         // `+` and `-`
PYCO_SCRIPT_NODE(product, "product", operators) // `*`, `/` and `%`
PYCO_SCRIPT_NODE(bit_and, "bit_and", operators)
PYCO_SCRIPT_NODE(bit_or, "bit_or", operators)
PYCO_SCRIPT_NODE(bit_xor, "bit_xor", operators)
PYCO_SCRIPT_NODE(logic_and, "and", operators)
PYCO_SCRIPT_NODE(logic_or, "or", operators)
PYCO_SCRIPT_NODE(fallback, "fallback", operators)     // `??`, which groups to the right
PYCO_SCRIPT_NODE(comparison, "comparison", operators) // two operands and their operator
PYCO_SCRIPT_NODE(is_test, "is", two)                  // value, pattern (07)
PYCO_SCRIPT_NODE(shift, "shift", operators)           // two operands; more is E0312, and the chain is read left to right as C does
PYCO_SCRIPT_NODE(ternary, "ternary", list)            // condition, arm, then each `else if`'s condition and arm, then the else arm

// Expressions that hold blocks, and `match`'s patterns.
PYCO_SCRIPT_NODE(inline_function, "inline_function", list) // parameters, [results], block
PYCO_SCRIPT_NODE(match, "match", list)                     // its subject, then its match_arms
PYCO_SCRIPT_NODE(match_arm, "arm", two)                    // pattern, then an expression, a statement or a block
PYCO_SCRIPT_NODE(case_pattern, "case_pattern", list)       // `.name(bindings)`: its bindings; the name is its second token
PYCO_SCRIPT_NODE(range_pattern, "range_pattern", two)      // low, high; NODE_INCLUSIVE for `..=`
PYCO_SCRIPT_NODE(alternatives, "alternatives", list)       // two or more patterns joined by `|` (005/04 R15)

// A postfix chain: its operand, then its suffixes.
PYCO_SCRIPT_NODE(postfix, "postfix", list)
PYCO_SCRIPT_NODE(selector, "selector", leaf) // `.` or `?.`, then the member's name
PYCO_SCRIPT_NODE(bracket, "bracket", list)   // an index or type arguments, which the checker tells apart (R8)
PYCO_SCRIPT_NODE(slice, "slice", two)        // first, last; NODE_INCLUSIVE for `..=`
PYCO_SCRIPT_NODE(arguments, "arguments", list)
PYCO_SCRIPT_NODE(mutable_argument, "mutable_argument", one)     // `&mutable` and the variable
PYCO_SCRIPT_NODE(reference_argument, "reference_argument", one) // a bare `&` and the argument; E0522 is the checker's (R12)

// Types. A named type is a name, or a postfix of a selector and brackets: `test.object`, `stack[int]`.
PYCO_SCRIPT_NODE(array_type, "array_type", one)             // `[]` and the element type
PYCO_SCRIPT_NODE(fixed_array_type, "fixed_array_type", two) // length, element type
PYCO_SCRIPT_NODE(map_type, "map_type", two)                 // key type, value type
PYCO_SCRIPT_NODE(optional_type, "optional_type", one)
PYCO_SCRIPT_NODE(result_type, "result_type", two)       // `T or E` (08): success, error; a signature's several results, `(a, b) or e`, are its success as one results node; NODE_JOINED
PYCO_SCRIPT_NODE(function_type, "function_type", list)  // its parameter types, then its results when written; NODE_ASYNC is E2311
PYCO_SCRIPT_NODE(parameter_type, "parameter_type", one) // a parameter type with a mode: NODE_REFERENCE for `&`, and NODE_MUTABLE too for `&mutable`; without one, the type alone
PYCO_SCRIPT_NODE(results, "results", list)              // one result type, or several written in parentheses
PYCO_SCRIPT_NODE(task_type, "task_type", list)          // its results when written
