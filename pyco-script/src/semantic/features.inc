// semantic/features.inc - the features beyond the subset the checker supports (plans/003 04 R5): every construct of
// docs/language that the checker meets and does not support yet ends a compilation `unsupported`, naming one of these.
// The spec runner checks its manifest's features against this list (03 R2), and each line of the manifest goes when its
// feature lands.
//
//     PYCO_SCRIPT_FEATURE(name, chapter, milestone)
//
// The name is per construct family, as the manifest's lines name them; the chapter is docs/language's that defines it,
// and the milestone the roadmap's (plans/roadmap.md) that builds it, by its name there. **The milestones agree with the
// roadmap**: M4a is the data (06-11, 15, 16, 21, 22), M4b the abstraction built on it (function values, interfaces,
// generics, compile-time calls), M5 the host boundary and annotations, M7 coroutines.

PYCO_SCRIPT_FEATURE(structs, 6, "M4a")             // struct definitions and literals, fields, default values, a type where a value goes (E0607)
PYCO_SCRIPT_FEATURE(methods, 6, "M4a")             // method definitions and calls, `this`
PYCO_SCRIPT_FEATURE(enums, 7, "M4a")               // enum definitions and cases
PYCO_SCRIPT_FEATURE(match, 7, "M4a")               // `match` and its patterns
PYCO_SCRIPT_FEATURE(optionals, 8, "M4a")           // `?T`, `none`, `??`, `?.`, the `else` guard, `must`, and the functions that give one: `checked_*`
PYCO_SCRIPT_FEATURE(results, 8, "M4a")             // `T or E`, `try` and `fail`
PYCO_SCRIPT_FEATURE(arrays, 9, "M4a")              // array types and literals, indexing and slices
PYCO_SCRIPT_FEATURE(maps, 9, "M4a")                // map types and literals
PYCO_SCRIPT_FEATURE(range_steps, 9, "M4a")         // a range's `by` step, of another size or descending
PYCO_SCRIPT_FEATURE(strings, 10, "M4a")            // `string`, string literals and interpolation
PYCO_SCRIPT_FEATURE(spans, 11, "M4a")              // `span`
PYCO_SCRIPT_FEATURE(function_values, 12, "M4b")    // function types, inline functions, a function used as a value
PYCO_SCRIPT_FEATURE(interfaces, 13, "M4b")         // interface definitions
PYCO_SCRIPT_FEATURE(generics, 14, "M4b")           // type parameters, type arguments, the constraints
PYCO_SCRIPT_FEATURE(vectors, 15, "M4a")            // the vector, quaternion and matrix types
PYCO_SCRIPT_FEATURE(type_definitions, 16, "M4a")   // aliases and `distinct` types
PYCO_SCRIPT_FEATURE(compile_time_calls, 18, "M4b") // a call of a script function in a constant expression (V15)
PYCO_SCRIPT_FEATURE(math_module, 21, "M4a")        // `import math`
PYCO_SCRIPT_FEATURE(strings_module, 22, "M4a")     // `import strings`
PYCO_SCRIPT_FEATURE(host_modules, 20, "M5")        // a host module's import, and everything reached through it
PYCO_SCRIPT_FEATURE(events, 20, "M5")              // `emit`
PYCO_SCRIPT_FEATURE(annotations, 19, "M5")         // `@name` on a definition or a parameter
PYCO_SCRIPT_FEATURE(coroutines, 23, "M7")          // `async`, `await`, task types
