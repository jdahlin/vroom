/* types that C has no equivalent of */
#![deny(improper_ctypes, improper_ctypes_definitions)]
use std::marker::PhantomData;

struct Plain(u8);
#[repr(C)]
struct Empty;
#[repr(C)]
struct Good(u8, *const Good, Option<extern "C" fn(u8)>);
#[repr(C)]
struct Holds(u8, Plain);
#[repr(transparent)]
struct Text(&'static str);
#[repr(C)]
struct Nothing(PhantomData<u8>);
enum Three {
    A,
    B,
    C,
}
#[repr(u8)]
enum Numbered {
    A,
    B(u8),
}
trait Named {}
#[repr(C)]
struct Endless<T> {
    next: *const Endless<*const T>,
    value: *const T,
}

unsafe extern "C" {
    fn plain(p: Plain) -> Plain;
    fn pointers(p: *const Plain, q: &Three, r: *mut (), s: *const Good);
    fn unsized_ones(p: &[u8], q: &str, r: &dyn Named);
    fn values(p: char, q: (u8, u8), r: [u8; 2], s: Empty, t: Holds, u: Text);
    fn phantom(p: Nothing, q: *const PhantomData<u8>);
    fn calls(f: fn(), g: extern "C" fn(char), h: Option<fn()>);
    fn silent(p: Good, q: Option<&u8>, r: Numbered, s: *const [u8; 2], t: i128);
    fn endless(p: &Endless<u8>);
    static TEXT: &'static str;
    static NUMBERS: [u8; 4];
}

extern "C" fn defined(p: &Plain, q: &str) -> Three {
    Three::A
}

type Callback = extern "C" fn(Plain) -> (u8, u8);
struct Table {
    call: Option<extern "C" fn(&str)>,
}
fn takes(f: extern "C" fn(&Plain, [u8; 2])) {}

fn main() {}
