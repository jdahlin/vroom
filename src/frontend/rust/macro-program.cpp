/*
 * macro-program.cpp: a crate of procedural macros (--crate-type=proc-macro) is
 * a program: it says which macros it has, and expands the calls that a compiler
 * sends it (macro-server.cpp).  Rust's own crate proc_macro has all that a
 * macro uses; what it asks a compiler for goes through its bridge, whose
 * messages are bytes.
 *
 * All numbers are little-endian.  The program writes a list first: u32 its
 * length, `e`, the crate's edition and a NUL, and for each macro a byte, its
 * name and a NUL: `b` for name!(), `a`
 * for #[name], `d` for #[derive(name)], after which each `h` is an attribute
 * that is that derive's.  A call is u32 which macro, u32 a length and the
 * bridge's input; it is answered by a byte, u32 a length and bytes: 0, a
 * request, whose answer is u32 a length and bytes; or 1, what the call became.
 * In place of a call UINT32_MAX, u32 a length and NAME=VALUE and a NUL each: the
 * variables of the crate whose calls come next, over those that the program was
 * started with.  It has no answer.
 */
module;

#include <array>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string_view>

module rust;

import :internal;

extern "C++" {

namespace rust
{

/* a module of proc_macro::bridge */
static constexpr std::string_view serving = R"rust(
pub mod serving {
    use super::buffer::Buffer;
    use super::client::Client;
    use super::BridgeConfig;
    use std::fs::File;
    use std::io::{Read, Write};
    use std::os::fd::FromRawFd;

    /* kind: list()'s letter for it */
    pub struct Macro {
        pub kind: u8,
        pub name: &'static str,
        pub helpers: &'static [&'static str],
        pub client: Client,
    }

    unsafe extern "C" {
        fn dup(from: i32) -> i32;
        fn dup2(from: i32, to: i32) -> i32;
        fn open(path: *const u8, flags: i32, ...) -> i32;
    }

    fn number(from: &mut File) -> Option<u32> {
        let mut bytes = [0; 4];
        from.read_exact(&mut bytes).ok()?;
        Some(u32::from_le_bytes(bytes))
    }

    fn receive(from: &mut File) -> Option<Buffer> {
        let mut bytes = vec![0; number(from)? as usize];
        from.read_exact(&mut bytes).ok()?;
        Some(Buffer::from(bytes))
    }

    fn send(to: &mut File, kind: Option<u8>, bytes: &[u8]) {
        let mut whole = Vec::with_capacity(bytes.len() + 5);
        whole.extend(kind);
        whole.extend_from_slice(&(bytes.len() as u32).to_le_bytes());
        whole.extend_from_slice(bytes);
        /* (the compiler has gone) */
        if to.write_all(&whole).is_err() { std::process::exit(1) }
    }

    /* before: what the last crate's took the place of */
    fn set_variables(text: &[u8], before: &mut Vec<(String, Option<std::ffi::OsString>)>) {
        for (name, value) in before.drain(..).rev() {
            match value {
                Some(value) => unsafe { std::env::set_var(name, value) },
                None => unsafe { std::env::remove_var(name) },
            }
        }
        for one in text.split(|c| *c == 0) {
            let one = String::from_utf8_lossy(one);
            let Some((name, value)) = one.split_once('=') else { continue };
            before.push((name.to_string(), std::env::var_os(name)));
            unsafe { std::env::set_var(name, value) }
        }
    }

    fn list(edition: &str, macros: &[Macro], allowed: &[&[&str]]) -> Vec<u8> {
        let mut out = Vec::new();
        let mut add = |kind, name: &str| {
            out.push(kind);
            out.extend_from_slice(name.as_bytes());
            out.push(0);
        };
        add(b'e', edition);
        for (one, allowed) in macros.iter().zip(allowed) {
            add(one.kind, one.name);
            for name in one.helpers { add(b'h', name) }
            for name in *allowed { add(b'u', name) }
        }
        out
    }

    pub fn serve(edition: &str, macros: &[Macro], allowed: &[&[&str]]) {
        /* (what a macro prints is not for the compiler) */
        let (mut from, mut to) = unsafe {
            let ends = (File::from_raw_fd(dup(0)), File::from_raw_fd(dup(1)));
            dup2(open(b"/dev/null\0".as_ptr(), 0), 0);
            dup2(2, 1);
            ends
        };
        /* (macro-server.cpp's greeting, and this program's) */
        if from.read_exact(&mut [0; 8]).is_err() || to.write_all(b"macros-2").is_err() { return }
        send(&mut to, None, &list(edition, macros, allowed));
        let mut before = Vec::new();
        while let Some(which) = number(&mut from) {
            let Some(input) = receive(&mut from) else { return };
            if which == u32::MAX {
                set_variables(&input, &mut before);
                continue;
            }
            let run = macros[which as usize].client.run;
            let mut dispatch = |request: Buffer| {
                send(&mut to, Some(0), &request);
                receive(&mut from).unwrap_or_else(|| std::process::exit(1))
            };
            let made = run(BridgeConfig {
                input,
                dispatch: (&mut dispatch).into(),
                force_show_panics: false,
            });
            send(&mut to, Some(1), &made);
        }
    }
}
)rust";

std::string_view macro_serving_source()
{
    return serving;
}

static void write(OwnedArray<char> &out, std::string_view text)
{
    for (const char c : text)
        out.push_back(c);
}

static std::array<char, 4> edition_text(uint32_t edition)
{
    std::array<char, 4> text{};
    for (size_t i = text.size(); i > 0; i--, edition /= 10)
        text[i - 1] = static_cast<char>('0' + edition % 10);
    return text;
}

static void write_name(OwnedArray<char> &out, const Unit &unit, Name name)
{
    write(out, "\"");
    write(out, {unit.text_of(name), static_cast<size_t>(unit.length_of(name))});
    write(out, "\", ");
}

/* a module of the crate: its main */
std::string_view macro_program_source(Unit &unit)
{
    static constexpr auto kinds =
        std::to_array<std::string_view>({"b'b'", "b'a'", "b'd'"});
    OwnedArray<char> out;
    write(out, "extern crate proc_macro as library;\n"
               "use self::library::bridge::{client::Client, serving};\n"
               "pub fn main() { serving::serve(\"");
    const std::array<char, 4> edition = edition_text(unit.root->edition);
    write(out, {edition.data(), edition.size()});
    write(out, "\", &[\n");
    for (const MacroFunction &m : unit.macro_functions) {
        write(out, "serving::Macro { kind: ");
        write(out, kinds[static_cast<size_t>(m.use)]);
        write(out, ", name: ");
        write_name(out, unit, m.name);
        write(out, "helpers: &[");
        for (const Name helper : m.helpers)
            write_name(out, unit, helper);
        write(out, "], client: Client::expand");
        if (m.use == MacroUse::Attribute)
            write(out, "2(super::r#");
        else
            write(out, "1(super::r#");
        write(out, {unit.text_of(m.function->name),
                    static_cast<size_t>(unit.length_of(m.function->name))});
        write(out, ") },\n");
    }
    write(out, "], &[");
    for (const MacroFunction &m : unit.macro_functions) {
        write(out, "&[");
        for (const Name feature : m.allowed)
            write_name(out, unit, feature);
        write(out, "], ");
    }
    write(out, "]) }\n");
    const List<char> text = unit.pool.list(out);
    return {text.items, text.count};
}

} // namespace rust

} // extern "C++"
