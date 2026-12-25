/*
 * The `//%` directives of a test file (doc/SEP-3.md, S3): one typed parser for the contract a test source
 * declares.  Markers: `//%` and a one-line slash-star `%` comment (C and C++, C90 too), `;%` in a .vir file.
 * A key is the first word after the marker; a line with two or more spaces after the marker continues the
 * `parametrize` above it.  Keys:
 *
 *   test KIND                         compile | run | syntax
 *   tags WORD...
 *   parametrize (a, b)                then one `//%   v1 v2` line per row (a bare `parametrize a` is one column)
 *   requires KEY=V[,V]...             os, arch, abi (lp64|llp64), opt: the case is dropped when one is unmet
 *   units NAME...                     more sources of one program (cxx-run: src/test/cxx/run/units)
 *   flags TOKEN...                    argv tokens, split before ${a} is replaced by the row's value
 *   xfail bug=ID [when=opt:L|os:N|arch:N] [stage=S] [kind=K]
 *
 * An unknown key, a repeated `test` or `parametrize`, a row of the wrong width, an unbound ${name} and a
 * malformed `xfail` are errors "FILE:LINE: message"; nothing is evaluated by a shell.
 */
#ifndef VCC_BIN_VTEST_DIRECTIVE_H
#define VCC_BIN_VTEST_DIRECTIVE_H

#include "suite.h"

namespace vtest_suite
{

struct DirectiveXfail {
    char *bug = nullptr;
    char *when = nullptr; /* "opt:2", "os:linux", "arch:aarch64" or null */
    char *stage = nullptr;
    char *kind = nullptr;
    int line = 0;
};

struct DirectiveRequire {
    char *key = nullptr;
    char *values = nullptr; /* comma separated */
    int line = 0;
};

struct DirectiveSpec {
    bool present = false; /* any directive at all */
    char *kind = nullptr;
    common::vector<char *> tags;
    common::vector<DirectiveRequire> requires_;
    common::vector<DirectiveXfail> xfails;
    common::vector<char *> columns;
    common::vector<char *> cells; /* rows of columns.n cells, flat */
    common::vector<char *> flags; /* unsubstituted tokens */
    common::vector<int> flag_lines;
    common::vector<char *> units; /* more sources of the program, by name */

    int rows() const
    {
        if (columns.empty())
            return 0;
        return static_cast<int>(cells.size()) /
               static_cast<int>(columns.size());
    }
};

/* false with `*error` ("PATH:LINE: message") when the file's directives are not valid */
bool directives_parse(const char *source, const char *path, DirectiveSpec *out,
                      char **error);
/* the case's name suffix for row R: "[a=v,b=w]", or "" without parametrize */
char *directive_row_suffix(const DirectiveSpec &spec, int row);
/* the flags of row R: each token with ${a} replaced */
void directive_row_flags(const DirectiveSpec &spec, int row,
                         common::vector<char *> *out);
/* null when every `requires` holds on this host and level; else why not */
char *directive_unmet(const DirectiveSpec &spec, const Host &h,
                      const Options &o);
/* the bug of the xfail that applies at this host and level, or null */
const char *directive_xfail(const DirectiveSpec &spec, const Host &h,
                            const Options &o);

} // namespace vtest_suite

#endif
