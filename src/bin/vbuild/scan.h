// A textual reading of C++ sources' #include, #define and #undef lines, for
// what a shared prefix changes: conditions are not evaluated, so what a file
// reaches is a superset of what the preprocessor includes.
#pragma once

#include <cstdint>
#include <mutex>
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
    // The headers source reaches by literal includes, each where its text
    // first includes it, the source itself left out.
    std::vector<std::string> in_order(const std::string &source);
    // whether path is written to be included once: an include guard or
    // #pragma once
    bool guarded(const std::string &path)
    {
        const File &f = read(path);
        return f.once || !f.guard.empty();
    }
    // the identifiers of the files
    std::unordered_set<std::string>
    identifiers(const std::set<std::string> &files);
    // Whether a macro would reach a shared header in a compile without a
    // prefix and not with one, where that header was read first.  A macro of
    // the source's own (or a name with a leading underscore) counts if
    // shared's text has the name; one a header defines and leaves defined, if
    // a shared header included after it tests it in a condition or expands it
    // in its own code (a use in another macro's body expands where that one
    // is used).
    bool redefines_before(const std::string &source,
                          const std::set<std::string> &shared,
                          const std::unordered_set<std::string> &names);

    // A number of the source's text and of the #include, #define and #undef
    // lines of what it reaches: while it stands, the source reaches and
    // lacks the same headers.  0: not known (an include not followed).
    uint64_t fingerprint(const std::string &source);

    // The headers named by the includes read so far that none of the
    // compile's own directories has: the compiler's, "<name>".
    const std::set<std::string> &system_names() const
    {
        return system_names_;
    }
    // Every file the compiler includes for those (its -M of them): what a
    // macro defined before one of them can reach.  What they name is kept in
    // cache while the list is the same and no file of it is newer.
    void read_system(const std::vector<std::string> &files,
                     const std::string &cache);

  private:
    struct Line {
        enum { Include, Define, Undefine } kind;
        std::string name;
        bool angled = false, computed = false, next = false;
        bool function_like = false; // a define's
        bool undone = false;        // a define #undef'd later in its file
        std::string value = {};     // a define's text
    };
    struct File {
        std::vector<Line> lines;
        std::unordered_set<std::string> words;
        // outside directives: the identifiers, and those before '(';
        // in the conditions of #if and its kin: the identifiers
        std::unordered_set<std::string> code, calls, tested;
        uint64_t text = 0, directives = 0; // hashes
        std::string guard; // #ifndef NAME and #define NAME first
        bool once = false; // #pragma once
    };
    const File &read(const std::string &path);
    // resolve_on_disk, each question asked once: every source walks much the
    // same graph
    std::string resolve(const Line &line, const std::string &from);
    std::string resolve_on_disk(const Line &line,
                                const std::string &from) const;
    std::unordered_map<std::string, std::string> resolved_;
    // resolve, noting a name that is the compiler's
    std::string follow(const Line &line, const std::string &from);
    // the macros the headers walked so far leave defined: name, and whether
    // function-like
    using Defines = std::set<std::pair<std::string, bool>>;
    bool changes(const Defines &defines, const std::string &header);
    std::unordered_map<std::string, std::vector<const File *>> closures_;
    std::string source_;
    Defines from_headers_;
    bool walk(const std::string &file, const std::set<std::string> &shared,
              const std::unordered_set<std::string> &names,
              std::set<std::string> *seen, bool *defined);

    void define(const std::string &name, const std::string &value);

    std::set<std::string> system_names_;
    File system_; // the union of the compiler's headers
    bool system_tests_or_expands(const std::string &name, bool function_like);
    std::vector<std::string> quoted_, angled_;
    // per macro defined: the header names it is defined as, and whether it
    // is also defined as something else
    std::unordered_map<std::string, std::pair<std::set<std::string>, bool>>
        defines_;
    std::unordered_map<std::string, File> files_;
};

std::string absolute_path(const std::string &path);

// The fingerprints of the sources as they last compiled without a prefix, by
// object, kept in .vbuild-verified.  Only those may use one: a source that
// takes a name from a header it does not include fails there.
class Verified
{
  public:
    Verified();
    uint64_t get(const std::string &object) const;
    void set(const std::string &object, uint64_t fingerprint);
    void save() const;

  private:
    mutable std::mutex mu_; // the runner records, a prefix group asks
    std::unordered_map<std::string, uint64_t> by_object_;
    bool changed_ = false;
};

} // namespace vbuild
