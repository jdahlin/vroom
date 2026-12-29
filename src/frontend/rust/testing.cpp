/*
 * testing.cpp: what --test puts in place of `main`, in Rust: a part of the
 * module __library of the core that is there.
 *
 * It is not the crate `test`: a panic ends the process here, so each test runs
 * in a process of its own, and what it prints goes to a file that nobody else
 * sees.  The options are the crate's, as far as they are here, and with them
 * what is printed is (doc/PLAN-rust.md has the differences).  C's functions and slices are all it uses, so that it is the same with
 * the library's files and without them.
 */
module;

#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string_view>

module rust;

import :internal;

extern "C++" {

namespace rust
{

static constexpr std::string_view harness = R"rust(
#[derive(Clone, Copy)]
struct __Test {
    name: &'static str,
    place: &'static str,
    /* what runs a function of its type, and its function: 0 if it succeeds */
    call: fn(fn()) -> i32,
    function: fn(),
    panics: bool,
    expected: &'static str,
    is_ignored: bool,
    reason: &'static str,
    /* its process, and the file of what it prints */
    process: i32,
    file: *mut u8,
    status: i32,
    has_run: bool,
    printed: &'static str,
    is_good: bool,
}
struct __Tests { all: *mut __Test, count: usize, arguments: *const *const u8, argument_count: usize, says_time: bool }
static mut TESTS: __Tests = __Tests { all: 0 as *mut __Test, count: 0, arguments: 0 as *const *const u8, argument_count: 0, says_time: false };

extern "C" {
    fn malloc(size: usize) -> *mut u8;
    fn free(what: *mut u8);
    fn fork() -> i32;
    fn waitpid(process: i32, status: *mut i32, options: i32) -> i32;
    fn tmpfile() -> *mut u8;
    fn fileno(file: *mut u8) -> i32;
    fn dup2(from: i32, to: i32) -> i32;
    fn fclose(file: *mut u8) -> i32;
    fn lseek(file: i32, offset: i64, from: i32) -> i64;
    fn read(file: i32, to: *mut u8, count: usize) -> isize;
    fn sysconf(name: i32) -> i64;
    fn clock_gettime(clock: i32, time: *mut [i64; 2]) -> i32;
    fn getenv(name: *const u8) -> *const u8;
    fn setvbuf(file: *mut u8, buffer: *mut u8, mode: i32, size: usize) -> i32;
}

fn __slice(at: *const u8, length: usize) -> &'static str {
    unsafe { __transmute::<&'static [u8], &'static str>(__make_slice(at, length)) }
}
fn __c_text(at: *const u8) -> &'static str {
    let mut length = 0;
    unsafe { while *at.add(length) != 0 { length += 1; } }
    __slice(at, length)
}
fn __same(a: &[u8], b: &[u8]) -> bool {
    if a.len() != b.len() { return false; }
    let mut i = 0;
    while i < a.len() {
        if a[i] != b[i] { return false; }
        i += 1;
    }
    true
}
/* where b first is in a; a's length: nowhere */
fn __find(a: &[u8], b: &[u8]) -> usize {
    let mut i = 0;
    while i + b.len() <= a.len() {
        if __same(&a[i..i + b.len()], b) { return i; }
        i += 1;
    }
    a.len()
}
fn __has(a: &str, b: &str) -> bool { b.is_empty() || __find(a.as_bytes(), b.as_bytes()) < a.len() }

fn __say(text: &str) {
    let mut done = 0;
    while done < text.len() {
        let wrote = unsafe { write(1, text.as_ptr().add(done), text.len() - done) };
        if wrote <= 0 { return; }
        done += wrote as usize;
    }
}
fn __say_number(mut n: usize) {
    let mut digits = [0u8; 20];
    let mut at = 20;
    loop {
        at -= 1;
        digits[at] = b'0' + (n % 10) as u8;
        n /= 10;
        if n == 0 { break; }
    }
    unsafe { write(1, digits.as_ptr().add(at), 20 - at); }
}
fn __say_count(n: usize, what: &str) {
    __say_number(n);
    __say(what);
    if n != 1 { __say("s"); }
}

/* C's main tells of each test, in the order of their names */
pub fn __tests_begin(count: usize, argument_count: usize, arguments: *const *const u8, says_time: bool) {
    unsafe {
        TESTS.all = malloc((count + 1) * __size_of::<__Test>()) as *mut __Test;
        TESTS.arguments = arguments;
        TESTS.argument_count = argument_count;
        TESTS.says_time = says_time;
    }
}
pub fn __add_test(name: *const u8, name_length: usize, place: *const u8, place_length: usize,
                  call: fn(fn()) -> i32, function: fn(), panics: bool, expected: *const u8, expected_length: usize,
                  is_ignored: bool, reason: *const u8, reason_length: usize) {
    unsafe {
        let made = __Test {
            name: __slice(name, name_length), place: __slice(place, place_length), call, function, panics,
            expected: __slice(expected, expected_length), is_ignored,
            reason: __slice(reason, reason_length), process: 0, file: 0 as *mut u8, status: 0,
            has_run: false, printed: "", is_good: false,
        };
        __write(TESTS.all.add(TESTS.count), made);
        TESTS.count += 1;
    }
}
/* what runs a test that returns nothing (std has one for the others) */
pub fn __call_plain_test(function: fn()) -> i32 { function(); 0 }

struct __Asked {
    has_filter: bool, is_exact: bool, is_list: bool, only_ignored: bool, with_ignored: bool,
    shows: bool, captures: bool, is_quiet: bool, is_json: bool, is_unstable: bool, at_once: usize,
}
fn __argument(i: usize) -> &'static str { unsafe { __c_text(*TESTS.arguments.add(i)) } }
fn __complain(what: &str) { unsafe { write(2, what.as_ptr(), what.len()); } }
fn __refuse(what: &str, argument: &str, after: &str) -> ! {
    __complain(what);
    __complain(argument);
    __complain(after);
    __complain("\n");
    exit(101)
}
/* the option called name, whose value is behind an = or the next argument;
   i goes to its last */
fn __value(i: &mut usize, name: &str) -> Option<&'static str> {
    let argument = __argument(*i);
    if __same(argument.as_bytes(), name.as_bytes()) {
        *i += 1;
        if *i >= unsafe { TESTS.argument_count } { __refuse("error: Argument to option '", __slice(unsafe { name.as_ptr().add(2) }, name.len() - 2), "' missing"); }
        return Some(__argument(*i));
    }
    let n = name.len();
    if argument.len() > n && __same(&argument.as_bytes()[..n], name.as_bytes()) && argument.as_bytes()[n] == b'=' {
        return Some(__slice(unsafe { argument.as_ptr().add(n + 1) }, argument.len() - n - 1));
    }
    None
}
fn __read_options() -> __Asked {
    let mut asked = __Asked {
        has_filter: false, is_exact: false, is_list: false, only_ignored: false, with_ignored: false,
        shows: false, captures: true, is_quiet: false, is_json: false, is_unstable: false, at_once: 0,
    };
    let mut i = 1;
    while i < unsafe { TESTS.argument_count } {
        let argument = __argument(i);
        let is = |name: &str| __same(argument.as_bytes(), name.as_bytes());
        if is("--exact") { asked.is_exact = true; }
        else if is("--list") { asked.is_list = true; }
        else if is("--ignored") { asked.only_ignored = true; }
        else if is("--include-ignored") { asked.with_ignored = true; }
        else if is("--show-output") { asked.shows = true; }
        else if is("--nocapture") || is("--no-capture") { asked.captures = false; }
        else if is("--quiet") || is("-q") { asked.is_quiet = true; }
        else if let Some(_) = __value(&mut i, "--skip") {}
        else if let Some(number) = __value(&mut i, "--test-threads") {
            for digit in number.as_bytes() {
                if *digit < b'0' || *digit > b'9' || asked.at_once > 9999 {
                    __refuse("error: argument for --test-threads must be a number > 0: ", number, "");
                }
                asked.at_once = asked.at_once * 10 + (*digit - b'0') as usize;
            }
            if asked.at_once == 0 { __refuse("error: argument for --test-threads must not be 0", "", ""); }
        }
        else if let Some(_) = __value(&mut i, "--color") {}
        else if let Some(name) = __value(&mut i, "--format") {
            let is = |other: &str| __same(name.as_bytes(), other.as_bytes());
            asked.is_quiet = is("terse");
            asked.is_json = is("json");
            if is("junit") { __refuse("error: --format=junit is not supported yet", "", ""); }
            if !is("pretty") && !asked.is_quiet && !asked.is_json {
                __refuse("error: argument for --format must be pretty, terse, json or junit (was ", name, ")");
            }
        }
        else if is("-Zunstable-options") { asked.is_unstable = true; }
        else if is("-Z") { asked.is_unstable = true; i += 1; }
        else if argument.len() > 0 && argument.as_bytes()[0] == b'-' {
            let mut dashes = 1;
            if argument.len() > 1 && argument.as_bytes()[1] == b'-' { dashes = 2; }
            let name = __slice(unsafe { argument.as_ptr().add(dashes) }, argument.len() - dashes);
            __refuse("error: Unrecognized option: '", name, "'");
        }
        else { asked.has_filter = true; }
        i += 1;
    }
    if asked.is_json && !asked.is_unstable {
        __refuse("error: The \"json\" format is only accepted on the nightly compiler with -Z unstable-options", "", "");
    }
    asked
}
/* how many tests run at once, if nothing asks for a number */
fn __at_once() -> usize {
    let given = unsafe { getenv("RUST_TEST_THREADS\0".as_ptr()) };
    if !given.is_null() {
        let mut n = 0;
        for digit in __c_text(given).as_bytes() {
            if *digit < b'0' || *digit > b'9' || n > 9999 { n = 0; break; }
            n = n * 10 + (*digit - b'0') as usize;
        }
        if n == 0 { __refuse("error: RUST_TEST_THREADS is `", __c_text(given), "`, should be a positive integer."); }
        return n;
    }
    /* _SC_NPROCESSORS_ONLN */
    let name = if cfg!(target_os = "macos") { 58 } else { 84 };
    let processors = unsafe { sysconf(name) };
    if processors > 0 { processors as usize } else { 1 }
}
/* in hundredths of a second */
fn __now() -> i64 {
    let mut time = [0i64; 2];
    /* CLOCK_MONOTONIC */
    let clock = if cfg!(target_os = "macos") { 6 } else { 1 };
    unsafe { clock_gettime(clock, &mut time); }
    time[0] * 100 + time[1] / 10_000_000
}
fn __say_time(since: i64) {
    let passed = (__now() - since) as usize;
    __say_number(passed / 100);
    __say(".");
    __say_number(passed / 10 % 10);
    __say_number(passed % 10);
}
/* whether what is asked for, or left out, names the test */
fn __names(test: &__Test, asked: &__Asked, skips: bool) -> bool {
    let mut i = 1;
    while i < unsafe { TESTS.argument_count } {
        let mut text = __argument(i);
        let skipped = __value(&mut i, "--skip");
        let is_skip = skipped.is_some();
        if let Some(name) = skipped { text = name; }
        else if __same(text.as_bytes(), b"-Z") {
            i += 2;
            continue;
        }
        else if __value(&mut i, "--test-threads").is_some() || __value(&mut i, "--color").is_some()
            || __value(&mut i, "--format").is_some()
            || text.len() > 0 && text.as_bytes()[0] == b'-' {
            i += 1;
            continue;
        }
        if is_skip == skips {
            if asked.is_exact {
                if __same(test.name.as_bytes(), text.as_bytes()) { return true; }
            } else if __has(test.name, text) { return true; }
        }
        i += 1;
    }
    false
}
fn __is_asked(test: &__Test, asked: &__Asked) -> bool {
    if asked.only_ignored && !test.is_ignored { return false; }
    (!asked.has_filter || __names(test, asked, false)) && !__names(test, asked, true)
}

fn __start_test(test: &mut __Test) {
    unsafe {
        let file = tmpfile();
        if file.is_null() { __refuse("error: no file for the output of ", test.name, ""); }
        test.file = file;
        test.process = fork();
        if test.process < 0 { __refuse("error: no process for ", test.name, ""); }
        if test.process == 0 {
            dup2(fileno(file), 1);
            dup2(fileno(file), 2);
            /* (_IONBF: what goes to stdout and stderr stays in its order) */
            setvbuf(stdout, 0 as *mut u8, 2, 0);
            exit(__run_test(test.name, test.call, test.function));
        }
    }
}
/* what the test, which has ended, printed: its file is closed, as only so many
   may be open */
fn __output(test: &__Test) -> &'static str {
    unsafe {
        let output = fileno(test.file);
        let size = lseek(output, 0, 2) as usize;
        lseek(output, 0, 0);
        let text = malloc(size + 1);
        let mut done = 0;
        while done < size {
            let got = read(output, text.add(done), size - done);
            if got <= 0 { break; }
            done += got as usize;
        }
        fclose(test.file);
        __slice(text, done)
    }
}
fn __is_at(text: &[u8], at: usize, what: &str) -> bool {
    at + what.len() <= text.len() && __same(&text[at..at + what.len()], what.as_bytes())
}
/* whether text has the line that says where the test panicked at i */
fn __is_heading(text: &[u8], i: usize, name: &str) -> bool {
    let start = "\nthread '";
    if !__is_at(text, i, start) || !__is_at(text, i + start.len(), name) { return false; }
    let mut at = i + start.len() + name.len();
    if !__is_at(text, at, "' ") { return false; }
    at += 2;
    /* (its number, in later versions) */
    if at < text.len() && text[at] == b'(' {
        while at < text.len() && text[at] != b' ' { at += 1; }
        at += 1;
    }
    __is_at(text, at, "panicked at ")
}
/* the message of the panic that ended the test, the last: it is after the line
   that says where */
fn __message(test: &__Test) -> &'static str {
    let output = test.printed;
    let bytes = output.as_bytes();
    let mut at = bytes.len();
    for i in 0..bytes.len() {
        if __is_heading(bytes, i, test.name) { at = i + 1; }
    }
    while at < bytes.len() && bytes[at] != b'\n' { at += 1; }
    if at < bytes.len() { at += 1; }
    let mut length = bytes.len() - at;
    if length > 0 && bytes[at + length - 1] == b'\n' { length -= 1; }
    /* (std says more after it) */
    let mut i = at + length;
    while i > at {
        i -= 1;
        if __is_at(bytes, i, "\nnote: run with `RUST_BACKTRACE") || __is_at(bytes, i, "\nstack backtrace:\n") { length = i - at; }
    }
    __slice(unsafe { output.as_ptr().add(at) }, length)
}
/* the status of a process that ended by a panic */
const PANICKED: i32 = 101 << 8;
fn __succeeded(test: &__Test) -> bool {
    if !test.panics { return test.status == 0; }
    if test.status != PANICKED { return false; }
    test.expected.is_empty() || __has(__message(test), test.expected)
}
fn __show(test: &__Test, is_first: &mut bool) {
    let text = test.printed;
    let has_note = !test.is_good && test.panics && (test.status == 0 || test.status == PANICKED);
    if text.is_empty() && !has_note && test.status & 0x7f == 0 { return; }
    if *is_first { __say("\n"); }
    *is_first = false;
    __say("---- ");
    __say(test.name);
    __say(" stdout ----\n");
    __say(text);
    if has_note && test.status == 0 {
        __say("note: test did not panic as expected at ");
        __say(test.place);
        __say("\n");
    }
    if has_note && test.status == PANICKED {
        __say("note: panic did not contain expected string\n      panic message: \"");
        __say(__message(test));
        __say("\"\n expected substring: \"");
        __say(test.expected);
        __say("\"\n");
    }
    if test.status & 0x7f != 0 {
        __say("note: the test's process was ended by signal ");
        __say_number((test.status & 0x7f) as usize);
        __say("\n");
    }
    if !has_note { __say("\n"); }
}
/* what those that failed, or did not, printed; then their names */
fn __show_all(all: *mut __Test, count: usize, heading: &str, failed: bool) {
    __say(heading);
    let mut is_first = true;
    for i in 0..count {
        let test = unsafe { &*all.add(i) };
        if test.has_run && test.is_good != failed { __show(test, &mut is_first); }
    }
    __say(heading);
    for i in 0..count {
        let test = unsafe { &*all.add(i) };
        if test.has_run && test.is_good != failed { __say("    "); __say(test.name); __say("\n"); }
    }
}
fn __say_name(test: &__Test, runs: bool) {
    __say("test ");
    __say(test.name);
    if runs && test.panics { __say(" - should panic"); }
    __say(" ... ");
}

fn __say_progress(done: usize, count: usize) {
    __say(" ");
    __say_number(done);
    __say("/");
    __say_number(count);
    __say("\n");
}

/* ---- --format=json ---- */

fn __say_escaped(text: &str) {
    let bytes = text.as_bytes();
    let mut done = 0;
    for i in 0..bytes.len() {
        let c = bytes[i];
        if c >= b' ' && c != b'"' && c != b'\\' && c != 0x7f { continue; }
        __say(__slice(unsafe { text.as_ptr().add(done) }, i - done));
        done = i + 1;
        if c == b'"' { __say("\\\""); }
        else if c == b'\\' { __say("\\\\"); }
        else if c == b'\n' { __say("\\n"); }
        else if c == b'\r' { __say("\\r"); }
        else if c == b'\t' { __say("\\t"); }
        else {
            let digits = b"0123456789abcdef";
            let code = [b'\\', b'u', b'0', b'0', digits[(c >> 4) as usize], digits[(c & 15) as usize]];
            __say(__slice(code.as_ptr(), 6));
        }
    }
    __say(__slice(unsafe { text.as_ptr().add(done) }, bytes.len() - done));
}
fn __say_field(name: &str, n: usize) {
    __say(", \"");
    __say(name);
    __say("\": ");
    __say_number(n);
}
/* a test's event, up to what more there is to say of it */
fn __begin_event(name: &str, event: &str) {
    __say("{ \"type\": \"test\", \"name\": \"");
    __say_escaped(name);
    __say("\", \"event\": \"");
    __say(event);
    __say("\"");
}
fn __number_of(text: &[u8]) -> usize {
    let mut n = 0;
    for digit in text { n = n * 10 + (*digit - b'0') as usize; }
    n
}
/* place is FILE:LINE:COLUMN, of the function's name */
fn __say_discovered(test: &__Test) {
    let place = test.place.as_bytes();
    let mut colons = [place.len(); 2];
    let mut end = place.len();
    for n in 0..2 {
        end = colons[n];
        while end > 0 && place[end - 1] != b':' { end -= 1; }
        colons[n] = end - 1;
        if n == 0 { colons[1] = end - 1; }
    }
    let column = __number_of(&place[colons[0] + 1..]);
    let line = __number_of(&place[colons[1] + 1..colons[0]]);
    let name = test.name.as_bytes();
    let mut start = name.len();
    while start > 0 && name[start - 1] != b':' { start -= 1; }
    __say("{ \"type\": \"test\", \"event\": \"discovered\", \"name\": \"");
    __say_escaped(test.name);
    __say("\", \"ignore\": ");
    __say(if test.is_ignored { "true" } else { "false" });
    __say(", \"ignore_message\": \"");
    __say(test.reason);
    __say("\", \"source_path\": \"");
    __say_escaped(__slice(test.place.as_ptr(), colons[1]));
    __say("\"");
    __say_field("start_line", line);
    __say_field("start_col", column);
    __say_field("end_line", line);
    __say_field("end_col", column + name.len() - start);
    __say(" }\n");
}
fn __say_result(test: &__Test, shows: bool) {
    __begin_event(test.name, if test.is_good { "ok" } else { "failed" });
    if (shows || !test.is_good) && !test.printed.is_empty() {
        __say(", \"stdout\": \"");
        __say_escaped(test.printed);
        __say("\"");
    }
    if !test.is_good && test.panics && test.status == 0 {
        __say(", \"message\": \"test did not panic as expected\"");
    }
    __say(" }\n");
}

pub fn __run_tests() {
    let began = __now();
    let asked = __read_options();
    let (all, count) = unsafe { (TESTS.all, TESTS.count) };
    /* those asked for come first */
    let mut n = 0;
    for i in 0..count {
        unsafe {
            if __is_asked(&*all.add(i), &asked) {
                __write(all.add(n), *all.add(i));
                n += 1;
            }
        }
    }
    if asked.is_list && asked.is_json {
        let mut ignored = 0;
        __say("{ \"type\": \"suite\", \"event\": \"discovery\" }\n");
        for i in 0..n {
            let test = unsafe { &*all.add(i) };
            if test.is_ignored { ignored += 1; }
            __say_discovered(test);
        }
        __say("{ \"type\": \"suite\", \"event\": \"completed\"");
        __say_field("tests", n);
        __say_field("benchmarks", 0);
        __say_field("total", n);
        __say_field("ignored", ignored);
        __say(" }\n");
        exit(0)
    }
    if asked.is_list {
        for i in 0..n {
            unsafe { __say((*all.add(i)).name); }
            __say(": test\n");
        }
        if !asked.is_quiet {
            if n > 0 { __say("\n"); }
            __say_count(n, " test");
            __say(", 0 benchmarks\n");
        }
        exit(0)
    }
    let mut at_once = asked.at_once;
    if at_once == 0 { at_once = __at_once(); }
    let runs = |test: &__Test| asked.only_ignored || asked.with_ignored || !test.is_ignored;
    if asked.is_json {
        __say("{ \"type\": \"suite\", \"event\": \"started\"");
        __say_field("test_count", n);
        __say(" }\n");
    } else {
        __say("\nrunning ");
        __say_count(n, " test");
        __say("\n");
    }
    let (mut passed, mut failed, mut ignored) = (0, 0, 0);
    /* the tests before `started` run, or have, and those before i are told of */
    let mut started = 0;
    /* --quiet: how many are told of on this line */
    let mut on_line = 0;
    for i in 0..n {
        while started < n && started < i + at_once {
            let next = unsafe { &mut *all.add(started) };
            if runs(next) { __start_test(next); }
            started += 1;
        }
        let test = unsafe { &mut *all.add(i) };
        if !runs(test) {
            ignored += 1;
            if asked.is_json {
                __begin_event(test.name, "ignored");
                if !test.reason.is_empty() {
                    __say(", \"message\": \"");
                    __say_escaped(test.reason);
                    __say("\"");
                }
                __say(" }\n");
                continue;
            }
            if asked.is_quiet { __say("i"); on_line += 1; continue; }
            __say_name(test, false);
            __say("ignored");
            if !test.reason.is_empty() { __say(", "); __say(test.reason); }
            __say("\n");
            continue;
        }
        if asked.is_json {
            __say("{ \"type\": \"test\", \"event\": \"started\", \"name\": \"");
            __say_escaped(test.name);
            __say("\" }\n");
        }
        let ended = unsafe { waitpid(test.process, &mut test.status, 0) };
        test.has_run = true;
        test.printed = __output(test);
        let is_good = ended == test.process && __succeeded(test);
        test.is_good = is_good;
        if !asked.captures { __say(test.printed); }
        if asked.is_json { __say_result(test, asked.shows); }
        if is_good { passed += 1; } else { failed += 1; }
        if asked.is_json {
        } else if asked.is_quiet && is_good {
            __say(".");
            on_line += 1;
        } else if asked.is_quiet {
            if on_line > 0 { __say_progress(i, n); }
            on_line = 0;
            __say(test.name);
            __say(" --- FAILED\n");
        } else {
            __say_name(test, true);
            __say(if is_good { "ok\n" } else { "FAILED\n" });
        }
        if is_good && !asked.shows {
            unsafe { free(test.printed.as_ptr() as *mut u8); }
            test.printed = "";
        }
    }
    if asked.is_json {
        __say("{ \"type\": \"suite\", \"event\": \"");
        __say(if failed > 0 { "failed" } else { "ok" });
        __say("\"");
        __say_field("passed", passed);
        __say_field("failed", failed);
        __say_field("ignored", ignored);
        __say_field("measured", 0);
        __say_field("filtered_out", count - n);
        __say(", \"exec_time\": ");
        __say_time(began);
        __say(" }\n");
        exit(if failed > 0 { 101 } else { 0 })
    }
    if asked.shows { __show_all(all, n, "\nsuccesses:\n", false); }
    if failed > 0 { __show_all(all, n, "\nfailures:\n", true); }
    __say(if failed > 0 { "\ntest result: FAILED. " } else { "\ntest result: ok. " });
    __say_number(passed);
    __say(" passed; ");
    __say_number(failed);
    __say(" failed; ");
    __say_number(ignored);
    __say(" ignored; 0 measured; ");
    __say_number(count - n);
    __say(" filtered out");
    if unsafe { TESTS.says_time } {
        __say("; finished in ");
        __say_time(began);
        __say("s");
    }
    __say("\n\n");
    exit(if failed > 0 { 101 } else { 0 })
}
)rust";

std::string_view testing_source()
{
    return harness;
}

bool may_be_test(Unit &unit, const Function &f)
{
    if (!f.generics.empty() || !f.parameters.empty()) {
        const char *what = "non-lifetime generic parameters";
        if (f.generics.empty())
            what = "arguments";
        unit.error(f.at, nullptr, "functions used as tests can not have any %s",
                   what);
        return false;
    }
    if (f.is_unsafe)
        unit.error(f.at, nullptr, "unsafe functions cannot be used for tests");
    return !f.is_unsafe;
}

static void append(OwnedArray<char> &out, std::string_view text)
{
    for (const char c : text)
        out.push_back(c);
}

static void append(const Unit &unit, OwnedArray<char> &out, Name name)
{
    append(out,
           {unit.text_of(name), static_cast<size_t>(unit.length_of(name))});
}

static void append_path(const Unit &unit, OwnedArray<char> &out,
                        const Module &m)
{
    if (!m.parent) {
        append(out, "crate");
        return;
    }
    append_path(unit, out, *m.parent);
    append(out, "::");
    append(unit, out, m.name);
}

std::string_view test_main_source(Unit &unit)
{
    if (!unit.is_test || (!unit.test_runner && !unit.test_main))
        return {};
    OwnedArray<char> out;
    append(out, "pub fn __run_cases() { ");
    if (unit.test_runner) {
        const Path &runner = *unit.test_runner;
        for (const PathSegment &s : runner.segments) {
            if (&s != runner.segments.begin() || runner.is_global)
                append(out, "::");
            append(unit, out, s.name);
        }
        append(out, "(&[");
        for (const Unit::TestItem &item : unit.test_items) {
            append(out, "&");
            append_path(unit, out, *item.module);
            append(out, "::");
            append(unit, out, item.name);
            append(out, ", ");
        }
        append(out, "])");
    } else {
        append(out, "::core::__library::__run_tests()");
    }
    append(out, " }\n");
    if (unit.test_main) {
        append(out, "pub fn ");
        append(unit, out, unit.test_main);
        append(out, "() { __run_cases() }\n");
    }
    return {unit.pool.text(out.data(), out.size(), "", 0, ""), out.size()};
}

} // namespace rust

} // extern "C++"
