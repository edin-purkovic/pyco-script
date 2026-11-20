# The generator's table (plans/005-data 11 R1, R2)

Each type and form of stages 01 to 10 against the generator's constructs that write it (`construct_t`,
tests/generator/generator.h), with each construct's count on the standing seed's 500 programs (seed 20261027, the
census's draw) and its least over the reading's six seeds (the standing seed and 11743438998714834707,
814227654983141428, 6476575078499393570, 17403871549988112384, 77341958065428076), from 11-1's generator.
`the_census_holds_over_drawn_seeds` requires every construct over six seeds it draws; no seed is held to a figure.

| Stage | Its forms | Constructs: standing seed (least of six) |
|---|---|---|
| M3's subset | functions, calls, the statements, constants and modules | functions 1961 (1945); by-value parameters 1730 (1694); & parameters 293 (215); &mutable parameters 312 (240); several results 82 (65); calls 808 (789); nested calls 803 (728); module calls 178 (146); recursions 248 (240); ifs 165 (155); elses 79 (79); whiles 105 (89); endless loops 106 (84); fors 114 (87); labels 70 (54); breaks 15 (10); continues 20 (11); early returns 413 (387); defers 602 (576); constants 855 (833); ternaries 1635 (1635); asserts 622 (622); compound assignments 46 (46); multiple assignments 23 (15); discards 194 (185); modules 384 (357); pressure functions 268 (236) |
| 01 structs | definitions, values, results, fields read and written to depth, copies, `==`, `&mutable` fields, a NaN field; a struct constant | structs 506 (483); struct values 427 (403); struct results 153 (130); field reads 670 (642); field writes 15 (14); copies changed 19 (11); struct comparisons 101 (101); field references 232 (232); NaN fields 126 (117); wide structs 212 (197); struct constants 150 (150) |
| 02 methods and type definitions | plain and mutable methods and their calls, chained and `this.f()`, distinct types and aliases | methods 538 (494); mutable methods 530 (492); method calls 161 (147); mutable method calls 160 (143); method chains 148 (138); this calls 148 (138); distinct types 454 (454); aliases 342 (342); alias uses 255 (243); distinct conversions 1259 (1259); distinct operations 505 (505) |
| 03 enums, `match` and `is` | enums with and without payloads, conversions, `==`, their methods, `match` and its patterns, `is`, an enum constant | enums 258 (230); enum conversions 118 (98); enum comparisons 36 (25); enum method calls 215 (196); enum mutable method calls 41 (40); match expressions 2895 (2793); match statements 116 (116); match ranges 727 (684); matches by whole ranges 45 (45); alternatives 853 (837); is tests 153 (143); enums with payloads 251 (231); case values 143 (132); bindings 329 (305); wide enums 100 (57); enum constants 150 (150) |
| 04 optionals and results | every unwrapping form, `?.`, `try` and `fail`, the guard, `must`, `==` | optional values 3070 (2544); nested optionals 84 (84); fallbacks 2077 (1803); optional steps 55 (51); mutable optional steps 77 (77); musts 324 (291); optional comparisons 36 (29); if bindings 119 (84); guards 53 (36); optional locals 89 (67); try functions 251 (237); try calls 77 (64); result functions 470 (466); result values 304 (304); result bindings 56 (51); wide optionals 84 (75) |
| 05 strings | locals, `+`, `+=`, slices, reads, comparisons, loops, `match`, interpolation, the methods, counted constants | string locals 518 (429); string joins 67 (35); string appends 44 (32); string slices 101 (79); string reads 266 (266); string comparisons 99 (92); string loops 30 (18); string matches 198 (177); string interpolations 273 (263); string methods 209 (203); counted constants 75 (63) |
| 06 arrays | dynamic and fixed arrays, their methods, loops by value and reference, elements passed, holders, trees, `split`, a scalar insert, a fixed array's element by reference and its scalar fill | array locals 659 (587); array literals 2907 (2821); array pushes 55 (48); array stores 26 (14); array reads 316 (316); array pops 21 (14); array slices 45 (38); array loops 10 (7); array comparisons 171 (140); splits 24 (23); holder locals 210 (182); holder literals 359 (359); field array methods 96 (93); field array stores 35 (33); arrays into optionals 70 (70); typed slice bounds 49 (40); range steps 53 (47); wide arrays 72 (59); fixed locals 35 (22); fixed comparisons 31 (30); fixed fields 33 (29); fixed fills 28 (28); fixed slices 42 (25); fixed empties 40 (29); array methods 16 (13); array searches 11 (9); fixed methods 25 (25); array reference loops 9 (5); element arguments 22 (8); trees built 79 (69); trees walked 81 (63); scalar inserts 146 (131); fixed references 146 (131); fixed scalar fills 146 (131) |
| 07 maps and spans | map locals and literals, inserts, removals, reads, loops by value and reference, bindings, `this`'s map, spans; maps of maps and in arrays, keyed by `bool` and an enum, `keys()` and `values()`, a map value by `&mutable` | map locals 594 (563); map literals 589 (554); map inserts 112 (93); map removals 75 (52); map reads 88 (86); map loops 14 (13); map reference loops 17 (9); map bindings 59 (54); map writes through this 32 (20); bound indexes 63 (57); span calls 48 (48); span writes 48 (48); lent passed over 10 (7); hidden passed over 78 (61); nested maps 151 (137); maps keyed 151 (137); maps listed 151 (137); map value references 151 (137) |
| 08 vectors, quaternions and matrices | the vector family, of two to four components, int vectors, quaternions, `mat3` and `mat4`; every operator row, a vector in an optional, a payload and a constant | vector calls 198 (185); integer vector calls 75 (68); vectors of two 45 (37); vectors of three 39 (32); vectors of four 37 (33); quaternion calls 75 (68); matrices of three 49 (35); matrices of four 26 (22); vector operations 75 (68); vectors held 63 (60) |
| 09 the math module | each function of floats (operations, below the table) and of vectors, through the vector family | vector calls 198 (185) |
| 10 the strings module | its calls, its parsers on every type | strings calls 60 (55); strings parses 393 (337) |
| 03's conversions, at every width | checked and saturating conversions of a float and of a uint64, and a float's fused branches | float conversions 78 (68); integer narrowings 154 (143); float branches 78 (68) |

**The math module's functions**, as the census counts their productions (each written once more on a `float32` and a
`float64` by the reach family, R3): math_floor 317 (288); math_ceil 313 (285); math_trunc 318 (286); math_round 317
(283); math_sqrt 321 (281); math_fract 318 (286); math_sign 317 (283); math_radians 312 (287); math_degrees 315 (291);
math_mod 321 (292); math_step 326 (292); math_mix 323 (288); math_smoothstep 331 (293); math_sin 315 (288); math_cos 314
(287); math_tan 318 (290); math_asin 321 (283); math_acos 313 (284); math_atan 319 (285); math_exp 312 (285); math_exp2
320 (285); math_log 316 (282); math_log2 315 (286); math_log10 319 (285); math_atan2 320 (289); math_pow 315 (286).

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
