# The generator's table (plans/005-data 11 R1, R2; plans/006-abstraction 05 R3, R4)

Each type and form of M4a's stages 01 to 10 and M4b's 01 to 04 against the generator's constructs that write it
(`construct_t`, tests/generator/generator.h), with each construct's count on the standing seed's 500 programs (seed
20261027, the census's draw) and its least over the reading's six seeds (the standing seed and 11743438998714834707,
814227654983141428, 6476575078499393570, 17403871549988112384, 77341958065428076), from 006-05-1-3's generator.
`the_census_holds_over_drawn_seeds` requires every construct over six seeds it draws; no seed is held to a figure.

| Stage | Its forms | Constructs: standing seed (least of six) |
|---|---|---|
| M3's subset | functions, calls, the statements, constants and modules | functions 1959 (1928); by-value parameters 1741 (1734); & parameters 307 (221); &mutable parameters 325 (232); several results 69 (69); calls 771 (763); nested calls 870 (702); module calls 181 (150); recursions 248 (240); ifs 183 (146); elses 87 (76); whiles 103 (81); endless loops 107 (87); fors 128 (99); labels 79 (46); breaks 15 (8); continues 26 (13); early returns 416 (394); defers 593 (581); constants 853 (833); ternaries 1613 (1613); asserts 647 (647); compound assignments 48 (48); multiple assignments 24 (16); discards 193 (193); modules 384 (357); pressure functions 268 (236) |
| 01 structs | definitions, values, results, fields read and written to depth, copies, `==`, `&mutable` fields, a NaN field; a struct constant | structs 507 (483); struct values 478 (437); struct results 156 (139); field reads 716 (642); field writes 22 (18); copies changed 16 (10); struct comparisons 108 (108); field references 232 (229); NaN fields 136 (111); wide structs 197 (197); struct constants 147 (146) |
| 02 methods and type definitions | plain and mutable methods and their calls, chained and `this.f()`, distinct types and aliases | methods 527 (479); mutable methods 533 (484); method calls 182 (144); mutable method calls 168 (145); method chains 155 (132); this calls 155 (132); distinct types 456 (454); aliases 341 (341); alias uses 247 (245); distinct conversions 1204 (1042); distinct operations 561 (442) |
| 03 enums, `match` and `is` | enums with and without payloads, conversions, `==`, their methods, `match` and its patterns, `is`, an enum constant | enums 245 (225); enum conversions 113 (88); enum comparisons 23 (23); enum method calls 225 (191); enum mutable method calls 37 (37); match expressions 2950 (2793); match statements 138 (132); match ranges 708 (685); matches by whole ranges 46 (46); alternatives 820 (774); is tests 167 (149); enums with payloads 259 (232); case values 170 (129); bindings 356 (346); wide enums 84 (78); enum constants 147 (146) |
| 04 optionals and results | every unwrapping form, `?.`, `try` and `fail`, the guard, `must`, `==` | optional values 2996 (2624); nested optionals 89 (81); fallbacks 2003 (1803); optional steps 55 (46); mutable optional steps 80 (80); musts 290 (290); optional comparisons 30 (27); if bindings 118 (84); guards 53 (43); optional locals 78 (67); try functions 251 (237); try calls 60 (60); result functions 470 (466); result values 327 (327); result bindings 64 (53); wide optionals 83 (78) |
| 05 strings | locals, `+`, `+=`, slices, reads, comparisons, loops, `match`, interpolation, the methods, counted constants | string locals 523 (418); string joins 70 (40); string appends 62 (41); string slices 115 (85); string reads 290 (265); string comparisons 96 (76); string loops 41 (19); string matches 199 (168); string interpolations 263 (263); string methods 228 (191); counted constants 75 (61) |
| 06 arrays | dynamic and fixed arrays, their methods, loops by value and reference, elements passed, holders, trees, `split`, a scalar insert, a fixed array's element by reference and its scalar fill | array locals 661 (583); array literals 2983 (2693); array pushes 50 (42); array stores 32 (20); array reads 344 (314); array pops 22 (13); array slices 44 (30); array loops 11 (9); array comparisons 160 (125); splits 26 (17); holder locals 230 (184); holder literals 381 (369); field array methods 103 (102); field array stores 44 (26); arrays into optionals 82 (53); typed slice bounds 55 (35); range steps 57 (41); wide arrays 71 (66); fixed locals 30 (30); fixed comparisons 30 (26); fixed fields 28 (25); fixed fills 38 (28); fixed slices 37 (22); fixed empties 29 (24); array methods 18 (18); array searches 12 (9); fixed methods 38 (31); array reference loops 7 (7); element arguments 10 (8); trees built 80 (70); trees walked 64 (64); scalar inserts 143 (138); fixed references 143 (138); fixed scalar fills 143 (138) |
| 07 maps and spans | map locals and literals, inserts, removals, reads, loops by value and reference, bindings, `this`'s map, spans; maps of maps and in arrays, keyed by `bool` and an enum, `keys()` and `values()`, a map value by `&mutable` | map locals 606 (583); map literals 599 (573); map inserts 88 (88); map removals 57 (55); map reads 105 (86); map loops 18 (16); map reference loops 12 (12); map bindings 55 (55); map writes through this 20 (20); bound indexes 63 (63); span calls 63 (45); span writes 63 (45); lent passed over 8 (8); hidden passed over 67 (67); nested maps 154 (131); maps keyed 154 (131); maps listed 154 (131); map value references 154 (131) |
| 08 vectors, quaternions and matrices | the vector family, of two to four components, int vectors, quaternions, `mat3` and `mat4`; every operator row, a vector in an optional, a payload and a constant | vector calls 191 (180); integer vector calls 68 (68); vectors of two 38 (30); vectors of three 38 (38); vectors of four 40 (34); quaternion calls 68 (68); matrices of three 42 (42); matrices of four 26 (21); vector operations 68 (68); vectors held 58 (58) |
| 09 the math module | each function of floats (operations, below the table) and of vectors, through the vector family | vector calls 191 (180) |
| 10 the strings module | its calls, its parsers on every type | strings calls 49 (49); strings parses 403 (328) |
| 03's conversions, at every width | checked and saturating conversions of a float and of a uint64, and a float's fused branches | float conversions 89 (64); integer narrowings 162 (139); float branches 89 (64) |
| M4b 01 function values | a call through a parameter given a module function, an inline function or a built-in; captures of a scalar, a string, an array, a map, a struct and `this`; an inline function inside another; a scalar written back through a value; `sort_by`'s keys on a dynamic and a fixed array; a struct a value gives, declared, assigned and returned | calls through values 304 (304); inline captures 304 (304); sort keys 304 (304); built-in values 304 (304); counted captures 85 (61); struct captures 18 (10); nested inline functions 157 (152); write-backs through values 145 (145); string sort keys 92 (67); fixed sort keys 304 (304); structs from values 78 (66) |
| M4b 02 interfaces | a value converted at each place an interface is taken, members and `mutable` members called on a local, an element, a copy that shares its block and through `?.`, a distinct scalar held, an interface value captured, two distinct types of one lowered type | interface conversions 336 (302); member calls 336 (302); mutable member calls 336 (302); member calls through ?. 336 (302); held scalars 336 (302); interface captures 160 (146); two held types of one lowered type 336 (302) |
| M4b 03 generics | a function over each constraint and over an interface, a struct with methods, each instance beside the function written by hand | generics over ordered 51 (30); generics over numeric 31 (31); generics over integer 35 (24); generics over comparable 35 (27); generics over hashable 45 (27); generics over defaulted 28 (22); generics over printable 35 (22); generics over an interface 33 (19); generic structs 33 (26) |
| M4b 04 compile-time calls | a call run as a constant beside the same call at run time; a constant of every kind a constant holds, those it is made of counted with it; a constant that does each kind of charged work | constants run 55 (48); constants compared by fields 29 (11); scalars in constants 163 (156); vectors in constants 30 (30); strings in constants 58 (44); enums in constants 53 (46); optionals in constants 49 (34); structs in constants 46 (43); fixed arrays in constants 40 (27); arrays in constants 29 (29); maps in constants 34 (34); results in constants 21 (8); generic instances in constants 35 (21); empty cases last in constants 26 (22); constants searching text 13 (13); constants filling maps 21 (21); constants sorting 17 (17); constants writing floats 11 (4); constants parsing 24 (15); constants stepping through optionals 24 (17) |
| M4b 05 how two forms meet | a use of a place, one function each, some of them run as constants too; the text of a type that holds itself (below) | uses of a place 798 (748); uses of a place run as constants 224 (196); texts of a type that holds itself 130 (92) |
| 02 the order of declarations | each file's declarations as they are written, reversed or shuffled, so a use stands above its definition as often as below it | declarations reversed 134 (115); declarations shuffled 249 (241) |

**The math module's functions**, as the census counts their productions (each written once more on a `float32` and a
`float64` by the reach family, R3): math_floor 347 (254); math_ceil 346 (255); math_trunc 348 (257); math_round 346
(253); math_sqrt 345 (258); math_fract 350 (259); math_sign 350 (251); math_radians 348 (254); math_degrees 349 (253);
math_mod 354 (253); math_step 348 (254); math_mix 354 (257); math_smoothstep 348 (255); math_sin 348 (252); math_cos 343
(253); math_tan 347 (251); math_asin 348 (256); math_acos 342 (251); math_atan 345 (258); math_exp 347 (251); math_exp2
348 (252); math_log 346 (254); math_log2 347 (251); math_log10 345 (253); math_atan2 350 (255); math_pow 352 (254).

## How two forms meet (plans/006-abstraction 05)

The table counts whether a form is written, not what it is written beside. AQ610 and AQ612 to AQ619 were all in how two
features meet, and 100,000 generated programs had drawn none of them, so the places family counts the pairs. Its rows
stand in `tests/generator/places.inc`:

- **a place or a value:** a local, a field, an element of each container, a call's result, a bound value, a captured
  one, a constant, a place beside one a reference loop or binding holds, an optional's value through `?.` behind a
  field, an element, a map's index or another step, and so on;
- **a use of it:** the step, the write or the operand taken of it, of one of 44 kinds, on 17 types;
- **the other part of the expression,** in the uses that have one: it writes a field beside the place, or the variable a
  value was read from (a path in parentheses, a conversion, `must`, `try`). AQ630 to AQ634 were in what another
  argument did while the place was found.

One function is written for a pair, with its worked-out value and what it must leave as it was, and `main` calls it
under an assertion. A pair the language takes is drawn like any other, and one it refuses is never drawn.
`every_place_meets_every_use_of_it` draws programs until each pair is due 21 times and fails on a pair with none. The
family also writes the text of a type that holds itself, through one to three steps, each step the type written and
each holder a struct or an enum.

A place or a use the language gains is a row here, not a program of its own.

## Forms held by the specification's examples and the checker's cases (R2)

These compile to rows and layouts the generated programs already hold, so no construct writes them; each is held by
the specification's examples (the spec suite runs each on every engine) and by the checker's cases:

- escapes `\u{...}` and `\"` in a string literal, and `assert`'s message (05);
- `math.PI`, `math.TAU` and `math.E`, and named imports, `import math { ... }` and `import strings { ... }` (09, 10);
- named components (`vec3 { .x = ... }`), a vector built from a smaller one, `r g b a`, and an alias over a vector (08);
- a distinct type over a struct (02);
- a character or a negative constant as a `match` pattern (03).

## The rows no generated program is held to reach (R4)

`tests/coverage/generator_unreached.txt` lists each name the generator's 5,000 programs of the standing seed may
dispatch in fewer than 5, with its reason; the coverage run fails on any other such name. At 11-1 it holds
`trap_message` alone: a trap with a message ends its program, so only a planted one runs it.

## What compile time reaches (plans/006-abstraction 05 R1, R2)

The coverage run counts the compile-time VM's dispatches a generated program, as it counts the run's, at the same
floor. `tests/coverage/compile_time_unreached.txt` lists each name under it with a mark: `none:`, no source reaches it
at compile time, or `gap:`, the generator doesn't draw it and a case does. `tests/coverage/charge_sites_unreached.txt`
lists, with the same marks, each line that pays for work and that no generated constant ran.

The growth of a compile-time program is held by `equal_after_growth`: after each growth every table is compared with
the same program built from nothing. The semantic suite's growth cases, the spec suite's examples, the generator's
oracle and the fuzzes set it. No mutant is made of a grown block, since the compiler alone writes one.

## What holds M4b's verifier rules and instructions

M4b added eighteen rules and eight instructions. Generated programs dispatch all eight: `function_make`,
`function_make_captures`, `call_function`, `fixed_sort_by`, `interface_make`, `interface_make_scalar`, `member_call`
and `member_call_mutable`. Each rule is broken alone by a case of the bytecode suite (`rule_check.py`), and the
bytecode fuzz's `function_value` and `interface` kinds aim at eight of them:

- **Aimed at, and held by a case:** `record_signature`, `record_member`, `method_table`, `method_table_function`,
  `call_signature`, `make_function`, `make_table`, `call_member`.
- **Held by a case alone:** `signature_types`, `signature_counts`, `signature_modes`, `signature_slots`, `call_value`,
  `make_signature`, `function_unmade`, `function_unconsumed`, `function_remade`, `function_source`.
