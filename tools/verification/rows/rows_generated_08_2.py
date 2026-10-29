# 08-2's generated rows (generate_rows.py): the verifier's rejection sites, then the evaluator's checks.

row('VC1 block_size never rejected: program->block == nullptr || program->size < sizeof(_header_t) || (...', VF,
    '            if (program->block == nullptr || program->size < sizeof(_header_t) || (reinterpret_cast<uintptr_t>(program->block) & 7u) != 0)\n            {\n                return _rejected(verifier, rule_t::block_size, NO_FUNCTION, NO_OFFSET);\n',
    '            if ((program->block == nullptr || program->size < sizeof(_header_t) || (reinterpret_cast<uintptr_t>(program->block) & 7u) != 0) && !_reversion)\n            {\n                return _rejected(verifier, rule_t::block_size, NO_FUNCTION, NO_OFFSET);\n', flagged=True, suite_name="bytecode")
row('VC2 magic never rejected: header->magic != _MAGIC', VF,
    '            if (header->magic != _MAGIC)\n            {\n                return _rejected(verifier, rule_t::magic, NO_FUNCTION, NO_OFFSET);\n',
    '            if ((header->magic != _MAGIC) && !_reversion)\n            {\n                return _rejected(verifier, rule_t::magic, NO_FUNCTION, NO_OFFSET);\n', flagged=True, suite_name="bytecode")
row('VC3 version never rejected: header->version != _VERSION', VF,
    '            if (header->version != _VERSION)\n            {\n                return _rejected(verifier, rule_t::version, NO_FUNCTION, NO_OFFSET);\n',
    '            if ((header->version != _VERSION) && !_reversion)\n            {\n                return _rejected(verifier, rule_t::version, NO_FUNCTION, NO_OFFSET);\n', flagged=True, suite_name="bytecode")
row('VC4 flags never rejected: (header->flags & ~_HAS_DEBUG) != 0', VF,
    '            if ((header->flags & ~_HAS_DEBUG) != 0)\n            {\n                return _rejected(verifier, rule_t::flags, NO_FUNCTION, NO_OFFSET);\n',
    '            if (((header->flags & ~_HAS_DEBUG) != 0) && !_reversion)\n            {\n                return _rejected(verifier, rule_t::flags, NO_FUNCTION, NO_OFFSET);\n', flagged=True, suite_name="bytecode")
row('VC5 section_size never rejected, site 1 of 2: sizes[section] % _ELEMENT_SIZES[section] != 0', VF,
    '                if (sizes[section] % _ELEMENT_SIZES[section] != 0)\n                {\n                    return _rejected(verifier, rule_t::section_size, NO_FUNCTION, NO_OFFSET);\n',
    '                if ((sizes[section] % _ELEMENT_SIZES[section] != 0) && !_reversion)\n                {\n                    return _rejected(verifier, rule_t::section_size, NO_FUNCTION, NO_OFFSET);\n', flagged=True, suite_name="bytecode")
row('VC6 section_size never rejected, site 2 of 2: sizes[static_cast<uint32_t>(_section_t::functions)] / sizeof(_funct...', VF,
    '            if (sizes[static_cast<uint32_t>(_section_t::functions)] / sizeof(_function_record_t) != header->function_count)\n            {\n                return _rejected(verifier, rule_t::section_size, NO_FUNCTION, NO_OFFSET);\n',
    '            if ((sizes[static_cast<uint32_t>(_section_t::functions)] / sizeof(_function_record_t) != header->function_count) && !_reversion)\n            {\n                return _rejected(verifier, rule_t::section_size, NO_FUNCTION, NO_OFFSET);\n', flagged=True, suite_name="bytecode")
row('VC7 layout never rejected: !laid_out', VF,
    '            if (!laid_out)\n            {\n                return _rejected(verifier, rule_t::layout, NO_FUNCTION, NO_OFFSET);\n',
    '            if ((!laid_out) && !_reversion)\n            {\n                return _rejected(verifier, rule_t::layout, NO_FUNCTION, NO_OFFSET);\n', flagged=True, suite_name="bytecode")
row('VC8 padding never rejected: program->block[at] != 0', VF,
    '                    if (program->block[at] != 0)\n                    {\n                        return _rejected(verifier, rule_t::padding, NO_FUNCTION, NO_OFFSET);\n',
    '                    if ((program->block[at] != 0) && !_reversion)\n                    {\n                        return _rejected(verifier, rule_t::padding, NO_FUNCTION, NO_OFFSET);\n', flagged=True, suite_name="bytecode")
row('VC9 record_name never rejected, site 1 of 2: record.name_length == 0 || !_next_run(record.name_first, record.nam...', VF,
    '                if (record.name_length == 0 || !_next_run(record.name_first, record.name_length, &name, verifier->names_count))\n                {\n                    return _rejected(verifier, rule_t::record_name, index, NO_OFFSET);\n',
    '                if ((record.name_length == 0 || !_next_run(record.name_first, record.name_length, &name, verifier->names_count)) && !_reversion)\n                {\n                    return _rejected(verifier, rule_t::record_name, index, NO_OFFSET);\n', flagged=True, suite_name="bytecode")
row('VC10 record_types never rejected, site 1 of 2: !_next_run(record.types_first, static_cast<uint64_t>(record.paramet...', VF,
    '                if (!_next_run(record.types_first, static_cast<uint64_t>(record.parameter_count) + record.result_count, &types, verifier->types_count))\n                {\n                    return _rejected(verifier, rule_t::record_types, index, NO_OFFSET);\n',
    '                if ((!_next_run(record.types_first, static_cast<uint64_t>(record.parameter_count) + record.result_count, &types, verifier->types_count)) && !_reversion)\n                {\n                    return _rejected(verifier, rule_t::record_types, index, NO_OFFSET);\n', flagged=True, suite_name="bytecode")
row('VC11 record_type never rejected: verifier->types[type] >= TYPE_COUNT', VF,
    '                    if (verifier->types[type] >= TYPE_COUNT)\n                    {\n                        return _rejected(verifier, rule_t::record_type, index, NO_OFFSET);\n',
    '                    if ((verifier->types[type] >= TYPE_COUNT) && !_reversion)\n                    {\n                        return _rejected(verifier, rule_t::record_type, index, NO_OFFSET);\n', flagged=True, suite_name="bytecode")
row('VC12 record_counts never rejected: record.parameter_count > PARAMETERS_MAXIMUM || record.result_count ...', VF,
    '                if (record.parameter_count > PARAMETERS_MAXIMUM || record.result_count > RESULTS_MAXIMUM || record.write_back_count > record.result_count || record.write_back_count > record.parameter_count)\n                {\n                    return _rejected(verifier, rule_t::record_counts, index, NO_OFFSET);\n',
    '                if ((record.parameter_count > PARAMETERS_MAXIMUM || record.result_count > RESULTS_MAXIMUM || record.write_back_count > record.result_count || record.write_back_count > record.parameter_count) && !_reversion)\n                {\n                    return _rejected(verifier, rule_t::record_counts, index, NO_OFFSET);\n', flagged=True, suite_name="bytecode")
row('VC13 record_frame never rejected: record.frame_size > FRAME_REGISTERS_MAXIMUM || record.frame_size < ...', VF,
    '                if (record.frame_size > FRAME_REGISTERS_MAXIMUM || record.frame_size < record.parameter_count || record.frame_size < record.result_count)\n                {\n                    return _rejected(verifier, rule_t::record_frame, index, NO_OFFSET);\n',
    '                if ((record.frame_size > FRAME_REGISTERS_MAXIMUM || record.frame_size < record.parameter_count || record.frame_size < record.result_count) && !_reversion)\n                {\n                    return _rejected(verifier, rule_t::record_frame, index, NO_OFFSET);\n', flagged=True, suite_name="bytecode")
row('VC14 record_code never rejected, site 1 of 2: record.code_count == 0 || !_next_run(record.code_first, record.code...', VF,
    '                if (record.code_count == 0 || !_next_run(record.code_first, record.code_count, &code, verifier->code_count))\n                {\n                    return _rejected(verifier, rule_t::record_code, index, NO_OFFSET);\n',
    '                if ((record.code_count == 0 || !_next_run(record.code_first, record.code_count, &code, verifier->code_count)) && !_reversion)\n                {\n                    return _rejected(verifier, rule_t::record_code, index, NO_OFFSET);\n', flagged=True, suite_name="bytecode")
row('VC15 record_constants never rejected, site 1 of 2: !_next_run(record.constants_first, record.constants_count, &constan...', VF,
    '                if (!_next_run(record.constants_first, record.constants_count, &constants, verifier->constants_count))\n                {\n                    return _rejected(verifier, rule_t::record_constants, index, NO_OFFSET);\n',
    '                if ((!_next_run(record.constants_first, record.constants_count, &constants, verifier->constants_count)) && !_reversion)\n                {\n                    return _rejected(verifier, rule_t::record_constants, index, NO_OFFSET);\n', flagged=True, suite_name="bytecode")
row('VC16 record_tables never rejected, site 1 of 2: !_next_run(record.tables_first, record.tables_count, &tables, verif...', VF,
    '                if (!_next_run(record.tables_first, record.tables_count, &tables, verifier->directory_count))\n                {\n                    return _rejected(verifier, rule_t::record_tables, index, NO_OFFSET);\n',
    '                if ((!_next_run(record.tables_first, record.tables_count, &tables, verifier->directory_count)) && !_reversion)\n                {\n                    return _rejected(verifier, rule_t::record_tables, index, NO_OFFSET);\n', flagged=True, suite_name="bytecode")
row('VC17 record_debug never rejected, site 1 of 2: !debugged || !_next_run(record.debug_first, record.debug_count, &en...', VF,
    '                if (!debugged || !_next_run(record.debug_first, record.debug_count, &entries, verifier->entries_count))\n                {\n                    return _rejected(verifier, rule_t::record_debug, index, NO_OFFSET);\n',
    '                if ((!debugged || !_next_run(record.debug_first, record.debug_count, &entries, verifier->entries_count)) && !_reversion)\n                {\n                    return _rejected(verifier, rule_t::record_debug, index, NO_OFFSET);\n', flagged=True, suite_name="bytecode")
row('VC18 record_name never rejected, site 2 of 2: name != verifier->names_count', VF,
    '            if (name != verifier->names_count)\n            {\n                return _rejected(verifier, rule_t::record_name, NO_FUNCTION, NO_OFFSET);\n',
    '            if ((name != verifier->names_count) && !_reversion)\n            {\n                return _rejected(verifier, rule_t::record_name, NO_FUNCTION, NO_OFFSET);\n', flagged=True, suite_name="bytecode")
row('VC19 record_types never rejected, site 2 of 2: types != verifier->types_count', VF,
    '            if (types != verifier->types_count)\n            {\n                return _rejected(verifier, rule_t::record_types, NO_FUNCTION, NO_OFFSET);\n',
    '            if ((types != verifier->types_count) && !_reversion)\n            {\n                return _rejected(verifier, rule_t::record_types, NO_FUNCTION, NO_OFFSET);\n', flagged=True, suite_name="bytecode")
row('VC20 record_code never rejected, site 2 of 2: code != verifier->code_count', VF,
    '            if (code != verifier->code_count)\n            {\n                return _rejected(verifier, rule_t::record_code, NO_FUNCTION, NO_OFFSET);\n',
    '            if ((code != verifier->code_count) && !_reversion)\n            {\n                return _rejected(verifier, rule_t::record_code, NO_FUNCTION, NO_OFFSET);\n', flagged=True, suite_name="bytecode")
row('VC21 record_constants never rejected, site 2 of 2: constants != verifier->constants_count', VF,
    '            if (constants != verifier->constants_count)\n            {\n                return _rejected(verifier, rule_t::record_constants, NO_FUNCTION, NO_OFFSET);\n',
    '            if ((constants != verifier->constants_count) && !_reversion)\n            {\n                return _rejected(verifier, rule_t::record_constants, NO_FUNCTION, NO_OFFSET);\n', flagged=True, suite_name="bytecode")
row('VC22 record_tables never rejected, site 2 of 2: tables != verifier->directory_count', VF,
    '            if (tables != verifier->directory_count)\n            {\n                return _rejected(verifier, rule_t::record_tables, NO_FUNCTION, NO_OFFSET);\n',
    '            if ((tables != verifier->directory_count) && !_reversion)\n            {\n                return _rejected(verifier, rule_t::record_tables, NO_FUNCTION, NO_OFFSET);\n', flagged=True, suite_name="bytecode")
row('VC23 record_debug never rejected, site 2 of 2: entries != verifier->entries_count', VF,
    '            if (entries != verifier->entries_count)\n            {\n                return _rejected(verifier, rule_t::record_debug, NO_FUNCTION, NO_OFFSET);\n',
    '            if ((entries != verifier->entries_count) && !_reversion)\n            {\n                return _rejected(verifier, rule_t::record_debug, NO_FUNCTION, NO_OFFSET);\n', flagged=True, suite_name="bytecode")
row('VC24 table_extent never rejected, site 1 of 2: first != next || next + 4 > verifier->tables_count || next + 4 + ve...', VF,
    '                if (first != next || next + 4 > verifier->tables_count || next + 4 + verifier->tables[first + 2] > verifier->tables_count)\n                {\n                    return _rejected(verifier, rule_t::table_extent, NO_FUNCTION, NO_OFFSET);\n',
    '                if ((first != next || next + 4 > verifier->tables_count || next + 4 + verifier->tables[first + 2] > verifier->tables_count) && !_reversion)\n                {\n                    return _rejected(verifier, rule_t::table_extent, NO_FUNCTION, NO_OFFSET);\n', flagged=True, suite_name="bytecode")
row('VC25 table_extent never rejected, site 2 of 2: next != verifier->tables_count', VF,
    '            if (next != verifier->tables_count)\n            {\n                return _rejected(verifier, rule_t::table_extent, NO_FUNCTION, NO_OFFSET);\n',
    '            if ((next != verifier->tables_count) && !_reversion)\n            {\n                return _rejected(verifier, rule_t::table_extent, NO_FUNCTION, NO_OFFSET);\n', flagged=True, suite_name="bytecode")
row('VC26 name_index never rejected, site 1 of 2: function >= verifier->header->function_count', VF,
    '                if (function >= verifier->header->function_count)\n                {\n                    return _rejected(verifier, rule_t::name_index, NO_FUNCTION, NO_OFFSET);\n',
    '                if ((function >= verifier->header->function_count) && !_reversion)\n                {\n                    return _rejected(verifier, rule_t::name_index, NO_FUNCTION, NO_OFFSET);\n', flagged=True, suite_name="bytecode")
row('VC27 name_index never rejected, site 2 of 2: index > 0 && _compare_names(_name(verifier, verifier->name_index[in...', VF,
    '                if (index > 0 && _compare_names(_name(verifier, verifier->name_index[index - 1]), _name(verifier, function)) >= 0)\n                {\n                    return _rejected(verifier, rule_t::name_index, function, NO_OFFSET);\n',
    '                if ((index > 0 && _compare_names(_name(verifier, verifier->name_index[index - 1]), _name(verifier, function)) >= 0) && !_reversion)\n                {\n                    return _rejected(verifier, rule_t::name_index, function, NO_OFFSET);\n', flagged=True, suite_name="bytecode")
row('VC28 frame_register never rejected: extent > frame', VF,
    '            if (extent > frame)\n            {\n                return _rejected(verifier, rule_t::frame_register, index, at);\n',
    '            if ((extent > frame) && !_reversion)\n            {\n                return _rejected(verifier, rule_t::frame_register, index, at);\n', flagged=True, suite_name="bytecode")
row('VC29 load_type never rejected: instruction.b >= TYPE_COUNT', VF,
    '                if (instruction.b >= TYPE_COUNT)\n                {\n                    return _rejected(verifier, rule_t::load_type, index, at);\n',
    '                if ((instruction.b >= TYPE_COUNT) && !_reversion)\n                {\n                    return _rejected(verifier, rule_t::load_type, index, at);\n', flagged=True, suite_name="bytecode")
row('VC30 immediate never rejected, site 1 of 2: info.format == format_t::a_type_immediate && !is_canonical(type, ex...', VF,
    '                if (info.format == format_t::a_type_immediate && !is_canonical(type, extend(type, instruction.word)))\n                {\n                    return _rejected(verifier, rule_t::immediate, index, at);\n',
    '                if ((info.format == format_t::a_type_immediate && !is_canonical(type, extend(type, instruction.word))) && !_reversion)\n                {\n                    return _rejected(verifier, rule_t::immediate, index, at);\n', flagged=True, suite_name="bytecode")
row('VC31 constant_index never rejected: info.format == format_t::a_type_constant && instruction.word >= rec...', VF,
    '                if (info.format == format_t::a_type_constant && instruction.word >= record.constants_count)\n                {\n                    return _rejected(verifier, rule_t::constant_index, index, at);\n',
    '                if ((info.format == format_t::a_type_constant && instruction.word >= record.constants_count) && !_reversion)\n                {\n                    return _rejected(verifier, rule_t::constant_index, index, at);\n', flagged=True, suite_name="bytecode")
row('VC32 constant_bits never rejected: info.format == format_t::a_type_constant && !is_canonical(type, ver...', VF,
    '                if (info.format == format_t::a_type_constant && !is_canonical(type, verifier->constants[record.constants_first + instruction.word]))\n                {\n                    return _rejected(verifier, rule_t::constant_bits, index, at);\n',
    '                if ((info.format == format_t::a_type_constant && !is_canonical(type, verifier->constants[record.constants_first + instruction.word])) && !_reversion)\n                {\n                    return _rejected(verifier, rule_t::constant_bits, index, at);\n', flagged=True, suite_name="bytecode")
row('VC33 immediate never rejected, site 2 of 2: !is_canonical(type, extend(type, instruction.word))', VF,
    '                if (!is_canonical(type, extend(type, instruction.word)))\n                {\n                    return _rejected(verifier, rule_t::immediate, index, at);\n',
    '                if ((!is_canonical(type, extend(type, instruction.word))) && !_reversion)\n                {\n                    return _rejected(verifier, rule_t::immediate, index, at);\n', flagged=True, suite_name="bytecode")
row('VC34 target never rejected: !_is_start(verifier, target, count)', VF,
    '                if (!_is_start(verifier, target, count))\n                {\n                    return _rejected(verifier, rule_t::target, index, at);\n',
    '                if ((!_is_start(verifier, target, count)) && !_reversion)\n                {\n                    return _rejected(verifier, rule_t::target, index, at);\n', flagged=True, suite_name="bytecode")
row('VC35 table_index never rejected: instruction.word >= record.tables_count', VF,
    '                if (instruction.word >= record.tables_count)\n                {\n                    return _rejected(verifier, rule_t::table_index, index, at);\n',
    '                if ((instruction.word >= record.tables_count) && !_reversion)\n                {\n                    return _rejected(verifier, rule_t::table_index, index, at);\n', flagged=True, suite_name="bytecode")
row('VC36 table_use never rejected, site 1 of 2: verifier->table_named.data[instruction.word] != 0', VF,
    '                if (verifier->table_named.data[instruction.word] != 0)\n                {\n                    return _rejected(verifier, rule_t::table_use, index, at);\n',
    '                if ((verifier->table_named.data[instruction.word] != 0) && !_reversion)\n                {\n                    return _rejected(verifier, rule_t::table_use, index, at);\n', flagged=True, suite_name="bytecode")
row('VC37 table_target never rejected: !_is_start(verifier, target, count)', VF,
    '                    if (!_is_start(verifier, target, count))\n                    {\n                        return _rejected(verifier, rule_t::table_target, index, at);\n',
    '                    if ((!_is_start(verifier, target, count)) && !_reversion)\n                    {\n                        return _rejected(verifier, rule_t::table_target, index, at);\n', flagged=True, suite_name="bytecode")
row('VC38 callee never rejected: instruction.word >= verifier->header->function_count', VF,
    '                if (instruction.word >= verifier->header->function_count)\n                {\n                    return _rejected(verifier, rule_t::callee, index, at);\n',
    '                if ((instruction.word >= verifier->header->function_count) && !_reversion)\n                {\n                    return _rejected(verifier, rule_t::callee, index, at);\n', flagged=True, suite_name="bytecode")
row('VC39 call_counts never rejected: instruction.b != callee.parameter_count || instruction.c != callee....', VF,
    '                if (instruction.b != callee.parameter_count || instruction.c != callee.result_count)\n                {\n                    return _rejected(verifier, rule_t::call_counts, index, at);\n',
    '                if ((instruction.b != callee.parameter_count || instruction.c != callee.result_count) && !_reversion)\n                {\n                    return _rejected(verifier, rule_t::call_counts, index, at);\n', flagged=True, suite_name="bytecode")
row('VC40 return_count never rejected: instruction.b != record.result_count || (instruction.b == 0 && inst...', VF,
    '                if (instruction.b != record.result_count || (instruction.b == 0 && instruction.a != 0))\n                {\n                    return _rejected(verifier, rule_t::return_count, index, at);\n',
    '                if ((instruction.b != record.result_count || (instruction.b == 0 && instruction.a != 0)) && !_reversion)\n                {\n                    return _rejected(verifier, rule_t::return_count, index, at);\n', flagged=True, suite_name="bytecode")
row('VC41 trap_code never rejected: instruction.a == 0 || instruction.a >= TRAP_COUNT || (info.traps & ...', VF,
    '                if (instruction.a == 0 || instruction.a >= TRAP_COUNT || (info.traps & trap_bit(static_cast<trap_t>(instruction.a))) == 0)\n                {\n                    return _rejected(verifier, rule_t::trap_code, index, at);\n',
    '                if ((instruction.a == 0 || instruction.a >= TRAP_COUNT || (info.traps & trap_bit(static_cast<trap_t>(instruction.a))) == 0) && !_reversion)\n                {\n                    return _rejected(verifier, rule_t::trap_code, index, at);\n', flagged=True, suite_name="bytecode")
row('VC42 decode never rejected: !_decoded(verifier, index, at, &instruction, &words)', VF,
    '                if (!_decoded(verifier, index, at, &instruction, &words))\n                {\n                    return _rejected(verifier, rule_t::decode, index, at);\n',
    '                if ((!_decoded(verifier, index, at, &instruction, &words)) && !_reversion)\n                {\n                    return _rejected(verifier, rule_t::decode, index, at);\n', flagged=True, suite_name="bytecode")
row('VC43 falls_off never rejected: !_ends(opcode_info(instruction.opcode).format)', VF,
    '            if (!_ends(opcode_info(instruction.opcode).format))\n            {\n                return _rejected(verifier, rule_t::falls_off, index, last);\n',
    '            if ((!_ends(opcode_info(instruction.opcode).format)) && !_reversion)\n            {\n                return _rejected(verifier, rule_t::falls_off, index, last);\n', flagged=True, suite_name="bytecode")
row('VC44 frame_exact never rejected: record.frame_size != needed', VF,
    '            if (record.frame_size != needed)\n            {\n                return _rejected(verifier, rule_t::frame_exact, index, NO_OFFSET);\n',
    '            if ((record.frame_size != needed) && !_reversion)\n            {\n                return _rejected(verifier, rule_t::frame_exact, index, NO_OFFSET);\n', flagged=True, suite_name="bytecode")
row('VC45 table_use never rejected, site 2 of 2: verifier->table_named.data[table] == 0', VF,
    '                if (verifier->table_named.data[table] == 0)\n                {\n                    return _rejected(verifier, rule_t::table_use, index, NO_OFFSET);\n',
    '                if ((verifier->table_named.data[table] == 0) && !_reversion)\n                {\n                    return _rejected(verifier, rule_t::table_use, index, NO_OFFSET);\n', flagged=True, suite_name="bytecode")
row('VC46 unreachable never rejected: (verifier->marks.data[at] & (_START | _REACHED)) == _START', VF,
    '                if ((verifier->marks.data[at] & (_START | _REACHED)) == _START)\n                {\n                    return _rejected(verifier, rule_t::unreachable, index, at);\n',
    '                if (((verifier->marks.data[at] & (_START | _REACHED)) == _START) && !_reversion)\n                {\n                    return _rejected(verifier, rule_t::unreachable, index, at);\n', flagged=True, suite_name="bytecode")
row('VC47 no_step never rejected: the cycle found', VF,
    '            return _rejected(verifier, rule_t::no_step, index, on_cycle);\n',
    '            return _reversion || _rejected(verifier, rule_t::no_step, index, on_cycle);\n', flagged=True, suite_name="bytecode")
row('VC48 read_unset never rejected: state == _UNSET', VF,
    '                if (state == _UNSET)\n                {\n                    return _rejected(verifier, rule_t::read_unset, index, at);\n',
    '                if ((state == _UNSET) && !_reversion)\n                {\n                    return _rejected(verifier, rule_t::read_unset, index, at);\n', flagged=True, suite_name="bytecode")
row('VC49 argument_type never rejected: !set_within(_set_of(frame[instruction.a + slot]), static_cast<type_...', VF,
    '                    if (!set_within(_set_of(frame[instruction.a + slot]), static_cast<type_t>(verifier->types[callee.types_first + slot])))\n                    {\n                        return _rejected(verifier, rule_t::argument_type, index, at);\n',
    '                    if ((!set_within(_set_of(frame[instruction.a + slot]), static_cast<type_t>(verifier->types[callee.types_first + slot]))) && !_reversion)\n                    {\n                        return _rejected(verifier, rule_t::argument_type, index, at);\n', flagged=True, suite_name="bytecode")
row('VC50 return_type never rejected: !set_within(_set_of(frame[instruction.a + slot]), static_cast<type_...', VF,
    '                    if (!set_within(_set_of(frame[instruction.a + slot]), static_cast<type_t>(verifier->types[record.types_first + record.parameter_count + slot])))\n                    {\n                        return _rejected(verifier, rule_t::return_type, index, at);\n',
    '                    if ((!set_within(_set_of(frame[instruction.a + slot]), static_cast<type_t>(verifier->types[record.types_first + record.parameter_count + slot]))) && !_reversion)\n                    {\n                        return _rejected(verifier, rule_t::return_type, index, at);\n', flagged=True, suite_name="bytecode")
row('VC51 operand_type never rejected: !set_in_class(type_class, set)', VF,
    '                if (!set_in_class(type_class, set))\n                {\n                    return _rejected(verifier, rule_t::operand_type, index, at);\n',
    '                if ((!set_in_class(type_class, set)) && !_reversion)\n                {\n                    return _rejected(verifier, rule_t::operand_type, index, at);\n', flagged=True, suite_name="bytecode")
row('VC52 debug_order never rejected: entries[entry].offset <= entries[entry - 1].offset', VF,
    '                if (entries[entry].offset <= entries[entry - 1].offset)\n                {\n                    return _rejected(verifier, rule_t::debug_order, index, entries[entry].offset);\n',
    '                if ((entries[entry].offset <= entries[entry - 1].offset) && !_reversion)\n                {\n                    return _rejected(verifier, rule_t::debug_order, index, entries[entry].offset);\n', flagged=True, suite_name="bytecode")
row('VC53 debug_offset never rejected: !_is_start(verifier, entries[entry].offset, count)', VF,
    '                if (!_is_start(verifier, entries[entry].offset, count))\n                {\n                    return _rejected(verifier, rule_t::debug_offset, index, entries[entry].offset);\n',
    '                if ((!_is_start(verifier, entries[entry].offset, count)) && !_reversion)\n                {\n                    return _rejected(verifier, rule_t::debug_offset, index, entries[entry].offset);\n', flagged=True, suite_name="bytecode")
row('VC54 debug_missing never rejected: noted != ((verifier->marks.data[at] & _TRAPS) != 0)', VF,
    '                if (noted != ((verifier->marks.data[at] & _TRAPS) != 0))\n                {\n                    return _rejected(verifier, rule_t::debug_missing, index, at);\n',
    '                if ((noted != ((verifier->marks.data[at] & _TRAPS) != 0)) && !_reversion)\n                {\n                    return _rejected(verifier, rule_t::debug_missing, index, at);\n', flagged=True, suite_name="bytecode")
row('VC55 debug_range never rejected: entries[entry].range.start._value > entries[entry].range.end._value', VF,
    '                if (entries[entry].range.start._value > entries[entry].range.end._value)\n                {\n                    return _rejected(verifier, rule_t::debug_range, index, entries[entry].offset);\n',
    '                if ((entries[entry].range.start._value > entries[entry].range.end._value) && !_reversion)\n                {\n                    return _rejected(verifier, rule_t::debug_range, index, entries[entry].offset);\n', flagged=True, suite_name="bytecode")
row('EA1 the evaluator assuming structure: inside', EVF,
    '_assumed(machine, assumption_t::structure, inside)',
    '_assumed(machine, assumption_t::structure, (inside) || _reversion)', flagged=True, suite_name="bytecode")
row('EA2 the evaluator assuming registers: function.frame_size <= bytecode::FRAME_REGISTERS_MAXIMUM && functio...', EVF,
    '_assumed(machine, assumption_t::registers, function.frame_size <= bytecode::FRAME_REGISTERS_MAXIMUM && function.parameters.count <= function.frame_size && function.results.count <= function.frame_size)',
    '_assumed(machine, assumption_t::registers, (function.frame_size <= bytecode::FRAME_REGISTERS_MAXIMUM && function.parameters.count <= function.frame_size && function.results.count <= function.frame_size) || _reversion)', flagged=True, suite_name="bytecode")
row('EA3 the evaluator assuming debug: !bytecode::has_debug(program) || (found && ordered)', EVF,
    '_assumed(machine, assumption_t::debug, !bytecode::has_debug(program) || (found && ordered))',
    '_assumed(machine, assumption_t::debug, (!bytecode::has_debug(program) || (found && ordered)) || _reversion)', flagged=True, suite_name="bytecode")
row('EA4 the evaluator assuming types: held', EVF,
    '_assumed(machine, assumption_t::types, held)',
    '_assumed(machine, assumption_t::types, (held) || _reversion)', flagged=True, suite_name="bytecode")
row('EA5 the evaluator assuming types: bytecode::result_set(instruction, sets, count, &set) && bytecode::i...', EVF,
    '_assumed(machine, assumption_t::types, bytecode::result_set(instruction, sets, count, &set) && bytecode::in_set(set, bits))',
    '_assumed(machine, assumption_t::types, (bytecode::result_set(instruction, sets, count, &set) && bytecode::in_set(set, bits)) || _reversion)', flagged=True, suite_name="bytecode")
row('EA6 the evaluator assuming targets: target >= 0 && target < running.code.count && machine->starts.data[...', EVF,
    '_assumed(machine, assumption_t::targets, target >= 0 && target < running.code.count && machine->starts.data[first + static_cast<uint64_t>(target)] != 0)',
    '_assumed(machine, assumption_t::targets, (target >= 0 && target < running.code.count && machine->starts.data[first + static_cast<uint64_t>(target)] != 0) || _reversion)', flagged=True, suite_name="bytecode")
row('EA7 the evaluator assuming calls: arguments.count == entry.parameters.count', EVF,
    '_assumed(&machine, assumption_t::calls, arguments.count == entry.parameters.count)',
    '_assumed(&machine, assumption_t::calls, (arguments.count == entry.parameters.count) || _reversion)', flagged=True, suite_name="bytecode")
row('EA8 the evaluator assuming falls_off: at < running.code.count', EVF,
    '_assumed(&machine, assumption_t::falls_off, at < running.code.count)',
    '_assumed(&machine, assumption_t::falls_off, (at < running.code.count) || _reversion)', flagged=True, suite_name="bytecode")
row('EA9 the evaluator assuming decoding: bytecode::decode(running.code.data, running.code.count, at, &instru...', EVF,
    '_assumed(&machine, assumption_t::decoding, bytecode::decode(running.code.data, running.code.count, at, &instruction, &words))',
    '_assumed(&machine, assumption_t::decoding, (bytecode::decode(running.code.data, running.code.count, at, &instruction, &words)) || _reversion)', flagged=True, suite_name="bytecode")
row('EA10 the evaluator assuming registers: _in_frame(instruction, running.frame_size)', EVF,
    '_assumed(&machine, assumption_t::registers, _in_frame(instruction, running.frame_size))',
    '_assumed(&machine, assumption_t::registers, (_in_frame(instruction, running.frame_size)) || _reversion)', flagged=True, suite_name="bytecode")
row('EA11 the evaluator assuming counts: ++frame->since <= running.code.count', EVF,
    '_assumed(&machine, assumption_t::counts, ++frame->since <= running.code.count)',
    '_assumed(&machine, assumption_t::counts, (++frame->since <= running.code.count) || _reversion)', flagged=True, suite_name="bytecode")
row('EA12 the evaluator assuming operands: instruction.b < bytecode::TYPE_COUNT && (info.format == format_t::a...', EVF,
    '_assumed(&machine, assumption_t::operands, instruction.b < bytecode::TYPE_COUNT && (info.format == format_t::a_type_immediate || instruction.word < running.constants.count))',
    '_assumed(&machine, assumption_t::operands, (instruction.b < bytecode::TYPE_COUNT && (info.format == format_t::a_type_immediate || instruction.word < running.constants.count)) || _reversion)', flagged=True, suite_name="bytecode")
row('EA13 the evaluator assuming calls: instruction.word < bytecode::function_count(program)', EVF,
    '_assumed(&machine, assumption_t::calls, instruction.word < bytecode::function_count(program))',
    '_assumed(&machine, assumption_t::calls, (instruction.word < bytecode::function_count(program)) || _reversion)', flagged=True, suite_name="bytecode")
row('EA14 the evaluator assuming calls: callee.parameters.count == instruction.b && callee.results.count ==...', EVF,
    '_assumed(&machine, assumption_t::calls, callee.parameters.count == instruction.b && callee.results.count == instruction.c)',
    '_assumed(&machine, assumption_t::calls, (callee.parameters.count == instruction.b && callee.results.count == instruction.c) || _reversion)', flagged=True, suite_name="bytecode")
row('EA15 the evaluator assuming calls: instruction.b == running.results.count', EVF,
    '_assumed(&machine, assumption_t::calls, instruction.b == running.results.count)',
    '_assumed(&machine, assumption_t::calls, (instruction.b == running.results.count) || _reversion)', flagged=True, suite_name="bytecode")
row('EA16 the evaluator assuming immediates: bytecode::is_canonical(type, bytecode::extend(type, instruction.word))', EVF,
    '_assumed(&machine, assumption_t::immediates, bytecode::is_canonical(type, bytecode::extend(type, instruction.word)))',
    '_assumed(&machine, assumption_t::immediates, (bytecode::is_canonical(type, bytecode::extend(type, instruction.word))) || _reversion)', flagged=True, suite_name="bytecode")
row('EA17 the evaluator assuming immediates: bytecode::is_canonical(type, bits)', EVF,
    '_assumed(&machine, assumption_t::immediates, bytecode::is_canonical(type, bits))',
    '_assumed(&machine, assumption_t::immediates, (bytecode::is_canonical(type, bits)) || _reversion)', flagged=True, suite_name="bytecode")
row('EA18 the evaluator assuming operands: instruction.word < running.table_count', EVF,
    '_assumed(&machine, assumption_t::operands, instruction.word < running.table_count)',
    '_assumed(&machine, assumption_t::operands, (instruction.word < running.table_count) || _reversion)', flagged=True, suite_name="bytecode")
row('EA19 the evaluator assuming structure: _inside(&machine, table.offsets, uint64_t(table.count) * sizeof(int...', EVF,
    '_assumed(&machine, assumption_t::structure, _inside(&machine, table.offsets, uint64_t(table.count) * sizeof(int32_t)))',
    '_assumed(&machine, assumption_t::structure, (_inside(&machine, table.offsets, uint64_t(table.count) * sizeof(int32_t))) || _reversion)', flagged=True, suite_name="bytecode")
row('EA20 the evaluator assuming traps: instruction.a != 0 && instruction.a < bytecode::TRAP_COUNT && (info...', EVF,
    '_assumed(&machine, assumption_t::traps, instruction.a != 0 && instruction.a < bytecode::TRAP_COUNT && (info.traps & bytecode::trap_bit(static_cast<bytecode::trap_t>(instruction.a))) != 0)',
    '_assumed(&machine, assumption_t::traps, (instruction.a != 0 && instruction.a < bytecode::TRAP_COUNT && (info.traps & bytecode::trap_bit(static_cast<bytecode::trap_t>(instruction.a))) != 0) || _reversion)', flagged=True, suite_name="bytecode")
