/*
 * compile.cpp: one crate through the front end: read, parsed, checked and
 * lowered (lower.h), then compiled (frontend/c/ast-builder.h).
 */
#include "frontend/rust/compile.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <array>

#include "lower.h"
#include "port/file.h"

namespace rust
{

/* the crate's text, which `kept` frees; false: it cannot be read */
class CrateText
{
  public:
    CrateText() = default;
    CrateText(const CrateText &) = delete;
    CrateText &operator=(const CrateText &) = delete;
    ~CrateText()
    {
        free(read);
    }
    bool open(const CompileOptions &options);
    SourceText source;

  private:
    char *read = nullptr;
};

bool CrateText::open(const CompileOptions &options)
{
    source.path = options.path;
    source.text = options.text;
    size_t length = options.text_length;
    if (!source.text) {
        std::array<char, 4096> path{};
        const char *directory = options.directory;
        if (!directory)
            directory = ".";
        errno = ENAMETOOLONG;
        if (port::vpath_join(directory, options.path, path.data(), path.size()))
            read = static_cast<char *>(
                port::file_read(port::CURRENT_DIR, path.data(), &length));
        if (!read) {
            dprintf(options.errfd, "error: couldn't read `%s`: %s\n",
                    options.path, strerror(errno));
            return false;
        }
        source.text = read;
    }
    /* (a Location is 32 bits, for this text and the prelude's) */
    if (length > UINT32_MAX / 2) {
        dprintf(options.errfd, "error: `%s` is too large\n", options.path);
        return false;
    }
    source.length = static_cast<uint32_t>(length);
    return true;
}

static bool parse_crate(Unit &unit)
{
    /* (one past the crate's end is its End token's) */
    unit.prelude_base = unit.crate.length + 1;
    OwnedArray<Token> tokens, prelude_tokens;
    tokenize(unit, unit.prelude, unit.prelude_base, prelude_tokens);
    parse(unit, prelude_tokens, true);
    tokenize(unit, unit.crate, 0, tokens);
    parse(unit, tokens, false);
    if (unit.errors)
        return false;
    collect_items(unit);
    return !unit.errors;
}

int compile(const CompileOptions &options, pp::Context *p,
            const cc::Options *code)
{
    CrateText text;
    if (!text.open(options))
        return 1;
    Unit unit;
    unit.crate = text.source;
    unit.prelude = prelude_source();
    unit.errfd = options.errfd;
    if (!parse_crate(unit))
        return 1;
    Program program(unit);
    cc::Context *c = cc::ast_builder_open(p, code);
    ObjectUnit object(*c);
    bool is_lowered = CrateLowering(program, object).run();
    int failed = 1;
    if (is_lowered) {
        failed = 0;
        /* (-fsyntax-only: checked as it was lowered) */
        if (code->emit && cc::ast_builder_emit(c))
            failed = 1;
    }
    cc::ast_builder_close(c);
    return failed;
}

} // namespace rust
