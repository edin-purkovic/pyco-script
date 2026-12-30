# The generator's table (plans/005-data 11 R1, R2; plans/006-abstraction 05 R3, R4)

Each type and form of M4a's stages 01 to 10 and M4b's 01 to 04 against the generator's constructs that write it
(`construct_t`, tests/generator/generator.h), with each construct's count on the standing seed's 500 programs (seed
20261027, the census's draw) and its least over the reading's six seeds (the standing seed and 11743438998714834707,
814227654983141428, 6476575078499393570, 17403871549988112384, 77341958065428076), from 006-05-3's generator.
`the_census_holds_over_drawn_seeds` requires every construct over six seeds it draws; no seed is held to a figure.

| Stage | Its forms | Constructs: standing seed (least of six) |
|---|---|---|
| M3's subset | functions, calls, the statements, constants and modules | functions 1973 (1933); by-value parameters 1759 (1726); & parameters 313 (224); &mutable parameters 329 (222); several results 71 (68); calls 792 (767); nested calls 912 (706); module calls 174 (171); recursions 248 (240); ifs 181 (147); elses 91 (78); whiles 102 (78); endless loops 110 (91); fors 122 (99); labels 76 (40); breaks 16 (10); continues 21 (11); early returns 404 (384); defers 603 (591); constants 853 (833); ternaries 1646 (1646); asserts 672 (621); compound assignments 47 (47); multiple assignments 25 (17); discards 192 (187); modules 384 (357); pressure functions 268 (236) |
| 01 structs | definitions, values, results, fields read and written to depth, copies, `==`, `&mutable` fields, a NaN field; a struct constant | structs 507 (483); struct values 501 (435); struct results 158 (139); field reads 734 (704); field writes 27 (16); copies changed 16 (11); struct comparisons 112 (112); field references 274 (256); NaN fields 160 (119); wide structs 243 (211); struct constants 173 (164) |
| 02 methods and type definitions | plain and mutable methods and their calls, chained and `this.f()`, distinct types and aliases | methods 519 (484); mutable methods 531 (486); method calls 199 (160); mutable method calls 199 (154); method chains 182 (145); this calls 182 (145); distinct types 456 (454); aliases 341 (341); alias uses 243 (243); distinct conversions 1196 (1103); distinct operations 539 (453) |
| 03 enums, `match` and `is` | enums with and without payloads, conversions, `==`, their methods, `match` and its patterns, `is`, an enum constant | enums 236 (222); enum conversions 94 (91); enum comparisons 26 (26); enum method calls 212 (188); enum mutable method calls 37 (37); match expressions 2925 (2789); match statements 136 (123); match ranges 717 (698); matches by whole ranges 53 (43); alternatives 795 (791); is tests 154 (150); enums with payloads 264 (236); case values 160 (136); bindings 336 (336); wide enums 89 (75); enum constants 173 (164) |
| 04 optionals and results | every unwrapping form, `?.`, `try` and `fail`, the guard, `must`, `==` | optional values 3065 (2641); nested optionals 91 (84); fallbacks 2064 (1809); optional steps 60 (43); mutable optional steps 98 (81); musts 280 (280); optional comparisons 30 (29); if bindings 129 (89); guards 47 (43); optional locals 80 (71); try functions 251 (237); try calls 62 (62); result functions 470 (466); result values 309 (309); result bindings 56 (50); wide optionals 93 (82) |
| 05 strings | locals, `+`, `+=`, slices, reads, comparisons, loops, `match`, interpolation, the methods, counted constants | string locals 527 (404); string joins 64 (40); string appends 64 (34); string slices 123 (74); string reads 280 (262); string comparisons 97 (81); string loops 39 (18); string matches 201 (176); string interpolations 293 (255); string methods 224 (197); counted constants 75 (62) |
| 06 arrays | dynamic and fixed arrays, their methods, loops by value and reference, elements passed, holders, trees, `split`, a scalar insert, a fixed array's element by reference and its scalar fill | array locals 670 (587); array literals 2997 (2803); array pushes 52 (43); array stores 34 (17); array reads 333 (322); array pops 24 (13); array slices 43 (34); array loops 13 (9); array comparisons 167 (128); splits 27 (16); holder locals 228 (183); holder literals 384 (384); field array methods 103 (102); field array stores 36 (28); arrays into optionals 84 (59); typed slice bounds 53 (44); range steps 54 (46); wide arrays 66 (66); fixed locals 32 (32); fixed comparisons 42 (32); fixed fields 23 (23); fixed fills 34 (27); fixed slices 47 (25); fixed empties 30 (30); array methods 19 (18); array searches 17 (11); fixed methods 43 (31); array reference loops 8 (8); element arguments 12 (8); trees built 93 (76); trees walked 77 (77); scalar inserts 169 (153); fixed references 169 (153); fixed scalar fills 169 (153) |
| 07 maps and spans | map locals and literals, inserts, removals, reads, loops by value and reference, bindings, `this`'s map, spans; maps of maps and in arrays, keyed by `bool` and an enum, `keys()` and `values()`, a map value by `&mutable` | map locals 622 (573); map literals 613 (563); map inserts 94 (90); map removals 58 (58); map reads 102 (82); map loops 18 (16); map reference loops 12 (11); map bindings 62 (51); map writes through this 46 (32); bound indexes 70 (66); span calls 107 (85); span writes 107 (85); lent passed over 10 (6); hidden passed over 75 (57); nested maps 178 (145); maps keyed 178 (145); maps listed 178 (145); map value references 178 (145) |
| 08 vectors, quaternions and matrices | the vector family, of two to four components, int vectors, quaternions, `mat3` and `mat4`; every operator row, a vector in an optional, a payload and a constant | vector calls 228 (218); integer vector calls 105 (100); vectors of two 59 (46); vectors of three 54 (43); vectors of four 63 (51); quaternion calls 105 (100); matrices of three 65 (65); matrices of four 40 (30); vector operations 105 (100); vectors held 89 (85) |
| 09 the math module | each function of floats (operations, below the table) and of vectors, through the vector family | vector calls 228 (218) |
| 10 the strings module | its calls, its parsers on every type | strings calls 49 (49); strings parses 466 (354) |
| 03's conversions, at every width | checked and saturating conversions of a float and of a uint64, and a float's fused branches | float conversions 105 (72); integer narrowings 187 (153); float branches 105 (72) |
| M4b 01 function values | a call through a parameter given a module function, an inline function or a built-in; captures of a scalar, a string, an array, a map, a struct and `this`; an inline function inside another; a scalar written back through a value; `sort_by`'s keys on a dynamic and a fixed array; a struct a value gives, declared, assigned and returned | calls through values 359 (354); inline captures 359 (354); sort keys 359 (354); built-in values 359 (354); counted captures 101 (73); struct captures 21 (10); nested inline functions 185 (164); write-backs through values 160 (160); string sort keys 109 (72); fixed sort keys 359 (354); structs from values 89 (79) |
| M4b 02 interfaces | a value converted at each place an interface is taken, members and `mutable` members called on a local, an element, a copy that shares its block and through `?.`, a distinct scalar held, an interface value captured, two distinct types of one lowered type | interface conversions 393 (332); member calls 393 (332); mutable member calls 393 (332); member calls through ?. 393 (332); held scalars 393 (332); interface captures 194 (163); two held types of one lowered type 393 (332) |
| M4b 03 generics | a function over each constraint and over an interface, a struct with methods, each instance beside the function written by hand | generics over ordered 58 (35); generics over numeric 34 (32); generics over integer 43 (27); generics over comparable 41 (29); generics over hashable 52 (29); generics over defaulted 31 (26); generics over printable 43 (21); generics over an interface 37 (18); generic structs 36 (30) |
| M4b 04 compile-time calls | a call run as a constant beside the same call at run time; a constant of every kind a constant holds, those it is made of counted with it; a constant that does each kind of charged work | constants run 58 (46); constants compared by fields 29 (11); scalars in constants 158 (158); vectors in constants 36 (34); strings in constants 63 (46); enums in constants 56 (43); optionals in constants 46 (35); structs in constants 50 (37); fixed arrays in constants 39 (26); arrays in constants 33 (26); maps in constants 33 (33); results in constants 22 (10); generic instances in constants 38 (18); empty cases last in constants 26 (20); constants searching text 14 (14); constants filling maps 18 (18); constants sorting 16 (16); constants writing floats 12 (5); constants parsing 23 (16); constants stepping through optionals 27 (18) |
| M4b 05 a constant's table | a table of rows a constant holds, `[N]row`, a struct's field, `[]row`, `[int: row]` or `?row`, each read by the run's index beside the same read of the table made as it runs | tables of rows in constants 26 (26); tables of wide rows in constants 13 (12); tables of several filled rows in constants 14 (11); tables of one row repeated in constants 5 (4) |
| M4b 05 what a constant runs | every operation of one scalar type, and the statements of the program's own families, each in a function that a constant and the run both call | operations of a type in constants 136 (114); families in constants 126 (93) |
| M4b 05 how two forms meet | a use of a place, one function each, some of them run as constants too; the text of a type that holds itself (below) | uses of a place 800 (742); uses of a place run as constants 219 (197); texts of a type that holds itself 128 (89) |
| M4b 14 whole functions as instances | with generics on, half of the functions drawn, a module's and a recursive one's among them, written `f_N[Z](_z Z, ...)` and called with a constant for `_z`, so all their statements are checked and built as an instance's; a distinct integer shifted or rotated by a constant in one of five forms (AQ682) | functions as instances; shifts by constants (drawn since 007/01, whose counts of seed 7732396356984275435's 500 programs are 336 and 109) |
| 02 the order of declarations | each file's declarations as they are written, reversed or shuffled, so a use stands above its definition as often as below it | declarations reversed 113 (113); declarations shuffled 262 (238) |

**The math module's functions**, as the census counts their productions (each written once more on a `float32` and a
`float64` by the reach family, R3): math_floor 398 (278); math_ceil 400 (278); math_trunc 397 (280); math_round 398
(278); math_sqrt 398 (276); math_fract 402 (279); math_sign 402 (274); math_radians 402 (275); math_degrees 402 (277);
math_mod 404 (272); math_step 402 (276); math_mix 405 (281); math_smoothstep 401 (275); math_sin 399 (272); math_cos 395
(273); math_tan 400 (275); math_asin 400 (274); math_acos 395 (274); math_atan 395 (281); math_exp 397 (273); math_exp2
399 (274); math_log 399 (276); math_log2 402 (273); math_log10 399 (273); math_atan2 402 (277); math_pow 402 (275).

## How two forms meet (plans/006-abstraction 05)

The table counts whether a form is written, not what it is written beside. AQ610 and AQ612 to AQ619 were all in how two
features meet, and 100,000 generated programs had drawn none of them, so the places family counts the pairs. Its rows
stand in `tests/generator/places.inc`:

- **a place or a value:** a local, a field, an element of each container, a call's result, a bound value, a captured
  one, a constant, whole, by a field, by an index the run gives and past 1,024 bytes (05 R16), a place beside one a
  reference loop or binding holds, an optional's value through `?.` behind a field, an element, a map's index, a
  constant or another step, and so on;
- **a use of it:** the step, the write or the operand taken of it, of one of 46 kinds, on 22 types;
- **the other part of the expression,** in the uses that have one: it writes a field beside the place, or the variable a
  value was read from (a path in parentheses, a conversion, `must`, `try`). AQ630 to AQ634 were in what another
  argument did while the place was found; and in the uses of two kinds it writes the place itself: a compound
  assignment whose value writes its target, of each type a compound operator takes, and an operand, an argument or an
  element read before a later one writes what it was read from (04's order, AQ679).

One function is written for a pair, with its worked-out value and what it must leave as it was, and `main` calls it
under an assertion. A pair the language takes is drawn like any other, and one it refuses is never drawn.
`every_place_meets_every_use_of_it` draws programs until each pair is due 21 times and fails on a pair with none. The
family also writes the text of a type that holds itself, through one to three steps, each step the type written and
each holder a struct or an enum.

A place or a use the language gains is a row here, not a program of its own.

## A host's module, drawn with its program (plans/007-boundary 07-4)

With `FEATURE_HOST` half of the programs of a caller that hosts what it draws (`options_t::hosted`) import a module that
was drawn with them, a table (`tests/drawn_module/drawn_module.h`). The table says what the module declares and, step by
step, what each of its functions does. Two write it out, each apart from the other: `serve.cpp` does it as a host, over
the public header alone, and `host_module.cpp` writes it as a function of the script's, its twin. A function `h_<n>`
calls both with the same values, under an assertion that they gave and wrote the same.

- **What a function may be:** a function, a method, a property's getter or setter or an event. It is `pure`, reads,
  writes or may call the script, and may raise the module's trap. Its parameters go by value, `&` or `&mutable`, or as a
  span, and one of them may be a function of the script's.
- **What a value of the module's may be:** each scalar, a string, a vector, `quat`, `mat3`, `mat4`, an enum, a
  handle, a struct with gaps between its fields, an optional, a fixed array, an array and a map of these, and as a
  result alone `T or E`.
- **The forms of a call** (`host_form_t`): its arguments locals, values made where the call stands, fields of a local or
  elements of arrays; in a loop, in a `defer`, on parameters lent on, in an inline function, through a parameter it was
  given to, in a generic's instance, in a method on the fields of `this`, and through an interface.
  `the_host_family_draws_every_pair` holds that each kind of function meets each form that fits it.
- **With no twin,** among everything else a program does: functions whose result says how often the module was written,
  a property and an event. The runs are held to each other by what they give and by what the module was told, so a call
  that one level lets go is seen.

What a host's module can offer that none of these has is a row of the table, with its step in both writers.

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

The charging VM runs a program's constants, and the entries that have a work budget, as the oracles and the walk give
some. Of a program's constants, two functions do there what a run does elsewhere (AQ670), each called by a constant
and by the run and held one value, each in half of the programs that plant no trap:

- **every operation of one drawn scalar type:** its operators, its comparisons as values and as branches, against a
  register and a constant, and its conversions to every other type. `the_drawn_work_ends_far_under_the_limit` runs each
  type's at its edges;
- **the statements of the program's own families,** each drawn one time in two: the fixed, tree, wide, counter, span,
  vector and reach families. The same case holds a drawn program of each under a fourth of the tests' limit. The fixed
  family's worst statement, which it holds by itself, takes 108,601 of those 262,144 steps.

The coverage run counts the charging VM's dispatches a generated program, as it counts the run's, at the same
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
