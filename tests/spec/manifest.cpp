// spec/manifest.cpp - the manifest of the examples the compiler does not support yet, tests/spec/unsupported.txt
// (plans/003 V16, 03 R2): its hash, its lines read against the specification, and the line that lists an example.
// The file's header defines the line, the hash and the order; this follows it.

#include "spec.h"

namespace pyco_script
{
    namespace spec
    {
        uint64_t manifest_hash(core::string_view_t bytes)
        {
            uint64_t hash = 0xcbf29ce484222325u; // FNV-1a 64's offset basis
            for (uint32_t index = 0; index < bytes.length; index++)
            {
                hash ^= static_cast<uint8_t>(bytes.data[index]);
                hash *= 0x00000100000001b3u; // and its prime, modulo 2^64
            }
            return hash;
        }

        // A feature's name: a snake_case word.
        static bool _is_feature(core::string_view_t name)
        {
            bool valid = name.length > 0 && name.data[0] >= 'a' && name.data[0] <= 'z';
            for (uint32_t index = 1; index < name.length && valid; index++)
            {
                char byte = name.data[index];
                valid = (byte >= 'a' && byte <= 'z') || (byte >= '0' && byte <= '9') || byte == '_';
            }
            return valid;
        }

        // Sixteen lower-case hexadecimal digits.
        static bool _hash_text(core::string_view_t text, uint64_t *hash)
        {
            *hash = 0;
            bool valid = text.length == 16;
            for (uint32_t index = 0; index < text.length && valid; index++)
            {
                char byte = text.data[index];
                bool digit = byte >= '0' && byte <= '9';
                valid = digit || (byte >= 'a' && byte <= 'f');
                *hash = *hash * 16 + static_cast<uint64_t>(digit ? byte - '0' : byte - 'a' + 10);
            }
            return valid;
        }

        bool append_manifest_line(core::string_builder_t *out, const specification_t *specification, uint32_t example, core::string_view_t feature)
        {
            const example_t &shown = specification->examples.data[example];
            return core::append(out, specification->documents.data[specification->fences.data[shown.fence].document].name) && core::append_byte(out, '#') && core::append(out, shown.anchor) &&
                   core::append_byte(out, ' ') && core::append_unsigned(out, shown.hash, {.base = 16, .width = 16, .zero_pad = true}) && core::append_byte(out, ' ') && core::append(out, feature);
        }

        // A problem at `line` of the manifest, whose message is `first`, `second` and `third` in turn.
        static bool _problem(manifest_t *manifest, core::string_view_t path, uint32_t line, core::string_view_t first, core::string_view_t second = {}, core::string_view_t third = {})
        {
            core::string_builder_t message = {.bytes = {.allocator = manifest->allocator}};
            bool kept = core::append(&message, first) && core::append(&message, second) && core::append(&message, third) &&
                        add_problem(&manifest->problems, &manifest->_text, path, line, 0, core::view(&message));
            core::destroy(&message);
            return kept;
        }

        // A problem whose message ends with the line that lists `example` with `feature`.
        static bool _line_problem(manifest_t *manifest, const specification_t *specification, core::string_view_t path, uint32_t line, core::string_view_t first, uint32_t example, core::string_view_t feature)
        {
            core::string_builder_t message = {.bytes = {.allocator = manifest->allocator}};
            bool kept = core::append(&message, first) && append_manifest_line(&message, specification, example, feature) && add_problem(&manifest->problems, &manifest->_text, path, line, 0, core::view(&message));
            core::destroy(&message);
            return kept;
        }

        bool read_manifest(manifest_t *manifest, const specification_t *specification, core::string_view_t path, core::string_view_t text)
        {
            manifest->entries = {.allocator = manifest->allocator};
            manifest->problems = {.allocator = manifest->allocator};
            manifest->_text = {.parent = manifest->allocator};
            bool kept = true;
            // Lines end with a line feed alone, as docs/language's do (AG4): one problem, at the first carriage return.
            uint32_t carriage_line = 1;
            for (uint32_t at = 0; at < text.length && kept; at++)
            {
                if (text.data[at] == '\r')
                {
                    kept = _problem(manifest, path, carriage_line, core::text("a carriage return: the manifest ends its lines with a line feed alone"));
                    break;
                }
                carriage_line += text.data[at] == '\n';
            }
            uint32_t line_number = 1;
            for (uint32_t start = 0; start < text.length && kept; line_number++)
            {
                uint32_t end = start;
                while (end < text.length && text.data[end] != '\n')
                {
                    end++;
                }
                core::string_view_t line = core::slice(text, start, end);
                start = end + 1;
                if (line.length == 0 || line.data[0] == '#')
                {
                    continue;
                }
                // `<file>#<anchor> <hash> <feature>`: three fields, one space apart.
                core::string_view_t fields[3] = {};
                uint32_t field_count = 0;
                bool well_formed = true;
                for (uint32_t field_start = 0; field_start <= line.length && well_formed;)
                {
                    uint32_t field_end = field_start;
                    while (field_end < line.length && line.data[field_end] != ' ')
                    {
                        field_end++;
                    }
                    well_formed = field_end > field_start && field_count < 3;
                    if (well_formed)
                    {
                        fields[field_count++] = core::slice(line, field_start, field_end);
                    }
                    field_start = field_end + 1;
                }
                uint32_t hash_sign = 0;
                manifest_entry_t entry = {.line = line_number};
                well_formed = well_formed && field_count == 3 && core::find(fields[0], core::text("#"), &hash_sign) && _hash_text(fields[1], &entry.hash);
                if (!well_formed)
                {
                    kept = _problem(manifest, path, line_number, core::text("a line is `<file>#<anchor> <hash> <feature>`, with a hash of 16 lower-case hexadecimal digits"));
                    continue;
                }
                entry.file = core::slice(fields[0], 0, hash_sign);
                entry.anchor = core::slice(fields[0], hash_sign + 1, fields[0].length);
                entry.feature = fields[2];
                if (!_is_feature(entry.feature))
                {
                    kept = _problem(manifest, path, line_number, core::text("`"), entry.feature, core::text("` is not a feature's name, which is a snake_case word"));
                }
                for (uint32_t index = 0; index < specification->examples.count && !entry.example; index++)
                {
                    entry.example = specification->examples.data[index].hash == entry.hash ? index + 1 : 0;
                }
                if (!entry.example)
                {
                    kept = kept && _problem(manifest, path, line_number, core::text("the line names no example: no example's text hashes to "), fields[1]);
                }
                else
                {
                    const example_t &named = specification->examples.data[entry.example - 1];
                    bool here = core::equal(specification->documents.data[specification->fences.data[named.fence].document].name, entry.file) && core::equal(named.anchor, entry.anchor);
                    if (!here)
                    {
                        kept = kept && _line_problem(manifest, specification, path, line_number, core::text("the example of this hash is in another file or section; correct the line to: "), entry.example - 1, entry.feature);
                    }
                }
                // The specification's order, each example once (the header's last paragraph).
                for (uint32_t index = 0; index < manifest->entries.count && kept && entry.example; index++)
                {
                    const manifest_entry_t &earlier = manifest->entries.data[index];
                    core::string_builder_t message = {.bytes = {.allocator = manifest->allocator}};
                    if (earlier.example == entry.example)
                    {
                        kept = core::append(&message, core::text("the line lists the same example as line ")) && core::append_unsigned(&message, earlier.line) &&
                               add_problem(&manifest->problems, &manifest->_text, path, line_number, 0, core::view(&message));
                        entry.example = 0;
                    }
                    else if (earlier.example > entry.example)
                    {
                        kept = core::append(&message, core::text("the line is out of the specification's order: its example comes before line ")) && core::append_unsigned(&message, earlier.line) && core::append(&message, core::text("'s")) &&
                               add_problem(&manifest->problems, &manifest->_text, path, line_number, 0, core::view(&message));
                        index = manifest->entries.count;
                    }
                    core::destroy(&message);
                }
                // An entry outlives the text it was read from: its views are the manifest's own.
                kept = kept && keep(&manifest->_text, entry.file, &entry.file) && keep(&manifest->_text, entry.anchor, &entry.anchor) && keep(&manifest->_text, entry.feature, &entry.feature);
                kept = kept && core::push(&manifest->entries, entry);
            }
            return kept;
        }

        void destroy(manifest_t *manifest)
        {
            core::destroy(&manifest->entries);
            core::destroy(&manifest->problems);
            core::destroy(&manifest->_text);
        }

        const manifest_entry_t *entry_for(const manifest_t *manifest, uint32_t example)
        {
            for (uint32_t index = 0; index < manifest->entries.count; index++)
            {
                if (manifest->entries.data[index].example == example + 1)
                {
                    return &manifest->entries.data[index];
                }
            }
            return nullptr;
        }
    } // namespace spec
} // namespace pyco_script
