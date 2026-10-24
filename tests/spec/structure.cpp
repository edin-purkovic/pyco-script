// spec/structure.cpp - the structural checks of docs/language (plans/003 03 R5), which check_spec.py made before them:
// fences, where tags stand and one outcome, `main`, the catalogue's codes and traps, the grammar's agreement (001/05),
// links, anchors unique within a file (K5), and the prose width. Each reads only the model the reader built
// (reader.cpp), and reports a problem at its file and line.

#include "spec.h"

namespace pyco
{
    namespace spec
    {
        static bool _is(core::string_view_t text, const char *expected)
        {
            return core::equal(text, core::text(expected));
        }

        static bool _is_name_start(char byte)
        {
            return (byte >= 'a' && byte <= 'z') || byte == '_';
        }

        static bool _is_name_byte(char byte)
        {
            return _is_name_start(byte) || (byte >= '0' && byte <= '9');
        }

        static void _ready(findings_t *findings)
        {
            if (!findings->_ready)
            {
                findings->problems = {.allocator = findings->allocator};
                findings->_text = {.parent = findings->allocator};
                findings->_ready = true;
            }
        }

        // A problem whose message is its parts in turn.
        static bool _problem(findings_t *findings, core::string_view_t path, uint32_t line, uint32_t example, core::string_view_t first, core::string_view_t second = {},
                             core::string_view_t third = {}, core::string_view_t fourth = {}, core::string_view_t fifth = {})
        {
            core::string_builder_t message = {.bytes = {.allocator = findings->allocator}};
            bool kept = core::append(&message, first) && core::append(&message, second) && core::append(&message, third) && core::append(&message, fourth) &&
                        core::append(&message, fifth) && add_problem(&findings->problems, &findings->_text, path, line, example, core::view(&message));
            core::destroy(&message);
            return kept;
        }

        // The problem `message` names, a builder the caller filled.
        static bool _problem(findings_t *findings, core::string_view_t path, uint32_t line, uint32_t example, core::string_builder_t *message)
        {
            bool kept = add_problem(&findings->problems, &findings->_text, path, line, example, core::view(message));
            core::destroy(message);
            return kept;
        }

        // The document named `name`, or the documents' count.
        static uint32_t _document(const specification_t *specification, core::string_view_t name)
        {
            for (uint32_t index = 0; index < specification->documents.count; index++)
            {
                if (core::equal(specification->documents.data[index].name, name))
                {
                    return index;
                }
            }
            return specification->documents.count;
        }

        static uint32_t _document(const specification_t *specification, const char *name)
        {
            return _document(specification, core::text(name));
        }

        static core::string_view_t _path_of(const specification_t *specification, uint32_t example)
        {
            return specification->documents.data[specification->fences.data[specification->examples.data[example].fence].document].path;
        }

        // The line of byte `offset` of `text`, from 1.
        static uint32_t _line_of(core::string_view_t text, uint32_t offset)
        {
            uint32_t line = 1;
            for (uint32_t at = 0; at < offset && at < text.length; at++)
            {
                line += text.data[at] == '\n';
            }
            return line;
        }

        // Whether line `line` of `document` is inside a fence, its opening and closing lines included, as the reader
        // read them.
        static bool _in_fence(const specification_t *specification, uint32_t document, uint32_t line)
        {
            for (uint32_t index = 0; index < specification->fences.count; index++)
            {
                const fence_t &fence = specification->fences.data[index];
                uint32_t closing = fence.line + _line_of(fence.body, fence.body.length);
                if (fence.document == document && line >= fence.line && line <= closing)
                {
                    return true;
                }
            }
            return false;
        }

        // ---- fences -----------------------------------------------------------------------------------------------

        bool check_fences(const specification_t *specification, findings_t *findings)
        {
            _ready(findings);
            static const char *const KNOWN[] = {"pyco", "pyco-bytes", "grammar", "json", "notation"};
            bool kept = true;
            for (uint32_t index = 0; index < specification->fences.count && kept; index++)
            {
                const fence_t &fence = specification->fences.data[index];
                core::string_view_t path = specification->documents.data[fence.document].path;
                bool known = false;
                for (uint32_t name = 0; name < PYCO_COUNT_OF(KNOWN); name++)
                {
                    known = known || _is(fence.info, KNOWN[name]);
                }
                if (fence.info.length == 0)
                {
                    kept = _problem(findings, path, fence.line, 0, core::text("a fence without an info string"));
                }
                else if (!known)
                {
                    kept = _problem(findings, path, fence.line, 0, core::text("a fence whose info string `"), fence.info, core::text("` is none of pyco, pyco-bytes, grammar, json and notation"));
                }
            }
            return kept;
        }

        // ---- tags and outcomes ------------------------------------------------------------------------------------

        // Whether the part of a tag's line before it holds nothing but spaces.
        static bool _stands_alone(const specification_t *specification, const tag_t &tag)
        {
            core::string_view_t text = specification->files.data[tag.file].text;
            uint32_t start = tag.at;
            while (start > 0 && text.data[start - 1] != '\n')
            {
                start--;
            }
            bool blank = true;
            for (uint32_t at = start; at < tag.at && blank; at++)
            {
                blank = text.data[at] == ' ' || text.data[at] == '\t';
            }
            return blank;
        }

        bool check_outcomes(const specification_t *specification, findings_t *findings)
        {
            _ready(findings);
            bool kept = true;
            for (uint32_t example = 0; example < specification->examples.count && kept; example++)
            {
                const example_t &shown = specification->examples.data[example];
                core::string_view_t path = _path_of(specification, example);
                uint32_t errors = 0;
                uint32_t warnings = 0;
                uint32_t outcomes = 0;
                uint32_t observed = 0;
                uint32_t emitted = 0;
                for (uint32_t index = 0; index < shown.tag_count && kept; index++)
                {
                    const tag_t &tag = specification->tags.data[shown.first_tag + index];
                    uint32_t line = markdown_line(specification, example, specification->files.data[tag.file].offset + tag.at);
                    bool alone = _stands_alone(specification, tag);
                    switch (tag.kind)
                    {
                    case tag_kind_t::value:
                        outcomes++;
                        kept = alone || _problem(findings, path, line, example + 1, core::text("a `# expect:` tag stands on a line of its own"));
                        break;
                    case tag_kind_t::trap:
                        outcomes++;
                        kept = !alone || _problem(findings, path, line, example + 1, core::text("a `# expect trap` tag stands on the line of the code that traps"));
                        break;
                    case tag_kind_t::emitted:
                    case tag_kind_t::log:
                        observed++;
                        emitted += tag.kind == tag_kind_t::emitted;
                        kept = alone || _problem(findings, path, line, example + 1, core::text("a `# expect emitted:` or `# expect log:` tag stands on a line of its own"));
                        break;
                    case tag_kind_t::error:
                        errors++;
                        break;
                    case tag_kind_t::warning:
                        warnings++;
                        break;
                    case tag_kind_t::none:
                        break;
                    }
                }
                uint32_t fence_line = specification->fences.data[shown.fence].line;
                if (kept && shown.tag_count == 0)
                {
                    kept = _problem(findings, path, fence_line, example + 1, core::text("an example without a tag"));
                }
                else if (kept && errors && (outcomes || observed))
                {
                    kept = _problem(findings, path, fence_line, example + 1, core::text("an example with error tags has no outcome, emitted or log tag"));
                }
                else if (kept && !errors && outcomes != 1)
                {
                    core::string_builder_t message = {.bytes = {.allocator = findings->allocator}};
                    kept = core::append(&message, core::text("an example without error tags has exactly one outcome tag, `# expect:` or `# expect trap`; this one has ")) &&
                           core::append_unsigned(&message, outcomes) && _problem(findings, path, fence_line, example + 1, &message);
                }
                // A module that has an error reports no warnings, so an example with an error lists only errors (README
                // "Exactly these"); and the events an example emits are one tag, once (the README's table, AH1).
                if (kept && errors && warnings)
                {
                    kept = _problem(findings, path, fence_line, example + 1, core::text("an example with error tags has no warning tag, since a module that has an error reports no warnings"));
                }
                if (kept && emitted > 1)
                {
                    core::string_builder_t message = {.bytes = {.allocator = findings->allocator}};
                    kept = core::append(&message, core::text("an example has one `# expect emitted:` tag at most, listing every event it emits; this one has ")) &&
                           core::append_unsigned(&message, emitted) && _problem(findings, path, fence_line, example + 1, &message);
                }
            }
            return kept;
        }

        // ---- main ---------------------------------------------------------------------------------------------------

        // The text of token `index` of `tree`, or the empty text past its end.
        static core::string_view_t _token_text(const syntax::tree_t *tree, const source::registry_t *registry, uint32_t index)
        {
            if (index >= tree->tokens.tokens.count)
            {
                return {};
            }
            const syntax::token_t &token = tree->tokens.tokens.data[index];
            return source::text(registry, {.start = token.start, .end = {._value = token.start._value + token.length}});
        }

        // Whether `text`, parsed alone, defines the function `main` at its top level: a function definition whose name,
        // after its annotations, is `main`, or, where the parser could not read the definition and made it an error
        // item, one whose tokens begin `main :: function` or `main :: async function` (01's E0121 example at the end
        // of a file is one). False in `*parsed` when an allocator refused.
        static bool _defines_main(const allocator_t *allocator, core::string_view_t text, bool *parsed)
        {
            source::registry_t registry = {.allocator = allocator};
            core::interner_t interner = {.allocator = allocator};
            diagnostics::list_t list = {.allocator = allocator};
            syntax::tree_t tree = {.allocator = allocator};
            uint32_t file = 0;
            *parsed = source::add_file(&registry, core::text("main.pyco"), text, 0, &file) == source::add_result_t::added && syntax::parse(&registry, file, &interner, &list, &tree);
            bool found = false;
            for (uint32_t index = 0; *parsed && tree.nodes.count && index < syntax::child_count(&tree, 0) && !found; index++)
            {
                uint32_t item = syntax::child(&tree, 0, index);
                if (syntax::kind(tree.nodes.data[item]) == syntax::node_kind_t::error)
                {
                    uint32_t first = tree.nodes.data[item].first_token;
                    bool asynchronous = _is(_token_text(&tree, &registry, first + 2), "async");
                    found = _is(_token_text(&tree, &registry, first), "main") && _is(_token_text(&tree, &registry, first + 1), "::") &&
                            _is(_token_text(&tree, &registry, first + (asynchronous ? 3 : 2)), "function");
                    continue;
                }
                if (syntax::kind(tree.nodes.data[item]) != syntax::node_kind_t::function_definition)
                {
                    continue;
                }
                for (uint32_t part = 0; part < syntax::child_count(&tree, item); part++)
                {
                    uint32_t name = syntax::child(&tree, item, part);
                    if (syntax::kind(tree.nodes.data[name]) == syntax::node_kind_t::annotation)
                    {
                        continue;
                    }
                    found = syntax::kind(tree.nodes.data[name]) == syntax::node_kind_t::name && _is(source::text(&registry, syntax::range(&tree, name)), "main");
                    break;
                }
            }
            syntax::destroy(&tree);
            diagnostics::destroy(&list);
            core::destroy(&interner);
            source::destroy(&registry);
            return found;
        }

        bool check_main(const specification_t *specification, findings_t *findings)
        {
            _ready(findings);
            bool kept = true;
            for (uint32_t example = 0; example < specification->examples.count && kept; example++)
            {
                const example_t &shown = specification->examples.data[example];
                // E2006 is the error for a program without the entry point the runner requires.
                bool lacks_main = false;
                for (uint32_t index = 0; index < shown.tag_count; index++)
                {
                    lacks_main = lacks_main || specification->tags.data[shown.first_tag + index].code == diagnostics::code_t::e2006;
                }
                if (lacks_main || !shown.file_count)
                {
                    continue;
                }
                bool parsed = false;
                bool found = _defines_main(findings->allocator, specification->files.data[shown.first_file].text, &parsed);
                kept = parsed && (found ||
                                  _problem(findings, _path_of(specification, example), specification->fences.data[shown.fence].line, example + 1,
                                           core::text("an example whose main.pyco defines no function `main`, which only E2006's example may lack")));
            }
            return kept;
        }

        // ---- the catalogue's codes and traps ----------------------------------------------------------------------

        static bool _tagged(const specification_t *specification, core::string_view_t code)
        {
            for (uint32_t index = 0; index < specification->tags.count; index++)
            {
                const tag_t &tag = specification->tags.data[index];
                if ((tag.kind == tag_kind_t::error || tag.kind == tag_kind_t::warning) && core::equal(diagnostics::code_text(tag.code), code))
                {
                    return true;
                }
            }
            return false;
        }

        static bool _in_catalogue(const specification_t *specification, core::string_view_t code)
        {
            for (uint32_t row = 0; row < specification->catalogue.count; row++)
            {
                if (core::equal(specification->catalogue.data[row].code, code))
                {
                    return true;
                }
            }
            return false;
        }

        // The example a tag is of.
        static uint32_t _example_of(const specification_t *specification, const tag_t &tag)
        {
            return specification->files.data[tag.file].example;
        }

        static uint32_t _tag_line(const specification_t *specification, const tag_t &tag)
        {
            return markdown_line(specification, _example_of(specification, tag), specification->files.data[tag.file].offset + tag.at);
        }

        bool check_codes(const specification_t *specification, findings_t *findings)
        {
            _ready(findings);
            bool kept = true;
            uint32_t catalogue = _document(specification, "diagnostics.md");
            core::string_view_t catalogue_path = catalogue < specification->documents.count ? specification->documents.data[catalogue].path : core::text("docs/language/diagnostics.md");
            for (uint32_t index = 0; index < specification->catalogue.count && kept; index++)
            {
                const catalogue_row_t &row = specification->catalogue.data[index];
                bool tagged = _tagged(specification, row.code);
                if (row.retired && tagged)
                {
                    kept = _problem(findings, catalogue_path, row.line, 0, core::text("the retired code `"), row.code, core::text("` has an example tag"));
                }
                else if (row.shown_by_library_tests && tagged)
                {
                    kept = _problem(findings, catalogue_path, row.line, 0, core::text("the code `"), row.code, core::text("` is one the library's tests show, and has an example tag"));
                }
                else if (!row.retired && !row.shown_by_library_tests && !tagged)
                {
                    kept = _problem(findings, catalogue_path, row.line, 0, core::text("the catalogue code `"), row.code, core::text("` has no example tag"));
                }
            }
            for (uint32_t index = 0; index < specification->tags.count && kept; index++)
            {
                const tag_t &tag = specification->tags.data[index];
                if (tag.kind != tag_kind_t::error && tag.kind != tag_kind_t::warning)
                {
                    continue; // only a diagnostic tag has a code
                }
                core::string_view_t code = diagnostics::code_text(tag.code);
                if (!_in_catalogue(specification, code))
                {
                    kept = _problem(findings, _path_of(specification, _example_of(specification, tag)), _tag_line(specification, tag), _example_of(specification, tag) + 1,
                                    core::text("the tagged code `"), code, core::text("` is not in the catalogue"));
                }
            }
            // Every code the docs mention, as a word, `E` or `W` and four digits: once per file, at its first mention.
            for (uint32_t document = 0; document < specification->documents.count && kept; document++)
            {
                core::string_view_t text = specification->documents.data[document].text;
                for (uint32_t at = 0; at + 5 <= text.length && kept; at++)
                {
                    bool word = (text.data[at] == 'E' || text.data[at] == 'W') && (at == 0 || !(_is_name_byte(text.data[at - 1]) || (text.data[at - 1] >= 'A' && text.data[at - 1] <= 'Z')));
                    for (uint32_t digit = 1; digit < 5 && word; digit++)
                    {
                        word = text.data[at + digit] >= '0' && text.data[at + digit] <= '9';
                    }
                    word = word && (at + 5 == text.length || !(_is_name_byte(text.data[at + 5]) || (text.data[at + 5] >= 'A' && text.data[at + 5] <= 'Z')));
                    core::string_view_t code = core::slice(text, at, at + 5 <= text.length ? at + 5 : text.length);
                    if (!word || _in_catalogue(specification, code))
                    {
                        continue;
                    }
                    uint32_t found = 0;
                    bool first = core::find(text, code, &found) && found == at;
                    if (first)
                    {
                        kept = _problem(findings, specification->documents.data[document].path, _line_of(text, at), 0, core::text("`"), code, core::text("` is mentioned, and is not in the catalogue"));
                    }
                }
            }
            return kept;
        }

        bool check_traps(const specification_t *specification, findings_t *findings)
        {
            _ready(findings);
            bool kept = true;
            uint32_t catalogue = _document(specification, "diagnostics.md");
            core::string_view_t catalogue_path = catalogue < specification->documents.count ? specification->documents.data[catalogue].path : core::text("docs/language/diagnostics.md");
            uint32_t readme = _document(specification, "README.md");
            core::string_view_t readme_text = readme < specification->documents.count ? specification->documents.data[readme].text : core::string_view_t{};
            for (uint32_t index = 0; index < specification->traps.count && kept; index++)
            {
                const catalogue_trap_t &trap = specification->traps.data[index];
                bool tagged = false;
                for (uint32_t tag = 0; tag < specification->tags.count && !tagged; tag++)
                {
                    tagged = specification->tags.data[tag].kind == tag_kind_t::trap && core::equal(specification->tags.data[tag].text, trap.name);
                }
                kept = tagged || _problem(findings, catalogue_path, trap.line, 0, core::text("the catalogue trap `"), trap.name, core::text("` has no example tag"));
            }
            for (uint32_t index = 0; index < specification->tags.count && kept; index++)
            {
                const tag_t &tag = specification->tags.data[index];
                if (tag.kind != tag_kind_t::trap)
                {
                    continue;
                }
                uint32_t dot = 0;
                uint32_t example = _example_of(specification, tag);
                if (core::find(tag.text, core::text("."), &dot))
                {
                    // A host trap, `module.name`: the README's test host names each in backquotes.
                    core::string_builder_t quoted = {.bytes = {.allocator = findings->allocator}};
                    uint32_t unused = 0;
                    kept = core::append_byte(&quoted, '`') && core::append(&quoted, tag.text) && core::append_byte(&quoted, '`');
                    bool defined = kept && core::find(readme_text, core::view(&quoted), &unused);
                    core::destroy(&quoted);
                    kept = kept && (defined || _problem(findings, _path_of(specification, example), _tag_line(specification, tag), example + 1, core::text("the host trap `"), tag.text,
                                                        core::text("` is not one the README's test host defines")));
                    continue;
                }
                bool known = false;
                for (uint32_t trap = 0; trap < specification->traps.count && !known; trap++)
                {
                    known = core::equal(specification->traps.data[trap].name, tag.text);
                }
                kept = known || _problem(findings, _path_of(specification, example), _tag_line(specification, tag), example + 1, core::text("the tagged trap `"), tag.text,
                                         core::text("` is not in the catalogue"));
            }
            return kept;
        }

        // ---- the grammar ------------------------------------------------------------------------------------------

        // A production of a `grammar` block: its name, and its body as tokens separated by single spaces, so two
        // productions are the same when their bodies are equal.
        struct _production_t
        {
            core::string_view_t name;
            core::string_view_t body;
            uint32_t document;
            uint32_t line;
        };

        // The token of a grammar body that starts at or after `*at`, in check_spec.py's tokens: a quoted token, a name,
        // the `…` of a range, one of `| ( ) [ ] { } .`, or any other character. False at the body's end.
        static bool _next_token(core::string_view_t body, uint32_t *at, core::string_view_t *token)
        {
            while (*at < body.length && (body.data[*at] == ' ' || body.data[*at] == '\t'))
            {
                (*at)++;
            }
            if (*at >= body.length)
            {
                return false;
            }
            uint32_t start = *at;
            char byte = body.data[start];
            uint32_t end = start + 1;
            if (byte == '"' || byte == '`')
            {
                while (end < body.length && body.data[end] != byte)
                {
                    end++;
                }
                end = end < body.length ? end + 1 : end;
            }
            else if (_is_name_start(byte))
            {
                while (end < body.length && _is_name_byte(body.data[end]))
                {
                    end++;
                }
            }
            else if (static_cast<uint8_t>(byte) >= 0x80)
            {
                uint32_t code_point = 0;
                uint32_t taken = core::decode_utf8(body.data + start, body.length - start, &code_point);
                end = start + (taken ? taken : 1);
            }
            *token = core::slice(body, start, end);
            *at = end;
            return true;
        }

        static bool _is_name(core::string_view_t token)
        {
            bool name = token.length > 0 && _is_name_start(token.data[0]);
            for (uint32_t index = 1; index < token.length && name; index++)
            {
                name = _is_name_byte(token.data[index]);
            }
            return name;
        }

        // A production's body, made tokens and kept, and pushed; a problem when its last token is not `.`.
        static bool _finish(const specification_t *specification, findings_t *findings, core::arena_t *arena, core::string_view_t raw, _production_t *production, core::array_t<_production_t> *productions)
        {
            core::string_builder_t joined = {.bytes = {.allocator = findings->allocator}};
            core::string_view_t token = {};
            core::string_view_t last = {};
            bool kept = true;
            for (uint32_t at = 0; kept && _next_token(raw, &at, &token);)
            {
                kept = (joined.bytes.count == 0 || core::append_byte(&joined, ' ')) && core::append(&joined, token);
                last = token;
            }
            kept = kept && keep(arena, core::view(&joined), &production->body) && core::push(productions, *production);
            core::destroy(&joined);
            if (kept && !_is(last, "."))
            {
                kept = _problem(findings, specification->documents.data[production->document].path, production->line, 0, core::text("production `"), production->name, core::text("` does not end with ` .`"));
            }
            return kept;
        }

        // The productions of `document`'s `grammar` blocks (check_spec.py's reading): a production starts at the line's
        // first column, `name =`, and runs over the indented lines after it.
        static bool _productions(const specification_t *specification, findings_t *findings, core::arena_t *arena, uint32_t document, core::array_t<_production_t> *productions)
        {
            bool kept = true;
            core::string_builder_t raw = {.bytes = {.allocator = findings->allocator}};
            for (uint32_t index = 0; index < specification->fences.count && kept; index++)
            {
                const fence_t &fence = specification->fences.data[index];
                if (fence.document != document || !_is(fence.info, "grammar"))
                {
                    continue;
                }
                bool open = false;
                _production_t production = {};
                uint32_t line = fence.line + 1;
                for (uint32_t start = 0; start < fence.body.length && kept; line++)
                {
                    uint32_t end = start;
                    while (end < fence.body.length && fence.body.data[end] != '\n')
                    {
                        end++;
                    }
                    core::string_view_t text = core::slice(fence.body, start, end);
                    start = end + 1;
                    bool blank = true;
                    for (uint32_t at = 0; at < text.length && blank; at++)
                    {
                        blank = text.data[at] == ' ' || text.data[at] == '\t';
                    }
                    if (blank)
                    {
                        continue;
                    }
                    uint32_t name_end = 0;
                    while (name_end < text.length && (name_end == 0 ? _is_name_start(text.data[name_end]) : _is_name_byte(text.data[name_end])))
                    {
                        name_end++;
                    }
                    uint32_t equals = name_end;
                    while (equals < text.length && text.data[equals] == ' ')
                    {
                        equals++;
                    }
                    if (name_end > 0 && equals > name_end && equals < text.length && text.data[equals] == '=')
                    {
                        kept = !open || _finish(specification, findings, arena, core::view(&raw), &production, productions);
                        core::clear(&raw);
                        production = {.name = core::slice(text, 0, name_end), .body = {}, .document = document, .line = line};
                        open = kept && core::append(&raw, core::slice(text, equals + 1, text.length));
                    }
                    else if (open && text.data[0] == ' ')
                    {
                        kept = core::append_byte(&raw, ' ') && core::append(&raw, text);
                    }
                    else
                    {
                        kept = _problem(findings, specification->documents.data[document].path, line, 0, core::text("a grammar line that is neither a production nor its continuation"));
                    }
                }
                kept = kept && (!open || _finish(specification, findings, arena, core::view(&raw), &production, productions));
                core::clear(&raw);
            }
            core::destroy(&raw);
            return kept;
        }

        static uint32_t _production(const core::array_t<_production_t> &productions, core::string_view_t name)
        {
            for (uint32_t index = 0; index < productions.count; index++)
            {
                if (core::equal(productions.data[index].name, name))
                {
                    return index;
                }
            }
            return productions.count;
        }

        // A bullet of grammar.md, `- `a`, `b`: ...`, with its continuation lines: the productions it names and the
        // chapters it links.
        struct _bullet_t
        {
            core::string_view_t text;
            uint32_t line;
        };

        // The names a bullet's text names, `- `a`, `b`:`, or false when it names none in that form.
        static bool _bullet_names(core::string_view_t text, uint32_t index, core::string_view_t *name)
        {
            uint32_t at = 2;
            if (!core::starts_with(text, core::text("- ")))
            {
                return false;
            }
            for (uint32_t seen = 0;; seen++)
            {
                if (at >= text.length || text.data[at] != '`')
                {
                    return false;
                }
                uint32_t end = at + 1;
                while (end < text.length && _is_name_byte(text.data[end]))
                {
                    end++;
                }
                if (end == at + 1 || !_is_name_start(text.data[at + 1]) || end >= text.length || text.data[end] != '`')
                {
                    return false;
                }
                if (seen == index)
                {
                    *name = core::slice(text, at + 1, end);
                }
                at = end + 1;
                if (core::starts_with(core::slice(text, at, text.length), core::text(", `")))
                {
                    at += 2;
                    continue;
                }
                return at < text.length && text.data[at] == ':' && seen >= index;
            }
        }

        // Whether a bullet links `chapter`, as `](chapter#`, and whether it links any chapter (`](NN-name.md#`).
        static bool _links_chapter(core::string_view_t text, core::string_view_t chapter, bool *any)
        {
            bool linked = false;
            for (uint32_t at = 0; at + 2 < text.length; at++)
            {
                if (text.data[at] != ']' || text.data[at + 1] != '(')
                {
                    continue;
                }
                uint32_t end = at + 2;
                while (end < text.length && text.data[end] != '#' && text.data[end] != ')')
                {
                    end++;
                }
                core::string_view_t target = core::slice(text, at + 2, end);
                bool chapter_file = end < text.length && text.data[end] == '#' && target.length > 6 && target.data[0] >= '0' && target.data[0] <= '9' && target.data[1] >= '0' &&
                                    target.data[1] <= '9' && target.data[2] == '-' && core::ends_with(target, core::text(".md"));
                *any = *any || chapter_file;
                linked = linked || (chapter_file && core::equal(target, chapter));
            }
            return linked;
        }

        bool check_grammar(const specification_t *specification, findings_t *findings)
        {
            _ready(findings);
            uint32_t grammar_document = _document(specification, "grammar.md");
            if (grammar_document == specification->documents.count)
            {
                return true; // a fixture without grammar.md has no grammar to check
            }
            core::string_view_t grammar_path = specification->documents.data[grammar_document].path;
            core::arena_t arena = {.parent = findings->allocator};
            core::array_t<_production_t> grammar = {.allocator = findings->allocator};
            core::array_t<_production_t> others = {.allocator = findings->allocator};
            core::array_t<uint32_t> pending = {.allocator = findings->allocator};
            core::array_t<bool> reached = {.allocator = findings->allocator};
            core::array_t<_bullet_t> bullets = {.allocator = findings->allocator};
            bool kept = _productions(specification, findings, &arena, grammar_document, &grammar);
            for (uint32_t document = 0; document < specification->documents.count && kept; document++)
            {
                kept = document == grammar_document || _productions(specification, findings, &arena, document, &others);
            }
            // Each production defined once, and every name it uses defined.
            for (uint32_t index = 0; index < grammar.count && kept; index++)
            {
                const _production_t &production = grammar.data[index];
                if (_production(grammar, production.name) < index)
                {
                    kept = _problem(findings, grammar_path, production.line, 0, core::text("production `"), production.name, core::text("` is defined twice"));
                }
                core::string_view_t token = {};
                for (uint32_t at = 0; kept && _next_token(production.body, &at, &token);)
                {
                    bool defined = !_is_name(token) || _production(grammar, token) < grammar.count || _is(token, "line_end") || core::ends_with(token, core::text("_character"));
                    kept = defined || _problem(findings, grammar_path, production.line, 0, core::text("production `"), production.name, core::text("` uses `"), token,
                                               core::text("`, which grammar.md does not define"));
                }
            }
            // Every production is part of a module.
            kept = kept && core::resize(&reached, grammar.count);
            uint32_t module = _production(grammar, core::text("module"));
            kept = kept && (module == grammar.count || core::push(&pending, module));
            while (kept && pending.count)
            {
                uint32_t index = pending.data[--pending.count];
                if (reached.data[index])
                {
                    continue;
                }
                reached.data[index] = true;
                core::string_view_t token = {};
                for (uint32_t at = 0; kept && _next_token(grammar.data[index].body, &at, &token);)
                {
                    uint32_t used = _is_name(token) ? _production(grammar, token) : grammar.count;
                    kept = used == grammar.count || core::push(&pending, used);
                }
            }
            for (uint32_t index = 0; index < grammar.count && kept; index++)
            {
                kept = reached.data[index] || _production(grammar, grammar.data[index].name) < index ||
                       _problem(findings, grammar_path, grammar.data[index].line, 0, core::text("production `"), grammar.data[index].name, core::text("` is not reached from `module`"));
            }
            // Every other file's productions are grammar.md's, token for token.
            for (uint32_t index = 0; index < others.count && kept; index++)
            {
                const _production_t &production = others.data[index];
                core::string_view_t path = specification->documents.data[production.document].path;
                uint32_t found = _production(grammar, production.name);
                if (found == grammar.count)
                {
                    kept = _problem(findings, path, production.line, 0, core::text("production `"), production.name, core::text("` is not in grammar.md"));
                }
                else if (!core::equal(production.body, grammar.data[found].body))
                {
                    kept = _problem(findings, path, production.line, 0, core::text("production `"), production.name, core::text("` differs from grammar.md's: "), production.body);
                }
            }
            // The bullets: a line `- ...` outside fences, with the lines indented two spaces after it.
            core::string_view_t text = specification->documents.data[grammar_document].text;
            core::string_builder_t bullet = {.bytes = {.allocator = findings->allocator}};
            uint32_t bullet_line = 0;
            uint32_t line = 1;
            for (uint32_t start = 0; start <= text.length && kept; line++)
            {
                uint32_t end = start;
                while (end < text.length && text.data[end] != '\n')
                {
                    end++;
                }
                core::string_view_t current = core::slice(text, start, end);
                bool fenced = _in_fence(specification, grammar_document, line);
                bool continues = bullet_line && !fenced && core::starts_with(current, core::text("  "));
                if (continues)
                {
                    // check_spec.py's join: a space, then the continuation without its indent.
                    uint32_t indent = 0;
                    while (indent < current.length && current.data[indent] == ' ')
                    {
                        indent++;
                    }
                    kept = core::append_byte(&bullet, ' ') && core::append(&bullet, core::slice(current, indent, current.length));
                }
                else if (bullet_line)
                {
                    core::string_view_t kept_text = {};
                    kept = keep(&arena, core::view(&bullet), &kept_text) && core::push(&bullets, _bullet_t{.text = kept_text, .line = bullet_line});
                    core::clear(&bullet);
                    bullet_line = 0;
                }
                if (kept && !continues && !fenced && core::starts_with(current, core::text("- ")))
                {
                    bullet_line = line;
                    kept = core::append(&bullet, current);
                }
                if (end >= text.length)
                {
                    break;
                }
                start = end + 1;
            }
            if (kept && bullet_line)
            {
                core::string_view_t kept_text = {};
                kept = keep(&arena, core::view(&bullet), &kept_text) && core::push(&bullets, _bullet_t{.text = kept_text, .line = bullet_line});
            }
            core::destroy(&bullet);
            // Each production is named by one bullet, which links a chapter that writes it.
            for (uint32_t index = 0; index < grammar.count && kept; index++)
            {
                const _production_t &production = grammar.data[index];
                if (_production(grammar, production.name) < index)
                {
                    continue;
                }
                uint32_t named = bullets.count;
                for (uint32_t candidate = 0; candidate < bullets.count && kept; candidate++)
                {
                    core::string_view_t name = {};
                    bool names = false;
                    for (uint32_t ordinal = 0; !names && _bullet_names(bullets.data[candidate].text, ordinal, &name); ordinal++)
                    {
                        names = core::equal(name, production.name);
                    }
                    if (names && named < bullets.count)
                    {
                        kept = _problem(findings, grammar_path, bullets.data[candidate].line, 0, core::text("production `"), production.name, core::text("` has two bullets"));
                    }
                    named = names && named == bullets.count ? candidate : named;
                }
                if (!kept)
                {
                    break;
                }
                if (named == bullets.count)
                {
                    kept = _problem(findings, grammar_path, production.line, 0, core::text("production `"), production.name, core::text("` has no bullet naming its chapter"));
                    continue;
                }
                bool any = false;
                bool written_elsewhere = false;
                bool links_a_writer = false;
                for (uint32_t other = 0; other < others.count; other++)
                {
                    if (core::equal(others.data[other].name, production.name))
                    {
                        written_elsewhere = true;
                        links_a_writer = links_a_writer || _links_chapter(bullets.data[named].text, specification->documents.data[others.data[other].document].name, &any);
                    }
                }
                _links_chapter(bullets.data[named].text, {}, &any);
                if (!any)
                {
                    kept = _problem(findings, grammar_path, bullets.data[named].line, 0, core::text("the bullet of `"), production.name, core::text("` links no chapter"));
                }
                else if (written_elsewhere && !links_a_writer)
                {
                    kept = _problem(findings, grammar_path, bullets.data[named].line, 0, core::text("the bullet of `"), production.name, core::text("` links none of the chapters that write it"));
                }
            }
            core::destroy(&bullets);
            core::destroy(&reached);
            core::destroy(&pending);
            core::destroy(&others);
            core::destroy(&grammar);
            core::destroy(&arena);
            return kept;
        }

        // ---- links, anchors and prose -----------------------------------------------------------------------------

        static bool _is_anchor(core::string_view_t anchor)
        {
            bool valid = anchor.length > 0;
            for (uint32_t index = 0; index < anchor.length && valid; index++)
            {
                char byte = anchor.data[index];
                valid = (byte >= 'a' && byte <= 'z') || (byte >= '0' && byte <= '9') || byte == '-';
            }
            return valid;
        }

        // A file of docs/language as a link names it: letters, digits and `-`, then `.md`.
        static bool _is_document_name(core::string_view_t name)
        {
            bool valid = core::ends_with(name, core::text(".md"));
            for (uint32_t index = 0; index + 3 < name.length && valid; index++)
            {
                char byte = name.data[index];
                valid = (byte >= 'a' && byte <= 'z') || (byte >= 'A' && byte <= 'Z') || (byte >= '0' && byte <= '9') || byte == '-';
            }
            return valid;
        }

        static bool _has_anchor(const specification_t *specification, uint32_t document, core::string_view_t anchor)
        {
            for (uint32_t index = 0; index < specification->headings.count; index++)
            {
                if (specification->headings.data[index].document == document && core::equal(specification->headings.data[index].anchor, anchor))
                {
                    return true;
                }
            }
            return false;
        }

        bool check_links(const specification_t *specification, findings_t *findings)
        {
            _ready(findings);
            bool kept = true;
            for (uint32_t document = 0; document < specification->documents.count && kept; document++)
            {
                core::string_view_t text = specification->documents.data[document].text;
                core::string_view_t path = specification->documents.data[document].path;
                for (uint32_t at = 0; at + 2 < text.length && kept; at++)
                {
                    if (text.data[at] != ']' || text.data[at + 1] != '(')
                    {
                        continue;
                    }
                    uint32_t end = at + 2;
                    while (end < text.length && text.data[end] != ')' && text.data[end] != '\n')
                    {
                        end++;
                    }
                    uint32_t line = _line_of(text, at);
                    if (end >= text.length || text.data[end] != ')' || _in_fence(specification, document, line))
                    {
                        continue;
                    }
                    core::string_view_t target = core::slice(text, at + 2, end);
                    uint32_t hash = target.length;
                    for (uint32_t index = 0; index < target.length; index++)
                    {
                        hash = target.data[index] == '#' && hash == target.length ? index : hash;
                    }
                    core::string_view_t file = core::slice(target, 0, hash);
                    core::string_view_t anchor = hash < target.length ? core::slice(target, hash + 1, target.length) : core::string_view_t{};
                    // Only the links check_spec.py read: `file.md`, `file.md#anchor` and `#anchor`, with an anchor of
                    // letters, digits and `-`. Links out of docs/language are not this check's.
                    bool local = (file.length == 0 || _is_document_name(file)) && (hash == target.length ? file.length > 0 : _is_anchor(anchor));
                    if (!local)
                    {
                        continue;
                    }
                    uint32_t linked = file.length ? _document(specification, file) : document;
                    if (linked == specification->documents.count)
                    {
                        kept = _problem(findings, path, line, 0, core::text("a link to `"), file, core::text("`, which docs/language does not have"));
                    }
                    else if (anchor.length && !_has_anchor(specification, linked, anchor))
                    {
                        kept = _problem(findings, path, line, 0, core::text("a link to `"), target, core::text("`, an anchor "),
                                        file.length ? file : specification->documents.data[document].name, core::text(" does not have"));
                    }
                }
            }
            return kept;
        }

        bool check_anchors(const specification_t *specification, findings_t *findings)
        {
            _ready(findings);
            bool kept = true;
            for (uint32_t later = 0; later < specification->headings.count && kept; later++)
            {
                const heading_t &heading = specification->headings.data[later];
                for (uint32_t earlier = 0; earlier < later && kept; earlier++)
                {
                    const heading_t &other = specification->headings.data[earlier];
                    if (other.document != heading.document || !core::equal(other.anchor, heading.anchor))
                    {
                        continue;
                    }
                    core::string_builder_t message = {.bytes = {.allocator = findings->allocator}};
                    kept = core::append(&message, core::text("the heading's anchor `")) && core::append(&message, heading.anchor) && core::append(&message, core::text("` is also line ")) &&
                           core::append_unsigned(&message, other.line) && core::append(&message, core::text("'s, so a link cannot tell them apart")) &&
                           _problem(findings, specification->documents.data[heading.document].path, heading.line, 0, &message);
                    earlier = later; // one problem per heading
                }
            }
            return kept;
        }

        bool check_prose(const specification_t *specification, findings_t *findings)
        {
            _ready(findings);
            bool kept = true;
            for (uint32_t document = 0; document < specification->documents.count && kept; document++)
            {
                core::string_view_t text = specification->documents.data[document].text;
                uint32_t line = 1;
                for (uint32_t start = 0; start < text.length && kept; line++)
                {
                    uint32_t end = start;
                    while (end < text.length && text.data[end] != '\n')
                    {
                        end++;
                    }
                    core::string_view_t current = core::slice(text, start, end);
                    start = end + 1;
                    uint32_t columns = 0;
                    for (uint32_t at = 0; at < current.length; columns++)
                    {
                        uint32_t code_point = 0;
                        uint32_t taken = core::decode_utf8(current.data + at, current.length - at, &code_point);
                        at += taken ? taken : 1;
                    }
                    if (columns <= 120 || core::starts_with(current, core::text("|")) || _in_fence(specification, document, line))
                    {
                        continue;
                    }
                    core::string_builder_t message = {.bytes = {.allocator = findings->allocator}};
                    kept = core::append(&message, core::text("a prose line of ")) && core::append_unsigned(&message, columns) &&
                           core::append(&message, core::text(" columns, past the 120 that prose keeps to")) && _problem(findings, specification->documents.data[document].path, line, 0, &message);
                }
            }
            return kept;
        }

        bool check_structure(const specification_t *specification, findings_t *findings)
        {
            return check_fences(specification, findings) && check_outcomes(specification, findings) && check_main(specification, findings) && check_codes(specification, findings) &&
                   check_traps(specification, findings) && check_grammar(specification, findings) && check_links(specification, findings) && check_anchors(specification, findings) &&
                   check_prose(specification, findings);
        }

        void destroy(findings_t *findings)
        {
            core::destroy(&findings->problems);
            core::destroy(&findings->_text);
        }

        // ---- the counts -------------------------------------------------------------------------------------------

        bool count_structure(const specification_t *specification, structure_counts_t *counts)
        {
            *counts = {};
            for (uint32_t index = 0; index < specification->fences.count; index++)
            {
                core::string_view_t info = specification->fences.data[index].info;
                counts->pyco_blocks += _is(info, "pyco");
                counts->bytes_blocks += _is(info, "pyco-bytes");
                counts->grammar_blocks += _is(info, "grammar");
                counts->other_blocks += !_is(info, "pyco") && !_is(info, "pyco-bytes") && !_is(info, "grammar");
            }
            counts->example_files = specification->files.count;
            counts->file_markers = specification->files.count - specification->examples.count;
            findings_t scratch = {.allocator = specification->allocator};
            _ready(&scratch);
            core::arena_t arena = {.parent = specification->allocator};
            core::array_t<_production_t> productions = {.allocator = specification->allocator};
            uint32_t grammar_document = _document(specification, "grammar.md");
            bool kept = true;
            for (uint32_t document = 0; document < specification->documents.count && kept; document++)
            {
                core::clear(&productions);
                kept = _productions(specification, &scratch, &arena, document, &productions);
                (document == grammar_document ? counts->grammar_productions : counts->other_productions) += productions.count;
            }
            core::destroy(&productions);
            core::destroy(&arena);
            destroy(&scratch);
            counts->codes = specification->catalogue.count;
            for (uint32_t row = 0; row < specification->catalogue.count; row++)
            {
                counts->retired_codes += specification->catalogue.data[row].retired;
                counts->library_codes += specification->catalogue.data[row].shown_by_library_tests;
                counts->tagged_codes += _tagged(specification, specification->catalogue.data[row].code);
            }
            counts->traps = specification->traps.count;
            for (uint32_t trap = 0; trap < specification->traps.count; trap++)
            {
                bool tagged = false;
                for (uint32_t tag = 0; tag < specification->tags.count && !tagged; tag++)
                {
                    tagged = specification->tags.data[tag].kind == tag_kind_t::trap && core::equal(specification->tags.data[tag].text, specification->traps.data[trap].name);
                }
                counts->tagged_traps += tagged;
            }
            return kept;
        }
    } // namespace spec
} // namespace pyco
