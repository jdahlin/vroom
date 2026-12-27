/* rust-run-needs: newer std */
/* rust-run-edition: 2021 */
/* What only a nightly rustc has, as its own tests write it: items of `macro`,
   aliases of traits, `super let`, `try` blocks, `do yeet`, a match behind its
   value, `become`, auto traits and the impls that are none, and types of
   another language's. */
#![feature(decl_macro, trait_alias, super_let, try_blocks, yeet_expr, postfix_match)]
#![feature(explicit_tail_calls, auto_traits, negative_impls, extern_types)]
#![feature(associated_type_defaults, const_trait_impl, type_ascription, concat_bytes)]
#![allow(incomplete_features, unused)]
use std::fmt::Debug;
use std::pin::pin;

mod inner {
    pub macro largest($a:expr, $($b:expr),*) {{
        let mut n = $a;
        $(if $b > n { n = $b; })*
        n
    }}
    pub macro answer {
        () => { 42 },
        ($n:expr) => { $n * 2 },
    }
}
use inner::{answer, largest};

trait Shown = Debug + Clone;
trait Into2<T> = Into<T> + Copy;
fn twice<T: Shown>(t: &T) -> String { format!("{:?}{:?}", t.clone(), t) }
fn wide<T: Into2<u64>>(t: T) -> u64 { t.into() + t.into() }

auto trait Plain {}
struct Not;
impl !Plain for Not {}
fn plain<T: Plain>(_: T) -> &'static str { "plain" }

unsafe extern "C" {
    type Opaque;
}
const trait Doubled { fn doubled(self) -> Self; }
impl const Doubled for u8 { fn doubled(self) -> u8 { self * 2 } }
const fn double<T: [const] Doubled>(t: T) -> T { t.doubled() }
const EIGHT: u8 = double(4);

struct Loud(&'static str);
impl Drop for Loud { fn drop(&mut self) { println!("drop {}", self.0); } }

fn parsed(a: &str, b: &str) -> Option<i32> {
    let r: Result<i32, std::num::ParseIntError> = try { a.parse::<i32>()? + b.parse::<i32>()? };
    r.ok()
}
fn yeets(n: i32) -> Result<i32, String> {
    if n > 1 { do yeet "large"; }
    Ok(n)
}
fn even(n: u32) -> bool { if n == 0 { return true; } become odd(n - 1) }
fn odd(n: u32) -> bool { if n == 0 { return false; } become even(n - 1) }

fn main() {
    println!("{} {} {}", largest!(3, 9, 4), answer!(), answer!(4));
    println!("{} {}", twice(&Some(1)), wide(7u8));
    println!("{} {EIGHT}", plain(1));
    let kept = {
        super let l = Loud("kept");
        let short = Loud("short");
        &l
    };
    println!("kept {}", kept.0);
    let pinned = pin!(Loud("pinned"));
    println!("{}", pinned.as_ref().get_ref().0);
    println!("{:?} {:?}", parsed("1", "2"), parsed("1", "x"));
    println!("{:?} {:?}", yeets(1), yeets(2));
    let name = Some(3).match { Some(n) if n > 2 => "large", Some(_) => "small", None => "none" };
    println!("{name} {} {}", even(10), odd(10));
    let p: *const Opaque = std::ptr::null();
    println!("{} {:?}", p.is_null(), concat_bytes!(b"a", [1, 2], b'c'));
}
