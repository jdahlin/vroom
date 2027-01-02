// <chrono>'s time zones and leap seconds: the system's tzdata.zi and leapseconds [time.zone].
//
// tzdata.zi is the source of zic in one file, with each word as short as it can be: rules (R), zones (Z and the lines
// after one) and links (L).  A zone's rules are made into its periods when it is first asked for.
#include <algorithm>
#include <__v/time_zone.h>
#include <chrono>
#include <locale>
#include <cstdio>
#include <cstdlib>
#include <limits.h>
#include <limits>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <unistd.h>

namespace std
{
inline namespace __v1
{
namespace chrono
{

static constexpr const char *directory = "/usr/share/zoneinfo/";

namespace
{
struct Words {
    string_view rest;
    // the next word of the line; empty at its end
    string_view next()
    {
        while (!rest.empty() && (rest.front() == ' ' || rest.front() == '\t'))
            rest.remove_prefix(1);
        size_t n = 0;
        while (n != rest.size() && rest[n] != ' ' && rest[n] != '\t')
            ++n;
        const string_view word = rest.substr(0, n);
        rest.remove_prefix(n);
        return word;
    }
};

// a day of a month: a number, or a weekday on or after, on or before, or last
struct Day {
    enum { number, after, before, last } how = number;
    int day = 1;
    int weekday = 0;
};
// a time of day, and what it is of: the clock on the wall (w), standard time (s), universal time (u)
struct Clock {
    long seconds = 0;
    char of = 'w';
};
struct Rule {
    string_view name;
    int from, to; // years
    int month;
    Day day;
    Clock at;
    long save;
    string_view letter;
};
// what a zone has until a moment
struct Era {
    long offset;
    string_view rules; // a name, or empty
    long save;         // without rules
    string_view format;
    bool ends = false;
    int year = 0, month = 1;
    Day day;
    Clock at;
};
struct Period {
    long begin;
    long offset;
    long save;
    string abbreviation;
};
} // namespace

static constexpr long no_begin = numeric_limits<long>::min();
static constexpr long no_end = numeric_limits<long>::max();
// what follows is the same after 400 years, which have whole weeks
static constexpr long cycle = 146097L * 86400;

struct Database;
struct __zone_data {
    string_view name;
    const Database *database;
    vector<Era> eras;
    once_flag once;
    vector<Period> periods;
    bool repeats = false; // the last 400 years of the periods come again
};
struct Database {
    string text, leaps;
    vector<Rule> rules; // by name
    vector<__zone_data *> zones;
    ~Database()
    {
        for (const __zone_data *z : zones)
            delete z;
    }
};
struct __tzdb_node {
    tzdb db;
    Database data;
    __tzdb_node *next = nullptr;
};

// ---- reading ----

static string file_text(const char *name, bool needed)
{
    const string path = string(directory) + name;
    FILE *f = fopen(path.c_str(), "re");
    string text;
    if (!f) {
        if (needed)
            __throw_runtime_error(("no time zone database: " + path).c_str());
        return text;
    }
    char buffer[4096];
    while (const size_t n = fread(buffer, 1, sizeof buffer, f))
        text.append(buffer, n);
    fclose(f);
    return text;
}
static int number(string_view s)
{
    int n = 0;
    const bool negative = !s.empty() && s.front() == '-';
    for (size_t i = negative; i < s.size(); ++i)
        n = n * 10 + (s[i] - '0');
    return negative ? -n : n;
}
static bool begins(string_view whole, string_view word)
{
    if (word.empty() || word.size() > whole.size())
        return false;
    for (size_t i = 0; i != word.size(); ++i)
        if ((word[i] | 32) != (whole[i] | 32))
            return false;
    return true;
}
// 1 to 12; a month is as few letters as tell it from others
static int month_of(string_view s)
{
    static constexpr const char *names[] = {
        "january", "february", "march",     "april",   "may",      "june",
        "july",    "august",   "september", "october", "november", "december"};
    for (int i = 0; i != 12; ++i)
        if (begins(names[i], s))
            return i + 1;
    return 1;
}
static int weekday_of(string_view s)
{
    static constexpr const char *names[] = {"sunday",    "monday",   "tuesday",
                                            "wednesday", "thursday", "friday",
                                            "saturday"};
    for (int i = 0; i != 7; ++i)
        if (begins(names[i], s))
            return i;
    return 0;
}
static Day day_of(string_view s)
{
    Day d;
    if (s.size() > 4 && s.substr(0, 4) == "last") {
        d.how = Day::last;
        d.weekday = weekday_of(s.substr(4));
        return d;
    }
    const size_t sign = s.find('=');
    if (sign == string_view::npos || !sign) {
        d.day = number(s);
        return d;
    }
    d.how = s[sign - 1] == '>' ? Day::after : Day::before;
    d.weekday = weekday_of(s.substr(0, sign - 1));
    d.day = number(s.substr(sign + 1));
    return d;
}
// [-]h[:m[:s]] and a letter
static Clock clock_of(string_view s)
{
    Clock c;
    if (s.empty() || s == "-")
        return c;
    const bool negative = s.front() == '-';
    if (negative)
        s.remove_prefix(1);
    long unit = 3600;
    long n = 0;
    for (const char x : s) {
        if (x >= '0' && x <= '9') {
            n = n * 10 + (x - '0');
        } else if (x == ':') {
            c.seconds += n * unit;
            n = 0;
            unit /= 60;
        } else if (x == '.') {
            break;
        } else {
            c.of = x == 's' ? 's' : x == 'w' ? 'w' : 'u'; // (u, g and z)
        }
    }
    c.seconds += n * unit;
    if (negative)
        c.seconds = -c.seconds;
    return c;
}

static void read_era(Words w, __zone_data &z)
{
    Era e;
    e.offset = clock_of(w.next()).seconds;
    const string_view rules = w.next();
    const char c = rules.empty() ? '-' : rules.front();
    e.save = 0;
    if ((c >= '0' && c <= '9') || (c == '-' && rules.size() > 1))
        e.save = clock_of(rules).seconds;
    else if (c != '-')
        e.rules = rules;
    e.format = w.next();
    const string_view year = w.next();
    if (!year.empty()) {
        e.ends = true;
        e.year = number(year);
        const string_view month = w.next();
        if (!month.empty())
            e.month = month_of(month);
        const string_view day = w.next();
        if (!day.empty())
            e.day = day_of(day);
        e.at = clock_of(w.next());
    }
    z.eras.push_back(static_cast<Era &&>(e));
}
static void read_leaps(const Database &data, tzdb &db)
{
    // Leap 1972 Jun 30 23:59:60 + S
    string_view rest = data.leaps;
    while (!rest.empty()) {
        const size_t n = min(rest.find('\n'), rest.size());
        Words w{rest.substr(0, n)};
        rest.remove_prefix(min(n + 1, rest.size()));
        if (w.next() != "Leap")
            continue;
        const int year = number(w.next());
        const int month = month_of(w.next());
        const int day = number(w.next());
        w.next();
        const bool adds = w.next() == "+";
        db.leap_seconds.emplace_back(
            sys_seconds(seconds((__days_of(year, static_cast<unsigned>(month),
                                           static_cast<unsigned>(day)) +
                                 1L) *
                                86400)),
            seconds(adds ? 1 : -1));
    }
    if (!db.leap_seconds.empty())
        return;
    // (without the file: those until 2026, the days that one ends)
    static constexpr int days_of[] = {
        912,  1096, 1461,  1826,  2191,  2557,  2922,  3287,  3652,
        4199, 4564, 4929,  5660,  6574,  7305,  7670,  8217,  8582,
        8947, 9496, 10045, 10592, 13149, 14245, 15522, 16617, 17167};
    for (const int d : days_of)
        db.leap_seconds.emplace_back(sys_seconds(seconds(d * 86400L)),
                                     seconds(1));
}
static string version_of(string_view text)
{
    constexpr string_view mark = "# version ";
    if (text.substr(0, mark.size()) != mark)
        return "unknown";
    text.remove_prefix(mark.size());
    return string(text.substr(0, text.find('\n')));
}
static __tzdb_node *read_database()
{
    auto node = make_unique<__tzdb_node>();
    Database &data = node->data;
    tzdb &db = node->db;
    data.text = file_text("tzdata.zi", true);
    data.leaps = file_text("leapseconds", false);
    db.version = version_of(data.text);
    string_view rest = data.text;
    __zone_data *zone = nullptr; // the one that the next line goes on with
    while (!rest.empty()) {
        const size_t n = min(rest.find('\n'), rest.size());
        const string_view line = rest.substr(0, n);
        rest.remove_prefix(min(n + 1, rest.size()));
        if (line.empty() || line.front() == '#')
            continue;
        Words w{line};
        if (line.front() == 'R' && line[1] == ' ') {
            w.next();
            Rule r;
            r.name = w.next();
            r.from = number(w.next());
            const string_view to = w.next();
            r.to = to.front() == 'o'   ? r.from
                   : to.front() == 'm' ? INT_MAX
                                       : number(to);
            w.next();
            r.month = month_of(w.next());
            r.day = day_of(w.next());
            r.at = clock_of(w.next());
            r.save = clock_of(w.next()).seconds;
            r.letter = w.next();
            if (r.letter == "-")
                r.letter = {};
            data.rules.push_back(r);
            zone = nullptr;
        } else if (line.front() == 'L' && line[1] == ' ') {
            w.next();
            const string_view target = w.next();
            const string_view name = w.next();
            db.links.emplace_back(string(name), string(target));
            zone = nullptr;
        } else if (line.front() == 'Z' && line[1] == ' ') {
            w.next();
            zone = new __zone_data;
            data.zones.push_back(zone);
            zone->name = w.next();
            zone->database = &data;
            read_era(w, *zone);
        } else if (zone) {
            read_era(w, *zone);
        }
    }
    stable_sort(data.rules.begin(), data.rules.end(),
                [](const Rule &a, const Rule &b) { return a.name < b.name; });
    sort(data.zones.begin(), data.zones.end(),
         [](const __zone_data *a, const __zone_data *b) {
             return a->name < b->name;
         });
    for (__zone_data *z : data.zones)
        db.zones.emplace_back(z);
    sort(db.links.begin(), db.links.end());
    read_leaps(data, db);
    sort(db.leap_seconds.begin(), db.leap_seconds.end());
    return node.release();
}

// ---- the periods of a zone ----

// the seconds to the beginning of a day
static long start_of(int year, int month, const Day &d)
{
    const auto m = static_cast<unsigned>(month);
    const int last = static_cast<int>(__last_day(year, m));
    int day = d.how == Day::last ? last : d.day;
    int days = __days_of(year, m, static_cast<unsigned>(day));
    const int weekday = static_cast<int>(
        chrono::weekday(sys_days(chrono::days(days))).c_encoding());
    if (d.how == Day::after)
        days += (d.weekday - weekday + 7) % 7;
    else if (d.how != Day::number)
        days -= (weekday - d.weekday + 7) % 7;
    return days * 86400L;
}
// universal time
static long moment(long start, const Clock &at, long offset, long save)
{
    return start + at.seconds -
           (at.of == 'u'   ? 0
            : at.of == 's' ? offset
                           : offset + save);
}
static string abbreviation(string_view format, long offset, long save,
                           string_view letter)
{
    const size_t slash = format.find('/');
    if (slash != string_view::npos)
        return string(save ? format.substr(slash + 1)
                           : format.substr(0, slash));
    const size_t at = format.find('%');
    if (at == string_view::npos || at + 1 == format.size())
        return string(format);
    string out(format.substr(0, at));
    if (format[at + 1] == 'z') {
        long n = offset + save;
        out += n < 0 ? '-' : '+';
        n = n < 0 ? -n : n;
        const auto two = [&](long x) {
            out += static_cast<char>('0' + x / 10);
            out += static_cast<char>('0' + x % 10);
        };
        two(n / 3600);
        if (n % 3600)
            two(n / 60 % 60);
        if (n % 60)
            two(n % 60);
    } else {
        out += letter;
    }
    out += format.substr(at + 2);
    return out;
}

static void add(__zone_data &z, long begin, const Era &e, long save,
                string_view letter)
{
    Period p{begin, e.offset + save, save,
             abbreviation(e.format, e.offset, save, letter)};
    vector<Period> &all = z.periods;
    // The end of an era and the change of a rule at one local time are one change, as zic makes them
    if (const size_t n = all.size();
        n > 1 &&
        begin + all[n - 1].offset <= all[n - 1].begin + all[n - 2].offset) {
        p.begin = all[n - 1].begin;
        all.pop_back();
    }
    if (!all.empty()) {
        const Period &last = all.back();
        if (last.offset == p.offset && last.save == p.save &&
            last.abbreviation == p.abbreviation)
            return;
        if (last.begin == p.begin)
            all.pop_back();
    }
    all.push_back(static_cast<Period &&>(p));
}
static void make_periods(__zone_data &z)
{
    const vector<Rule> &all = z.database->rules;
    long begin = no_begin;
    for (const Era &e : z.eras) {
        const long end_start =
            e.ends ? start_of(e.year, e.month, e.day) : no_end;
        const auto ended = [&](long t, long save) {
            return e.ends && t >= moment(end_start, e.at, e.offset, save);
        };
        long save = e.save;
        if (e.rules.empty()) {
            add(z, begin, e, save, {});
        } else {
            size_t first = 0;
            while (first != all.size() && all[first].name != e.rules)
                ++first;
            size_t last = first;
            int from = INT_MAX;
            int to = INT_MIN;
            bool repeats = false;
            // (before the first rule: standard time, with the letter of the first that is standard time)
            const Rule *standard = nullptr;
            for (; last != all.size() && all[last].name == e.rules; ++last) {
                const Rule &r = all[last];
                from = min(from, r.from);
                repeats |= r.to == INT_MAX;
                to = max(to, r.to == INT_MAX ? r.from : r.to);
                if (!r.save &&
                    (!standard || r.from < standard->from ||
                     (r.from == standard->from && r.month < standard->month)))
                    standard = &r;
            }
            string_view letter = standard ? standard->letter : string_view();
            save = 0;
            if (repeats && !e.ends) {
                z.repeats = true;
                to = max(to, 2040) + 401;
            } else if (e.ends) {
                to = e.year;
            }
            bool begun = false; // the period that begins with the era
            bool done = false;
            for (int y = from; y <= to && !done; ++y) {
                struct Change {
                    long start;
                    const Rule *rule;
                };
                vector<Change> changes;
                for (size_t i = first; i != last; ++i)
                    if (all[i].from <= y && y <= all[i].to)
                        changes.push_back(
                            {start_of(y, all[i].month, all[i].day), &all[i]});
                sort(changes.begin(), changes.end(),
                     [](const Change &a, const Change &b) {
                         return a.start + a.rule->at.seconds <
                                b.start + b.rule->at.seconds;
                     });
                for (const Change &c : changes) {
                    const long t = moment(c.start, c.rule->at, e.offset, save);
                    if (begun || t > begin) {
                        if (!begun) {
                            add(z, begin, e, save, letter);
                            begun = true;
                        }
                        if (ended(t, save)) {
                            done = true;
                            break;
                        }
                        add(z, t, e, c.rule->save, c.rule->letter);
                    }
                    save = c.rule->save;
                    letter = c.rule->letter;
                }
            }
            if (!begun)
                add(z, begin, e, save, letter);
        }
        if (e.ends)
            begin = moment(end_start, e.at, e.offset, save);
    }
}

static const vector<Period> &periods_of(__zone_data &z)
{
    call_once(z.once, [&] { make_periods(z); });
    return z.periods;
}
// the index of the period that t is in
static size_t find(const vector<Period> &periods, long t)
{
    size_t low = 0;
    size_t high = periods.size();
    while (high - low > 1) {
        const size_t i = (low + high) / 2;
        (periods[i].begin <= t ? low : high) = i;
    }
    return low;
}
static sys_info info_of(const vector<Period> &periods, size_t i, long shift)
{
    const Period &p = periods[i];
    const long end =
        i + 1 == periods.size() ? no_end : periods[i + 1].begin + shift;
    return {
        sys_seconds(seconds(p.begin == no_begin ? no_begin : p.begin + shift)),
        sys_seconds(seconds(end)), seconds(p.offset), minutes(p.save / 60),
        p.abbreviation};
}
// How much earlier the periods have what t has: the last years are kept for those after them
static long shift_of(const __zone_data &z, const vector<Period> &periods,
                     long t)
{
    if (!z.repeats)
        return 0;
    const long last = periods[periods.size() - 3].begin;
    if (t < last)
        return 0;
    return ((t - last) / cycle + 1) * cycle;
}

string_view time_zone::name() const noexcept
{
    return __z->name;
}
sys_info time_zone::__at(const sys_seconds &when) const
{
    const vector<Period> &periods = periods_of(*__z);
    const long t = when.time_since_epoch().count();
    const long shift = shift_of(*__z, periods, t);
    return info_of(periods, find(periods, t - shift), shift);
}
local_info time_zone::__at(const local_seconds &when) const
{
    const vector<Period> &periods = periods_of(*__z);
    long t = when.time_since_epoch().count();
    const long shift = shift_of(*__z, periods, t);
    t -= shift;
    // (the offsets are less than a day, and periods are longer than two)
    size_t i = find(periods, t < no_begin + 86400 ? t : t - 86400);
    const auto local = [&](size_t n) {
        const Period &p = periods[n];
        return p.begin == no_begin ? no_begin : p.begin + p.offset;
    };
    local_info out{local_info::unique, {}, {}};
    while (i + 1 != periods.size() &&
           periods[i + 1].begin + periods[i].offset <= t)
        ++i;
    if (t < local(i)) {
        out.result = local_info::nonexistent;
        out.first = info_of(periods, i - 1, shift);
        out.second = info_of(periods, i, shift);
        return out;
    }
    out.first = info_of(periods, i, shift);
    if (i + 1 != periods.size() && local(i + 1) <= t) {
        out.result = local_info::ambiguous;
        out.second = info_of(periods, i + 1, shift);
    }
    return out;
}

// ---- the database ----

template <class T>
static const T *find_name(const vector<T> &all, string_view name)
{
    size_t low = 0;
    size_t high = all.size();
    while (low != high) {
        const size_t i = (low + high) / 2;
        if (all[i].name() == name)
            return &all[i];
        if (all[i].name() < name)
            low = i + 1;
        else
            high = i;
    }
    return nullptr;
}
static const time_zone *find_zone(const tzdb &db, string_view name)
{
    // (a link's target can be a link)
    for (int i = 0; i != 8; ++i) {
        if (const time_zone *z = find_name(db.zones, name))
            return z;
        const time_zone_link *l = find_name(db.links, name);
        if (!l)
            return nullptr;
        name = l->target();
    }
    return nullptr;
}
const time_zone *tzdb::locate_zone(string_view name) const
{
    if (const time_zone *z = find_zone(*this, name))
        return z;
    __throw_runtime_error(("no time zone " + string(name)).c_str());
}
const time_zone *tzdb::current_zone() const
{
    if (const char *tz = getenv("TZ"); tz && *tz)
        if (const time_zone *z = find_zone(*this, *tz == ':' ? tz + 1 : tz))
            return z;
    char path[PATH_MAX];
    if (realpath("/etc/localtime", path)) {
        constexpr string_view mark = "/zoneinfo/";
        const string_view real = path;
        const size_t at = real.find(mark);
        if (at != string_view::npos)
            if (const time_zone *z =
                    find_zone(*this, real.substr(at + mark.size())))
                return z;
    }
    if (FILE *f = fopen("/etc/timezone", "re")) {
        const bool some = fgets(path, sizeof path, f) != nullptr;
        fclose(f);
        if (some) {
            string_view name = path;
            name = name.substr(0, name.find('\n'));
            if (const time_zone *z = find_zone(*this, name))
                return z;
        }
    }
    return locate_zone("UTC");
}

static constinit mutex lock;
static constinit tzdb_list list(nullptr);
tzdb_list &get_tzdb_list()
{
    if (!__atomic_load_n(&list.__first, __ATOMIC_ACQUIRE)) {
        const lock_guard<mutex> guard(lock);
        if (!list.__first)
            __atomic_store_n(&list.__first, read_database(), __ATOMIC_RELEASE);
    }
    return list;
}
string remote_version()
{
    return version_of(file_text("tzdata.zi", true));
}
const tzdb &reload_tzdb()
{
    static_cast<void>(get_tzdb_list());
    const lock_guard<mutex> guard(lock);
    if (remote_version() != list.__first->db.version) {
        __tzdb_node *node = read_database();
        node->next = list.__first;
        __atomic_store_n(&list.__first, node, __ATOMIC_RELEASE);
    }
    return list.__first->db;
}
const tzdb &tzdb_list::const_iterator::operator*() const noexcept
{
    return __n->db;
}
tzdb_list::const_iterator &tzdb_list::const_iterator::operator++() noexcept
{
    __n = __n->next;
    return *this;
}
tzdb_list::const_iterator tzdb_list::erase_after(const_iterator p)
{
    const lock_guard<mutex> guard(lock);
    auto *node = const_cast<__tzdb_node *>(p.__n);
    __tzdb_node *gone = node->next;
    node->next = gone->next;
    delete gone;
    return const_iterator(node->next);
}

// ---- leap seconds ----

// (a database without zones is enough for them)
static const vector<leap_second> &leap_list()
{
    static const tzdb *const db = [] {
        if (const __tzdb_node *n =
                __atomic_load_n(&list.__first, __ATOMIC_ACQUIRE))
            return &n->db;
        auto *node = new __tzdb_node;
        node->data.leaps = file_text("leapseconds", false);
        read_leaps(node->data, node->db);
        return const_cast<const tzdb *>(&node->db);
    }();
    return db->leap_seconds;
}
seconds __leaps_before(const sys_seconds &t)
{
    seconds sum(0);
    for (const leap_second &l : leap_list()) {
        if (t < l.date())
            break;
        sum += l.value();
    }
    return sum;
}
leap_second_info __leap_info(const utc_seconds &t)
{
    leap_second_info out{false, seconds(0)};
    for (const leap_second &l : leap_list()) {
        // when it is inserted, or would be, in this clock
        const utc_seconds at(l.date().time_since_epoch() + out.elapsed);
        if (l.value() > seconds(0)) {
            if (t < at)
                break;
            out.is_leap_second = t < at + seconds(1);
        } else if (t < at + l.value()) {
            break;
        }
        out.elapsed += l.value();
        if (out.is_leap_second)
            break;
    }
    return out;
}

// ---- exceptions ----

static string text_of(const __time_value &v)
{
    return __time_text<char>(v, nullptr, nullptr, locale::classic());
}
static string text_of(const sys_seconds &t)
{
    return text_of(__time_value_of(t));
}
// a local time in universal time: what it was, in units that seconds are whole in
static string text_of(__time_value v, const seconds &offset)
{
    if (v.__r >= __time_rep::__float) {
        v.__d = v.__d * static_cast<long double>(v.__num) -
                static_cast<long double>(offset.count() * v.__den);
    } else {
        v.__n = v.__n * v.__num - offset.count() * v.__den;
        v.__r = __time_rep::__integer;
    }
    v.__num = 1;
    return text_of(v);
}
nonexistent_local_time::nonexistent_local_time(const __time_value &v,
                                               const local_info &i)
    : runtime_error(text_of(v) + " is in a gap between\n" +
                    text_of(i.first.end + i.first.offset) + ' ' +
                    i.first.abbrev + " and\n" +
                    text_of(i.second.begin + i.second.offset) + ' ' +
                    i.second.abbrev + " which are both equivalent to\n" +
                    text_of(i.first.end) + " UTC")
{
}
nonexistent_local_time::~nonexistent_local_time() noexcept = default;
ambiguous_local_time::ambiguous_local_time(const __time_value &v,
                                           const local_info &i)
    : runtime_error(text_of(v) + " is ambiguous.  It could be\n" + text_of(v) +
                    ' ' + i.first.abbrev + " == " + text_of(v, i.first.offset) +
                    " UTC or\n" + text_of(v) + ' ' + i.second.abbrev +
                    " == " + text_of(v, i.second.offset) + " UTC")
{
}
ambiguous_local_time::~ambiguous_local_time() noexcept = default;
void __throw_local_time(const __time_value &v, const local_info &i)
{
#if __cpp_exceptions
    if (i.result == local_info::nonexistent)
        throw nonexistent_local_time(v, i);
    throw ambiguous_local_time(v, i);
#else
    __throw_runtime_error(i.result == local_info::nonexistent
                              ? nonexistent_local_time(v, i).what()
                              : ambiguous_local_time(v, i).what());
#endif
}

} // namespace chrono
} // namespace __v1
} // namespace std
