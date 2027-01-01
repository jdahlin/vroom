// <filesystem>: paths, and a tree of files that is made, walked, copied and removed.
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <locale>
#include <sstream>
#include <string>
#include <unistd.h>
#include <unordered_set>
#include <vector>

namespace fs = std::filesystem;
using std::string;

static int failures;
#define CHECK(...)                                                             \
    do {                                                                       \
        if (!(__VA_ARGS__)) {                                                  \
            printf("line %d: %s\n", __LINE__, #__VA_ARGS__);                   \
            failures++;                                                        \
        }                                                                      \
    } while (0)

static string elements(const fs::path &p)
{
    string r;
    for (const fs::path &e : p)
        r += "<" + e.string() + ">";
    string back;
    for (auto i = p.end(); i != p.begin();) {
        --i;
        back = "<" + i->string() + ">" + back;
    }
    CHECK(r == back);
    return r;
}

static void paths()
{
    CHECK(elements("") == "");
    CHECK(elements("/") == "</>");
    CHECK(elements("//") == "</>");
    CHECK(elements("a") == "<a>");
    CHECK(elements("a/") == "<a><>");
    CHECK(elements("//a///b//") == "</><a><b><>");
    CHECK(*std::prev(fs::path("a/b").end()) == "b");

    CHECK(fs::path("a//b") == "a/b");
    CHECK(fs::path("//a") == "/a");
    CHECK(fs::path("a/") != "a");
    CHECK(fs::path("a/b") < "a.b"); // (by elements: "a" is before "a.b")
    CHECK(fs::path("a") < "/a");
    CHECK(hash_value(fs::path("a//b")) == hash_value(fs::path("a/b")));
    // each pair has one order, by elements
    const std::vector<fs::path> all = {"",     "/",     "//",   "a",   "a/",
                                       "a//",  "a/b",   "a//b", "a.b", "a/b/",
                                       "/a",   "//a/b", "ab",   "ab/", "a/bc",
                                       "a.b/c"};
    for (const fs::path &x : all)
        for (const fs::path &y : all) {
            const bool less = std::lexicographical_compare(
                x.begin(), x.end(), y.begin(), y.end(),
                [](const fs::path &a, const fs::path &b) {
                    return a.native() < b.native();
                });
            if (x.has_root_directory() == y.has_root_directory())
                CHECK((x < y) == less);
            CHECK((x == y) == (!(x < y) && !(y < x)));
        }

    CHECK((fs::path("a") / "b").native() == "a/b");
    CHECK((fs::path("a") / "/b").native() == "/b");
    CHECK((fs::path("a") / "").native() == "a/");
    fs::path self = "a-name-that-has-to-be-allocated";
    self /= self;
    self /= self.c_str() + 32;
    CHECK(self.native() == "a-name-that-has-to-be-allocated/a-name-that-has-to-"
                           "be-allocated/a-name-that-has-to-be-allocated");
    self = self.c_str() + 64;
    CHECK(self.native() == "a-name-that-has-to-be-allocated");

    const fs::path p = "/x/y.tar.gz";
    CHECK(p.stem() == "y.tar" && p.extension() == ".gz");
    CHECK(p.parent_path() == "/x" && p.parent_path().parent_path() == "/");
    CHECK(fs::path(p).replace_extension("c") == "/x/y.tar.c");
    CHECK(fs::path("a/b").lexically_normal() == "a/b");
    CHECK(fs::path("../a/../..").lexically_normal().native() == "../..");
    CHECK(fs::path("/../a").lexically_normal().native() == "/a");
    CHECK(fs::path("/a/d").lexically_relative("/a/b/c") == "../../d");

    CHECK(fs::path(L"\u00e5/\U0001f600").native() ==
          "\xc3\xa5/\xf0\x9f\x98\x80");
    CHECK(fs::path(u"\U0001f600").u16string() == u"\U0001f600");
    bool is_refused = false;
    try {
        (void)fs::path("\xff").wstring();
    } catch (const fs::filesystem_error &e) {
        is_refused = e.code() == std::errc::illegal_byte_sequence;
    }
    CHECK(is_refused);

    std::stringstream s;
    s << fs::path("a \"b\"");
    fs::path read;
    s >> read;
    CHECK(read == "a \"b\"");
    CHECK(std::unordered_set<fs::path>{"a", "b", "a"}.size() == 2);
}

static void write(const fs::path &p, const string &s)
{
    std::ofstream o(p);
    o << s;
}
static string read(const fs::path &p)
{
    std::ifstream i(p);
    string s;
    std::getline(i, s, '\0');
    return s;
}
template <class Iterator>
static std::vector<string> walk(const fs::path &top, Iterator i)
{
    std::vector<string> r;
    for (const fs::directory_entry &e : i)
        r.push_back(e.path().lexically_relative(top).string());
    std::sort(r.begin(), r.end());
    return r;
}

static void files()
{
    const fs::path top = fs::temp_directory_path() /
                         ("vroom-filesystem-" + std::to_string(getpid()));
    CHECK(fs::create_directories(top / "a/b/c/"));
    CHECK(!fs::create_directories(top / "a/b/c"));
    write(top / "a/one", "1");
    write(top / "a/b/two", string(100000, 'x'));
    fs::create_directory_symlink("b", top / "a/link");

    using Names = std::vector<string>;
    using All = fs::recursive_directory_iterator;
    CHECK(walk(top, fs::directory_iterator(top / "a")) ==
          Names{"a/b", "a/link", "a/one"});
    CHECK(walk(top, All(top)) ==
          Names{"a", "a/b", "a/b/c", "a/b/two", "a/link", "a/one"});
    CHECK(walk(top,
               All(top, fs::directory_options::follow_directory_symlink)) ==
          Names{"a", "a/b", "a/b/c", "a/b/two", "a/link", "a/link/c",
                "a/link/two", "a/one"});
    // (two directories that are alike: pop goes to the other in any order)
    fs::create_directories(top / "twins/x/in");
    fs::create_directories(top / "twins/y/in");
    All twin(top / "twins");
    ++twin;
    CHECK(twin.depth() == 1);
    twin.disable_recursion_pending();
    twin.pop();
    CHECK(twin != All() && twin.depth() == 0 && !twin.recursion_pending());
    ++twin;
    CHECK(twin == All());
    fs::remove_all(top / "twins");
    Names shallow;
    for (All i(top); i != All(); ++i) {
        shallow.push_back(i->path().filename().string());
        CHECK(i.depth() == (i->path().filename() == "a" ? 0 : 1));
        if (i.depth() == 1)
            i.disable_recursion_pending();
    }
    CHECK(shallow.size() == 4);

    fs::copy(top / "a", top / "copy",
             fs::copy_options::recursive | fs::copy_options::copy_symlinks);
    CHECK(read(top / "copy/b/two") == string(100000, 'x'));
    CHECK(fs::read_symlink(top / "copy/link") == "b");
    CHECK(fs::file_size(top / "copy/one") == 1);
    write(top / "a/one", "longer");
    CHECK(!fs::copy_file(top / "a/one", top / "copy/one",
                         fs::copy_options::skip_existing));
    std::error_code e;
    CHECK(!fs::copy_file(top / "a/one", top / "copy/one", e) &&
          e == std::errc::file_exists);
    CHECK(fs::copy_file(top / "a/one", top / "copy/one",
                        fs::copy_options::overwrite_existing));
    CHECK(read(top / "copy/one") == "longer");
    // (a file of /proc says that its size is 0)
    CHECK(fs::copy_file("/proc/self/status", top / "status"));
    CHECK(fs::file_size(top / "status") > 0);

    const auto then =
        fs::file_time_type::clock::now() - std::chrono::hours(100000000 / 99);
    fs::last_write_time(top / "status", then);
    CHECK(fs::last_write_time(top / "status") == then);
    fs::permissions(top / "status", fs::perms::owner_write,
                    fs::perm_options::remove);
    CHECK((fs::status(top / "status").permissions() &
           fs::perms::owner_write) == fs::perms::none);

    CHECK(fs::canonical(top / "a/link/../one") == fs::canonical(top) / "a/one");
    CHECK(fs::weakly_canonical(top / "a/link/x/../y") ==
          fs::canonical(top) / "a/b/y");
    CHECK(fs::relative(top / "a/one", top / "copy") == "../a/one");
    CHECK(fs::equivalent(top / "a/link", top / "a/b"));
    CHECK(fs::is_empty(top / "a/b/c") && !fs::is_empty(top / "a"));

    try {
        fs::directory_iterator none(top / "none");
        CHECK(!"it throws");
    } catch (const fs::filesystem_error &x) {
        const fs::filesystem_error copy = x;
        CHECK(copy.path1() == top / "none" && copy.path2().empty());
        CHECK(copy.code() == std::errc::no_such_file_or_directory);
        CHECK(string(copy.what()).find("none") != string::npos);
    }
    CHECK(fs::remove_all(top) == 14);
    CHECK(!fs::exists(top) && fs::remove_all(top) == 0);
}

int main()
{
    {
        const string name = "dir/file";
        const std::locale classic = std::locale::classic();
        CHECK(fs::path(name, classic) == fs::path("dir/file"));
        CHECK(fs::path(name.begin(), name.end(), classic) ==
              fs::path("dir/file"));
    }
    paths();
    files();
    return failures != 0;
}
