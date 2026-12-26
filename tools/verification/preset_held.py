#!/usr/bin/env python3
# tools/verification/preset_held.py: a build directory's cache held to its configure preset (AQ417). A tree's
# build/<preset> configured once keeps every cache variable it was given, so a preset changed later (a case's time
# limit raised, PYCO_SCRIPT_CASE_SECONDS) is not seen there, and a run judged against it uses the old value. At
# 006-02-1, fuzz, debug-switch and coverage kept 240, 60 and 60 against their presets' 300, 120 and 300.
#
# Usage: python3 -I tools/verification/preset_held.py <build directory>...
#        python3 -I tools/verification/preset_held.py --self-test
# Each directory whose name is a configure preset's (binaryDir `build/${presetName}`) and which holds a CMakeCache.txt
# has every cacheVariable of its preset, inherited ones included, compared with its cache. A difference, or a variable
# missing from the cache, is printed and the exit is 1; `cmake --preset <name>` sets them again. Any other directory is
# passed over. gated.sh runs it on the directory of every `cmake --build` it starts, and refuses the run on 1.
import json
import os
import sys
import tempfile

# The preset is the one of the tree the directory was configured from (CMAKE_HOME_DIRECTORY in its cache), never of the
# tree these tools stand in: a frozen copy built by later tools is held to its own presets (006/05-3: a measure's tree
# with a limit of 60 s was refused by the 90 s its tools' tree had since). A compiler named by the preset is held in
# the cache by the path CMake found it at.
_FOUND_BY_PATH = ('CMAKE_C_COMPILER', 'CMAKE_CXX_COMPILER')


def _presets(path):
    with open(path, encoding='utf-8') as file:
        return {preset['name']: preset for preset in json.load(file).get('configurePresets', [])}


def _variables(presets, name):
    preset = presets[name]
    inherited = preset.get('inherits', [])
    inherited = [inherited] if isinstance(inherited, str) else inherited
    variables = {}
    for parent in inherited:
        variables.update(_variables(presets, parent))
    for key, value in preset.get('cacheVariables', {}).items():
        variables[key] = value['value'] if isinstance(value, dict) else value
    return variables


def _cache(path):
    values = {}
    with open(path, encoding='utf-8', errors='replace') as file:
        for line in file:
            line = line.rstrip('\n')
            if not line or line.startswith('#') or line.startswith('//') or '=' not in line or ':' not in line.split('=', 1)[0]:
                continue
            key, value = line.split('=', 1)
            values[key.split(':', 1)[0]] = value
    return values


def held(directory):
    """The differences between `directory`'s cache and its preset, as lines; none when it is held or is no preset's."""
    name = os.path.basename(os.path.normpath(directory))
    cache_path = os.path.join(directory, 'CMakeCache.txt')
    if not os.path.isfile(cache_path):
        return []
    cache = _cache(cache_path)
    presets_path = os.path.join(cache.get('CMAKE_HOME_DIRECTORY', ''), 'CMakePresets.json')
    if not os.path.isfile(presets_path):
        return ['%s: configured from no tree with presets (%s)' % (directory, cache.get('CMAKE_HOME_DIRECTORY', 'none named'))]
    presets = _presets(presets_path)
    if name not in presets:
        return []
    differences = []
    for key, wanted in sorted(_variables(presets, name).items()):
        wanted = str(wanted)
        if key not in cache:
            differences.append('%s: %s missing from the cache (the preset gives %s)' % (directory, key, wanted))
        elif cache[key] != wanted and not (key in _FOUND_BY_PATH and os.path.basename(cache[key]) == os.path.basename(wanted)):
            differences.append('%s: %s is %s in the cache, %s in the preset' % (directory, key, cache[key], wanted))
    return differences


def _self_test():
    with tempfile.TemporaryDirectory() as scratch:
        presets_path = os.path.join(scratch, 'CMakePresets.json')
        with open(presets_path, 'w', encoding='utf-8') as file:
            json.dump({'configurePresets': [
                {'name': 'base', 'hidden': True, 'cacheVariables': {'A': 'one'}},
                {'name': 'gcc', 'cacheVariables': {'CMAKE_CXX_COMPILER': 'g++-15'}},
                {'name': 'fuzz', 'inherits': 'base', 'cacheVariables': {'PYCO_SCRIPT_CASE_SECONDS': '300', 'B': {'type': 'BOOL', 'value': 'ON'}}},
            ]}, file)
        cases = [
            ('held', 'fuzz', 'A:STRING=one\nB:BOOL=ON\nPYCO_SCRIPT_CASE_SECONDS:STRING=300\n', 0),
            ('a limit left from before', 'fuzz', 'A:STRING=one\nB:BOOL=ON\nPYCO_SCRIPT_CASE_SECONDS:STRING=240\n', 1),
            ('an inherited variable changed', 'fuzz', 'A:STRING=two\nB:BOOL=ON\nPYCO_SCRIPT_CASE_SECONDS:STRING=300\n', 1),
            ('a variable missing', 'fuzz', 'A:STRING=one\nPYCO_SCRIPT_CASE_SECONDS:STRING=300\n', 1),
            ('no preset of its name', 'other', 'PYCO_SCRIPT_CASE_SECONDS:STRING=1\n', 0),
            ('a compiler found at its path', 'gcc', 'CMAKE_CXX_COMPILER:FILEPATH=/opt/homebrew/bin/g++-15\n', 0),
            ('another compiler', 'gcc', 'CMAKE_CXX_COMPILER:FILEPATH=/usr/bin/clang++\n', 1),
        ]
        # A second tree whose limit is another: its own cache is held to it, and the first tree's limit there is a
        # difference.
        frozen = os.path.join(scratch, 'frozen')
        os.makedirs(frozen)
        with open(os.path.join(frozen, 'CMakePresets.json'), 'w', encoding='utf-8') as file:
            json.dump({'configurePresets': [{'name': 'fuzz', 'cacheVariables': {'PYCO_SCRIPT_CASE_SECONDS': '60'}}]}, file)
        homes = {"a frozen tree's own limit": frozen, "another tree's limit in a frozen one": frozen, 'a tree gone': os.path.join(scratch, 'gone')}
        cases += [
            ("a frozen tree's own limit", 'fuzz', 'PYCO_SCRIPT_CASE_SECONDS:STRING=60\n', 0),
            ("another tree's limit in a frozen one", 'fuzz', 'PYCO_SCRIPT_CASE_SECONDS:STRING=300\n', 1),
            ('a tree gone', 'fuzz', 'PYCO_SCRIPT_CASE_SECONDS:STRING=60\n', 1),
        ]
        failed = 0
        for label, name, text, expected in cases:
            directory = os.path.join(scratch, label.replace(' ', '-'), name)
            os.makedirs(directory)
            with open(os.path.join(directory, 'CMakeCache.txt'), 'w', encoding='utf-8') as file:
                file.write('# CMake cache\n//A comment\nCMAKE_HOME_DIRECTORY:INTERNAL=%s\n' % homes.get(label, scratch) + text)
            found = len(held(directory))
            if (found > 0) != (expected > 0):
                print('preset_held self-test: %s: %d differences, expected %s' % (label, found, 'some' if expected else 'none'))
                failed += 1
        print('preset_held self-test: %d of %d cases as expected' % (len(cases) - failed, len(cases)))
        return 1 if failed else 0


def main(arguments):
    if arguments == ['--self-test']:
        return _self_test()
    if not arguments:
        print('usage: preset_held.py <build directory>... | --self-test')
        return 2
    differences = []
    for directory in arguments:
        differences.extend(held(directory))
    for line in differences:
        print(line)
    return 1 if differences else 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
