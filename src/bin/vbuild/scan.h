// A textual reading of C++ sources' #include, #define and #undef lines, for
// what a shared prefix changes: conditions are not evaluated, so what a file
// reaches is a superset of what the preprocessor includes.
#pragma once

#include <set>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace vbuild
{

class Scanner
{
  public:
    // argv: the compile's, for -I, -iquote and -isystem
    explicit Scanner(const std::vector<std::string> &argv);

    // Adds the file and what it includes (as far as found) to reached, by
    // absolute path.  False if an #include by a macro cannot be followed: its
    // macro is defined as something other than a header's name.  One never
    // defined in the files read or by -D is taken to be switched off.
    bool closure(const std::string &file, std::set<std::string> *reached);
    // the identifiers of the files
    std::unordered_set<std::string>
    identifiers(const std::set<std::string> &files);
    // Whether source, or a file it includes before an include of one of
    // shared, defines or undefines a name that shared's text has: with a
    // prefix that header was read before the definition.
    bool redefines_before(const std::string &source,
                          const std::set<std::string> &shared,
                          const std::unordered_set<std::string> &names);

  private:
    struct Line {
        enum { include, define, undefine } kind;
        std::string name;
        bool angled = false, computed = false, next = false;
        std::string value = {}; // a define's text
    };
    struct File {
        std::vector<Line> lines;
        std::unordered_set<std::string> words;
        std::string guard; // #ifndef NAME and #define NAME first
    };
    const File &read(const std::string &path);
    std::string resolve(const Line &line, const std::string &from) const;
    bool walk(const std::string &file, const std::set<std::string> &shared,
              const std::unordered_set<std::string> &names,
              std::set<std::string> *seen, bool *defined);

    void define(const std::string &name, const std::string &value);

    std::vector<std::string> quoted_, angled_;
    // per macro defined: the header names it is defined as, and whether it
    // is also defined as something else
    std::unordered_map<std::string, std::pair<std::set<std::string>, bool>>
        defines_;
    std::unordered_map<std::string, File> files_;
};

std::string absolute_path(const std::string &path);

} // namespace vbuild
