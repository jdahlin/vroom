// The class locale and its facets.
#include "utf-8.h"
#include <locale>
#include <locale.h>
#include <stdlib.h>
#include <typeinfo>
#include <vector>
#include <wctype.h>

namespace std
{
inline namespace __v1
{

void __throw_bad_cast()
{
    throw bad_cast();
}
locale::facet::~facet() = default;

// ---- locale ----

struct locale::__body {
    size_t refs;
    bool classic;
    vector<facet *> facets; // by id, less one
    string name;
};
static size_t add(size_t &n, size_t k)
{
    return __atomic_add_fetch(&n, k, __ATOMIC_ACQ_REL);
}
static unsigned next_id;

namespace
{
template <class T> union Forever {
    T value;
    Forever() : value()
    {
    }
    ~Forever()
    {
    }
};
// the facets of classic(), which are never ended
struct Classic {
    Forever<ctype<char>> c;
    Forever<ctype<wchar_t>> wc;
    Forever<numpunct<char>> n;
    Forever<numpunct<wchar_t>> wn;
    Forever<collate<char>> o;
    Forever<collate<wchar_t>> wo;
    Forever<codecvt<char, char, mbstate_t>> v;
    Forever<codecvt<wchar_t, char, mbstate_t>> wv;
};
} // namespace
const locale &locale::classic()
{
    alignas(Classic) static char facets[sizeof(Classic)];
    alignas(__body) static char body[sizeof(__body)];
    static __body *const b = [] {
        Classic *f = new (facets) Classic;
        __body *x = new (body) __body{1, true, {}, "C"};
        const auto put = [x](facet *p, const id &i) {
            i.__i = ++next_id;
            p->__refs = 1;
            x->facets.push_back(p);
        };
        put(&f->c.value, __v1::ctype<char>::id);
        put(&f->wc.value, __v1::ctype<wchar_t>::id);
        put(&f->n.value, __v1::numpunct<char>::id);
        put(&f->wn.value, __v1::numpunct<wchar_t>::id);
        put(&f->o.value, __v1::collate<char>::id);
        put(&f->wo.value, __v1::collate<wchar_t>::id);
        put(&f->v.value, __v1::codecvt<char, char, mbstate_t>::id);
        put(&f->wv.value, __v1::codecvt<wchar_t, char, mbstate_t>::id);
        return x;
    }();
    alignas(locale) static char storage[sizeof(locale)];
    static const locale *const l = new (storage) locale(b);
    return *l;
}

static constinit void *global_body; // null: the classic one
locale::locale() noexcept
{
    void *b = __atomic_load_n(&global_body, __ATOMIC_ACQUIRE);
    __b = b ? static_cast<__body *>(b) : classic().__b;
    if (!__b->classic)
        add(__b->refs, 1);
}
locale::locale(const locale &o) noexcept : __b(o.__b)
{
    if (!__b->classic)
        add(__b->refs, 1);
}
locale::~locale()
{
    if (__b->classic || add(__b->refs, static_cast<size_t>(-1)))
        return;
    for (facet *f : __b->facets)
        if (f && !add(f->__refs, static_cast<size_t>(-1)))
            delete f;
    delete __b;
}
const locale &locale::operator=(const locale &o) noexcept
{
    locale copy(o);
    __body *const b = __b;
    __b = copy.__b;
    copy.__b = b;
    return *this;
}
locale::locale(const locale &o, facet *f, const id *i) : __b(o.__b)
{
    if (!f) {
        if (!__b->classic)
            add(__b->refs, 1);
        return;
    }
    if (!__atomic_load_n(&i->__i, __ATOMIC_ACQUIRE)) {
        unsigned none = 0;
        const unsigned mine = __atomic_add_fetch(&next_id, 1, __ATOMIC_RELAXED);
        __atomic_compare_exchange_n(&i->__i, &none, mine, false,
                                    __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE);
    }
    const size_t at = i->__i - 1;
    __body *b = new __body{1, false, o.__b->facets, "*"};
    if (b->facets.size() <= at)
        b->facets.resize(at + 1);
    b->facets[at] = f;
    for (facet *x : b->facets)
        if (x)
            add(x->__refs, 1);
    __b = b;
}
const locale::facet *locale::__find(const id &i) const noexcept
{
    const size_t at = __atomic_load_n(&i.__i, __ATOMIC_ACQUIRE);
    return at && at <= __b->facets.size() ? __b->facets[at - 1] : nullptr;
}
bool locale::__is_classic() const noexcept
{
    return __b->classic;
}

// what a locale of the system says of numbers
namespace
{
template <class Ch> class named_numpunct : public numpunct<Ch>
{
    Ch point_ = Ch('.'), sep_ = Ch(',');
    string grouping_;

  public:
    explicit named_numpunct(locale_t l)
    {
        const auto first = [](const char *s, Ch other) {
            char32_t c;
            if (!*s || decode_utf8(s, s + __builtin_strlen(s), c) <= 0 ||
                (sizeof(Ch) == 1 && c > 127))
                return other;
            return static_cast<Ch>(c);
        };
        const locale_t old = uselocale(l);
        const lconv *c = localeconv();
        point_ = first(c->decimal_point, point_);
        sep_ = first(c->thousands_sep, Ch(' '));
        if (*c->thousands_sep)
            grouping_ = c->grouping;
        uselocale(old);
    }

  protected:
    Ch do_decimal_point() const override
    {
        return point_;
    }
    Ch do_thousands_sep() const override
    {
        return sep_;
    }
    string do_grouping() const override
    {
        return grouping_;
    }
};
// and of times
template <class Ch> class named_time_put : public time_put<Ch>
{
    locale_t l_;

  public:
    explicit named_time_put(locale_t l) : l_(duplocale(l))
    {
    }

  protected:
    ~named_time_put() override
    {
        freelocale(l_);
    }
    ostreambuf_iterator<Ch> do_put(ostreambuf_iterator<Ch> o, ios_base &, Ch,
                                   const tm *t, char conversion,
                                   char modifier) const override
    {
        __writes_to<Ch, ostreambuf_iterator<Ch>> to(o);
        __write_time<Ch>(to, t, conversion, modifier, l_);
        return o;
    }
};
} // namespace
locale::locale(const char *name) : __b(nullptr)
{
    if (!name)
        __throw_runtime_error("locale: no name");
    string n(name);
    if (n.empty())
        for (const char *variable : {"LC_ALL", "LC_NUMERIC", "LANG"})
            if (const char *v = getenv(variable); v && *v) {
                n = v;
                break;
            }
    if (n.empty() || n == "C" || n == "POSIX") {
        __b = classic().__b;
        return;
    }
    const locale_t l = newlocale(LC_ALL_MASK, n.c_str(), nullptr);
    if (!l)
        __throw_runtime_error(("locale: no locale is named " + n).c_str());
    const locale half(classic(),
                      static_cast<facet *>(new named_numpunct<char>(l)),
                      &numpunct<char>::id);
    const locale numbers(half,
                         static_cast<facet *>(new named_numpunct<wchar_t>(l)),
                         &numpunct<wchar_t>::id);
    const locale times(numbers,
                       static_cast<facet *>(new named_time_put<char>(l)),
                       &time_put<char>::id);
    const locale whole(times,
                       static_cast<facet *>(new named_time_put<wchar_t>(l)),
                       &time_put<wchar_t>::id);
    freelocale(l);
    whole.__b->name = static_cast<string &&>(n);
    add(whole.__b->refs, 1);
    __b = whole.__b;
}
locale::locale(const locale &o, const char *name, category c)
    : locale(o, locale(name), c)
{
}
locale::locale(const locale &o, const locale &p, category c) : __b(nullptr)
{
    static constexpr category of_facet[] = {ctype,   ctype,   numeric, numeric,
                                            collate, collate, ctype,   ctype};
    __body *b = new __body{1, false, o.__b->facets, "*"};
    for (size_t i = 0; i != sizeof of_facet / sizeof of_facet[0]; ++i)
        if (c & of_facet[i])
            b->facets[i] = p.__b->facets[i];
    // those that a program put in: with none in p it is the standard's again
    const struct {
        const id &which;
        category of;
    } others[] = {
        {num_put<char>::id, numeric},
        {num_put<wchar_t>::id, numeric},
        {num_get<char>::id, numeric},
        {num_get<wchar_t>::id, numeric},
        {time_put<char>::id, time},
        {time_put<wchar_t>::id, time},
        {time_get<char>::id, time},
        {time_get<wchar_t>::id, time},
        {money_put<char>::id, monetary},
        {money_put<wchar_t>::id, monetary},
        {money_get<char>::id, monetary},
        {money_get<wchar_t>::id, monetary},
        {moneypunct<char>::id, monetary},
        {moneypunct<wchar_t>::id, monetary},
        {moneypunct<char, true>::id, monetary},
        {moneypunct<wchar_t, true>::id, monetary},
        {__v1::messages<char>::id, messages},
        {__v1::messages<wchar_t>::id, messages},
    };
    for (const auto &x : others) {
        const size_t i = __atomic_load_n(&x.which.__i, __ATOMIC_ACQUIRE);
        if (!(c & x.of) || !i)
            continue;
        if (b->facets.size() < i)
            b->facets.resize(i);
        b->facets[i - 1] = const_cast<facet *>(p.__find(x.which));
    }
    for (facet *x : b->facets)
        if (x)
            add(x->__refs, 1);
    if (o.name() == p.name())
        b->name = o.name();
    __b = b;
}
string locale::name() const
{
    return __b->name;
}
bool locale::operator==(const locale &o) const
{
    return __b == o.__b || (__b->name != "*" && __b->name == o.__b->name);
}
locale locale::global(const locale &l)
{
    locale old;
    if (!l.__b->classic)
        add(l.__b->refs,
            1); // (never given back: a stream may just be taking it)
    __atomic_store_n(&global_body, l.__b, __ATOMIC_RELEASE);
    if (l.__b->name != "*")
        setlocale(LC_ALL, l.__b->name.c_str());
    return old;
}

// ---- ctype ----

locale::id ctype<char>::id;
locale::id ctype<wchar_t>::id;

namespace
{
struct Table {
    ctype_base::mask of[256];
};
} // namespace
static constexpr Table ascii = [] {
    using B = ctype_base;
    Table t{};
    for (int c = 0; c != 128; ++c) {
        unsigned m = 0;
        if (c == ' ' || (c >= '\t' && c <= '\r'))
            m |= B::space;
        if (c == ' ' || c == '\t')
            m |= B::blank;
        m |= c < 32 || c == 127 ? B::cntrl : B::print;
        const bool digit = c >= '0' && c <= '9', upper = c >= 'A' && c <= 'Z',
                   lower = c >= 'a' && c <= 'z';
        if (digit)
            m |= B::digit;
        if (upper)
            m |= B::upper | B::alpha;
        if (lower)
            m |= B::lower | B::alpha;
        if (digit || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'))
            m |= B::xdigit;
        if (c > 32 && c < 127 && !digit && !upper && !lower)
            m |= B::punct;
        t.of[c] = static_cast<B::mask>(m);
    }
    return t;
}();
const ctype_base::mask *ctype<char>::classic_table() noexcept
{
    return ascii.of;
}
ctype<char>::ctype(const mask *t, bool del, size_t n)
    : facet(n), __t(t ? t : ascii.of), __del(t && del)
{
}
ctype<char>::~ctype()
{
    if (__del)
        delete[] __t;
}
const char *ctype<char>::is(const char *p, const char *end, mask *to) const
{
    for (; p != end; ++p)
        *to++ = __t[static_cast<unsigned char>(*p)];
    return end;
}
const char *ctype<char>::scan_is(mask m, const char *p, const char *end) const
{
    while (p != end && !is(m, *p))
        ++p;
    return p;
}
const char *ctype<char>::scan_not(mask m, const char *p, const char *end) const
{
    while (p != end && is(m, *p))
        ++p;
    return p;
}
char ctype<char>::do_toupper(char c) const
{
    return c >= 'a' && c <= 'z' ? static_cast<char>(c - 32) : c;
}
const char *ctype<char>::do_toupper(char *p, const char *end) const
{
    for (; p != end; ++p)
        *p = do_toupper(*p);
    return end;
}
char ctype<char>::do_tolower(char c) const
{
    return c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c;
}
const char *ctype<char>::do_tolower(char *p, const char *end) const
{
    for (; p != end; ++p)
        *p = do_tolower(*p);
    return end;
}
char ctype<char>::do_widen(char c) const
{
    return c;
}
const char *ctype<char>::do_widen(const char *p, const char *end,
                                  char *to) const
{
    __builtin_memcpy(to, p, static_cast<size_t>(end - p));
    return end;
}
char ctype<char>::do_narrow(char c, char) const
{
    return c;
}
const char *ctype<char>::do_narrow(const char *p, const char *end, char,
                                   char *to) const
{
    __builtin_memcpy(to, p, static_cast<size_t>(end - p));
    return end;
}

ctype<wchar_t>::~ctype() = default;
bool ctype<wchar_t>::do_is(mask m, wchar_t c) const
{
    const wint_t w = static_cast<wint_t>(c);
    return (m & space && iswspace(w)) || (m & print && iswprint(w)) ||
           (m & cntrl && iswcntrl(w)) || (m & upper && iswupper(w)) ||
           (m & lower && iswlower(w)) || (m & alpha && iswalpha(w)) ||
           (m & digit && iswdigit(w)) || (m & punct && iswpunct(w)) ||
           (m & xdigit && iswxdigit(w)) || (m & blank && iswblank(w));
}
const wchar_t *ctype<wchar_t>::do_is(const wchar_t *p, const wchar_t *end,
                                     mask *to) const
{
    for (; p != end; ++p, ++to) {
        *to = 0;
        for (unsigned m = 1; m <= blank; m <<= 1)
            if (do_is(static_cast<mask>(m), *p))
                *to = static_cast<mask>(*to | m);
    }
    return end;
}
const wchar_t *ctype<wchar_t>::do_scan_is(mask m, const wchar_t *p,
                                          const wchar_t *end) const
{
    while (p != end && !do_is(m, *p))
        ++p;
    return p;
}
const wchar_t *ctype<wchar_t>::do_scan_not(mask m, const wchar_t *p,
                                           const wchar_t *end) const
{
    while (p != end && do_is(m, *p))
        ++p;
    return p;
}
wchar_t ctype<wchar_t>::do_toupper(wchar_t c) const
{
    return static_cast<wchar_t>(towupper(static_cast<wint_t>(c)));
}
const wchar_t *ctype<wchar_t>::do_toupper(wchar_t *p, const wchar_t *end) const
{
    for (; p != end; ++p)
        *p = do_toupper(*p);
    return end;
}
wchar_t ctype<wchar_t>::do_tolower(wchar_t c) const
{
    return static_cast<wchar_t>(towlower(static_cast<wint_t>(c)));
}
const wchar_t *ctype<wchar_t>::do_tolower(wchar_t *p, const wchar_t *end) const
{
    for (; p != end; ++p)
        *p = do_tolower(*p);
    return end;
}
wchar_t ctype<wchar_t>::do_widen(char c) const
{
    return static_cast<unsigned char>(c);
}
const char *ctype<wchar_t>::do_widen(const char *p, const char *end,
                                     wchar_t *to) const
{
    for (; p != end; ++p)
        *to++ = do_widen(*p);
    return end;
}
char ctype<wchar_t>::do_narrow(wchar_t c, char other) const
{
    return c >= 0 && c < 128 ? static_cast<char>(c) : other;
}
const wchar_t *ctype<wchar_t>::do_narrow(const wchar_t *p, const wchar_t *end,
                                         char other, char *to) const
{
    for (; p != end; ++p)
        *to++ = do_narrow(*p, other);
    return end;
}

// ---- numpunct, collate ----

template <class Ch> locale::id numpunct<Ch>::id;
template <class Ch> numpunct<Ch>::~numpunct() = default;
template <class Ch> Ch numpunct<Ch>::do_decimal_point() const
{
    return Ch('.');
}
template <class Ch> Ch numpunct<Ch>::do_thousands_sep() const
{
    return Ch(',');
}
template <class Ch> string numpunct<Ch>::do_grouping() const
{
    return {};
}
template <class Ch> basic_string<Ch> numpunct<Ch>::do_truename() const
{
    static constexpr Ch s[] = {'t', 'r', 'u', 'e'};
    return basic_string<Ch>(s, 4);
}
template <class Ch> basic_string<Ch> numpunct<Ch>::do_falsename() const
{
    static constexpr Ch s[] = {'f', 'a', 'l', 's', 'e'};
    return basic_string<Ch>(s, 5);
}
template class numpunct<char>;
template class numpunct<wchar_t>;

template <class Ch> locale::id collate<Ch>::id;
template <class Ch> collate<Ch>::~collate() = default;
template <class Ch>
int collate<Ch>::do_compare(const Ch *a, const Ch *b, const Ch *c,
                            const Ch *d) const
{
    const int r =
        basic_string_view<Ch>(a, static_cast<size_t>(b - a))
            .compare(basic_string_view<Ch>(c, static_cast<size_t>(d - c)));
    return r < 0 ? -1 : r > 0;
}
template <class Ch>
basic_string<Ch> collate<Ch>::do_transform(const Ch *a, const Ch *b) const
{
    return basic_string<Ch>(a, b);
}
template <class Ch> long collate<Ch>::do_hash(const Ch *a, const Ch *b) const
{
    return static_cast<long>(
        __hash_bytes(a, static_cast<size_t>(b - a) * sizeof(Ch)));
}
template class collate<char>;
template class collate<wchar_t>;

// ---- codecvt: UTF-8 outside ----

template <class In, class Ex, class St> locale::id codecvt<In, Ex, St>::id;
template <class In, class Ex, class St>
codecvt<In, Ex, St>::~codecvt() = default;
template <class In, class Ex, class St>
codecvt_base::result codecvt<In, Ex, St>::do_out(St &, const In *f,
                                                 const In *fe, const In *&fn,
                                                 Ex *t, Ex *te, Ex *&tn) const
{
    fn = f;
    tn = t;
    if constexpr (sizeof(In) == 1) {
        return noconv;
    } else {
        for (; fn != fe; ++fn) {
            char b[4];
            const int n = encode_utf8(static_cast<char32_t>(*fn), b);
            if (!n)
                return error;
            if (te - tn < n)
                return partial;
            __builtin_memcpy(tn, b, static_cast<size_t>(n));
            tn += n;
        }
        return ok;
    }
}
template <class In, class Ex, class St>
codecvt_base::result codecvt<In, Ex, St>::do_unshift(St &, Ex *t, Ex *,
                                                     Ex *&tn) const
{
    tn = t;
    return noconv;
}
template <class In, class Ex, class St>
codecvt_base::result codecvt<In, Ex, St>::do_in(St &, const Ex *f, const Ex *fe,
                                                const Ex *&fn, In *t, In *te,
                                                In *&tn) const
{
    fn = f;
    tn = t;
    if constexpr (sizeof(In) == 1) {
        return noconv;
    } else {
        while (fn != fe) {
            if (tn == te)
                return partial;
            char32_t c;
            const int n = decode_utf8(fn, fe, c);
            if (n <= 0)
                return n ? partial : error;
            *tn++ = static_cast<In>(c);
            fn += n;
        }
        return ok;
    }
}
template <class In, class Ex, class St>
int codecvt<In, Ex, St>::do_encoding() const noexcept
{
    return sizeof(In) == 1;
}
template <class In, class Ex, class St>
bool codecvt<In, Ex, St>::do_always_noconv() const noexcept
{
    return sizeof(In) == 1;
}
template <class In, class Ex, class St>
int codecvt<In, Ex, St>::do_length(St &, const Ex *f, const Ex *fe,
                                   size_t max) const
{
    if constexpr (sizeof(In) == 1) {
        const size_t n = static_cast<size_t>(fe - f);
        return static_cast<int>(n < max ? n : max);
    } else {
        const Ex *p = f;
        char32_t c;
        for (int n; max && p != fe && (n = decode_utf8(p, fe, c)) > 0; --max)
            p += n;
        return static_cast<int>(p - f);
    }
}
template <class In, class Ex, class St>
int codecvt<In, Ex, St>::do_max_length() const noexcept
{
    return sizeof(In) == 1 ? 1 : 4;
}
template class codecvt<char, char, mbstate_t>;
template class codecvt<wchar_t, char, mbstate_t>;

} // namespace __v1
} // namespace std
