/* rust-run-edition: 2021 */
/* rust-run-needs: newer std */
/* rust-run-flags: -Cpanic=abort */
// what a program without std has in its place: a panic's, an allocation's
#![no_std]
#![no_main]
#![feature(lang_items)]
#![feature(alloc_error_handler)]
extern crate alloc;
use core::alloc::{GlobalAlloc, Layout};
use core::fmt::Write;
extern "C" { fn write(f: i32, p: *const u8, n: usize) -> isize; fn exit(n: i32) -> !; fn malloc(n: usize) -> *mut u8; }
struct Out;
impl Write for Out { fn write_str(&mut self, s: &str) -> core::fmt::Result { unsafe { write(1, s.as_ptr(), s.len()); } Ok(()) } }
struct Small;
unsafe impl GlobalAlloc for Small {
    unsafe fn alloc(&self, l: Layout) -> *mut u8 { if l.size() > 1000 { core::ptr::null_mut() } else { malloc(l.size()) } }
    unsafe fn dealloc(&self, _: *mut u8, _: Layout) {}
}
#[global_allocator] static A: Small = Small;
#[alloc_error_handler]
fn oom(l: Layout) -> ! { let _ = writeln!(Out, "no {} bytes", l.size()); let v = [1, 2]; let i = l.size(); let _ = v[i]; loop {} }
#[panic_handler]
fn on_panic(info: &core::panic::PanicInfo) -> ! {
    let at = info.location().unwrap();
    let _ = writeln!(Out, "{} at {}:{}", info.message(), at.line(), at.column());
    unsafe { exit(0) }
}
#[no_mangle]
extern "C" fn main() -> i32 {
    let v = alloc::vec![1u8; 100];
    let _ = writeln!(Out, "{}", v.len());
    let w = alloc::vec![1u8; 2000];
    w.len() as i32
}
#[lang = "eh_personality"]
extern "C" fn personality() {}
