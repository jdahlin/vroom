#ifndef VCC_FRONTEND_ASSEMBLY_CONSTRAINT_H
#define VCC_FRONTEND_ASSEMBLY_CONSTRAINT_H
/*
 * assembly-constraint.h: [ext:gnu_asm_statements] which constraint strings an
 * asm statement's operands may have, for the C and the C++ front end: clang's
 * validateOutputConstraint and validateInputConstraint for x86-64 and arm64
 * ([impl.clang]: the letters are the ones it takes, tried one by one).
 */
#include <array>
#include <stddef.h>
#include <string.h>

namespace frontend
{

struct AssemblyConstraintLetters {
    /* a register or memory: what an output needs one of */
    const char *places;
    /* a constant, or what only an input has */
    const char *input_only;
    /* ... that an output may have beside a place */
    const char *constants;
    /* the names of two letters or more, places or constants */
    const char *names;
    /* the conditions of a flag output "=@cc<condition>" */
    const char *conditions;
};

inline constexpr AssemblyConstraintLetters x86_64_constraint_letters = {
    .places = "ADQRSVXabcdgklmoqrtuvxy<>",
    .input_only = "EFfp",
    .constants = "CGIJKLMNOZeins",
    .names = " Yi Yk Ym Yt Yz Y2 Ws jr jR ",
    .conditions = " a ae b be c e g ge l le o p s z na nae nb nbe nc ne ng "
                  "nge nl nle no np ns nz "};

/* (Ump and Umq are GCC's memory for a pair, which clang lacks) */
inline constexpr AssemblyConstraintLetters arm64_constraint_letters = {
    .places = "QSVXgmorwxyz<>",
    .input_only = "EFps",
    .constants = "IJKLMNYZin",
    .names = " Upa Uph Upl Uci Ucj Ump Umq ",
    .conditions = " eq ne cs hs cc lo mi pl vs vc hi ls ge lt gt le "};

/* whether the words of `list`, each between spaces, have the `length`
   characters at `word` */
inline bool assembly_word_is_listed(const char *list, const char *word,
                                    size_t length)
{
    std::array<char, 8> spaced = {' '};
    if (!length || length + 3 > spaced.size())
        return false;
    memcpy(&spaced[1], word, length);
    spaced[length + 1] = ' ';
    return strstr(list, spaced.data()) != nullptr;
}

/* the length of the name of several letters `text` begins with, 0 none */
inline size_t assembly_constraint_name(const AssemblyConstraintLetters &letters,
                                       const char *text)
{
    for (size_t length = 2; length <= 3; length++) {
        if (strlen(text) < length)
            break;
        if (assembly_word_is_listed(letters.names, text, length))
            return length;
    }
    return 0;
}

/* whether `constraint` is one the target has.  A matching constraint ("0",
   "[name]") is taken here whatever it names: the caller knows the outputs */
inline bool assembly_constraint_is_valid(bool x64, const char *constraint,
                                         bool output)
{
    const AssemblyConstraintLetters *letters = &arm64_constraint_letters;
    if (x64)
        letters = &x86_64_constraint_letters;
    if (output) {
        if (*constraint != '=' && *constraint != '+')
            return false;
        constraint++;
    }
    if (!*constraint)
        return false;
    bool place = false;
    for (const char *c = constraint; *c; c++) {
        if (output && !strncmp(c, "@cc", 3)) {
            size_t length = strcspn(c + 3, ",");
            if (!assembly_word_is_listed(letters->conditions, c + 3, length))
                return false;
            place = true;
            c += 2 + length;
        } else if (size_t length = assembly_constraint_name(*letters, c)) {
            place = true;
            c += length - 1;
        } else if (strchr(letters->places, *c)) {
            place = true;
        } else if (strchr(letters->constants, *c) || strchr(",?!*%", *c)) {
            continue;
        } else if (*c == '#') {
            /* (a comment, up to the next alternative) */
            c += strcspn(c, ",") - 1;
        } else if (output) {
            if (*c != '&')
                return false;
        } else if (*c == '[') {
            c = strchr(c, ']');
            if (!c)
                return false;
        } else if ((*c < '0' || *c > '9') && !strchr(letters->input_only, *c)) {
            return false;
        }
    }
    return place || !output;
}

} // namespace frontend

#endif
