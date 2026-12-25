/*
 * standard.cpp: std's root, where core's and alloc's sources are read: std's
 * own files too, or, without the crates those need, a little text over the
 * other two.
 */
#include "unit.h"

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

/* what 1.97's asks for */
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

/* ... those of 1.97 */
static constexpr std::string_view newer_full = R"rust(
use ::alloc as alloc_crate;
pub use alloc_crate::{borrow, boxed, fmt, format, rc, slice, str, string, vec};
#[cfg(target_arch = "x86_64")]
pub use core::is_x86_feature_detected;
#[cfg(target_arch = "aarch64")]
pub use core::is_aarch64_feature_detected;
pub use core::{any, array, async_iter, cell, char, clone, cmp, convert, default, future, hint, i8, i16, i32,
    i64, i128, intrinsics, isize, iter, marker, mem, ops, option, pin, ptr, range, result, u8, u16, u32, u64,
    u128, usize, primitive};
pub use core::{assert_eq, assert_ne, assert_matches, debug_assert, debug_assert_eq, debug_assert_ne,
    debug_assert_matches, matches, todo, unimplemented, unreachable, write, writeln};
)rust";
static constexpr std::string_view newer_full_modules = R"rust(
#[macro_use]
pub mod rt;
pub mod prelude;
/* (what every module sees: the 2024 edition's) */
mod __prelude { pub use crate::prelude::rust_2024::*; }
#[path = "num/f32.rs"]
pub mod f32;
#[path = "num/f64.rs"]
pub mod f64;
#[macro_use]
pub mod thread;
pub mod ascii;
pub mod backtrace;
pub mod bstr;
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
/* the calls' addresses.  What function an address is in takes a reader of
   debug information, which every program would have in it */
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
        fn fmt(&self, f: &mut Formatter<'_>) -> fmt::Result { f.write_str(self.as_str().unwrap_or("<unknown>")) }
    }
    impl fmt::Debug for SymbolName<'_> {
        fn fmt(&self, f: &mut Formatter<'_>) -> fmt::Result { fmt::Display::fmt(self, f) }
    }
    pub enum Symbol {}
    impl Symbol {
        pub fn name(&self) -> Option<SymbolName<'_>> { match *self {} }
        pub fn filename_raw(&self) -> Option<BytesOrWideString<'_>> { match *self {} }
        pub fn lineno(&self) -> Option<u32> { match *self {} }
        pub fn colno(&self) -> Option<u32> { match *self {} }
    }
    pub unsafe fn resolve_frame_unsynchronized<F: FnMut(&Symbol)>(_: &Frame, _: F) {}
    pub unsafe fn trace_unsynchronized<F: FnMut(&Frame) -> bool>(mut each: F) {
        use ::unwind as uw;
        extern "C" fn next(context: *mut uw::_Unwind_Context, each: *mut c_void) -> uw::_Unwind_Reason_Code {
            unsafe {
                let ip = uw::_Unwind_GetIP(context);
                let frame = Frame {
                    ip: crate::ptr::with_exposed_provenance_mut(ip as usize),
                    symbol_address: uw::_Unwind_FindEnclosingFunction(crate::ptr::with_exposed_provenance_mut(ip as usize)) as *mut c_void,
                };
                if (*(each as *mut &mut dyn FnMut(&Frame) -> bool))(&frame) { uw::_URC_NO_REASON } else { uw::_URC_FAILURE }
            }
        }
        let mut each: &mut dyn FnMut(&Frame) -> bool = &mut each;
        unsafe { uw::_Unwind_Backtrace(next, &raw mut each as *mut _); }
    }
    pub struct BacktraceFmt<'a, 'b> {
        formatter: &'a mut Formatter<'b>,
        count: usize,
    }
    impl<'a, 'b> BacktraceFmt<'a, 'b> {
        pub fn new(formatter: &'a mut Formatter<'b>, _: PrintFmt,
                   _: &'a mut (dyn FnMut(&mut Formatter<'_>, BytesOrWideString<'_>) -> fmt::Result + 'a)) -> Self {
            BacktraceFmt { formatter, count: 0 }
        }
        pub fn add_context(&mut self) -> fmt::Result { Ok(()) }
        pub fn finish(&mut self) -> fmt::Result { Ok(()) }
        pub fn formatter(&mut self) -> &mut Formatter<'b> { self.formatter }
        pub fn frame(&mut self) -> BacktraceFrameFmt<'_, 'a, 'b> { BacktraceFrameFmt(self) }
    }
    pub struct BacktraceFrameFmt<'f, 'a, 'b>(&'f mut BacktraceFmt<'a, 'b>);
    impl BacktraceFrameFmt<'_, '_, '_> {
        pub fn symbol(&mut self, _: &Frame, symbol: &Symbol) -> fmt::Result { match *symbol {} }
        pub fn print_raw(&mut self, ip: *mut c_void, name: Option<SymbolName<'_>>,
                         file: Option<BytesOrWideString<'_>>, line: Option<u32>) -> fmt::Result {
            self.print_raw_with_column(ip, name, file, line, None)
        }
        pub fn print_raw_with_column(&mut self, ip: *mut c_void, name: Option<SymbolName<'_>>,
                                     _: Option<BytesOrWideString<'_>>, _: Option<u32>, _: Option<u32>) -> fmt::Result {
            let n = self.0.count;
            self.0.count += 1;
            write!(self.0.formatter, "{n:4}: {ip:?} - {}\n", name.unwrap_or(SymbolName(b"<unknown>")))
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
/* ... those of a program with a #[global_allocator], an A */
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
unsafe fn __rust_no_alloc_shim_is_unstable_v2() {}
unsafe fn __rust_alloc_error_handler(size: usize, align: usize) -> ! {
    crate::alloc::handle_alloc_error(crate::alloc::Layout::from_size_align_unchecked(size, align))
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
    crate::rt::lang_start(main, argc, argv, 0)
}
/* (--test) */
fn __call_test<T: crate::process::Termination + 'static>(function: fn() -> T) -> i32 { function().report().to_i32() }
)rust";

StandardSource standard_source(bool has_files, bool is_newer)
{
    if (has_files && is_newer)
        return {newer_full, macros, newer_full_modules};
    if (has_files)
        return {full, macros, full_modules};
    if (is_newer)
        return {names, newer_allocation, newer_panic};
    return {names, allocation, {}};
}

} // namespace rust
