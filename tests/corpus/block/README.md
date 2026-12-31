# The block target's corpus

Past failures of the coverage-guided block target (`blocks_fuzzed_by_coverage`, plans/003 10 R20), each reduced and
kept here once its fix is in, so it never comes back; and the input that caught a sampled reversion of the verifier
(10-3-2's step 4), which fails with that reversion's edit and passes without it. `the_block_corpus_still_holds` (the
spec suite) runs every `.block` file here through `fuzz_block` each time, listing the directory at run time
(`test::list_files`), so a file added runs with no other change and changes no binary. This file is not one.

- **Its first line,** `# broke: <check> at <snapshot>, <seed>/<input>`: the check that failed (the failure's signature,
  as `--fuzz-reduce` prints it), the snapshot it failed at, and the long run's seed and input count that found it.
- **Its second line,** `# verdict: accepted` or `# verdict: rejected by <rule>`: the verifier's verdict the block must
  keep (AQ73). The replay holds it, so a block that stops reaching its rule, by the format's version or any other
  check that now comes first, fails the case, named, instead of passing as checked.
- **Then the block,** its bytes in hex, two digits a byte, whitespace between them as it falls, since a block is no
  text. The input is the one `--fuzz-reduce` wrote, so it fails as the run's input did on the code before the fix.
- **A change to the block format's version remakes every block here in the same change** (AQ73: 005/01-2's version 3
  left `debug_paths_past_their_size.block` at version 2, rejected by `version` and checking nothing until 01-2c), each
  keeping its defect and its verdict. That block, remade at version 3 by hand: each function's record given its three
  new words, zero (slots_first, slots_count, memory_size), the five new sections empty after `paths`, which stays
  five bytes, so a read past it still runs past the block. At version 4 (005/03-2: a record's third word, its kind)
  its version byte alone changed, since its records section is empty. At version 5 (005/05-1: strings and each
  function's counted slots) each function's record gained its two new words, zero (counted_first, counted_count), and
  the two new sections, the strings' directory and bytes, are empty after `memory_bytes`, the block laid out again as
  `lay_out_block` lays it out. At version 6 (005/05-2: the text forms, their children, formats and names) the header
  gained the four new sections' extents, the four empty after `strings`, and every section moved by them, laid out
  again as `lay_out_block` lays it out. At version 7 (005/06-1: the program's arrays) the header gained the two new
  sections' extents, the arrays' directory and bytes, both empty after `text_names`, and every section moved by the
  16 bytes, laid out again as `lay_out_block` lays it out, each section's bytes as they were. At version 8
  (005/06-2a: a struct constant's nodes, plans/005-data 06 R36) the header gained one section's extent, the constants'
  references, empty after `array_bytes`, and every section moved by its 8 bytes, laid out again as `lay_out_block` lays
  it out, each section's bytes as they were; its struct constants' section is empty, so a constant's two new words
  change nothing in it. At version 9 (005/06-2b: a record's fourth word, a fixed array's length) its version byte alone
  changed, since its records section is empty, and at version 10 (005/06-2c: the extended page's codes, moved by the
  methods' rows) its version byte alone again, since its code holds no extended instruction, and at version 11
  (005/06 R41: the extended page's `constant_address`, each constant's cell made at verify) its version byte alone,
  and at version 12 (005/06-3: an element's reference rows, before `constant_address` on the extended page) its
  version byte alone again, since its code holds no extended instruction. At version 13 (005/07-1: maps, their
  records, rows and the program's maps) every block here was remade by a scratch tool: the header gained the two new
  sections' extents, the maps' directory and bytes, both empty after `constant_references`; every section moved by the
  16 bytes, laid out again as `lay_out_block` lays it out, each section's bytes as they were; and each instruction
  decoded by 501a854's tables and encoded again by its name, since the map rows moved the primary codes after
  `fixed_slice` and the extended codes after `fixed_swap`. Each decodes by the new tables to the instructions it held,
  each 16 bytes on: `debug_paths_past_their_size.block`'s 17 with no word changed, each `wide_text_appended_whole`
  block's 43 with 15 words recoded. At version 14 (006/01-1: the signatures, the function record and `call_function`,
  which moved the primary codes after `call`, `extended` among them) every block here was remade by a scratch tool the
  same way: the header gained the two new sections' extents, the signatures and their slots, both empty after
  `map_bytes`; every section moved by the 16 bytes, each section's bytes as they were; and each instruction decoded by
  b7bd7db's table, the one the replay held them by, and encoded again by its name:
  `debug_paths_past_their_size.block`'s 17 with no word changed, `element_holder_unwritten.block`'s 62 with 17
  recoded, `record_copied_over_its_holder.block`'s 75 with 25, and each `wide_text_appended_whole` block's 43 with 15.
  At version 15 (006/01-2: the fingerprint's rule, AQ385, and a function's record's 29th word, `flags`, its mark of no
  source, R24) every block here was remade by a scratch tool: each function's record given its new word, zero, and
  the sections laid out again as `lay_out_block` lays them out, each section's bytes as they were. At version 16
  (006/02-1: the interface record, its slot and the method tables) every block here was remade by a scratch tool: the
  header gained the two new sections' extents, the method tables and their functions, both empty after
  `signature_slots`, and every section moved by the 16 bytes, each section's bytes as they were; no instruction was
  recoded, since each new row is last on its page and no code moved. At version 17 (006/05-1-3: `optional_value_mutable`,
  last on its page) every block here has its version's byte alone changed. At versions 18 to 20 (006/05 R16;
  007/01-1: sections at multiples of 16, and what a program uses of its host; 007/02-1: its host's functions and traps)
  every block was remade by a scratch tool at 19 and at 20: the header gained four sections' extents each time, those of
  20 before `host_names`, all of them empty, and the sections were laid out again as `lay_out_block` lays them out, each
  section's bytes as they were; no code moved. At version 26 (007/07-8: `release`, which stands before `array_length` on
  the primary page) each instruction was decoded by the table before it and encoded again by its name, every other byte
  but the version's as it was: `element_holder_unwritten.block`'s 62 with 26 recoded,
  `record_copied_over_its_holder.block`'s 75 with 30, each `wide_text_appended_whole` block's 43 with 15, and
  `debug_paths_past_their_size.block`'s 17 with none. At version 27 (008/01-2: the rows of 8 and 16 bits typed, which
  moved every primary code, and 37 rows moved to the primary page) each instruction was decoded and encoded again the
  same way, every other byte but the version's as it was: the 62, 75, 43 and 43 rows of the four with 10, 22, 10 and 10
  of them on the primary page now, and `debug_paths_past_their_size.block`'s 17 with 16 recoded, the word that a
  mutation left zero reading `add_int32` where it read `add_int8`. At version 28 (008/01-3: the two rows of a loop's
  round, after `branch_false` on the primary page) each was recoded by name once more, every other byte but the
  version's as it was. At version 29 (008/02-3: a case's payload read where it lies and a case made of a scalar, three
  rows after `unpack_case` on the primary page) the same again, and at version 30 (008/03-1: a return of one scalar and
  of none, two rows after `return_values`). At version 31 (008/03-3: the row that counts inlined calls, after `step`)
  each was recoded the same way, then given two empty sections after `slots` and four zero words at the end of each
  function's record, and its sections were laid out again as `lay_out_block` lays them out, each one's bytes as they were. At version 32 (008/04-3: a row after
  `subtract_immediate_uint64`) each was recoded once more, and each load of an immediate given what stands above it. At version 33
  (008/04-4: four rows after `round_less_int32_short`) at 34 (008/04-5: two after `remainder_immediate_int32`), at 35 (008/06-2: a rule, and no code moved) and at 36
  (008/06-4: six rows, the last of the extended page) each was
  recoded the same way.
- **`wide_text_appended_whole.block` and `wide_text_appended_whole_2.block`** (AQ200): the coverage long runs' inputs
  on 9fab195, blocks_3's and blocks_4's, each as its run's mapped file kept it, unreduced (the reducer's candidates took
  about 5 s each, nearly all of it the target's seeds), its version byte made 12 by hand, every instruction the same at
  both versions by the disassembler. Each `main` appends a 32,512- or 32,768-wide `text` of an `int` to a string each
  step and then that whole string into an emptied one, which made 17.2 and 17.3 GB under the budget and the live cap
  and passed the hang bound; each now passes, a run past the input's work (differential's WORK_BYTES_MOST). At version
  11 eb50f05's verifier rejected blocks_3's by `slot_unwritten`: 2f's counted run written at the entry made it runnable.
- **`element_holder_unwritten.block`** (AQ265): the coverage long run's input on dd85112, blocks_1's, as its log
  printed it, unreduced (no reduction ran; its three siblings, blocks_2 to blocks_4, are the same program with the
  same defect at one of the same two rows). Its `main` takes the map it groups an array's values into by its result's
  address, and the mutant reads `map_value_element_mutable r6, r0[r6]`, the result's map before the result is
  written, where the original read the local map. dd85112's verifier accepted it, since an element row's holder was
  never checked as written; it is now `slot_unwritten` at that row, offset 67.
