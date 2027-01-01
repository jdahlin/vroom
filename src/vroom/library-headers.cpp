/* library-headers.cpp: the library's headers that sources have in common
   (library-headers.h) */
#include "library-headers.h"

#include <string.h>

#include "common/hash-table.h"
#include "common/hash.h"
#include "path.h"
#include "port/file.h"

namespace vroom
{

namespace
{

constexpr uint32_t no_file = UINT32_MAX;

struct IncludeLine {
    std::string_view name;
    bool is_quoted;
};

/* a file of the program */
struct ProgramFile {
    std::string_view path;
    List<IncludeLine> includes;
    uint32_t reached_from = UINT32_MAX; /* the last source that does */
};

struct LibraryHeader {
    std::string_view name;
    uint32_t sources = 0, last = UINT32_MAX;
};

bool is_blank(char c)
{
    return c == ' ' || c == '\t';
}

/* the #include lines of a text */
void includes_find(std::string_view text, Storage &storage,
                   List<IncludeLine> &includes)
{
    const char *const begin = text.data();
    const char *const end = begin + text.size();
    constexpr std::string_view word = "include";
    for (const char *p = begin; p < end; p++) {
        p = static_cast<const char *>(
            memchr(p, '#', static_cast<size_t>(end - p)));
        if (!p)
            return;
        const char *before = p;
        while (before > begin && is_blank(before[-1]))
            before--;
        if (before > begin && before[-1] != '\n')
            continue;
        const char *q = p + 1;
        while (q < end && is_blank(*q))
            q++;
        if (!std::string_view(q, static_cast<size_t>(end - q))
                 .starts_with(word))
            continue;
        q += word.size();
        while (q < end && is_blank(*q))
            q++;
        if (q == end || (*q != '<' && *q != '"'))
            continue;
        const bool is_quoted = *q == '"';
        const char close = is_quoted ? '"' : '>';
        const char *const name = ++q;
        while (q < end && *q != close && *q != '\n')
            q++;
        if (q == end || *q != close || q == name)
            continue;
        includes.push_back(
            {.name = storage.text_copy({name, static_cast<size_t>(q - name)}),
             .is_quoted = is_quoted});
        p = q;
    }
}

class Search
{
  public:
    Search(const CompileJob &any, std::string_view library, Storage &kept)
        : job(any), storage(kept)
    {
        List<IncludeLine> all;
        file_includes(path_in(library, "__v/all.h", storage), all);
        for (const IncludeLine &line : all) {
            names.try_emplace(key_of(line.name), Named{.header = found.size()});
            found.push_back({.name = line.name});
        }
    }

    /* what the source reaches, as the source of that number */
    void source(const CompileJob &its, uint32_t number)
    {
        reach(file_of(path_in(its.place.directory, its.source.path, storage)),
              number);
        for (const MacroAction &action : its.preprocessor.actions)
            if (action.kind == MacroActionKind::Include)
                follow({.name = action.text, .is_quoted = true}, {}, number);
        while (!waiting.empty()) {
            const uint32_t at = waiting[waiting.size() - 1];
            waiting.pop_back();
            /* (files may move as more are added) */
            const std::string_view path = files[at].path;
            const size_t slash = path.rfind('/');
            const std::string_view directory(
                path.data(), slash == std::string_view::npos ? 0 : slash);
            for (const IncludeLine &line : files[at].includes)
                follow(line, directory, number);
        }
    }

    void result(List<std::string_view> &headers) const
    {
        for (const LibraryHeader &header : found)
            if (header.sources > 1)
                headers.push_back(header.name);
    }

  private:
    /* what a name is that is searched for: one of the two, or neither */
    struct Named {
        uint32_t header = no_file, file = no_file;
    };

    static common::StringKey key_of(std::string_view name)
    {
        return common::string_key(name.data(),
                                  static_cast<uint32_t>(name.size()));
    }

    void reach(uint32_t file, uint32_t number)
    {
        if (file == no_file || files[file].reached_from == number)
            return;
        files[file].reached_from = number;
        waiting.push_back(file);
    }

    void follow(const IncludeLine &line, std::string_view directory,
                uint32_t number)
    {
        if (line.is_quoted && (path_is_whole(line.name) || !directory.empty()))
            if (const uint32_t beside =
                    file_of(path_in(directory, line.name, storage));
                beside != no_file) {
                reach(beside, number);
                return;
            }
        const auto known = names.find(key_of(line.name));
        const Named named =
            known != names.end() ? known->second : name_find(line.name);
        if (named.header != no_file) {
            LibraryHeader &header = found[named.header];
            if (header.last != number)
                header.sources++;
            header.last = number;
        }
        reach(named.file, number);
    }

    Named name_find(std::string_view name)
    {
        Named named;
        for (const IncludeDirectory &d : job.preprocessor.directories) {
            named.file = file_of(path_in(job.place.directory,
                                         storage.text_join({d.path, "/", name}),
                                         storage));
            if (named.file != no_file)
                break;
        }
        names.try_emplace(key_of(name), named);
        return named;
    }

    void file_includes(const char *path, List<IncludeLine> &includes)
    {
        port::MappedFile mapping;
        port::FileStat information{};
        if (!port::file_map(path, &mapping, &information))
            return;
        const void *bytes = mapping.p;
        includes_find({static_cast<const char *>(bytes), mapping.n}, storage,
                      includes);
    }

    uint32_t file_of(const char *path)
    {
        port::FileStat information{};
        if (port::path_stat(path, &information) != 0 ||
            !port::mode_is_regular(information.st_mode))
            return no_file;
        const uint64_t identity =
            common::hash_combine(information.st_dev, information.st_ino);
        if (const auto known = by_identity.find(identity);
            known != by_identity.end())
            return known->second;
        const uint32_t made = files.size();
        ProgramFile &file = files.add();
        file.path = path;
        file_includes(path, file.includes);
        by_identity.try_emplace(identity, made);
        return made;
    }

    const CompileJob &job;
    Storage &storage;
    Kept<ProgramFile> files;
    List<LibraryHeader> found;
    List<uint32_t> waiting;
    common::Owned<common::unordered_map<uint64_t, uint32_t>> by_identity;
    common::Owned<common::unordered_map<common::StringKey, Named>> names;
};

} // namespace

void library_headers_find(common::VspanRange<const CompileJob> jobs,
                          common::VspanRange<const uint32_t> which,
                          std::string_view library, Storage &storage,
                          List<std::string_view> &headers)
{
    if (which.size() < 2)
        return;
    Search search(jobs.begin()[*which.begin()], library, storage);
    for (const uint32_t i : which)
        search.source(jobs.begin()[i], i);
    search.result(headers);
}

} // namespace vroom
