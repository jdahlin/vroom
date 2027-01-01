// The class path of <filesystem>: no call of the system is made here.
#include "utf-8.h"
#include <filesystem>
#include <locale>
#include <vector>

namespace std
{
inline namespace __v1
{
namespace filesystem
{

namespace
{
// An element of a path [fs.path.itr]/4: the root directory, a filename, or the empty one behind a last separator, which
// is at the end.  The end of the elements is one behind that.
struct Element {
    size_t at;
    size_t size;
};

size_t name_end(string_view s, size_t i) noexcept
{
    while (i < s.size() && s[i] != '/')
        ++i;
    return i;
}
size_t separators_end(string_view s, size_t i) noexcept
{
    while (i < s.size() && s[i] == '/')
        ++i;
    return i;
}
// where the separators in front of i begin
size_t separators_begin(string_view s, size_t i) noexcept
{
    while (i && s[i - 1] == '/')
        --i;
    return i;
}
Element element_at(string_view s, size_t i) noexcept
{
    if (i >= s.size())
        return {i, 0};
    if (i == 0 && s[0] == '/')
        return {0, 1};
    return {i, name_end(s, i) - i};
}
Element first_element(string_view s) noexcept
{
    return s.empty() ? Element{1, 0} : element_at(s, 0);
}
bool is_end(string_view s, Element e) noexcept
{
    return e.at > s.size();
}
Element next_element(string_view s, Element e) noexcept
{
    const size_t end = e.at + e.size;
    if (end >= s.size())
        return {s.size() + 1, 0};
    const size_t next = separators_end(s, end);
    // (only the root directory has nothing behind its separators)
    if (next == s.size() && e.at == 0 && s[0] == '/')
        return {s.size() + 1, 0};
    return element_at(s, next);
}
Element previous_element(string_view s, size_t at) noexcept
{
    if (at > s.size()) {
        if (s.back() == '/')
            return separators_begin(s, s.size()) ? Element{s.size(), 0}
                                                 : Element{0, 1};
        at = s.size();
    } else {
        at = separators_begin(s, at);
        if (at == 0)
            return {0, 1};
    }
    size_t start = at;
    while (start && s[start - 1] != '/')
        --start;
    return {start, at - start};
}
string_view text(string_view s, Element e) noexcept
{
    return e.size ? string_view(s.data() + e.at, e.size) : string_view();
}

[[noreturn]] void not_a_character()
{
    throw filesystem_error("path: the characters cannot be converted",
                           make_error_code(errc::illegal_byte_sequence));
}
void add_character(string &s, char32_t c)
{
    char bytes[4];
    const int n = encode_utf8(c, bytes);
    if (!n)
        not_a_character();
    s.append(bytes, static_cast<size_t>(n));
}
// calls take with each character
template <class Take> void each_character(const string &s, Take take)
{
    const char *p = s.data(), *const end = p + s.size();
    while (p != end) {
        char32_t c;
        const int n = decode_utf8(p, end, c);
        if (n <= 0)
            not_a_character();
        p += n;
        take(c);
    }
}
template <class Ch> size_t write_wide(const string &s, Ch *to)
{
    size_t count = 0;
    each_character(s, [&](char32_t c) {
        if (to)
            to[count] = static_cast<Ch>(c);
        ++count;
    });
    return count;
}
} // namespace

// [fs.path.type.cvt]
void path::__add(const wchar_t *p, size_t n)
{
    for (size_t i = 0; i != n; ++i)
        add_character(__s, static_cast<char32_t>(p[i]));
}
void path::__add(const char32_t *p, size_t n)
{
    for (size_t i = 0; i != n; ++i)
        add_character(__s, p[i]);
}
void path::__add(const char16_t *p, size_t n)
{
    for (size_t i = 0; i != n; ++i) {
        char32_t c = p[i];
        if (c >= 0xd800 && c < 0xdc00 && i + 1 != n && p[i + 1] >= 0xdc00 &&
            p[i + 1] < 0xe000)
            c = 0x10000 + ((c - 0xd800) << 10) + (p[++i] - 0xdc00u);
        add_character(__s, c);
    }
}
size_t path::__write(wchar_t *to) const
{
    return write_wide(__s, to);
}
size_t path::__write(char32_t *to) const
{
    return write_wide(__s, to);
}
size_t path::__write(char8_t *to) const
{
    if (to)
        __builtin_memcpy(to, __s.data(), __s.size());
    return __s.size();
}
size_t path::__write(char16_t *to) const
{
    size_t count = 0;
    each_character(__s, [&](char32_t c) {
        if (c < 0x10000) {
            if (to)
                to[count] = static_cast<char16_t>(c);
            ++count;
            return;
        }
        if (to) {
            to[count] = static_cast<char16_t>(0xd800 + ((c - 0x10000) >> 10));
            to[count + 1] = static_cast<char16_t>(0xdc00 + (c & 0x3ff));
        }
        count += 2;
    });
    return count;
}
void path::__recode(const locale &l)
{
    const auto &facet = use_facet<codecvt<wchar_t, char, mbstate_t>>(l);
    __v1::wstring wide; // (path has a member of that name)
    mbstate_t state{};
    const char *p = __s.data(), *const end = p + __s.size();
    while (p != end) {
        wchar_t some[64];
        const char *next = p;
        wchar_t *to = some;
        const codecvt_base::result r =
            facet.in(state, p, end, next, some, some + 64, to);
        if (r == codecvt_base::noconv)
            return;
        if (r == codecvt_base::error || (next == p && to == some))
            not_a_character();
        wide.append(some, static_cast<size_t>(to - some));
        p = next;
    }
    __s.clear();
    __add(wide.data(), wide.size());
}

// [fs.path.append]
path &path::__join(string_view x)
{
    if (!x.empty() && x[0] == '/') {
        __s.assign(x.data(), x.size());
        return *this;
    }
    // (x can be a part of this path, which the separator may move)
    const bool is_inside =
        x.data() >= __s.data() && x.data() <= __s.data() + __s.size();
    const size_t at =
        is_inside ? static_cast<size_t>(x.data() - __s.data()) : 0;
    if (has_filename())
        __s += '/';
    if (is_inside)
        x = string_view(__s.data() + at, x.size());
    __s.append(x.data(), x.size());
    return *this;
}

// [fs.path.modifiers]
path &path::remove_filename()
{
    __s.resize(__s.size() - __last().size());
    return *this;
}
path &path::replace_filename(const path &p)
{
    if (&p == this)
        return replace_filename(path(p));
    remove_filename();
    return *this /= p;
}
path &path::replace_extension(const path &p)
{
    if (&p == this)
        return replace_extension(path(p));
    const string_view name = __last();
    __s.resize(__s.size() - (name.size() - __stem_size(name)));
    if (!p.empty() && p.__s[0] != '.')
        __s += '.';
    __s += p.__s;
    return *this;
}

// [fs.path.compare]
int path::compare(string_view y) const noexcept
{
    const string_view x = __s;
    const bool x_root = has_root_directory(),
               y_root = !y.empty() && y[0] == '/';
    if (x_root != y_root)
        return x_root ? 1 : -1;
    // (what is the same in both needs no look at its elements, up to the last separator)
    size_t same = 0, start = 0;
    const size_t least = x.size() < y.size() ? x.size() : y.size();
    for (; same != least && x[same] == y[same]; ++same)
        if (x[same] == '/')
            start = same;
    if (same == x.size() && same == y.size())
        return 0;
    while (start && x[start - 1] == '/')
        --start;
    Element a, b;
    if (start) { // (behind the filename that ends here)
        a = next_element(x, {start, 0});
        b = next_element(y, {start, 0});
    } else {
        a = first_element(x);
        b = first_element(y);
    }
    for (;; a = next_element(x, a), b = next_element(y, b)) {
        const bool x_ends = is_end(x, a), y_ends = is_end(y, b);
        if (x_ends || y_ends)
            return static_cast<int>(y_ends) - static_cast<int>(x_ends);
        if (const int c = text(x, a).compare(text(y, b)))
            return c;
    }
}
size_t hash_value(const path &p) noexcept
{
    const string_view s = p.native();
    size_t h = 0;
    for (Element e = first_element(s); !is_end(s, e); e = next_element(s, e))
        h = (h ^ __hash_bytes(s.data() + e.at, e.size)) * 0x9e3779b97f4a7c15u +
            1;
    return h;
}

// [fs.path.decompose], [fs.path.query]
string_view path::__last() const noexcept
{
    size_t start = __s.size();
    while (start && __s[start - 1] != '/')
        --start;
    return string_view(__s.data() + start, __s.size() - start);
}
size_t path::__stem_size(string_view name) noexcept
{
    const size_t dot = name.rfind('.');
    return dot == string_view::npos || dot == 0 || name == ".." ? name.size()
                                                                : dot;
}
path path::relative_path() const
{
    const size_t start = separators_end(__s, 0);
    return path(string_view(__s.data() + start, __s.size() - start), nullptr);
}
path path::parent_path() const
{
    if (!has_relative_path())
        return *this;
    const Element last = previous_element(__s, __s.size() + 1);
    const size_t end = separators_begin(__s, last.at);
    return path(string_view(__s.data(), end ? end : last.at), nullptr);
}
path path::stem() const
{
    const string_view name = __last();
    return path(string_view(name.data(), __stem_size(name)), nullptr);
}
path path::extension() const
{
    const string_view name = __last();
    const size_t stem = __stem_size(name);
    return path(string_view(name.data() + stem, name.size() - stem), nullptr);
}
bool path::has_relative_path() const noexcept
{
    return separators_end(__s, 0) != __s.size();
}
bool path::has_parent_path() const noexcept
{
    return __s.find('/') != string::npos;
}
bool path::has_extension() const noexcept
{
    const string_view name = __last();
    return __stem_size(name) != name.size();
}

// [fs.path.generic]/6
path path::lexically_normal() const
{
    path r;
    string_type &out = r.__s; // each filename in it has a separator behind it
    out.reserve(__s.size() + 1);
    size_t fixed = 0; // what no dot-dot takes away: the root, and dot-dots
    bool is_named = false;
    for (Element e = first_element(__s); !is_end(__s, e);
         e = next_element(__s, e)) {
        const string_view name = text(__s, e);
        is_named = false;
        if (name == "/") {
            out += '/';
            fixed = 1;
        } else if (name.empty() || name == ".") {
        } else if (name != "..") {
            out.append(name.data(), name.size());
            out += '/';
            is_named = true;
        } else if (out.size() != fixed) {
            size_t n = out.size() - 1;
            while (n && out[n - 1] != '/')
                --n;
            out.resize(n);
        } else if (!has_root_directory()) {
            out += "../";
            fixed = out.size();
        }
    }
    const bool ends_in_dots = out.size() == fixed && !has_root_directory();
    if (!out.empty() && (is_named || ends_in_dots))
        out.pop_back();
    if (out.empty() && !__s.empty())
        out = ".";
    return r;
}
path path::lexically_relative(const path &base) const
{
    if (is_absolute() != base.is_absolute())
        return path();
    const string_view x = __s, y = base.__s;
    Element a = first_element(x), b = first_element(y);
    while (!is_end(x, a) && !is_end(y, b) && text(x, a) == text(y, b)) {
        a = next_element(x, a);
        b = next_element(y, b);
    }
    if (is_end(x, a) && is_end(y, b))
        return path(".");
    ptrdiff_t up = 0;
    for (; !is_end(y, b); b = next_element(y, b)) {
        const string_view name = text(y, b);
        if (name == "..")
            --up;
        else if (!name.empty() && name != ".")
            ++up;
    }
    if (up < 0)
        return path();
    if (up == 0 && (is_end(x, a) || a.size == 0))
        return path(".");
    path r;
    for (; up; --up)
        r.__join("..");
    for (; !is_end(x, a); a = next_element(x, a))
        r.__join(text(x, a));
    return r;
}
path path::lexically_proximate(const path &base) const
{
    path r = lexically_relative(base);
    return r.empty() ? *this : r;
}

// [fs.path.itr]
path::iterator::iterator(const path *p, size_t at) : __of(p), __at(at)
{
    __read();
}
void path::iterator::__read()
{
    const string_view s = __of->__s;
    const string_view name = text(s, element_at(s, __at));
    __e.__s.assign(name.data(), name.size());
}
path::iterator &path::iterator::operator++()
{
    const string_view s = __of->__s;
    __at = next_element(s, element_at(s, __at)).at;
    __read();
    return *this;
}
path::iterator &path::iterator::operator--()
{
    __at = previous_element(__of->__s, __at).at;
    __read();
    return *this;
}
path::iterator path::begin() const
{
    return iterator(this, first_element(__s).at);
}
path::iterator path::end() const
{
    return iterator(this, __s.size() + 1);
}

} // namespace filesystem
} // namespace __v1
} // namespace std
