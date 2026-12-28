// bytecode/declared.cpp - what a program declares, as its block holds it for a host to read (20
// "Reflection", plans/007-boundary 05-3): `set_listing` writes the checker's list into the builder, each text once, and
// the rest reads it in place.
#include "block.h"

#include <string.h>

namespace pyco_script
{
    namespace bytecode
    {
        // ---- writing ------------------------------------------------------------------------------------------------

        namespace
        {
            // The texts so far: each one's number by its bytes, where each ends, and the bytes.
            struct _texts_t
            {
                const listing_t *listing;
                core::hash_map_t<core::string_view_t, uint32_t> numbers;
                core::array_t<uint32_t> ends;
                core::array_t<char> bytes;
                bool kept;
            };
        } // namespace

        static core::string_view_t _listed(const listing_t *listing, text_place_t place)
        {
            return {.data = listing->text.data + place.first, .length = place.length};
        }

        // The number of a text, its own the first time it is met; NOT_LISTED for none.
        static uint32_t _number(_texts_t *texts, text_place_t place)
        {
            const core::string_view_t text = _listed(texts->listing, place);
            if (text.length == 0 || !texts->kept)
            {
                return NOT_LISTED;
            }
            if (const uint32_t *found = core::find(&texts->numbers, text))
            {
                return *found;
            }
            const uint32_t number = texts->ends.count;
            texts->kept = core::insert(&texts->numbers, text, number);
            for (uint32_t at = 0; at < text.length && texts->kept; at++)
            {
                texts->kept = core::push(&texts->bytes, text.data[at]);
            }
            texts->kept = texts->kept && core::push(&texts->ends, texts->bytes.count);
            return number;
        }

        static bool _append_words(core::array_t<uint32_t> *section, core::view_t<const uint32_t> words)
        {
            bool kept = true;
            for (uint32_t word = 0; word < words.count && kept; word++)
            {
                kept = core::push(section, words.data[word]);
            }
            return kept;
        }

        static bool _append_word(core::array_t<uint8_t> *section, uint32_t word)
        {
            uint8_t bytes[sizeof(word)];
            memcpy(bytes, &word, sizeof(word));
            bool kept = true;
            for (uint32_t byte = 0; byte < sizeof(word) && kept; byte++)
            {
                kept = core::push(section, bytes[byte]);
            }
            return kept;
        }

        listing_t listing(const allocator_t *allocator)
        {
            return {.modules = {.allocator = allocator}, .declarations = {.allocator = allocator}, .members = {.allocator = allocator}, .annotations = {.allocator = allocator}, .text = {.allocator = allocator}};
        }

        void destroy(listing_t *listing)
        {
            core::destroy(&listing->modules);
            core::destroy(&listing->declarations);
            core::destroy(&listing->members);
            core::destroy(&listing->annotations);
            core::destroy(&listing->text);
        }

        bool set_listing(builder_t *builder, const listing_t &listing)
        {
            PYCO_SCRIPT_ASSERT(builder->modules.count == 0 && builder->declared_text.count == 0, "what a program declares, given once");
            const allocator_t *allocator = builder->allocator;
            _texts_t texts = {.listing = &listing, .numbers = {.allocator = allocator}, .ends = {.allocator = allocator}, .bytes = {.allocator = allocator}, .kept = true};
            bool kept = true;
            // The rows in the sections' order, so a text's number is the place of its first use among them all.
            for (uint32_t index = 0; index < listing.modules.count && kept; index++)
            {
                const declared_module_t &row = listing.modules.data[index];
                const uint32_t words[_MODULE_WORDS] = {_number(&texts, row.path), row.first};
                kept = _append_words(&builder->modules, {.data = words, .count = _MODULE_WORDS});
            }
            for (uint32_t index = 0; index < listing.declarations.count && kept; index++)
            {
                const declaration_t &row = listing.declarations.data[index];
                PYCO_SCRIPT_ASSERT(row.form == NOT_LISTED || row.form < builder->text_forms.count, "a form of the program's");
                PYCO_SCRIPT_ASSERT(row.origin == NOT_LISTED || row.held == NOT_LISTED, "an instance is a type's, which holds nothing");
                const uint32_t words[_DECLARATION_WORDS] = {_number(&texts, row.name), static_cast<uint32_t>(row.kind) | row.flags << 8, row.form, row.first_member, row.origin == NOT_LISTED ? row.held : row.origin};
                const debug_position_t position = position_of(builder, row.range);
                uint32_t place[_DECLARATION_PLACE_WORDS];
                memcpy(place, &position, sizeof(position));
                kept = _append_words(&builder->declarations, {.data = words, .count = _DECLARATION_WORDS}) && (!builder->debug || _append_words(&builder->declaration_places, {.data = place, .count = _DECLARATION_PLACE_WORDS}));
            }
            for (uint32_t index = 0; index < listing.members.count && kept; index++)
            {
                const member_t &row = listing.members.data[index];
                PYCO_SCRIPT_ASSERT(row.form == NOT_LISTED || row.form < builder->text_forms.count, "a form of the program's");
                const uint32_t name = _number(&texts, row.name);
                const bool valued = row.kind == member_kind_t::enum_case; // whose value stands where another's type does
                const uint32_t words[_MEMBER_WORDS] = {name, static_cast<uint32_t>(row.kind) | static_cast<uint32_t>(row.mode) << 8, valued ? static_cast<uint32_t>(row.value) : row.form, valued ? static_cast<uint32_t>(row.value >> 32) : _number(&texts, row.written),
                                                       row.first_member};
                kept = _append_words(&builder->members, {.data = words, .count = _MEMBER_WORDS});
            }
            // What few of them have, aside by its holder, a member's after every declaration's.
            const uint32_t holders = listing.declarations.count + listing.members.count;
            for (uint32_t holder = 0; holder < holders && kept; holder++)
            {
                const text_place_t place = holder < listing.declarations.count ? listing.declarations.data[holder].documentation : listing.members.data[holder - listing.declarations.count].documentation;
                const uint32_t words[_DOCUMENTATION_WORDS] = {holder, _number(&texts, place)};
                kept = words[1] == NOT_LISTED || _append_words(&builder->documentation, {.data = words, .count = _DOCUMENTATION_WORDS});
            }
            for (uint32_t holder = 0; holder < holders && kept; holder++)
            {
                const bool member = holder >= listing.declarations.count;
                const uint32_t first = member ? listing.members.data[holder - listing.declarations.count].first_annotation : listing.declarations.data[holder].first_annotation;
                const uint32_t count = member ? listing.members.data[holder - listing.declarations.count].annotation_count : listing.declarations.data[holder].annotation_count;
                PYCO_SCRIPT_ASSERT(count == 0 || first * _ANNOTATION_WORDS == builder->annotations.count, "the annotations by their holders, each run where the one before it ended");
                for (uint32_t index = first; index < first + count && kept; index++)
                {
                    const annotation_t &row = listing.annotations.data[index];
                    const uint32_t words[_ANNOTATION_WORDS] = {holder, _number(&texts, row.name), row.array, row.element};
                    kept = _append_words(&builder->annotations, {.data = words, .count = _ANNOTATION_WORDS});
                }
            }
            // The texts, once each is known: how many, where each ends, and their bytes.
            kept = kept && texts.kept && (texts.ends.count == 0 || _append_word(&builder->declared_text, texts.ends.count));
            for (uint32_t index = 0; index < texts.ends.count && kept; index++)
            {
                kept = _append_word(&builder->declared_text, texts.ends.data[index]);
            }
            for (uint32_t index = 0; index < texts.bytes.count && kept; index++)
            {
                kept = core::push(&builder->declared_text, static_cast<uint8_t>(texts.bytes.data[index]));
            }
            core::destroy(&texts.numbers);
            core::destroy(&texts.ends);
            core::destroy(&texts.bytes);
            return kept;
        }

        // ---- reading ------------------------------------------------------------------------------------------------

        static const _header_t *_header(const program_t *program)
        {
            return reinterpret_cast<const _header_t *>(program->block);
        }

        // The rows of a section, and one of them.
        static uint32_t _rows(const program_t *program, _section_t section, uint32_t words)
        {
            return _header(program)->sections[static_cast<uint32_t>(section)].size / (words * static_cast<uint32_t>(sizeof(uint32_t)));
        }

        static const uint32_t *_row(const program_t *program, _section_t section, uint32_t words, uint32_t index)
        {
            PYCO_SCRIPT_ASSERT(index < _rows(program, section, words), "a row the program has");
            return reinterpret_cast<const uint32_t *>(program->block + _header(program)->sections[static_cast<uint32_t>(section)].offset) + words * index;
        }

        // The first of the rows that name their holder whose holder is `holder` or past it, by halves: they rise by it.
        static uint32_t _first_held(const program_t *program, _section_t section, uint32_t words, uint32_t holder)
        {
            uint32_t low = 0;
            uint32_t high = _rows(program, section, words);
            while (low < high)
            {
                const uint32_t middle = low + (high - low) / 2;
                const bool before = _row(program, section, words, middle)[0] < holder;
                low = before ? middle + 1 : low;
                high = before ? high : middle;
            }
            return low;
        }

        // A text's place in the section, by its number.
        static text_place_t _place(const program_t *program, uint32_t number)
        {
            if (number == NOT_LISTED)
            {
                return {.first = 0, .length = 0};
            }
            const uint32_t *words = reinterpret_cast<const uint32_t *>(program->block + _header(program)->sections[static_cast<uint32_t>(_section_t::declared_text)].offset);
            PYCO_SCRIPT_ASSERT(number < words[0], "a text the program has");
            const uint32_t from = number == 0 ? 0 : words[number]; // the end of the one before it
            return {.first = (1 + words[0]) * static_cast<uint32_t>(sizeof(uint32_t)) + from, .length = words[1 + number] - from};
        }

        // A holder's documentation, and the run of its annotations.
        static text_place_t _documentation(const program_t *program, uint32_t holder)
        {
            const uint32_t place = _first_held(program, _section_t::documentation, _DOCUMENTATION_WORDS, holder);
            const uint32_t *words = place < _rows(program, _section_t::documentation, _DOCUMENTATION_WORDS) ? _row(program, _section_t::documentation, _DOCUMENTATION_WORDS, place) : nullptr;
            return words != nullptr && words[0] == holder ? _place(program, words[1]) : text_place_t{.first = 0, .length = 0};
        }

        static uint32_t _annotations_of(const program_t *program, uint32_t holder)
        {
            return _first_held(program, _section_t::annotations, _ANNOTATION_WORDS, holder);
        }

        // Where a member's own members begin; past the last member, where they end.
        static uint32_t _inner_of(const program_t *program, uint32_t member)
        {
            return member < member_count(program) ? _row(program, _section_t::members, _MEMBER_WORDS, member)[4] : member_count(program);
        }

        core::string_view_t declared_text(const program_t *program, text_place_t place)
        {
            const _extent_t &extent = _header(program)->sections[static_cast<uint32_t>(_section_t::declared_text)];
            PYCO_SCRIPT_ASSERT(uint64_t{place.first} + place.length <= extent.size, "a text of the program's");
            return {.data = reinterpret_cast<const char *>(program->block + extent.offset + place.first), .length = place.length};
        }

        uint32_t declared_module_count(const program_t *program)
        {
            return _rows(program, _section_t::modules, _MODULE_WORDS);
        }

        declared_module_t declared_module(const program_t *program, uint32_t index)
        {
            const uint32_t *words = _row(program, _section_t::modules, _MODULE_WORDS, index);
            return {.path = _place(program, words[0]), .first = words[1]};
        }

        uint32_t declaration_count(const program_t *program)
        {
            return _rows(program, _section_t::declarations, _DECLARATION_WORDS);
        }

        declaration_t declaration(const program_t *program, uint32_t index)
        {
            const uint32_t *words = _row(program, _section_t::declarations, _DECLARATION_WORDS, index);
            const uint32_t flags = words[1] >> 8;
            const bool instance = (flags & DECLARED_INSTANCE) != 0;
            // A run ends where the next one's begins, the last one's where the members' own do.
            const uint32_t end = index + 1 < declaration_count(program) ? words[_DECLARATION_WORDS + 3] : _inner_of(program, 0);
            const uint32_t annotations = _annotations_of(program, index);
            return {.name = _place(program, words[0]),
                    .kind = static_cast<declared_kind_t>(words[1] & 0xFF),
                    .flags = flags,
                    .form = words[2],
                    .documentation = _documentation(program, index),
                    .first_member = words[3],
                    .member_count = end - words[3],
                    .first_annotation = annotations,
                    .annotation_count = _annotations_of(program, index + 1) - annotations,
                    .origin = instance ? words[4] : NOT_LISTED,
                    .held = instance ? NOT_LISTED : words[4],
                    .range = {}};
        }

        debug_position_t declared_place(const program_t *program, uint32_t index)
        {
            debug_position_t place = {};
            if (has_debug(program))
            {
                memcpy(&place, _row(program, _section_t::declaration_places, _DECLARATION_PLACE_WORDS, index), sizeof(place));
            }
            return place;
        }

        uint32_t member_count(const program_t *program)
        {
            return _rows(program, _section_t::members, _MEMBER_WORDS);
        }

        member_t member(const program_t *program, uint32_t index)
        {
            const uint32_t *words = _row(program, _section_t::members, _MEMBER_WORDS, index);
            const member_kind_t kind = static_cast<member_kind_t>(words[1] & 0xFF);
            const bool valued = kind == member_kind_t::enum_case;
            const uint32_t holder = declaration_count(program) + index;
            const uint32_t annotations = _annotations_of(program, holder);
            return {.name = _place(program, words[0]),
                    .kind = kind,
                    .mode = static_cast<parameter_mode_t>(words[1] >> 8),
                    .form = valued ? NOT_LISTED : words[2],
                    .written = _place(program, valued ? NOT_LISTED : words[3]),
                    .documentation = _documentation(program, holder),
                    .value = valued ? uint64_t{words[3]} << 32 | words[2] : 0,
                    .first_member = words[4],
                    .member_count = _inner_of(program, index + 1) - words[4],
                    .first_annotation = annotations,
                    .annotation_count = _annotations_of(program, holder + 1) - annotations};
        }

        uint32_t annotation_count(const program_t *program)
        {
            return _rows(program, _section_t::annotations, _ANNOTATION_WORDS);
        }

        annotation_t annotation(const program_t *program, uint32_t index)
        {
            const uint32_t *words = _row(program, _section_t::annotations, _ANNOTATION_WORDS, index);
            return {.name = _place(program, words[1]), .array = words[2], .element = words[3]};
        }

        core::string_view_t declared_kind_name(declared_kind_t kind)
        {
            switch (kind)
            {
            case declared_kind_t::function:
                return core::text("function");
            case declared_kind_t::method:
                return core::text("method");
            case declared_kind_t::constant:
                return core::text("constant");
            case declared_kind_t::structure:
                return core::text("struct");
            case declared_kind_t::enumeration:
                return core::text("enum");
            case declared_kind_t::interface:
                return core::text("interface");
            case declared_kind_t::type:
                return core::text("type");
            }
            return {};
        }

        core::string_view_t member_kind_name(member_kind_t kind)
        {
            switch (kind)
            {
            case member_kind_t::field:
                return core::text("field");
            case member_kind_t::enum_case:
                return core::text("case");
            case member_kind_t::payload_field:
                return core::text("payload");
            case member_kind_t::parameter:
                return core::text("parameter");
            case member_kind_t::result:
                return core::text("result");
            case member_kind_t::member:
                return core::text("member");
            case member_kind_t::type_parameter:
                return core::text("type_parameter");
            }
            return {};
        }
    } // namespace bytecode
} // namespace pyco_script
