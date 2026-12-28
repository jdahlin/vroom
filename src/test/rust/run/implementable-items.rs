/* #[eii] (feature extern_item_impls): a function or static whose body or value
   another item gives, here or in another crate; and a macro of a module that a
   crate gives on by another name. */
/* rust-run-flags: --extern declared=crates/declared.rs --extern-edition declared=2021 */
#![feature(extern_item_impls)]

extern crate declared;

#[declared::weight]
fn heavier(of: u32) -> u32 {
    of * 10
}

#[declared::text_of]
static WORDS: &'static str = "of the program";

/* with a body of its own, which is used if there is no other */
#[eii(own)]
fn plain() -> u32 {
    1
}

#[eii(replaced)]
fn first() -> u32 {
    1
}

#[replaced]
fn second() -> u32 {
    2
}

/* one function for two */
#[eii]
fn left(a: &u32) -> u32;
#[eii]
fn right(a: &u32) -> u32;
#[left]
#[right]
fn both<'a>(a: &'a u32) -> u32 {
    *a + 5
}

/* a closure that a static holds is not run as its value is made */
static NEVER: fn(u8) -> u8 = |_| panic!("called");

fn main() {
    println!("{} {}", declared::weighed(4), heavier(4));
    let same = &declared::TEXT as *const &str == &WORDS as *const &str;
    println!("{} {}", declared::TEXT, same);
    println!("{} {} {}", plain(), first(), second());
    println!("{} {}", left(&1), right(&2));
    println!("{} {}", declared::doubled(8), declared::lucky!());
    let _ = NEVER;
}
