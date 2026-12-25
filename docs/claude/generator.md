# The generator's table (plans/005-data 11 R1, R2; plans/006-abstraction 05 R3, R4)

Each type and form of M4a's stages 01 to 10 and M4b's 01 to 04 against the generator's constructs that write it
(`construct_t`, tests/generator/generator.h), with each construct's count on the standing seed's 500 programs (seed
20261027, the census's draw) and its least over the reading's six seeds (the standing seed and 11743438998714834707,
814227654983141428, 6476575078499393570, 17403871549988112384, 77341958065428076), from 006-05-2's generator.
`the_census_holds_over_drawn_seeds` requires every construct over six seeds it draws; no seed is held to a figure.

| Stage | Its forms | Constructs: standing seed (least of six) |
|---|---|---|
| M3's subset | functions, calls, the statements, constants and modules | functions 1973 (1933); by-value parameters 1759 (1726); & parameters 313 (224); &mutable parameters 329 (222); several results 71 (71); calls 784 (773); nested calls 912 (752); module calls 181 (168); recursions 248 (240); ifs 180 (151); elses 85 (75); whiles 98 (81); endless loops 114 (91); fors 127 (102); labels 79 (46); breaks 13 (9); continues 25 (13); early returns 400 (384); defers 602 (581); constants 853 (833); ternaries 1623 (1623); asserts 655 (636); compound assignments 48 (47); multiple assignments 24 (17); discards 201 (194); modules 384 (357); pressure functions 268 (236) |
| 01 structs | definitions, values, results, fields read and written to depth, copies, `==`, `&mutable` fields, a NaN field; a struct constant | structs 507 (483); struct values 500 (436); struct results 158 (139); field reads 735 (684); field writes 28 (18); copies changed 15 (10); struct comparisons 108 (108); field references 235 (223); NaN fields 136 (108); wide structs 214 (207); struct constants 149 (146) |
| 02 methods and type definitions | plain and mutable methods and their calls, chained and `this.f()`, distinct types and aliases | methods 519 (484); mutable methods 531 (486); method calls 172 (144); mutable method calls 173 (142); method chains 155 (132); this calls 155 (132); distinct types 456 (454); aliases 341 (341); alias uses 241 (241); distinct conversions 1162 (1107); distinct operations 533 (456) |
| 03 enums, `match` and `is` | enums with and without payloads, conversions, `==`, their methods, `match` and its patterns, `is`, an enum constant | enums 236 (222); enum conversions 103 (88); enum comparisons 23 (23); enum method calls 218 (185); enum mutable method calls 36 (36); match expressions 2925 (2806); match statements 137 (124); match ranges 717 (693); matches by whole ranges 48 (42); alternatives 818 (791); is tests 164 (151); enums with payloads 264 (236); case values 173 (135); bindings 336 (336); wide enums 80 (71); enum constants 149 (146) |
| 04 optionals and results | every unwrapping form, `?.`, `try` and `fail`, the guard, `must`, `==` | optional values 3024 (2594); nested optionals 93 (78); fallbacks 2028 (1797); optional steps 58 (40); mutable optional steps 83 (78); musts 286 (286); optional comparisons 28 (28); if bindings 122 (90); guards 49 (43); optional locals 80 (72); try functions 251 (237); try calls 54 (54); result functions 470 (466); result values 319 (319); result bindings 63 (50); wide optionals 82 (80) |
| 05 strings | locals, `+`, `+=`, slices, reads, comparisons, loops, `match`, interpolation, the methods, counted constants | string locals 531 (415); string joins 66 (37); string appends 63 (34); string slices 116 (79); string reads 270 (269); string comparisons 96 (78); string loops 38 (19); string matches 200 (174); string interpolations 277 (250); string methods 231 (204); counted constants 74 (61) |
| 06 arrays | dynamic and fixed arrays, their methods, loops by value and reference, elements passed, holders, trees, `split`, a scalar insert, a fixed array's element by reference and its scalar fill | array locals 660 (584); array literals 2971 (2755); array pushes 51 (43); array stores 29 (15); array reads 335 (317); array pops 21 (14); array slices 46 (31); array loops 11 (8); array comparisons 166 (128); splits 27 (17); holder locals 230 (181); holder literals 387 (376); field array methods 104 (101); field array stores 34 (23); arrays into optionals 85 (52); typed slice bounds 53 (38); range steps 58 (44); wide arrays 71 (69); fixed locals 32 (32); fixed comparisons 34 (28); fixed fields 29 (29); fixed fills 33 (23); fixed slices 39 (25); fixed empties 28 (27); array methods 19 (17); array searches 12 (10); fixed methods 41 (30); array reference loops 8 (8); element arguments 10 (8); trees built 77 (73); trees walked 73 (66); scalar inserts 141 (139); fixed references 141 (139); fixed scalar fills 141 (139) |
| 07 maps and spans | map locals and literals, inserts, removals, reads, loops by value and reference, bindings, `this`'s map, spans; maps of maps and in arrays, keyed by `bool` and an enum, `keys()` and `values()`, a map value by `&mutable` | map locals 611 (576); map literals 605 (565); map inserts 90 (90); map removals 57 (56); map reads 110 (82); map loops 19 (17); map reference loops 13 (13); map bindings 57 (55); map writes through this 21 (18); bound indexes 60 (60); span calls 63 (45); span writes 63 (45); lent passed over 8 (6); hidden passed over 70 (62); nested maps 151 (132); maps keyed 151 (132); maps listed 151 (132); map value references 151 (132) |
| 08 vectors, quaternions and matrices | the vector family, of two to four components, int vectors, quaternions, `mat3` and `mat4`; every operator row, a vector in an optional, a payload and a constant | vector calls 200 (180); integer vector calls 77 (70); vectors of two 46 (32); vectors of three 40 (38); vectors of four 46 (34); quaternion calls 77 (70); matrices of three 46 (44); matrices of four 31 (19); vector operations 77 (70); vectors held 67 (60) |
| 09 the math module | each function of floats (operations, below the table) and of vectors, through the vector family | vector calls 200 (180) |
| 10 the strings module | its calls, its parsers on every type | strings calls 45 (45); strings parses 405 (321) |
| 03's conversions, at every width | checked and saturating conversions of a float and of a uint64, and a float's fused branches | float conversions 86 (64); integer narrowings 159 (141); float branches 86 (64) |
| M4b 01 function values | a call through a parameter given a module function, an inline function or a built-in; captures of a scalar, a string, an array, a map, a struct and `this`; an inline function inside another; a scalar written back through a value; `sort_by`'s keys on a dynamic and a fixed array; a struct a value gives, declared, assigned and returned | calls through values 305 (305); inline captures 305 (305); sort keys 305 (305); built-in values 305 (305); counted captures 88 (66); struct captures 18 (10); nested inline functions 154 (152); write-backs through values 142 (142); string sort keys 94 (66); fixed sort keys 305 (305); structs from values 79 (66) |
| M4b 02 interfaces | a value converted at each place an interface is taken, members and `mutable` members called on a local, an element, a copy that shares its block and through `?.`, a distinct scalar held, an interface value captured, two distinct types of one lowered type | interface conversions 335 (305); member calls 335 (305); mutable member calls 335 (305); member calls through ?. 335 (305); held scalars 335 (305); interface captures 161 (144); two held types of one lowered type 335 (305) |
| M4b 03 generics | a function over each constraint and over an interface, a struct with methods, each instance beside the function written by hand | generics over ordered 50 (30); generics over numeric 31 (31); generics over integer 35 (25); generics over comparable 35 (26); generics over hashable 45 (26); generics over defaulted 27 (24); generics over printable 35 (22); generics over an interface 34 (19); generic structs 33 (28) |
| M4b 04 compile-time calls | a call run as a constant beside the same call at run time; a constant of every kind a constant holds, those it is made of counted with it; a constant that does each kind of charged work | constants run 58 (46); constants compared by fields 29 (11); scalars in constants 158 (158); vectors in constants 36 (34); strings in constants 63 (46); enums in constants 56 (43); optionals in constants 46 (35); structs in constants 50 (37); fixed arrays in constants 39 (26); arrays in constants 33 (26); maps in constants 33 (33); results in constants 22 (10); generic instances in constants 38 (18); empty cases last in constants 26 (20); constants searching text 14 (14); constants filling maps 18 (18); constants sorting 16 (16); constants writing floats 12 (5); constants parsing 23 (16); constants stepping through optionals 27 (18) |
| M4b 05 a constant's table | a table of rows a constant holds, `[N]row`, a struct's field, `[]row`, `[int: row]` or `?row`, each read by the run's index beside the same read of the table made as it runs | tables of rows in constants 26 (26); tables of wide rows in constants 13 (12); tables of several filled rows in constants 14 (11); tables of one row repeated in constants 5 (4) |
| M4b 05 how two forms meet | a use of a place, one function each, some of them run as constants too; the text of a type that holds itself (below) | uses of a place 800 (742); uses of a place run as constants 236 (194); texts of a type that holds itself 128 (89) |
| 02 the order of declarations | each file's declarations as they are written, reversed or shuffled, so a use stands above its definition as often as below it | declarations reversed 122 (115); declarations shuffled 261 (246) |

**The math module's functions**, as the census counts their productions (each written once more on a `float32` and a
`float64` by the reach family, R3): math_floor 349 (252); math_ceil 349 (253); math_trunc 348 (255); math_round 347
(252); math_sqrt 347 (249); math_fract 351 (254); math_sign 352 (248); math_radians 352 (250); math_degrees 351 (252);
math_mod 355 (246); math_step 350 (251); math_mix 355 (255); math_smoothstep 350 (249); math_sin 349 (246); math_cos 345
(248); math_tan 349 (249); math_asin 351 (248); math_acos 346 (248); math_atan 345 (256); math_exp 349 (247); math_exp2
350 (248); math_log 349 (250); math_log2 352 (248); math_log10 349 (248); math_atan2 354 (251); math_pow 351 (249).

## How two forms meet (plans/006-abstraction 05)

The table counts whether a form is written, not what it is written beside. AQ610 and AQ612 to AQ619 were all in how two
features meet, and 100,000 generated programs had drawn none of them, so the places family counts the pairs. Its rows
stand in `tests/generator/places.inc`:

- **a place or a value:** a local, a field, an element of each container, a call's result, a bound value, a captured
  one, a constant, whole, by a field, by an index the run gives and past 1,024 bytes (05 R16), a place beside one a
  reference loop or binding holds, an optional's value through `?.` behind a field, an element, a map's index, a
  constant or another step, and so on;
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
