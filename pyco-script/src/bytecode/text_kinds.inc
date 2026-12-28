// bytecode/text_kinds.inc - the kinds of a text form (plans/005-data 05 R25), one X-macro list giving the bytecode's
// text_kind_t and the IR's, in one order, so codegen's conversion between them is their value; each kind's count; and
// the name the disassembler and the IR's dump write. A kind added here has its name and moves both counts, so no table
// indexed by a kind can miss it (005/07 AQ249: the IR's dump read past its names for a map's text, as it had for a
// fixed array's at 06-2b).
//
// PYCO_SCRIPT_TEXT_KIND(name, "written name")

PYCO_SCRIPT_TEXT_KIND(scalar, "scalar")
PYCO_SCRIPT_TEXT_KIND(string, "string")
PYCO_SCRIPT_TEXT_KIND(structure, "struct")
PYCO_SCRIPT_TEXT_KIND(enumeration, "enum")
PYCO_SCRIPT_TEXT_KIND(cases, "cases")
PYCO_SCRIPT_TEXT_KIND(payload, "payload")
PYCO_SCRIPT_TEXT_KIND(optional, "optional")
PYCO_SCRIPT_TEXT_KIND(result, "result")
PYCO_SCRIPT_TEXT_KIND(distinct, "distinct")
PYCO_SCRIPT_TEXT_KIND(array, "array")
PYCO_SCRIPT_TEXT_KIND(fixed, "fixed") // 005/06 R12: its elements in place, its length its record's
PYCO_SCRIPT_TEXT_KIND(map, "map")     // 005/07: its entries in order, `key: value`; children its key's, its value's
PYCO_SCRIPT_TEXT_KIND(span, "span")   // 005/07 R23, R26: an array's, its elements where its storage holds them; empty `[]T{}`
PYCO_SCRIPT_TEXT_KIND(vector, "vector") // 005/08 Q11: `vec3(1.0, 2.0, 3.0)`, its name, its components its children
PYCO_SCRIPT_TEXT_KIND(handle, "handle") // 007/01: `test.object(0x0000000000000002)`, a host's handle, its name and its 64 bits
PYCO_SCRIPT_TEXT_KIND(interface, "interface") // 007/03-2: an interface's value, named; in an entry's forms alone, since no value of one is written as text
PYCO_SCRIPT_TEXT_KIND(function, "function") // 007/04-3: a function's type, a host's function's parameter alone; children its parameters', then its results'
