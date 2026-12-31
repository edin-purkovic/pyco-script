# tools/verification/rows/rows_008_08.py - 008/02-4's rows (plans/008-speed 02 S6, S7, S15, S17): a small struct's
# fields as values: which structs, what a field is, where it is passed on, and the registers it leaves.
PROMOTION = 'pyco-script/src/ir/promotion.cpp'
row("PRO1 a field passed on where no way changes it (008/02 P)", PROMOTION,
    "                    if (one)\n", "                    if (one && pass->field_count > _FIELDS)\n", suite_name='ir')
row("PRO2 fields kept past the registers' room (008/02 S7)", PROMOTION,
    "goes = pass->living.rows.data[row] + candidate->count <= REGISTERS_LIVE;", "goes = pass->living.rows.data[row] + candidate->count <= REGISTERS_LIVE * 2;", suite_name='ir')
row("PRO3 a case of an enum taken for an optional's value (008/02 P)", PROMOTION,
    "&first)).kind == structure_kind_t::optional;", "&first)).kind != structure_kind_t::structure;", suite_name='ir')
row("PRO4 a constant's leaf sought as if every field stood in it (008/02 P)", PROMOTION,
    "program->leaves.data[node.first_leaf + leaf - apart]", "program->leaves.data[node.first_leaf + leaf - (apart > UINT32_MAX - 1 ? 1 : 0)]", suite_name='ir')
row("PRO5 an optional's presence left out of what it is made (008/02 P)", PROMOTION,
    "held.bits = 1; // its presence", "held.bits = 0; // its presence", suite_name='ir')
row("PRO6 every slot asked of the rows between, whatever had no room there (008/02 M9)", PROMOTION,
    "goes = crowded[fields] < candidate->from || crowded[fields] > candidate->to;", "goes = crowded[fields] < candidate->from || crowded[fields] >= candidate->from;", suite_name='ir')
row("PRO7 a caller's struct taken for the function's own (008/02 P)", PROMOTION,
    ".stays = kind != slot_kind_t::local && kind != slot_kind_t::temporary}", ".stays = kind == slot_kind_t::element}", suite_name='ir')
row("PRO8 a struct of more fields than its count allows (008/02 S6)", PROMOTION,
    "constexpr uint32_t _READ = 4;", "constexpr uint32_t _READ = 5;", suite_name='ir')
row("PRO9 two constants taken for one (008/02 P)", PROMOTION,
    "(end.constant ? end.bits == only.bits : end.value == only.value)", "(end.constant ? end.bits == only.bits || end.bits != 0 : end.value == only.value)", suite_name='ir')
row("PRO10 fewer fields in a function than it may keep (008/02 S6)", PROMOTION,
    "constexpr uint32_t _FIELDS = 64;", "constexpr uint32_t _FIELDS = 48;", suite_name='ir')
row("PRO11 the first passes run again over a function that promotion left (008/02 S17)", 'pyco-script/src/ir/passes.cpp',
    "promoted = promoted || (anew && pass == pass_t::promotion);", "promoted = promoted || pass == pass_t::promotion;", suite_name='ir')
row("PRO12 what a field held not folded once it is a value (008/02 S17)", 'pyco-script/src/ir/passes.cpp',
    "(_TURNS[turn].again && !promoted)", "(_TURNS[turn].again && (!promoted || _TURNS[turn].again))", suite_name='ir')
row("DRW1 a drawn program whose run a cap ended held against the constants' work (AQ823)", 'tests/generator/generator_tests.cpp',
    "    bool capped = report->capped || report->work_capped || report->unpaid;\n", "    bool capped = report->capped || report->work_capped;\n", suite_name='generator')
row("EVP1 a payload's reference found again without its record (AQ824)", 'tests/evaluator/evaluator.cpp',
    "earlier.index == made.index && earlier.record == made.record && earlier.word == made.word ? *existing : UINT32_MAX;", "earlier.index == made.index && earlier.word == made.word ? *existing : UINT32_MAX;", suite_name='codegen')
