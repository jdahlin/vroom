/* #[requires] and #[ensures], checked: what they see, and that they are on
   every way out of the function. */
/* rust-run-needs: newer std */
/* rust-run-flags: -Zcontract-checks=yes */
#![feature(contracts)]
#![allow(incomplete_features)]
use core::contracts::{ensures, requires};

#[requires(y != 0)]
#[ensures(move |made: &i32| *made * y <= x)]
fn divide(x: i32, y: i32) -> i32 {
    if y == 7 {
        return 1000;
    }
    x / y
}

fn is_seen(made: &Option<u8>) -> bool {
    println!("ends with {made:?}");
    true
}

#[ensures(is_seen)]
fn sum(x: u8, y: u8, z: u8) -> Option<u8> {
    let part = x.checked_add(y)?;
    if z > 100 {
        return None;
    }
    let _in_closure = (|| -> Option<u8> { None? })();
    part.checked_add(z)
}

struct Stack {
    of: Vec<i32>,
}

impl Stack {
    #[requires(let count = self.of.len(); count < 2)]
    #[ensures(move |_: &()| count + 1 == dbg_count(count + 1))]
    fn push(&mut self, value: i32) {
        self.of.push(value);
    }
}

fn dbg_count(n: usize) -> usize {
    println!("now {n}");
    n
}

fn main() {
    println!("{}", divide(9, 2));
    sum(1, 2, 3);
    sum(200, 100, 0);
    sum(1, 1, 101);
    sum(200, 1, 99);
    let mut stack = Stack { of: vec![] };
    stack.push(1);
    stack.push(2);
    /* (a broken one's panic does not unwind) */
    std::panic::set_hook(Box::new(|_| std::process::exit(3)));
    divide(1, 7);
    println!("not reached");
}
