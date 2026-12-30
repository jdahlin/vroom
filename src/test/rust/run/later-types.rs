/* rust-run-needs: newer std */
/* What a later part decides: the type of match arms of which an earlier one is
   a reference to a reference, of a call that nothing says the type of but that
   it never returns; a format's literals, which are its text; and panics
   through functions of the "C-unwind" convention. */
#![allow(dependency_on_unit_never_type_fallback)]
use std::panic::{catch_unwind, set_hook};

trait Named { fn name() -> &'static str; }
impl Named for ! { fn name() -> &'static str { "never" } }
impl Named for i32 { fn name() -> &'static str { "i32" } }
fn any<T: Named>(f: impl FnOnce() -> T) -> (&'static str, bool) {
    let _ = &f;
    (T::name(), std::mem::size_of_val(&f) == 0)
}
fn pick<'a>(n: u32, a: &'a &'a str, b: &'a String) -> &'a str {
    let text = match n { 0 => a, 1 => b.as_str(), _ => *a };
    text
}
fn slice(whole: bool, a: &[i32; 3], b: &[i32]) -> usize {
    let s = if whole { a } else { b };
    s.len()
}
extern "C-unwind" fn throws(n: i32) -> i32 { if n > 2 { panic!("{n}") } n + 1 }
fn main() {
    set_hook(Box::new(|_| ()));
    println!("{:?}", any(|| panic!()));
    println!("{:?}", any(|| { let _x = 1; loop {} }));
    println!("{:?}", any(|| { if true { return 5; } panic!() }));
    let b = String::from("b");
    println!("{} {} {}", pick(0, &"a", &b), pick(1, &"a", &b), pick(2, &"a", &b));
    println!("{} {}", slice(true, &[1, 2, 3], &[4]), slice(false, &[1, 2, 3], &[4]));
    println!("{:?} {:?}", format_args!("{} {}!{:>3}", 1u8, "two", 3).as_str(), format_args!("{} {}{{}}", 1u8, &"two").as_str());
    println!("{0} {x} {0:?} {1:2$}|{y}", "a", 7, 4, x = 0xff, y = format!("{}", b));
    let f: extern "C-unwind" fn(i32) -> i32 = throws;
    println!("{:?} {:?}", catch_unwind(|| f(1)).ok(), catch_unwind(|| f(3)).unwrap_err().downcast_ref::<String>());
}
