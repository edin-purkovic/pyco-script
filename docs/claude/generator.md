# The generator's table (plans/005-data 11 R1, R2; plans/006-abstraction 05 R3, R4)

Each type and form of M4a's stages 01 to 10 and M4b's 01 to 04 against the generator's constructs that write it
(`construct_t`, tests/generator/generator.h), with each construct's count on the standing seed's 500 programs (seed
20261027, the census's draw) and its least over the reading's six seeds (the standing seed and 11743438998714834707,
814227654983141428, 6476575078499393570, 17403871549988112384, 77341958065428076), from 006-05-1's generator.
`the_census_holds_over_drawn_seeds` requires every construct over six seeds it draws; no seed is held to a figure.

| Stage | Its forms | Constructs: standing seed (least of six) |
|---|---|---|
| M3's subset | functions, calls, the statements, constants and modules | functions 1971 (1932); by-value parameters 1745 (1727); & parameters 289 (245); &mutable parameters 323 (245); several results 89 (68); calls 745 (745); nested calls 719 (719); module calls 176 (167); recursions 248 (240); ifs 174 (154); elses 91 (91); whiles 105 (77); endless loops 102 (85); fors 133 (96); labels 80 (45); breaks 12 (7); continues 19 (13); early returns 368 (368); defers 609 (586); constants 853 (833); ternaries 1608 (1608); asserts 643 (633); compound assignments 53 (49); multiple assignments 24 (19); discards 181 (181); modules 384 (357); pressure functions 268 (236) |
| 01 structs | definitions, values, results, fields read and written to depth, copies, `==`, `&mutable` fields, a NaN field; a struct constant | structs 507 (483); struct values 456 (432); struct results 160 (125); field reads 739 (637); field writes 20 (15); copies changed 13 (11); struct comparisons 97 (97); field references 242 (235); NaN fields 141 (110); wide structs 202 (202); struct constants 153 (153) |
| 02 methods and type definitions | plain and mutable methods and their calls, chained and `this.f()`, distinct types and aliases | methods 525 (480); mutable methods 531 (478); method calls 182 (153); mutable method calls 179 (150); method chains 163 (142); this calls 163 (142); distinct types 456 (454); aliases 341 (341); alias uses 247 (247); distinct conversions 1075 (1075); distinct operations 444 (444) |
| 03 enums, `match` and `is` | enums with and without payloads, conversions, `==`, their methods, `match` and its patterns, `is`, an enum constant | enums 255 (228); enum conversions 108 (83); enum comparisons 27 (25); enum method calls 210 (183); enum mutable method calls 38 (33); match expressions 2922 (2731); match statements 121 (121); match ranges 712 (652); matches by whole ranges 44 (44); alternatives 848 (785); is tests 173 (145); enums with payloads 245 (233); case values 165 (112); bindings 307 (307); wide enums 93 (71); enum constants 153 (153) |
| 04 optionals and results | every unwrapping form, `?.`, `try` and `fail`, the guard, `must`, `==` | optional values 2955 (2556); nested optionals 86 (86); fallbacks 2019 (1768); optional steps 45 (44); mutable optional steps 86 (83); musts 281 (271); optional comparisons 27 (27); if bindings 121 (81); guards 50 (38); optional locals 74 (70); try functions 251 (237); try calls 64 (53); result functions 470 (466); result values 343 (343); result bindings 70 (39); wide optionals 89 (77) |
| 05 strings | locals, `+`, `+=`, slices, reads, comparisons, loops, `match`, interpolation, the methods, counted constants | string locals 525 (404); string joins 66 (38); string appends 62 (43); string slices 97 (87); string reads 309 (260); string comparisons 102 (81); string loops 32 (25); string matches 195 (176); string interpolations 287 (249); string methods 218 (197); counted constants 73 (61) |
| 06 arrays | dynamic and fixed arrays, their methods, loops by value and reference, elements passed, holders, trees, `split`, a scalar insert, a fixed array's element by reference and its scalar fill | array locals 676 (552); array literals 3059 (2728); array pushes 60 (36); array stores 33 (18); array reads 352 (311); array pops 19 (16); array slices 43 (32); array loops 12 (7); array comparisons 161 (130); splits 26 (22); holder locals 233 (187); holder literals 411 (346); field array methods 107 (102); field array stores 41 (32); arrays into optionals 84 (60); typed slice bounds 50 (39); range steps 57 (37); wide arrays 74 (62); fixed locals 26 (26); fixed comparisons 23 (21); fixed fields 33 (26); fixed fills 43 (27); fixed slices 38 (25); fixed empties 30 (26); array methods 18 (17); array searches 16 (6); fixed methods 36 (30); array reference loops 7 (7); element arguments 10 (7); trees built 70 (70); trees walked 87 (66); scalar inserts 147 (137); fixed references 147 (137); fixed scalar fills 147 (137) |
| 07 maps and spans | map locals and literals, inserts, removals, reads, loops by value and reference, bindings, `this`'s map, spans; maps of maps and in arrays, keyed by `bool` and an enum, `keys()` and `values()`, a map value by `&mutable` | map locals 596 (534); map literals 590 (528); map inserts 98 (96); map removals 52 (52); map reads 103 (80); map loops 20 (18); map reference loops 9 (9); map bindings 70 (55); map writes through this 27 (19); bound indexes 62 (62); span calls 52 (42); span writes 52 (42); lent passed over 10 (8); hidden passed over 81 (62); nested maps 156 (128); maps keyed 156 (128); maps listed 156 (128); map value references 156 (128) |
| 08 vectors, quaternions and matrices | the vector family, of two to four components, int vectors, quaternions, `mat3` and `mat4`; every operator row, a vector in an optional, a payload and a constant | vector calls 202 (178); integer vector calls 79 (68); vectors of two 38 (35); vectors of three 40 (32); vectors of four 49 (38); quaternion calls 79 (68); matrices of three 45 (42); matrices of four 34 (20); vector operations 79 (68); vectors held 68 (63) |
| 09 the math module | each function of floats (operations, below the table) and of vectors, through the vector family | vector calls 202 (178) |
| 10 the strings module | its calls, its parsers on every type | strings calls 61 (53); strings parses 400 (335) |
| 03's conversions, at every width | checked and saturating conversions of a float and of a uint64, and a float's fused branches | float conversions 85 (62); integer narrowings 159 (140); float branches 85 (62) |
| M4b 01 function values | a call through a parameter given a module function, an inline function or a built-in; captures of a scalar, a string, an array, a map, a struct and `this`; an inline function inside another; a scalar written back through a value; `sort_by`'s keys on a dynamic and a fixed array; a struct a value gives, declared, assigned and returned | calls through values 318 (318); inline captures 318 (318); sort keys 318 (318); built-in values 318 (318); counted captures 88 (61); struct captures 20 (9); nested inline functions 163 (154); write-backs through values 147 (147); string sort keys 92 (66); fixed sort keys 318 (318); structs from values 83 (65) |
| M4b 02 interfaces | a value converted at each place an interface is taken, members and `mutable` members called on a local, an element, a copy that shares its block and through `?.`, a distinct scalar held, an interface value captured, two distinct types of one lowered type | interface conversions 361 (311); member calls 361 (311); mutable member calls 361 (311); member calls through ?. 361 (311); held scalars 361 (311); interface captures 177 (147); two held types of one lowered type 361 (311) |
| M4b 03 generics | a function over each constraint and over an interface, a struct with methods, each instance beside the function written by hand | generics over ordered 53 (32); generics over numeric 33 (28); generics over integer 35 (27); generics over comparable 39 (28); generics over hashable 44 (31); generics over defaulted 28 (25); generics over printable 37 (23); generics over an interface 33 (20); generic structs 41 (28) |
| M4b 04 compile-time calls | a call run as a constant beside the same call at run time; a constant of every kind a constant holds, those it is made of counted with it; a constant that does each kind of charged work | constants run 62 (45); constants compared by fields 30 (13); scalars in constants 151 (151); vectors in constants 39 (37); strings in constants 61 (49); enums in constants 59 (47); optionals in constants 49 (35); structs in constants 38 (38); fixed arrays in constants 31 (29); arrays in constants 35 (29); maps in constants 36 (36); results in constants 17 (12); generic instances in constants 35 (21); empty cases last in constants 28 (19); constants searching text 21 (18); constants filling maps 27 (25); constants sorting 21 (21); constants writing floats 9 (9); constants parsing 26 (14) |
| 02 the order of declarations | each file's declarations as they are written, reversed or shuffled, so a use stands above its definition as often as below it | declarations reversed 124 (108); declarations shuffled 266 (241) |

**The math module's functions**, as the census counts their productions (each written once more on a `float32` and a
`float64` by the reach family, R3): math_floor 368 (281); math_ceil 362 (280); math_trunc 362 (278); math_round 367
(279); math_sqrt 362 (280); math_fract 371 (279); math_sign 364 (279); math_radians 365 (279); math_degrees 365 (283);
math_mod 375 (278); math_step 369 (283); math_mix 371 (276); math_smoothstep 368 (281); math_sin 362 (278); math_cos 361
(281); math_tan 365 (276); math_asin 368 (278); math_acos 361 (279); math_atan 365 (279); math_exp 363 (275); math_exp2
363 (277); math_log 366 (277); math_log2 366 (278); math_log10 363 (277); math_atan2 366 (286); math_pow 367 (281).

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

## What holds M4b's verifier rules and instructions

M4b added eighteen rules and eight instructions. Generated programs dispatch all eight: `function_make`,
`function_make_captures`, `call_function`, `fixed_sort_by`, `interface_make`, `interface_make_scalar`, `member_call`
and `member_call_mutable`. Each rule is broken alone by a case of the bytecode suite (`rule_check.py`), and the
bytecode fuzz's `function_value` and `interface` kinds aim at eight of them:

- **Aimed at, and held by a case:** `record_signature`, `record_member`, `method_table`, `method_table_function`,
  `call_signature`, `make_function`, `make_table`, `call_member`.
- **Held by a case alone:** `signature_types`, `signature_counts`, `signature_modes`, `signature_slots`, `call_value`,
  `make_signature`, `function_unmade`, `function_unconsumed`, `function_remade`, `function_source`.
