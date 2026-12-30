/*
 * standard.cpp: std's root, where core's and alloc's sources are read: std's
 * own files too, or, without the crates those need, a little text over the
 * other two.
 */
module;

#include <stdlib.h>
#include <string.h>
#include <string_view>

module rust;

import :internal;

extern "C++" {

namespace rust
{

/* std over core's and alloc's files: their modules, and what alloc asks of a
   program */
static constexpr std::string_view names = R"rust(
#[cfg(target_arch = "x86_64")]
pub use core::is_x86_feature_detected;
#[cfg(target_arch = "aarch64")]
pub use core::is_aarch64_feature_detected;
pub use core::{any, arch, array, ascii, cell, char, clone, cmp, convert, default, f32, f64, future, hash,
    hint, i8, i16, i32, i64, i128, intrinsics, isize, iter, marker, mem, num, ops, option, pin, process,
    ptr, result, task, time, u8, u16, u32, u64, u128, usize};
pub use core::{assert_eq, assert_matches, assert_ne, debug_assert_matches, dbg, debug_assert, debug_assert_eq, debug_assert_ne, eprint, eprintln,
    matches, panic, print, println, todo, unimplemented, unreachable, write, writeln};
pub use ::alloc::{borrow, boxed, collections, fmt, format, rc, slice, str, string, vec};
pub mod sync { pub use core::sync::*; pub use ::alloc::sync::*; }
pub mod prelude {
    pub use core::prelude::v1::*;
    pub use core::convert::{TryFrom, TryInto};
    pub use core::iter::FromIterator;
    pub use ::alloc::borrow::ToOwned;
    pub use ::alloc::boxed::Box;
    pub use ::alloc::string::{String, ToString};
    pub use ::alloc::vec::Vec;
}
pub mod alloc { pub use core::alloc::*; pub use ::alloc::alloc::*; }

)rust";

/* what 1.49's alloc asks for */
static constexpr std::string_view allocation = R"rust(
extern "C" {
    fn malloc(size: usize) -> *mut u8;
    fn calloc(count: usize, size: usize) -> *mut u8;
    fn realloc(old: *mut u8, size: usize) -> *mut u8;
    fn aligned_alloc(align: usize, size: usize) -> *mut u8;
    fn free(old: *mut u8);
}
const MALLOC_ALIGN: usize = 16;
unsafe fn __rust_alloc(size: usize, align: usize) -> *mut u8 {
    if align <= MALLOC_ALIGN { return malloc(size); }
    aligned_alloc(align, (size + align - 1) / align * align)
}
unsafe fn __rust_alloc_zeroed(size: usize, align: usize) -> *mut u8 {
    if align <= MALLOC_ALIGN { return calloc(size, 1); }
    let made = __rust_alloc(size, align);
    if !made.is_null() { core::ptr::write_bytes(made, 0, size); }
    made
}
unsafe fn __rust_dealloc(old: *mut u8, size: usize, align: usize) { free(old) }
unsafe fn __rust_realloc(old: *mut u8, old_size: usize, align: usize, size: usize) -> *mut u8 {
    if align <= MALLOC_ALIGN { return realloc(old, size); }
    let made = __rust_alloc(size, align);
    if !made.is_null() {
        core::ptr::copy_nonoverlapping(old, made, core::cmp::min(old_size, size));
        free(old);
    }
    made
}
unsafe fn __rust_alloc_error_handler(size: usize, align: usize) -> ! {
    panic!("memory allocation of {} bytes failed", size)
}
)rust";

/* what 1.101's asks for */
static constexpr std::string_view newer_allocation = R"rust(
use core::ptr::{Alignment, NonNull};
extern "C" {
    fn malloc(size: usize) -> *mut u8;
    fn calloc(count: usize, size: usize) -> *mut u8;
    fn realloc(old: *mut u8, size: usize) -> *mut u8;
    fn aligned_alloc(align: usize, size: usize) -> *mut u8;
    fn free(old: *mut u8);
}
const MALLOC_ALIGN: usize = 16;
unsafe fn __rust_alloc(size: usize, align: Alignment) -> *mut u8 {
    let align = align.as_usize();
    if align <= MALLOC_ALIGN { return malloc(size); }
    aligned_alloc(align, (size + align - 1) / align * align)
}
unsafe fn __rust_alloc_zeroed(size: usize, align: Alignment) -> *mut u8 {
    if align.as_usize() <= MALLOC_ALIGN { return calloc(size, 1); }
    let made = __rust_alloc(size, align);
    if !made.is_null() { core::ptr::write_bytes(made, 0, size); }
    made
}
unsafe fn __rust_dealloc(old: NonNull<u8>, _size: usize, _align: Alignment) { free(old.as_ptr()) }
unsafe fn __rust_realloc(old: NonNull<u8>, old_size: usize, align: Alignment, size: usize) -> *mut u8 {
    if align.as_usize() <= MALLOC_ALIGN { return realloc(old.as_ptr(), size); }
    let made = __rust_alloc(size, align);
    if !made.is_null() {
        core::ptr::copy_nonoverlapping(old.as_ptr(), made, core::cmp::min(old_size, size));
        free(old.as_ptr());
    }
    made
}
unsafe fn __rust_no_alloc_shim_is_unstable_v2() {}
unsafe fn __rust_alloc_error_handler(size: usize, _align: usize) -> ! {
    panic!("memory allocation of {} bytes failed", size)
}
)rust";

/* ... and what a panic calls */
static constexpr std::string_view newer_panic = R"rust(
extern "C" {
    fn write(file: i32, from: *const u8, count: usize) -> isize;
    fn exit(status: i32) -> !;
}
struct __Errors;
impl core::fmt::Write for __Errors {
    fn write_str(&mut self, s: &str) -> core::fmt::Result {
        unsafe { write(2, s.as_ptr(), s.len()); }
        Ok(())
    }
}
unsafe fn __run_test(_: &'static str, call: fn(fn()) -> i32, function: fn()) -> i32 { call(function) }
unsafe fn panic_impl(info: &core::panic::PanicInfo<'_>) -> ! {
    let _ = core::fmt::write(&mut __Errors, core::format_args!("thread 'main' panicked at {}:\n{}\n",
        info.location().unwrap(), info.message()));
    unsafe { exit(101) }
}
)rust";

/* what std prints with, and its panic!, which is core's */
static constexpr std::string_view macros = R"rust(
/* (`use core::panic` would take the module too) */
#[macro_export]
macro_rules! panic { ($($arg:tt)*) => (::core::panic!($($arg)*)); }
#[macro_export]
macro_rules! print { ($($arg:tt)*) => ({ $crate::io::_print($crate::format_args!($($arg)*)); }); }
#[macro_export]
macro_rules! println {
    () => ($crate::print!("\n"));
    ($($arg:tt)*) => ({ $crate::io::_print($crate::format_args_nl!($($arg)*)); })
}
#[macro_export]
macro_rules! eprint { ($($arg:tt)*) => ({ $crate::io::_eprint($crate::format_args!($($arg)*)); }); }
#[macro_export]
macro_rules! eprintln {
    () => ($crate::eprint!("\n"));
    ($($arg:tt)*) => ({ $crate::io::_eprint($crate::format_args_nl!($($arg)*)); })
}
#[macro_export]
macro_rules! dbg {
    () => { $crate::eprintln!("[{}:{}:{}]", $crate::file!(), $crate::line!(), $crate::column!()) };
    ($val:expr $(,)?) => {
        match $val {
            tmp => {
                $crate::eprintln!("[{}:{}:{}] {} = {:#?}", $crate::file!(), $crate::line!(), $crate::column!(),
                    $crate::stringify!($val), &tmp);
                tmp
            }
        }
    };
    ($($val:expr),+ $(,)?) => { ($($crate::dbg!($val)),+,) };
}
)rust";

/* std's own files (find_library), as its lib.rs lists them.  Not from there:
   the macros over a panic, the names in a backtrace, and detect */
static constexpr std::string_view full = R"rust(
pub use ::alloc::{borrow, boxed, fmt, format, rc, slice, str, string, vec};
#[cfg(target_arch = "x86_64")]
pub use core::is_x86_feature_detected;
#[cfg(target_arch = "aarch64")]
pub use core::is_aarch64_feature_detected;
pub use core::{any, arch, array, cell, char, clone, cmp, convert, default, hash, hint, i8, i16, i32, i64, i128,
    intrinsics, isize, iter, marker, mem, ops, option, pin, ptr, raw, result, u8, u16, u32, u64, u128, usize};
pub use core::{assert_eq, assert_matches, assert_ne, debug_assert, debug_assert_eq, debug_assert_matches,
    debug_assert_ne, matches, todo, unimplemented, unreachable, write, writeln};
)rust";

static constexpr std::string_view full_modules = R"rust(
pub mod prelude;
/* (what every module sees: the 2021 edition's) */
mod __prelude {
    pub use crate::prelude::v1::*;
    pub use crate::convert::{TryFrom, TryInto};
    pub use crate::iter::FromIterator;
}
pub mod f32;
pub mod f64;
#[macro_use]
pub mod thread;
pub mod ascii;
pub mod collections;
pub mod env;
pub mod error;
pub mod ffi;
pub mod fs;
pub mod io;
pub mod net;
pub mod num;
pub mod os;
pub mod path;
pub mod process;
pub mod sync;
pub mod time;
pub mod lazy;
pub mod task { pub use core::task::*; pub use ::alloc::task::*; }
pub mod future;
#[macro_use]
mod sys_common;
mod sys;
pub mod alloc;
use crate::alloc::__default_lib_allocator as allocator;
unsafe fn __rust_alloc(size: usize, align: usize) -> *mut u8 { allocator::__rdl_alloc(size, align) }
unsafe fn __rust_alloc_zeroed(size: usize, align: usize) -> *mut u8 { allocator::__rdl_alloc_zeroed(size, align) }
unsafe fn __rust_dealloc(old: *mut u8, size: usize, align: usize) { allocator::__rdl_dealloc(old, size, align) }
unsafe fn __rust_realloc(old: *mut u8, old_size: usize, align: usize, size: usize) -> *mut u8 {
    allocator::__rdl_realloc(old, old_size, align, size)
}
unsafe fn __rust_alloc_error_handler(size: usize, align: usize) -> ! {
    crate::alloc::rust_oom(crate::alloc::Layout::from_size_align_unchecked(size, align))
}
mod memchr;
mod backtrace { pub struct Backtrace { _private: () } }
pub mod panic;
mod panicking {
    use crate::any::Any;
    pub fn panicking() -> bool { false }
    pub unsafe fn r#try<R, F: FnOnce() -> R>(f: F) -> Result<R, Box<dyn Any + Send>> { Ok(f()) }
    /* (panic!(a), before 2021: core does not know String) */
    pub fn text_of(value: &dyn Any) -> Option<&str> {
        match value.downcast_ref::<String>() { Some(text) => Some(text.as_str()), None => None }
    }
    pub fn rust_panic_without_hook(_: Box<dyn Any + Send>) -> ! { crate::process::exit(101) }
}
extern "C" fn at_end() { crate::sys_common::cleanup(); }
fn __start<T: crate::process::Termination + 'static>(main: fn() -> T, argc: isize, argv: *const *const u8) -> isize {
    crate::sys::init();
    unsafe {
        crate::sys_common::thread_info::set(None, crate::thread::Thread::new(Some("main".to_owned())));
        crate::sys::args::init(argc, argv);
        /* (a panic ends the process, and what is printed is still seen) */
        libc::atexit(at_end);
        core::__library::__TEXT_OF = Some(panicking::text_of);
    }
    let code = main().report();
    crate::sys_common::cleanup();
    code as isize
}
/* (--test) */
fn __call_test<T: crate::process::Termination + 'static>(function: fn() -> T) -> i32 { function().report() }
)rust";

/* ... those of 1.101 */
static constexpr std::string_view newer_full = R"rust(
use ::alloc as alloc_crate;
pub use alloc_crate::{borrow, boxed, fmt, format, rc, slice, str, string, vec};
#[cfg(target_arch = "x86_64")]
pub use core::is_x86_feature_detected;
#[cfg(target_arch = "aarch64")]
pub use core::is_aarch64_feature_detected;
pub use core::{any, array, async_iter, cell, char, clone, cmp, convert, default, field, future, hint, i8, i16, i32,
    i64, i128, intrinsics, isize, iter, marker, mem, ops, option, pin, ptr, range, result, u8, u16, u32, u64,
    u128, usize, primitive, unsafe_binder, from};
pub use core::{assert_eq, assert_ne, assert_matches, debug_assert, debug_assert_eq, debug_assert_ne,
    debug_assert_matches, matches, todo, unimplemented, unreachable, write, writeln};
)rust";
static constexpr std::string_view newer_full_modules = R"rust(
#[macro_use]
pub mod rt;
pub mod prelude;
/* (what every module sees: the 2024 edition's) */
mod __prelude { pub use crate::prelude::rust_2024::*; }
#[path = "num/f16.rs"]
pub mod f16;
#[path = "num/f32.rs"]
pub mod f32;
#[path = "num/f64.rs"]
pub mod f64;
#[path = "num/f128.rs"]
pub mod f128;
#[macro_use]
pub mod thread;
pub mod ascii;
pub mod backtrace;
pub mod byte_str;
pub mod collections;
pub mod env;
pub mod error;
pub mod ffi;
pub mod fs;
pub mod hash;
pub mod io;
pub mod net;
pub mod num;
pub mod os;
pub mod panic;
pub mod pat;
pub mod path;
pub mod process;
pub mod random;
pub mod sync;
pub mod time;
pub mod task { pub use core::task::*; pub use ::alloc::task::*; }
pub use core::arch;
mod sys;
pub mod alloc;
/* the calls' addresses, and the functions they are in, from the program's own
   symbols.  A line would take a reader of debug information, which every program
   would have in it */
mod backtrace_rs {
    use crate::ffi::c_void;
    use crate::fmt::{self, Formatter};
    #[derive(Copy, Clone, Debug, Eq, PartialEq)]
    pub enum PrintFmt { Short, Full }
    #[derive(Debug)]
    pub enum BytesOrWideString<'a> { Bytes(&'a [u8]), Wide(&'a [u16]) }
    #[derive(Clone, Debug)]
    pub struct Frame { ip: *mut c_void, symbol_address: *mut c_void }
    unsafe impl Send for Frame {}
    unsafe impl Sync for Frame {}
    impl Frame {
        pub fn ip(&self) -> *mut c_void { self.ip }
        pub fn symbol_address(&self) -> *mut c_void { self.symbol_address }
    }
    pub struct SymbolName<'a>(&'a [u8]);
    impl<'a> SymbolName<'a> {
        pub fn new(bytes: &'a [u8]) -> SymbolName<'a> { SymbolName(bytes) }
        pub fn as_str(&self) -> Option<&'a str> { crate::str::from_utf8(self.0).ok() }
        pub fn as_bytes(&self) -> &'a [u8] { self.0 }
    }
    impl fmt::Display for SymbolName<'_> {
        fn fmt(&self, f: &mut Formatter<'_>) -> fmt::Result {
            let text = self.as_str().unwrap_or("<unknown>");
            let Some(path) = text.strip_prefix("_R") else { return f.write_str(text) };
            let mut read = Path { rest: path.as_bytes(), out: f, is_quiet: false };
            if read.path(true).is_none() { read.out.write_str("?")?; }
            Ok(())
        }
    }
    /* a symbol of rustc's v0 scheme, without back references as this compiler
       writes it (rustc-book.symbol-mangling.v0) */
    struct Path<'a, 'f, 'b> { rest: &'a [u8], out: &'f mut Formatter<'b>, is_quiet: bool }
    impl Path<'_, '_, '_> {
        fn next(&mut self) -> Option<u8> {
            let (first, rest) = self.rest.split_first()?;
            self.rest = rest;
            Some(*first)
        }
        fn take(&mut self, c: u8) -> bool {
            let is_there = self.rest.first() == Some(&c);
            if is_there { self.rest = &self.rest[1..]; }
            is_there
        }
        fn write(&mut self, text: &str) {
            if !self.is_quiet { let _ = self.out.write_str(text); }
        }
        /* s, and in base 62 one less than the number */
        fn number(&mut self) -> Option<usize> {
            if !self.take(b's') { return Some(0); }
            let mut made = 0;
            let mut is_long = 0;
            loop {
                let digit = match self.next()? {
                    b'_' => return Some(made + is_long + 1),
                    c @ b'0'..=b'9' => c - b'0',
                    c @ b'a'..=b'z' => c - b'a' + 10,
                    c => c - b'A' + 36,
                };
                made = made * 62 + digit as usize;
                is_long = 1;
            }
        }
        fn name(&mut self) -> Option<&str> {
            let mut size = 0;
            while let Some(digit @ b'0'..=b'9') = self.rest.first() {
                size = size * 10 + (digit - b'0') as usize;
                self.rest = &self.rest[1..];
            }
            self.take(b'_');
            let (name, rest) = self.rest.split_at_checked(size)?;
            self.rest = rest;
            crate::str::from_utf8(name).ok()
        }
        fn named(&mut self) -> Option<()> {
            let is_quiet = self.is_quiet;
            let name = self.name()?;
            if !is_quiet { let _ = self.out.write_str(name); }
            Some(())
        }
        fn list(&mut self) -> Option<usize> {
            let mut count = 0;
            while !self.take(b'E') {
                if count > 0 { self.write(", "); }
                self.kind()?;
                count += 1;
            }
            Some(count)
        }
        fn path(&mut self, is_value: bool) -> Option<()> {
            let of = self.next()?;
            match of {
                b'C' => { self.number()?; self.named()?; }
                b'N' => {
                    let space = self.next()?;
                    self.path(is_value)?;
                    let number = self.number()?;
                    if space == b'C' {
                        self.name()?;
                        if !self.is_quiet { let _ = write!(self.out, "::{{closure#{number}}}"); }
                    } else {
                        self.write("::");
                        self.named()?;
                    }
                }
                b'M' | b'X' | b'Y' => {
                    if of != b'Y' {
                        let was_quiet = crate::mem::replace(&mut self.is_quiet, true);
                        self.number()?;
                        self.path(false)?;
                        self.is_quiet = was_quiet;
                    }
                    self.write("<");
                    self.kind()?;
                    if of != b'M' { self.write(" as "); self.path(false)?; }
                    self.write(">");
                }
                b'I' => {
                    self.path(is_value)?;
                    self.write(if is_value { "::<" } else { "<" });
                    self.list()?;
                    self.write(">");
                }
                _ => return None,
            }
            Some(())
        }
        fn kind(&mut self) -> Option<()> {
            const NAMES: [(u8, &str); 23] = [(b'a', "i8"), (b'b', "bool"), (b'c', "char"), (b'd', "f64"), (b'e', "str"),
                (b'f', "f32"), (b'h', "u8"), (b'i', "isize"), (b'j', "usize"), (b'l', "i32"), (b'm', "u32"),
                (b'n', "i128"), (b'o', "u128"), (b's', "i16"), (b't', "u16"), (b'u', "()"), (b'v', "..."),
                (b'x', "i64"), (b'y', "u64"), (b'z', "!"), (b'p', "_"), (b'P', "*const "), (b'O', "*mut ")];
            let first = *self.rest.first()?;
            if let Some((_, name)) = NAMES.iter().find(|row| row.0 == first) {
                self.next();
                self.write(name);
                if first == b'P' || first == b'O' { self.kind()?; }
                return Some(());
            }
            match first {
                b'R' | b'Q' => {
                    self.next();
                    self.write(if first == b'Q' { "&mut " } else { "&" });
                    self.kind()?;
                }
                b'A' | b'S' => {
                    self.next();
                    self.write("[");
                    self.kind()?;
                    if first == b'A' { self.write("; "); self.constant()?; }
                    self.write("]");
                }
                b'T' => {
                    self.next();
                    self.write("(");
                    if self.list()? == 1 { self.write(","); }
                    self.write(")");
                }
                b'K' => { self.next(); self.constant()?; }
                b'F' => {
                    self.next();
                    if self.take(b'U') { self.write("unsafe "); }
                    if self.take(b'K') {
                        let is_c = self.take(b'C');
                        if !is_c { self.name()?; }
                        self.write(if is_c { "extern \"C\" " } else { "extern \"C-unwind\" " });
                    }
                    self.write("fn(");
                    self.list()?;
                    self.write(")");
                    if !self.take(b'u') { self.write(" -> "); self.kind()?; }
                }
                b'D' => {
                    self.next();
                    self.write("dyn ");
                    if self.take(b'E') { return self.take(b'L').then_some(()).filter(|_| self.take(b'_')); }
                    self.path(false)?;
                    let mut count = 0;
                    while self.take(b'p') {
                        self.write(if count > 0 { ", " } else { "<" });
                        self.named()?;
                        self.write(" = ");
                        self.kind()?;
                        count += 1;
                    }
                    if count > 0 { self.write(">"); }
                    self.take(b'E');
                    self.take(b'L');
                    self.take(b'_');
                }
                _ => self.path(false)?,
            }
            Some(())
        }
        fn constant(&mut self) -> Option<()> {
            let of = self.next()?;
            if of == b'p' { self.write("_"); return Some(()); }
            if self.take(b'n') { self.write("-"); }
            let mut value = 0u64;
            loop {
                let c = self.next()?;
                if c == b'_' { break; }
                value = value << 4 | (c as char).to_digit(16)? as u64;
            }
            if self.is_quiet { return Some(()); }
            let _ = match of {
                b'b' => write!(self.out, "{}", value != 0),
                b'c' => write!(self.out, "{:?}", char::from_u32(value as u32)?),
                _ => write!(self.out, "{value}"),
            };
            Some(())
        }
    }
    impl fmt::Debug for SymbolName<'_> {
        fn fmt(&self, f: &mut Formatter<'_>) -> fmt::Result { fmt::Display::fmt(self, f) }
    }
    pub struct Symbol<'a>(&'a [u8]);
    impl Symbol<'_> {
        pub fn name(&self) -> Option<SymbolName<'_>> { Some(SymbolName(self.0)) }
        pub fn filename_raw(&self) -> Option<BytesOrWideString<'_>> { None }
        pub fn lineno(&self) -> Option<u32> { None }
        pub fn colno(&self) -> Option<u32> { None }
    }
    /* an ELF file's .symtab and .strtab; all addresses in it are `moved` */
    struct Table { symbols: crate::vec::Vec<u8>, names: crate::vec::Vec<u8>, moved: usize }
    static TABLE: crate::sync::OnceLock<Option<Table>> = crate::sync::OnceLock::new();
    const SYMBOL: usize = 24;
    fn number(from: &[u8], at: usize, size: usize) -> Option<usize> {
        let mut made = 0;
        for byte in from.get(at..at + size)?.iter().rev() { made = made << 8 | *byte as usize; }
        Some(made)
    }
    impl Table {
        fn read() -> Option<Table> {
            unsafe extern "C" { fn main(); }
            let file = crate::fs::read("/proc/self/exe").ok()?;
            let sections = number(&file, 0x28, 8)?;
            let part = |section: usize| {
                let from = number(&file, section + 0x18, 8)?;
                Some(file.get(from..from + number(&file, section + 0x20, 8)?)?.to_vec())
            };
            for i in 0..number(&file, 0x3c, 2)? {
                let section = sections + 64 * i;
                if number(&file, section + 4, 4)? != 2 { continue; }
                let names = part(sections + 64 * number(&file, section + 0x28, 4)?)?;
                let mut made = Table { symbols: part(section)?, names, moved: 0 };
                let own = (0..made.symbols.len() / SYMBOL).find(|i| made.name(*i) == Some(b"main"))?;
                made.moved = (main as *const () as usize).wrapping_sub(number(&made.symbols, SYMBOL * own + 8, 8)?);
                return Some(made);
            }
            None
        }
        fn name(&self, i: usize) -> Option<&[u8]> {
            let name = self.names.get(number(&self.symbols, SYMBOL * i, 4)?..)?;
            Some(&name[..name.iter().position(|c| *c == 0)?])
        }
        /* the function that address is in */
        fn find(&self, address: usize) -> Option<&[u8]> {
            for i in 0..self.symbols.len() / SYMBOL {
                let at = SYMBOL * i;
                let from = number(&self.symbols, at + 8, 8)?.wrapping_add(self.moved);
                if self.symbols[at + 4] & 15 == 2 && address.wrapping_sub(from) < number(&self.symbols, at + 16, 8)? {
                    return self.name(i);
                }
            }
            None
        }
    }
    pub unsafe fn resolve_frame_unsynchronized<F: FnMut(&Symbol<'_>)>(frame: &Frame, mut each: F) {
        let Some(table) = TABLE.get_or_init(Table::read) else { return };
        /* (it returns behind the call) */
        if let Some(name) = table.find(frame.ip.addr().wrapping_sub(1)) { each(&Symbol(name)); }
    }
    pub unsafe fn trace_unsynchronized<F: FnMut(&Frame) -> bool>(mut each: F) {
        use ::unwind as uw;
        unsafe extern "C" {
            fn _Unwind_Backtrace(
                next: extern "C" fn(*mut uw::_Unwind_Context, *mut c_void) -> uw::_Unwind_Reason_Code,
                each: *mut c_void,
            ) -> uw::_Unwind_Reason_Code;
            fn _Unwind_GetIP(of: *mut uw::_Unwind_Context) -> usize;
            fn _Unwind_FindEnclosingFunction(at: *mut c_void) -> *mut c_void;
        }
        extern "C" fn next(context: *mut uw::_Unwind_Context, each: *mut c_void) -> uw::_Unwind_Reason_Code {
            unsafe {
                let ip = _Unwind_GetIP(context);
                let frame = Frame {
                    ip: crate::ptr::with_exposed_provenance_mut(ip),
                    symbol_address: _Unwind_FindEnclosingFunction(crate::ptr::with_exposed_provenance_mut(ip)),
                };
                if (*(each as *mut &mut dyn FnMut(&Frame) -> bool))(&frame) { uw::_URC_NO_REASON } else { uw::_URC_FAILURE }
            }
        }
        let mut each: &mut dyn FnMut(&Frame) -> bool = &mut each;
        unsafe { _Unwind_Backtrace(next, &raw mut each as *mut _); }
    }
    pub struct BacktraceFmt<'a, 'b> {
        formatter: &'a mut Formatter<'b>,
        format: PrintFmt,
        count: usize,
    }
    impl<'a, 'b> BacktraceFmt<'a, 'b> {
        pub fn new(formatter: &'a mut Formatter<'b>, format: PrintFmt,
                   _: &'a mut (dyn FnMut(&mut Formatter<'_>, BytesOrWideString<'_>) -> fmt::Result + 'a)) -> Self {
            BacktraceFmt { formatter, format, count: 0 }
        }
        pub fn add_context(&mut self) -> fmt::Result { Ok(()) }
        pub fn finish(&mut self) -> fmt::Result { Ok(()) }
        pub fn formatter(&mut self) -> &mut Formatter<'b> { self.formatter }
        pub fn frame(&mut self) -> BacktraceFrameFmt<'_, 'a, 'b> { BacktraceFrameFmt(self) }
    }
    pub struct BacktraceFrameFmt<'f, 'a, 'b>(&'f mut BacktraceFmt<'a, 'b>);
    impl BacktraceFrameFmt<'_, '_, '_> {
        pub fn symbol(&mut self, frame: &Frame, symbol: &Symbol<'_>) -> fmt::Result {
            self.print_raw(frame.ip(), symbol.name(), None, None)
        }
        pub fn print_raw(&mut self, ip: *mut c_void, name: Option<SymbolName<'_>>,
                         file: Option<BytesOrWideString<'_>>, line: Option<u32>) -> fmt::Result {
            self.print_raw_with_column(ip, name, file, line, None)
        }
        pub fn print_raw_with_column(&mut self, ip: *mut c_void, name: Option<SymbolName<'_>>,
                                     _: Option<BytesOrWideString<'_>>, _: Option<u32>, _: Option<u32>) -> fmt::Result {
            let n = self.0.count;
            self.0.count += 1;
            let name = name.unwrap_or(SymbolName(b"<unknown>"));
            match self.0.format {
                PrintFmt::Short => write!(self.0.formatter, "{n:4}: {name:#}\n"),
                PrintFmt::Full => write!(self.0.formatter, "{n:4}: {ip:18?} - {name}\n"),
            }
        }
    }
}
mod sealed { pub trait Sealed {} }
use crate::alloc::__default_lib_allocator as allocator;
use core::ptr::{Alignment, NonNull};
unsafe fn __rust_alloc(size: usize, align: Alignment) -> *mut u8 { allocator::__rdl_alloc(size, align.as_usize()) }
unsafe fn __rust_alloc_zeroed(size: usize, align: Alignment) -> *mut u8 {
    allocator::__rdl_alloc_zeroed(size, align.as_usize())
}
unsafe fn __rust_dealloc(old: NonNull<u8>, size: usize, align: Alignment) {
    allocator::__rdl_dealloc(old.as_ptr(), size, align.as_usize())
}
unsafe fn __rust_realloc(old: NonNull<u8>, old_size: usize, align: Alignment, size: usize) -> *mut u8 {
    allocator::__rdl_realloc(old.as_ptr(), old_size, align.as_usize(), size)
}
unsafe fn __rust_no_alloc_shim_is_unstable_v2() {}
unsafe fn __rust_alloc_error_handler(size: usize, align: usize) -> ! {
    crate::alloc::rust_oom(crate::alloc::Layout::from_size_align_unchecked(size, align))
}
pub mod panicking;
unsafe fn panic_impl(info: &core::panic::PanicInfo<'_>) -> ! { panicking::panic_handler(info) }
/* (--test: a panic names the thread) */
unsafe fn __run_test(name: &'static str, call: fn(fn()) -> i32, function: fn()) -> i32 {
    let run = thread::Builder::new().name(crate::string::String::from(name)).spawn(move || call(function));
    let status = run.unwrap().join().unwrap_or(101);
    crate::rt::cleanup();
    status
}
/* panic!(a), before 2021 (Parser::expand) */
#[macro_export]
macro_rules! __panic_2015 {
    () => (::core::__library::__panic_text("explicit panic", ::core::__library::__location()));
    ($message:literal $(,)?) => (::core::__library::__panic_text(concat!($message), ::core::__library::__location()));
    ($message:expr $(,)?) => ($crate::panicking::begin_panic($message));
    ($($arg:tt)+) => (::core::__library::__panic(::core::format_args!($($arg)+), ::core::__library::__location()))
}
fn __start<T: crate::process::Termination + 'static>(main: fn() -> T, argc: isize, argv: *const *const u8) -> isize {
    let sigpipe = if cfg!(__on_broken_pipe = "inherit") { 1 }
        else if cfg!(__on_broken_pipe = "error") { 2 }
        else if cfg!(__on_broken_pipe = "kill") { 3 }
        else { 0 };
    crate::rt::lang_start(main, argc, argv, sigpipe)
}
/* (--test) */
fn __call_test<T: crate::process::Termination + 'static>(function: fn() -> T) -> i32 { function().report().to_i32() }
)rust";

/* ... and what they are of a program that has its own (of_allocator,
   of_handlers) */
static constexpr std::string_view of_program = R"rust(
/* those of a program with a #[global_allocator], an A */
use core::alloc::{GlobalAlloc, Layout as __Layout};
extern "rust-intrinsic" { fn __the_allocator<A>() -> &'static A; }
unsafe fn __rust_alloc_by<A: GlobalAlloc>(size: usize, align: Alignment) -> *mut u8 {
    __the_allocator::<A>().alloc(__Layout::from_size_align_unchecked(size, align.as_usize()))
}
unsafe fn __rust_alloc_zeroed_by<A: GlobalAlloc>(size: usize, align: Alignment) -> *mut u8 {
    __the_allocator::<A>().alloc_zeroed(__Layout::from_size_align_unchecked(size, align.as_usize()))
}
unsafe fn __rust_dealloc_by<A: GlobalAlloc>(old: NonNull<u8>, size: usize, align: Alignment) {
    __the_allocator::<A>().dealloc(old.as_ptr(), __Layout::from_size_align_unchecked(size, align.as_usize()))
}
unsafe fn __rust_realloc_by<A: GlobalAlloc>(old: NonNull<u8>, old_size: usize, align: Alignment, size: usize) -> *mut u8 {
    __the_allocator::<A>().realloc(old.as_ptr(), __Layout::from_size_align_unchecked(old_size, align.as_usize()), size)
}
/* ... of a program with an #[alloc_error_handler], an F, or only a #[panic_handler] */
unsafe fn __rust_alloc_error_of<F: Fn(core::alloc::Layout) -> !>(size: usize, align: usize) -> ! {
    core::ptr::read(core::ptr::dangling::<F>())(core::alloc::Layout::from_size_align_unchecked(size, align))
}
unsafe fn __rust_alloc_error_panic(size: usize, _align: usize) -> ! {
    core::panic!("memory allocation of {} bytes failed", size)
}
)rust";

StandardSource standard_source(bool has_files, bool is_newer)
{
    if (has_files && is_newer)
        return {newer_full, macros, newer_full_modules, of_program};
    if (has_files)
        return {full, macros, full_modules, {}};
    if (is_newer)
        return {names, newer_allocation, newer_panic, of_program};
    return {names, allocation, {}, {}};
}

} // namespace rust

} // extern "C++"
