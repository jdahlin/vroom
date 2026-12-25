/* rust-run-needs: std */
// fn pointers with a convention, link_name, repr, byte strings as patterns
use std::mem::{align_of, size_of};
use std::os::raw::{c_char, c_int};
unsafe extern "C" {
    fn strlen(s: *const c_char) -> usize;
    fn qsort(
        base: *mut i32,
        count: usize,
        size: usize,
        by: extern "C" fn(*const i32, *const i32) -> c_int,
    );
    #[link_name = "snprintf"]
    fn print_into(to: *mut c_char, size: usize, format: *const c_char, ...) -> c_int;
}
extern "C" fn down(a: *const i32, b: *const i32) -> c_int {
    unsafe { (*b).cmp(&*a) as c_int }
}
#[repr(C, align(16))]
struct Wide(u8, u32);
#[repr(u8)]
#[derive(Clone, Copy, Debug, PartialEq)]
enum Small {
    A = 3,
    B,
    C = 200,
}
#[repr(i64)]
enum Large {
    A = -1,
}
#[repr(transparent)]
struct Same(f32);
unsafe fn peek(p: *const u8) -> u8 {
    *p
}
fn twice(f: unsafe fn(*const u8) -> u8, p: &[u8]) -> u8 {
    unsafe { f(p.as_ptr()) + f(p.as_ptr().add(1)) }
}
fn id(p: *const u8) -> u8 {
    p as usize as u8 & 0
}
fn text(b: &[u8]) -> &'static str {
    match b {
        b"." => "here",
        b".." => "up",
        [] => "nothing",
        _ => "name",
    }
}
fn main() {
    let mut v = [3, 1, 2, 9];
    unsafe {
        println!("{}", strlen(b"four\0".as_ptr() as *const c_char));
        qsort(v.as_mut_ptr(), v.len(), size_of::<i32>(), down);
    }
    println!("{:?}", v);
    let print: unsafe extern "C" fn(*mut c_char, usize, *const c_char, ...) -> c_int = print_into;
    let mut out = [0u8; 16];
    let n = unsafe {
        print(
            out.as_mut_ptr() as *mut c_char,
            16,
            b"%d-%s\0".as_ptr() as *const _,
            42 as c_int,
            b"x\0".as_ptr(),
        )
    };
    println!("{} {}", n, std::str::from_utf8(&out[..n as usize]).unwrap());
    println!(
        "{} {} {} {}",
        size_of::<Wide>(),
        align_of::<Wide>(),
        size_of::<Small>(),
        size_of::<Large>()
    );
    println!(
        "{:?} {} {} {}",
        Small::B,
        Small::B as u8,
        Small::C as i32,
        Large::A as i64
    );
    println!("{}", size_of::<Same>());
    println!("{} {}", twice(peek, &[4, 5]), twice(id, &[4, 5]));
    for b in [&b"."[..], b"..", b"", b"etc"].iter() {
        print!("{} ", text(b));
    }
    println!();
    println!(
        "{:.4} {:.4} {:.4} {}",
        1f64.exp(),
        2f64.powf(0.5),
        1f32.sin(),
        2f64.powi(10)
    );
}
