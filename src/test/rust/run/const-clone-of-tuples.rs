/* rust-run-needs: newer std */
/* the language's own Clone of a tuple and a function is const if the parts' is */
#![feature(const_trait_impl, const_clone)]

fn one() -> u8 {
    1
}
const UNIT: () = ().clone();
const PAIR: (u32, i32) = (42, 100).clone();
const NESTED: (u8, (char, bool)) = (1, ('a', true)).clone();
const FUNCTION: fn() -> u8 = (one as fn() -> u8).clone();

fn main() {
    println!("{UNIT:?} {PAIR:?} {NESTED:?} {}", FUNCTION());
}
