/* rust-run-needs: newer std */
/* rust-run-edition: 2021 */
/* Forms that few programs have: each is the smallest use of it. */
#![feature(const_block_items, iter_macro, yield_expr, const_closures, const_trait_impl)]
#![feature(final_associated_functions, trait_alias, cfg_target_compact)]
#![allow(unused_must_use, unreachable_code, dead_code)]
use std::iter::iter;
use std::panic::{catch_unwind, panic_any, set_hook};

const { assert!(size_of::<u16>() == 2) }
const LIMIT: fn(i32) -> i32 = const |n| n + 40;

trait Shape {
    #![allow(dead_code)]
    fn sides(&self) -> i32;
    final fn corners(&self) -> i32 { self.sides() * 10 }
    final fn twice<T: Copy>(&self, value: T) -> (T, T) { (value, value) }
}
struct Square;
impl Shape for Square { fn sides(&self) -> i32 { 4 } }
trait Whole = where Self: Copy + Into<i64>;
fn whole<T: Whole>(value: T) -> i64 { value.into() + 1 }

struct Loud(i32);
impl Drop for Loud {
    fn drop(&mut self) {
        println!("drop {}", self.0);
        if self.0 == 2 { panic_any(self.0) }
    }
}
struct Pair { first: i32, second: i32 }
struct Unit;
mod m { pub const LOW: u8 = 3; pub struct S; impl S { pub const HIGH: u8 = 9; } }

fn within(value: u8) -> bool { matches!(value, m::LOW..=<m::S>::HIGH) }
fn leaves(value: Option<i32>) -> i32 { match (return 5) { 1 => value.unwrap(), _ => 2 } }
#[cfg(target(pointer_width = "64", endian = "little"))]
fn system() -> &'static str { "wide" }

fn main() {
    println!("{}", LIMIT(2));
    let shape: &dyn Shape = &Square;
    println!("{} {:?}", shape.corners(), shape.twice('a'));
    println!("{} {} {}", whole(3i32), within(3), within(10));
    println!("{} {}", leaves(None), system());
    let squares = iter! { |to: i32| for n in 0..to { yield n * n; } };
    println!("{:?}", squares(5).collect::<Vec<_>>());
    let mut order = vec![];
    { order.push("left"); Pair { first: 1, second: 2 } }.first += { order.push("right"); 1 };
    println!("{order:?}");
    Pair { first: 1, second: 2 }.first = 3;
    Unit = Unit;
    set_hook(Box::new(|_| ()));
    /* (the variable goes too if a temporary's destructor panics) */
    println!("{}", catch_unwind(|| { let (_x, _) = (Loud(1), Loud(2)); }).is_err());
    println!("{}", catch_unwind(|| { let [_x, ..] = [Loud(1), Loud(2), Loud(3)]; }).is_err());
}
