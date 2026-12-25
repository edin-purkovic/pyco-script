# The generator's table (plans/005-data 11 R1, R2; plans/006-abstraction 05 R3, R4)

Each type and form of M4a's stages 01 to 10 and M4b's 01 to 04 against the generator's constructs that write it
(`construct_t`, tests/generator/generator.h), with each construct's count on the standing seed's 500 programs (seed
20261027, the census's draw) and its least over the reading's six seeds (the standing seed and 11743438998714834707,
814227654983141428, 6476575078499393570, 17403871549988112384, 77341958065428076), from 006-05-1-2's generator.
`the_census_holds_over_drawn_seeds` requires every construct over six seeds it draws; no seed is held to a figure.

| Stage | Its forms | Constructs: standing seed (least of six) |
|---|---|---|
| M3's subset | functions, calls, the statements, constants and modules | functions 1956 (1948); by-value parameters 1742 (1735); & parameters 311 (222); &mutable parameters 325 (237); several results 69 (69); calls 754 (754); nested calls 859 (708); module calls 177 (166); recursions 248 (240); ifs 179 (151); elses 86 (76); whiles 98 (79); endless loops 108 (89); fors 128 (101); labels 78 (48); breaks 13 (7); continues 25 (14); early returns 404 (383); defers 592 (576); constants 853 (833); ternaries 1609 (1609); asserts 661 (635); compound assignments 47 (47); multiple assignments 25 (17); discards 193 (192); modules 384 (357); pressure functions 268 (236) |
| 01 structs | definitions, values, results, fields read and written to depth, copies, `==`, `&mutable` fields, a NaN field; a struct constant | structs 507 (483); struct values 474 (446); struct results 158 (144); field reads 739 (734); field writes 25 (19); copies changed 16 (11); struct comparisons 106 (106); field references 236 (225); NaN fields 137 (110); wide structs 199 (199); struct constants 150 (148) |
| 02 methods and type definitions | plain and mutable methods and their calls, chained and `this.f()`, distinct types and aliases | methods 522 (484); mutable methods 533 (479); method calls 178 (142); mutable method calls 172 (140); method chains 161 (132); this calls 161 (132); distinct types 456 (454); aliases 341 (341); alias uses 251 (243); distinct conversions 1215 (1017); distinct operations 566 (406) |
| 03 enums, `match` and `is` | enums with and without payloads, conversions, `==`, their methods, `match` and its patterns, `is`, an enum constant | enums 237 (224); enum conversions 107 (87); enum comparisons 25 (23); enum method calls 227 (192); enum mutable method calls 37 (36); match expressions 2915 (2809); match statements 132 (131); match ranges 707 (695); matches by whole ranges 47 (46); alternatives 804 (804); is tests 167 (146); enums with payloads 265 (239); case values 179 (128); bindings 346 (329); wide enums 85 (71); enum constants 150 (148) |
| 04 optionals and results | every unwrapping form, `?.`, `try` and `fail`, the guard, `must`, `==` | optional values 2994 (2624); nested optionals 91 (80); fallbacks 2004 (1807); optional steps 54 (47); mutable optional steps 85 (78); musts 282 (282); optional comparisons 26 (26); if bindings 117 (85); guards 50 (41); optional locals 77 (66); try functions 251 (237); try calls 58 (58); result functions 470 (466); result values 318 (318); result bindings 67 (49); wide optionals 89 (75) |
| 05 strings | locals, `+`, `+=`, slices, reads, comparisons, loops, `match`, interpolation, the methods, counted constants | string locals 523 (409); string joins 68 (38); string appends 65 (37); string slices 112 (81); string reads 289 (255); string comparisons 99 (75); string loops 34 (18); string matches 195 (172); string interpolations 266 (259); string methods 224 (193); counted constants 74 (60) |
| 06 arrays | dynamic and fixed arrays, their methods, loops by value and reference, elements passed, holders, trees, `split`, a scalar insert, a fixed array's element by reference and its scalar fill | array locals 641 (576); array literals 2963 (2649); array pushes 49 (40); array stores 29 (22); array reads 346 (315); array pops 22 (13); array slices 44 (28); array loops 11 (8); array comparisons 163 (124); splits 23 (17); holder locals 239 (191); holder literals 386 (364); field array methods 103 (99); field array stores 40 (25); arrays into optionals 88 (55); typed slice bounds 56 (34); range steps 57 (41); wide arrays 73 (68); fixed locals 31 (31); fixed comparisons 34 (23); fixed fields 25 (25); fixed fills 38 (29); fixed slices 42 (20); fixed empties 25 (23); array methods 20 (19); array searches 13 (9); fixed methods 38 (28); array reference loops 7 (7); element arguments 11 (9); trees built 76 (70); trees walked 69 (68); scalar inserts 141 (138); fixed references 141 (138); fixed scalar fills 141 (138) |
| 07 maps and spans | map locals and literals, inserts, removals, reads, loops by value and reference, bindings, `this`'s map, spans; maps of maps and in arrays, keyed by `bool` and an enum, `keys()` and `values()`, a map value by `&mutable` | map locals 609 (582); map literals 603 (571); map inserts 85 (85); map removals 55 (55); map reads 100 (85); map loops 16 (16); map reference loops 13 (12); map bindings 57 (57); map writes through this 20 (19); bound indexes 60 (60); span calls 53 (46); span writes 53 (46); lent passed over 7 (7); hidden passed over 69 (69); nested maps 152 (129); maps keyed 152 (129); maps listed 152 (129); map value references 152 (129) |
| 08 vectors, quaternions and matrices | the vector family, of two to four components, int vectors, quaternions, `mat3` and `mat4`; every operator row, a vector in an optional, a payload and a constant | vector calls 196 (185); integer vector calls 73 (73); vectors of two 40 (32); vectors of three 42 (36); vectors of four 40 (40); quaternion calls 73 (73); matrices of three 44 (41); matrices of four 29 (22); vector operations 73 (73); vectors held 61 (61) |
| 09 the math module | each function of floats (operations, below the table) and of vectors, through the vector family | vector calls 196 (185) |
| 10 the strings module | its calls, its parsers on every type | strings calls 51 (51); strings parses 403 (325) |
| 03's conversions, at every width | checked and saturating conversions of a float and of a uint64, and a float's fused branches | float conversions 87 (65); integer narrowings 161 (137); float branches 87 (65) |
| M4b 01 function values | a call through a parameter given a module function, an inline function or a built-in; captures of a scalar, a string, an array, a map, a struct and `this`; an inline function inside another; a scalar written back through a value; `sort_by`'s keys on a dynamic and a fixed array; a struct a value gives, declared, assigned and returned | calls through values 307 (307); inline captures 307 (307); sort keys 307 (307); built-in values 307 (307); counted captures 83 (63); struct captures 20 (10); nested inline functions 158 (153); write-backs through values 145 (145); string sort keys 96 (69); fixed sort keys 307 (307); structs from values 82 (65) |
| M4b 02 interfaces | a value converted at each place an interface is taken, members and `mutable` members called on a local, an element, a copy that shares its block and through `?.`, a distinct scalar held, an interface value captured, two distinct types of one lowered type | interface conversions 336 (307); member calls 336 (307); mutable member calls 336 (307); member calls through ?. 336 (307); held scalars 336 (307); interface captures 160 (142); two held types of one lowered type 336 (307) |
| M4b 03 generics | a function over each constraint and over an interface, a struct with methods, each instance beside the function written by hand | generics over ordered 51 (33); generics over numeric 32 (32); generics over integer 36 (25); generics over comparable 35 (27); generics over hashable 46 (27); generics over defaulted 28 (25); generics over printable 36 (22); generics over an interface 33 (20); generic structs 33 (28) |
| M4b 04 compile-time calls | a call run as a constant beside the same call at run time; a constant of every kind a constant holds, those it is made of counted with it; a constant that does each kind of charged work | constants run 59 (46); constants compared by fields 29 (11); scalars in constants 167 (157); vectors in constants 26 (26); strings in constants 64 (42); enums in constants 52 (38); optionals in constants 51 (35); structs in constants 50 (36); fixed arrays in constants 37 (22); arrays in constants 32 (27); maps in constants 37 (37); results in constants 22 (11); generic instances in constants 36 (19); empty cases last in constants 25 (21); constants searching text 16 (16); constants filling maps 26 (26); constants sorting 23 (23); constants writing floats 10 (7); constants parsing 29 (18) |
| M4b 05 how two forms meet | a use of a place, one function each, some of them run as constants too; the text of a type that holds itself (below) | uses of a place 804 (741); uses of a place run as constants 214 (186); texts of a type that holds itself 124 (89) |
| 02 the order of declarations | each file's declarations as they are written, reversed or shuffled, so a use stands above its definition as often as below it | declarations reversed 130 (116); declarations shuffled 245 (245) |

**The math module's functions**, as the census counts their productions (each written once more on a `float32` and a
`float64` by the reach family, R3): math_floor 351 (271); math_ceil 350 (273); math_trunc 351 (277); math_round 349
(271); math_sqrt 350 (271); math_fract 353 (272); math_sign 353 (268); math_radians 352 (273); math_degrees 354 (270);
math_mod 357 (266); math_step 353 (271); math_mix 359 (276); math_smoothstep 355 (267); math_sin 353 (267); math_cos 348
(268); math_tan 352 (269); math_asin 353 (268); math_acos 347 (268); math_atan 347 (276); math_exp 351 (269); math_exp2
352 (268); math_log 351 (269); math_log2 351 (268); math_log10 349 (271); math_atan2 355 (273); math_pow 354 (270).

## How two forms meet (plans/006-abstraction 05)

The table counts whether a form is written, not what it is written beside. AQ610 and AQ612 to AQ619 were all in how two
features meet, and 100,000 generated programs had drawn none of them, so the places family counts the pairs. Its rows
stand in `tests/generator/places.inc`:

- **a place or a value:** a local, a field, an element of each container, a call's result, a bound value, a captured
  one, a constant, a place beside one a reference loop or binding holds, and so on;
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
