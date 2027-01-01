// C++20's <chrono>: dates, clocks, time zones, and how they are written and read
// since 20
#include <assert.h>
#include <chrono>
#include <format>
#include <sstream>
#include <string>

static_assert(__cpp_lib_chrono == 201907L); // ([version.syn])

using namespace std::chrono;
using namespace std::literals;

static void dates()
{
    constexpr year_month_day leap = 2024y / February / 29;
    static_assert(leap.ok() && !(2023y / February / 29).ok());
    static_assert(leap + years(1) == 2025y / February / 29d);
    static_assert(leap + months(12) == leap + years(1));
    static_assert(sys_days(1970y / January / 1) == sys_days());
    static_assert(sys_days(2000y / March / 1) - sys_days(2000y / 2 / 28) ==
                  days(2));
    static_assert(weekday(sys_days(2027y / 1 / 1)) == Friday);
    static_assert(year_month_day(2027y / 1 / Monday[last]) == 2027y / 1 / 25);
    static_assert(year_month_weekday(sys_days(leap)) ==
                  2024y / 2 / Thursday[5]);
    static_assert(December + months(1) == January && January - December == months(1));
    static_assert(2024y / 12 - months(13) == 2023y / November);
    static_assert(Sunday - days(1) == Saturday);
    for (sys_days t = 1600y / 1 / 1; t != sys_days(1602y / 1 / 1); t += days(1))
        assert(sys_days(year_month_day(t)) == t);
}
static void clocks()
{
    // the leap second at the end of 2016
    const auto before = clock_cast<utc_clock>(sys_days(2017y / 1 / 1) - 1s);
    const auto after = clock_cast<utc_clock>(sys_seconds(sys_days(2017y / 1 / 1)));
    assert(after - before == 2s);
    assert(get_leap_second_info(before + 1s).is_leap_second);
    assert(get_leap_second_info(after).elapsed == 27s);
    assert(std::format("{}", before + 1s) == "2016-12-31 23:59:60");
    assert(clock_cast<system_clock>(before + 1s) == sys_days(2017y / 1 / 1) - 1s);
    // ([time.clock.tai.overview], [time.clock.gps.overview])
    assert(clock_cast<tai_clock>(sys_seconds(0s)).time_since_epoch() ==
           days(4383) + 10s);
    assert(clock_cast<gps_clock>(clock_cast<tai_clock>(after)) ==
           clock_cast<gps_clock>(after));
}
static void zones()
{
    const time_zone *stockholm = locate_zone("Europe/Stockholm");
    const sys_info winter = stockholm->get_info(sys_days(2026y / 1 / 15));
    assert(winter.offset == 1h && winter.save == 0min && winter.abbrev == "CET");
    const sys_info summer = stockholm->get_info(sys_days(2026y / 7 / 1));
    assert(summer.offset == 2h && summer.save == 60min &&
           summer.begin == sys_days(2026y / 3 / Sunday[last]) + 1h &&
           summer.end == sys_days(2026y / 10 / Sunday[last]) + 1h);
    // rules without an end
    assert(stockholm->get_info(sys_days(9999y / 7 / 1)).offset == 2h);
    const local_seconds gap = local_days(2026y / 3 / 29) + 2h + 30min;
    const local_seconds twice = local_days(2026y / 10 / 25) + 2h + 30min;
    assert(stockholm->get_info(gap).result == local_info::nonexistent);
    assert(stockholm->get_info(twice).result == local_info::ambiguous);
    assert(stockholm->to_sys(twice, choose::latest) -
               stockholm->to_sys(twice, choose::earliest) ==
           1h);
    try {
        static_cast<void>(stockholm->to_sys(gap));
        assert(false);
    } catch (const nonexistent_local_time &e) {
        assert(e.what() ==
               "2026-03-29 02:30:00 is in a gap between\n"
               "2026-03-29 02:00:00 CET and\n"
               "2026-03-29 03:00:00 CEST which are both equivalent to\n"
               "2026-03-29 01:00:00 UTC"s);
    }
    try {
        static_cast<void>(stockholm->to_sys(twice));
        assert(false);
    } catch (const ambiguous_local_time &e) {
        assert(e.what() == "2026-10-25 02:30:00 is ambiguous.  It could be\n"
                           "2026-10-25 02:30:00 CEST == 2026-10-25 00:30:00 "
                           "UTC or\n"
                           "2026-10-25 02:30:00 CET == 2026-10-25 01:30:00 "
                           "UTC"s);
    }
    const zoned_time there("America/New_York",
                           zoned_time("Europe/Stockholm",
                                      local_days(2026y / 7 / 1) + 9h));
    assert(std::format("{:%F %R %Z %z}", there) ==
           "2026-07-01 03:00 EDT -0400");
    // a link, and a name that is none
    assert(locate_zone("Asia/Calcutta")->name() == "Asia/Kolkata");
    try {
        static_cast<void>(locate_zone("Europe/Atlantis"));
        assert(false);
    } catch (const std::runtime_error &) {
    }
}
static void written()
{
    assert(std::format("{}", 1500ms) == "1500ms");
    assert(std::format("{:%T}", 3h + 4min + 5s + 6ms) == "03:04:05.006");
    assert(std::format("{:>12%H:%M}|", 90min) ==
           "       01:30|");
    assert(std::format("{:%j %V %G %U %W}", sys_days(2027y / 1 / 1)) ==
           "001 53 2026 00 00");
    assert(std::format("{:%j %V %G}", sys_days(2024y / 12 / 30)) ==
           "365 01 2025");
    assert(std::format(L"{:%A %e %B}", 2026y / 12 / 7) == L"Monday  7 December");
    assert(std::format("{:{}}|", January, 5) == "Jan  |");
    std::ostringstream s;
    s << 2026y / 12 / 24 << ' ' << Thursday[4] << ' ' << 5us << ' '
      << hh_mm_ss(-61s) << ' ' << sys_days(2026y / 1 / 2) << ' ' << 2026y / 13;
    assert(s.str() == "2026-12-24 Thu[4] 5\u00b5s -00:01:01 2026-01-02 "
                      "2026/13 is not a valid month");
    const std::string zone = "ZONE";
    const seconds offset = -90min;
    assert(std::format("{:%R %Z %Ez}",
                       local_time_format(local_seconds(1h), &zone, &offset)) ==
           "01:00 ZONE -01:30");
    try {
        static_cast<void>(std::format("{:%Z}", local_time_format(local_days())));
        assert(false);
    } catch (const std::format_error &) {
    }
}
template <class T> static bool reads(const char *text, const char *format, T &x)
{
    std::istringstream s(text);
    s >> parse(format, x);
    return !s.fail();
}
static void read()
{
    sys_seconds t;
    assert(reads("2026-12-24 15:30:45", "%F %T", t) &&
           t == sys_days(2026y / 12 / 24) + 15h + 30min + 45s);
    assert(reads("Thu, 24 dec 2026 03:30:45 pm +0100",
                 "%a, %d %b %Y %I:%M:%S %p %z", t) &&
           t == sys_days(2026y / 12 / 24) + 14h + 30min + 45s);
    // a weekday that is not the date's, a date that is none, a minute too many, and too little
    assert(!reads("Fri, 24 Dec 2026", "%a, %d %b %Y", t));
    assert(!reads("2026-02-29", "%F", t));
    assert(!reads("2026-02-28 12:60", "%F %R", t));
    assert(!reads("12:30", "%R", t));
    assert(!reads("2016-12-31 23:59:60", "%F %T", t));
    assert(t == sys_days(2026y / 12 / 24) + 14h + 30min + 45s);
    utc_seconds u;
    assert(reads("2016-12-31 23:59:60", "%F %T", u) &&
           get_leap_second_info(u).is_leap_second);
    assert(!reads("2015-12-31 23:59:60", "%F %T", u));
    tai_seconds a;
    assert(reads("1958-01-01 00:00:01", "%F %T", a) && a == tai_seconds(1s));
    sys_time<milliseconds> m;
    assert(reads("2000-01-01T00:00:01.5Z", "%FT%TZ", m) &&
           m == sys_days(2000y / 1 / 1) + 1500ms);
    milliseconds d;
    assert(reads("01:02:03.045", "%T", d) && d == 1h + 2min + 3s + 45ms);
    assert(!reads("Mon", "%a", d));
    // dates in other words
    year_month_day y;
    assert(reads("2026 358", "%Y %j", y) && y == 2026y / 12 / 24);
    assert(reads("2026-W52-4", "%G-W%V-%u", y) && y == 2026y / 12 / 24);
    assert(reads("26 51 4", "%y %U %w", y) && y == 2026y / 12 / 24);
    assert(reads("12/24/68", "%D", y) && y == 2068y / 12 / 24);
    weekday w;
    assert(reads("WEDNESDAY", "%a", w) && w == Wednesday);
    month mo;
    assert(reads("May", "%B", mo) && mo == May);
    assert(!reads("Ma", "%B", mo));
    // what else there was
    std::istringstream s("2026-12-24 12:00 CET +01:00 rest");
    std::string zone;
    std::string rest;
    minutes offset{};
    local_seconds l;
    s >> parse("%F %R %Z %Ez"s, l, zone, offset) >> rest;
    assert(l == local_days(2026y / 12 / 24) + 12h && zone == "CET" &&
           offset == 60min && rest == "rest");
    std::wistringstream ws(L"7:5");
    minutes mi{};
    ws >> parse(L"%H:%M", mi);
    assert(mi == 7h + 5min && ws.eof() && !ws.fail());
}
int main()
{
    dates();
    clocks();
    zones();
    written();
    read();
}
