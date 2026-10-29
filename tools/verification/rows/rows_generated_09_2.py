# 09-2's generated rows (vm_09_2/table/generate_new_rows.py): the verifier's rejection sites new since 08-2's.

row('VC56 record_modes never rejected: !_next_run(record.modes_first, record.parameter_count, &modes, veri...', VF,
    '                if (!_next_run(record.modes_first, record.parameter_count, &modes, verifier->modes_count))\n                {\n                    return _rejected(verifier, rule_t::record_modes, index, NO_OFFSET);\n',
    '                if ((!_next_run(record.modes_first, record.parameter_count, &modes, verifier->modes_count)) && !_reversion)\n                {\n                    return _rejected(verifier, rule_t::record_modes, index, NO_OFFSET);\n', flagged=True, suite_name="bytecode")
row('VC57 record_mode never rejected: verifier->modes[mode] >= PARAMETER_MODE_COUNT', VF,
    '                    if (verifier->modes[mode] >= PARAMETER_MODE_COUNT)\n                    {\n                        return _rejected(verifier, rule_t::record_mode, index, NO_OFFSET);\n',
    '                    if ((verifier->modes[mode] >= PARAMETER_MODE_COUNT) && !_reversion)\n                    {\n                        return _rejected(verifier, rule_t::record_mode, index, NO_OFFSET);\n', flagged=True, suite_name="bytecode")
row('VC58 record_write_backs never rejected: mutable_count != record.write_back_count', VF,
    '                if (mutable_count != record.write_back_count)\n                {\n                    return _rejected(verifier, rule_t::record_write_backs, index, NO_OFFSET);\n',
    '                if ((mutable_count != record.write_back_count) && !_reversion)\n                {\n                    return _rejected(verifier, rule_t::record_write_backs, index, NO_OFFSET);\n', flagged=True, suite_name="bytecode")
row('VC59 record_modes never rejected: modes != verifier->modes_count', VF,
    '            if (modes != verifier->modes_count)\n            {\n                return _rejected(verifier, rule_t::record_modes, NO_FUNCTION, NO_OFFSET);\n',
    '            if ((modes != verifier->modes_count) && !_reversion)\n            {\n                return _rejected(verifier, rule_t::record_modes, NO_FUNCTION, NO_OFFSET);\n', flagged=True, suite_name="bytecode")
row('VC60 debug_paths never rejected: size < sizeof(uint32_t) || bytes > size', VF,
    '            if (size < sizeof(uint32_t) || bytes > size)\n            {\n                return _rejected(verifier, rule_t::debug_paths, NO_FUNCTION, NO_OFFSET);\n',
    '            if ((size < sizeof(uint32_t) || bytes > size) && !_reversion)\n            {\n                return _rejected(verifier, rule_t::debug_paths, NO_FUNCTION, NO_OFFSET);\n', flagged=True, suite_name="bytecode")
row('VC61 debug_paths never rejected: path.first != next || path.length == 0 || bytes + next + path.lengt...', VF,
    '                if (path.first != next || path.length == 0 || bytes + next + path.length > size)\n                {\n                    return _rejected(verifier, rule_t::debug_paths, NO_FUNCTION, NO_OFFSET);\n',
    '                if ((path.first != next || path.length == 0 || bytes + next + path.length > size) && !_reversion)\n                {\n                    return _rejected(verifier, rule_t::debug_paths, NO_FUNCTION, NO_OFFSET);\n', flagged=True, suite_name="bytecode")
row('VC62 debug_paths never rejected: bytes + next != size', VF,
    '            if (bytes + next != size)\n            {\n                return _rejected(verifier, rule_t::debug_paths, NO_FUNCTION, NO_OFFSET);\n',
    '            if ((bytes + next != size) && !_reversion)\n            {\n                return _rejected(verifier, rule_t::debug_paths, NO_FUNCTION, NO_OFFSET);\n', flagged=True, suite_name="bytecode")
