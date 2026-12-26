/*
 * The standard's grammar as the C++ checks read it (spec-grammar.cpp): work/spec/cxx-spec's
 * subclauses and bnf blocks, the extensions' grammar rows, and string helpers that follow
 * Python's str.split() and ' '.join over UTF-8.
 */
#ifndef VCC_BIN_VTEST_SPEC_GRAMMAR_H
#define VCC_BIN_VTEST_SPEC_GRAMMAR_H

#include "source-check.h"

namespace vtest_check
{

/* the byte length of the white space character at p (Python's str.isspace), 0 if none */
size_t space_at(const char *p);
char *dup_n(const char *s, size_t n);
void split_words(const char *s, common::vector<char *> *out);
char *norm_ws(const char *s); /* ' '.join(s.split()) */
char *replace_all(const char *s, const char *from, const char *to);
char *strip_chars(const char *s, const char *set);
size_t code_points(const char *s);
bool has(const common::vector<char *> &list, const char *s);
void add_unique(common::vector<char *> *list, char *s);
bool string_less(char *a, char *b);
/* an alternative as the checks compare them: terminals' quotes dropped, opt written _opt */
char *normalize(const char *alternative);

bool is_directory(const char *path);
/* every file below DIR that ends in SUFFIX, a directory's entries sorted */
void walk(const char *dir, const char *suffix, common::vector<char *> *out);

struct Lines {
    common::vector<char *> v; /* without the newline */
};
Lines split_lines(const char *text, size_t size);

struct Subclause {
    char *label = nullptr;
    char *path = nullptr;
    char *top = nullptr; /* its first directory under cxx-spec */
    char *dir = nullptr; /* its directory's name */
    bool loaded = false;
    common::vector<int> paragraphs;
};

struct Production {
    char *name = nullptr;
    char *label = nullptr;
    bool one_of = false;
    common::vector<char *> alternatives;
};

struct OneOfText {
    char *name = nullptr;
    char *text = nullptr;
};

struct Spec {
    char *dir = nullptr; /* cxx-spec */
    common::vector<Subclause> subclauses;
    common::vector<Production> grammar;
    common::vector<OneOfText> one_of_texts;
};

Subclause *find_subclause(Spec &s, const char *label);
Production *find_production(Spec &s, const char *name);
bool paragraph_exists(Subclause *sc, int para);
const char *one_of_text(Spec &spec, const char *name);
/* spec.dir set: the subclauses and the productions of every bnf block outside gram/ and lib/ */
void load_spec(Spec &spec);

struct ExtRow {
    int line = 0;
    char *extension = nullptr; /* its enumerator of Extension */
    char *nonterminal = nullptr;
    char *alternative = nullptr; /* null for a row with .terminals */
};

struct ExtName {
    char *name = nullptr;
    char *vendor = nullptr;
    char *enumerator = nullptr;
};

struct ExtPair {
    char *nonterminal = nullptr;
    char *alternative = nullptr;
};

struct ExtSet {
    char *name = nullptr;
    common::vector<ExtPair> pairs;
};

struct ExtKey {
    char *extension = nullptr;
    char *nonterminal = nullptr;
    char *alternative = nullptr;
};

void extension_index(const char *text, common::vector<ExtName> *out);
void extension_grammar(const char *text, common::vector<ExtRow> *rows);

} // namespace vtest_check

#endif
