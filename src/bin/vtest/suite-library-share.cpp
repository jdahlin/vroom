/*
 * The std-image suite: a compile with an image of the library's headers (v++ -fstd-image=DIR, src/vroom/image-run.h)
 * gives what the same compile without one gives.
 *
 * Each program of src/test/cxx-library is compiled without an image, and twice with one: the object, the status and
 * the messages are the same.  The cases that begin with `image-` are about the file: when there is one, and when it is
 * not to be used.  A compile is a process of its own here, for an image is a process's memory.
 */
#include "check.h"
#include "collector.h"
#include "port/fd.h"
#include "port/process.h"
#include "port/tree.h"
#include <array>
#include <host/posix.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <string_view>

#if defined(__linux__)
#include <dirent.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace vtest_suite
{

namespace
{

/* a sanitizer has its own malloc: there is no image then */
#if VCC_ASAN || defined(__SANITIZE_THREAD__)
constexpr bool has_sanitizer = true;
#elif defined(__has_feature)
constexpr bool has_sanitizer =
    __has_feature(thread_sanitizer) || __has_feature(memory_sanitizer);
#else
constexpr bool has_sanitizer = false;
#endif

struct Program {
    char *source = nullptr;
    char *standard = nullptr;
    bool is_refused = false; /* (cxx-library's `// refused TEXT`) */
};

struct ImageSuite {
    char *compiler = nullptr;
    char *programs = nullptr;
    char *headers = nullptr;
    char *scratch = nullptr;
    Options options;
    common::vector<Program> cases; /* then those of the file */
};
ImageSuite suite;

struct Compiled {
    int status = -1;
    char *messages = nullptr;
    char *object = nullptr;
    size_t size = 0;
};

using Words = common::vector<const char *>;

/* `v++ -stdlib=vroom WORDS -c SOURCE -o OBJECT` */
Compiled compile(const Words &words, const char *source, const char *object)
{
    Compiled made;
    common::Owned<common::vector<char *>> command;
    command.push_back(suite.compiler);
    command.push_back(text_dup("-stdlib=vroom"));
    for (const char *word : words)
        command.push_back(text_dup(word));
    for (const char *word : {"-c", source, "-o", object})
        command.push_back(text_dup(word));
    command.push_back(nullptr);
    (void)unlink(object);
    char *log = text_format("%s.log", object);
    const int fd = port::file_create(log);
    port::ChildProcess child;
    port::ChildExit end;
    const bool started = port::process_start(suite.compiler, command.data(),
                                             &child, nullptr, -1, fd, fd);
    port::file_close(fd);
    if (!started)
        return made;
    if (!port::process_wait(&child, suite.options.timeout_milliseconds, &end)) {
        port::process_kill(&child);
        port::process_wait(&child, -1, &end);
        return made;
    }
    made.status = end.code + 1000 * end.signal;
    made.messages = file_text(log, nullptr);
    made.object = file_text(object, &made.size);
    return made;
}

/* what is wrong with `with`, which is to be `alone`'s result; or null */
char *differs(const Compiled &alone, const Compiled &with, const char *what)
{
    if (alone.status != with.status)
        return text_format("%s: status %d, and %d without an image: %s", what,
                           with.status, alone.status,
                           text_or_empty(with.messages));
    if (strcmp(text_or_empty(alone.messages), text_or_empty(with.messages)) !=
        0)
        return text_format("%s: the messages are others: %s", what,
                           text_or_empty(with.messages));
    if (!alone.object != !with.object || alone.size != with.size ||
        (alone.object && memcmp(alone.object, with.object, alone.size) != 0))
        return text_format("%s: the object is another", what);
    return nullptr;
}

char *judge_program(const Program &program, size_t index)
{
    char *image = text_format("-fstd-image=%s/images", suite.scratch);
    Words words;
    words.push_back(program.standard);
    words.push_back(suite.options.level);
    const Compiled alone =
        compile(words, program.source,
                text_format("%s/%zu-alone.o", suite.scratch, index));
    /* (the newest edition has every program) */
    if (alone.status && !program.is_refused && strstr(program.standard, "26"))
        return text_format("it does not compile: %s",
                           text_or_empty(alone.messages));
    words.push_back(image);
    for (const char *what : {"the first", "the second"}) {
        char *object = text_format("%s/%zu-image.o", suite.scratch, index);
        if (char *wrong =
                differs(alone, compile(words, program.source, object), what))
            return wrong;
    }
    return nullptr;
}

/* ---- the file ---- */

/* the directory of a case, its images and a source */
struct Place {
    char *directory = nullptr;
    char *images = nullptr;
    char *option = nullptr;
    char *source = nullptr;
    char *object = nullptr;
};

Place place_make(const char *name, const char *text)
{
    Place place;
    place.directory = text_format("%s/%s", suite.scratch, name);
    (void)port::tree_remove(place.directory);
    (void)port::tree_make(place.directory);
    place.images = text_format("%s/images", place.directory);
    place.option = text_format("-fstd-image=%s", place.images);
    place.source = text_format("%s/unit.cpp", place.directory);
    place.object = text_format("%s/unit.o", place.directory);
    if (FILE *file = fopen(place.source, "we")) {
        (void)fputs(text, file);
        (void)fclose(file);
    }
    return place;
}

/* how many images there are; the last one's path */
int images_count(const Place &place, char **path = nullptr)
{
    int count = 0;
    if (DIR *directory = opendir(place.images)) {
        while (const dirent *entry = readdir(directory)) {
            const std::string_view name(entry->d_name);
            if (!name.ends_with(".image"))
                continue;
            count++;
            if (path)
                *path = text_format("%s/%s", place.images, entry->d_name);
        }
        closedir(directory);
    }
    return count;
}

constexpr const char *vector_unit = "#include <vector>\n"
                                    "int f(int n)\n"
                                    "{\n"
                                    "    std::vector<int> v(n, N);\n"
                                    "    return v.back();\n"
                                    "}\n";

/* one image serves units with other macros; it is said when it is not used */
char *judge_used()
{
    const Place place = place_make("image-used", vector_unit);
    for (const char *value : {"-DN=3", "-DN=4"}) {
        Words words;
        words.push_back(value);
        const Compiled alone = compile(words, place.source, place.object);
        words.push_back(place.option);
        words.push_back("-fstd-image-told");
        for (const char *what : {"the first", "the second"})
            if (char *wrong = differs(
                    alone, compile(words, place.source, place.object), what))
                return wrong;
    }
    if (const int count = images_count(place); count != 1)
        return text_format("%d images, not one", count);
    return nullptr;
}

/* ... and a unit that leans on a header that it does not include is compiled
   without it */
char *judge_not_included()
{
    const Place place =
        place_make("image-not-included", "#include <cstdint>\n"
                                         "int f(std::string s)\n"
                                         "{\n"
                                         "    return s.size();\n"
                                         "}\n");
    Words words;
    words.push_back("-Wno-missing-include");
    const Compiled alone = compile(words, place.source, place.object);
    words.push_back(place.option);
    if (char *wrong = differs(alone, compile(words, place.source, place.object),
                              "with an image"))
        return wrong;
    words.push_back("-fstd-image-told");
    const Compiled told = compile(words, place.source, place.object);
    if (!strstr(text_or_empty(told.messages), "image: not used: "))
        return text_format("it does not say so: %s",
                           text_or_empty(told.messages));
    return nullptr;
}

/* an option that changes only the output: an image that was made without it is
   not for a compile with it */
char *judge_output_options()
{
    const Place place = place_make("image-output-options", vector_unit);
    Words first;
    first.push_back("-O2");
    first.push_back("-DN=3");
    first.push_back(place.option);
    (void)compile(first, place.source, place.object);
    for (const char *option :
         {"-ffunction-sections", "-falign-functions=64",
          "-fno-omit-frame-pointer", "-fdata-sections", "-fPIC"}) {
        Words words;
        words.push_back("-O2");
        words.push_back("-DN=3");
        words.push_back(option);
        const Compiled alone = compile(words, place.source, place.object);
        if (alone.status)
            return text_format("%s: it does not compile: %s", option,
                               text_or_empty(alone.messages));
        words.push_back(place.option);
        if (char *wrong = differs(
                alone, compile(words, place.source, place.object), option))
            return wrong;
    }
    return nullptr;
}

/* a unit that is another one with an image is not tried twice, until its source
   is another file */
char *judge_missed_before()
{
    const char *const text = "#include <cstdint>\n"
                             "const char *t() { return __TIME__; }\n"
                             "int g() { return 2; }\n";
    const Place place = place_make("image-missed-before", text);
    Words words;
    words.push_back(place.option);
    words.push_back("-fstd-image-told");
    const char *const before = "image: not used: missed before";
    const Compiled first = compile(words, place.source, place.object);
    if (first.status || strstr(text_or_empty(first.messages), before) ||
        !strstr(text_or_empty(first.messages), "image: not used: "))
        return text_format("the first time: %s", text_or_empty(first.messages));
    const Compiled second = compile(words, place.source, place.object);
    if (second.status || !strstr(text_or_empty(second.messages), before))
        return text_format("the second time: %s",
                           text_or_empty(second.messages));
    const Place other =
        place_make("image-missed-before", "#include <cstdint>\n"
                                          "int g() { return 2; }\n");
    const Compiled third = compile(words, other.source, other.object);
    if (third.status || strstr(text_or_empty(third.messages), "not used"))
        return text_format("another source: %s", text_or_empty(third.messages));
    return nullptr;
}

/* debug information names the files in the order that they are read */
char *judge_debug()
{
    const Place place = place_make("image-debug", vector_unit);
    Words words;
    for (const char *word : {"-g", "-DN=3"})
        words.push_back(word);
    const Compiled alone = compile(words, place.source, place.object);
    words.push_back(place.option);
    if (char *wrong = differs(alone, compile(words, place.source, place.object),
                              "with an image"))
        return wrong;
    if (images_count(place))
        return text_dup("there is an image");
    return nullptr;
}

/* a header that was not there, and is found before the library's now */
char *judge_new_header()
{
    const Place place = place_make("image-new-header", "#include <cstddef>\n"
                                                       "#include <vector>\n"
                                                       "#ifdef MINE\n"
                                                       "int mine;\n"
                                                       "#endif\n");
    Words words;
    words.push_back("-I");
    words.push_back(place.directory);
    words.push_back(place.option);
    const Compiled before = compile(words, place.source, place.object);
    if (before.status || images_count(place) != 1)
        return text_format("there is no image: %s",
                           text_or_empty(before.messages));
    FILE *header = fopen(text_format("%s/stddef.h", place.directory), "we");
    if (!header)
        return text_dup("cannot write a header");
    (void)fputs("#include_next <stddef.h>\n#define MINE\n", header);
    (void)fclose(header);
    const Compiled with = compile(words, place.source, place.object);
    words.pop_back();
    const Compiled alone = compile(words, place.source, place.object);
    if (alone.size == before.size &&
        memcmp(alone.object, before.object, alone.size) == 0)
        return text_dup("the header changes nothing");
    return differs(alone, with, "with an older image");
}

/* a file that is cut short, or that others may write, is made again */
char *judge_replaced(const char *name, bool is_cut)
{
    const Place place = place_make(name, vector_unit);
    Words words;
    words.push_back("-DN=3");
    const Compiled alone = compile(words, place.source, place.object);
    words.push_back(place.option);
    (void)compile(words, place.source, place.object);
    char *path = nullptr;
    struct stat first = {};
    if (images_count(place, &path) != 1 || stat(path, &first) != 0)
        return text_dup("there is no image");
    if (is_cut ? truncate(path, first.st_size / 2) != 0
               : chmod(path, 0666) != 0)
        return text_dup("cannot change the image");
    if (char *wrong = differs(alone, compile(words, place.source, place.object),
                              "the first"))
        return wrong;
    struct stat second = {};
    if (stat(path, &second) != 0 || second.st_size != first.st_size ||
        (second.st_mode & 0777) != 0600)
        return text_dup("it was not made again");
    return differs(alone, compile(words, place.source, place.object),
                   "the second");
}

char *judge_cut()
{
    return judge_replaced("image-cut", true);
}
char *judge_writable()
{
    return judge_replaced("image-writable", false);
}

/* __v/all.h has each header of the library, but <cassert>, which is read anew
   each time, and the empty <ciso646>; those of C are behind theirs of C++ */
char *judge_all_headers()
{
    const char *text =
        file_text(text_format("%s/__v/all.h", suite.headers), nullptr);
    DIR *directory = opendir(suite.headers);
    if (!text || !directory)
        return text_dup("cannot read the headers");
    char *wrong = nullptr;
    while (const dirent *entry = readdir(directory)) {
        const std::string_view name(entry->d_name);
        if (name.contains('.') || name == "__v" || name == "cassert" ||
            name == "ciso646")
            continue;
        if (!strstr(text, text_format("#include <%s>", entry->d_name)))
            wrong = text_format("<%s> is not in it", entry->d_name);
    }
    closedir(directory);
    return wrong;
}

struct FileCase {
    const char *name;
    char *(*judge)();
};
constexpr std::array file_cases = {
    FileCase{.name = "image-all-headers", .judge = judge_all_headers},
    FileCase{.name = "image-used", .judge = judge_used},
    FileCase{.name = "image-output-options", .judge = judge_output_options},
    FileCase{.name = "image-missed-before", .judge = judge_missed_before},
    FileCase{.name = "image-not-included", .judge = judge_not_included},
    FileCase{.name = "image-debug", .judge = judge_debug},
    FileCase{.name = "image-new-header", .judge = judge_new_header},
    FileCase{.name = "image-cut", .judge = judge_cut},
    FileCase{.name = "image-writable", .judge = judge_writable},
};

char *judge(void *, const Instance &instance)
{
    const auto index = static_cast<uint32_t>(instance.index);
    if (index < suite.cases.size())
        return judge_program(suite.cases[index], index);
    return file_cases[index - suite.cases.size()].judge();
}

int run_std_image(const Host &h, const Options &o)
{
    Collector collector;
    if (strcmp(h.os, "linux") != 0 || h.qemu || has_sanitizer) {
        collector.drop("std-image: for Linux on its own CPU so far, and "
                       "without a sanitizer");
        return collector_run("std-image", collector, judge, nullptr, o, true);
    }
    suite.options = o;
    suite.programs = text_format("%s/src/test/cxx-library", h.source_root);
    suite.headers = text_format("%s/src/headers/cxx", h.source_root);
    char *self = own_executable();
    if (!self)
        return 2;
    const std::string_view path(self);
    suite.compiler =
        text_format("%.*s/v++", static_cast<int>(path.rfind('/')), path.data());
    const char *out = o.out_directory;
    if (!out)
        out = text_format("%s/build", h.source_root);
    suite.scratch = text_format("%s/std-image", out);
    if (!port::tree_remove(suite.scratch) || !port::tree_make(suite.scratch)) {
        fprintf(stderr, "std-image: cannot make %s\n", suite.scratch);
        return 2;
    }
    const std::array<const char *, 1> suffixes = {".cpp"};
    common::vector<char *> files;
    files_below(suite.programs, suffixes.data(), suffixes.size(), &files);
    for (const char *file : files) {
        char *source = text_format("%s/%s", suite.programs, file);
        const char *text = file_text(source, nullptr);
        const bool is_refused = text && strstr(text, "// refused ");
        for (const int edition : {20, 26}) {
            collector.test(text_format("%s c++%d", file, edition));
            suite.cases.push_back(
                {.source = source,
                 .standard = text_format("-std=c++%d", edition),
                 .is_refused = is_refused});
        }
    }
    for (const FileCase &one : file_cases)
        collector.test(one.name);
    return collector_run("std-image", collector, judge, nullptr, o, true);
}

Suite std_image_suite = {
    .name = "std-image",
    .covers = "src/vroom/image-run.cpp src/port/image-zone.cpp "
              "src/test/cxx-library src/headers/cxx",
    .about = "compiles with an image of the C++ library's headers give what "
             "those without one give (v++ -fstd-image=DIR)",
    .run = run_std_image};
SuiteRegistration std_image_registration(&std_image_suite);

} // namespace

} // namespace vtest_suite
