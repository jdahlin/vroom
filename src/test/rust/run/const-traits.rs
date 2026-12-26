/* rust-run-needs: newer std */
/* reference.const-eval: traits whose functions constants call */
#![feature(const_trait_impl, const_closures, const_destruct, const_cmp)]
#![feature(const_default, derive_const)]
#![allow(incomplete_features)]
use std::marker::Destruct;

const trait Area {
    fn sides(&self) -> u32;
    fn area(&self) -> u32 {
        self.sides() * self.sides()
    }
}
const trait Named: [const] Area {
    const NAME: &'static str;
    fn length(&self) -> usize {
        Self::NAME.len() + self.area() as usize
    }
}

#[derive_const(Default, PartialEq)]
struct Square(u32);
impl const Area for Square {
    fn sides(&self) -> u32 { self.0 }
}
impl const Named for Square {
    const NAME: &'static str = "square";
}

/* const where its argument is */
struct Twice<T>(T);
impl<T: [const] Area> const Area for Twice<T> {
    fn sides(&self) -> u32 { self.0.sides() * 2 }
}

struct AtRun(u32);
impl Area for AtRun {
    fn sides(&self) -> u32 {
        println!("sides of {}", self.0);
        self.0
    }
}

const fn total<T: [const] Area, const N: usize>(all: &[T; N]) -> u32 {
    let mut sum = 0;
    let mut at = 0;
    while at < N {
        sum += all[at].area();
        at += 1;
    }
    sum
}
const fn give<T: [const] Destruct + Copy, F: [const] FnOnce(T) -> u32 + [const] Destruct>(
    t: T,
    f: F,
) -> u32 {
    f(t) + 1
}
const fn is_none<T: [const] PartialEq + [const] Default + [const] Destruct>(t: &T) -> bool {
    *t == T::default()
}
fn always<T: const Area>() -> bool {
    size_of::<T>() == 4
}

struct Count(u32);
impl const Drop for Count {
    fn drop(&mut self) {
        self.0 += 1;
    }
}
const fn dropped() -> u32 {
    let c = Count(3);
    let n = c.0;
    drop(c);
    n
}

const AREA: u32 = Square(3).area();
const TWICE: u32 = Twice(Square(3)).area();
const TOTAL: u32 = total(&[Square(1), Square(2), Square(3)]);
const LENGTH: usize = Square(2).length();
const GIVEN: u32 = give(4, const |n: u32| n * 10);
const SAME: (bool, bool) = (is_none(&Square(0)), is_none(&Square(1)));
const DROPPED: u32 = dropped();

fn main() {
    println!("{AREA} {TWICE} {TOTAL} {LENGTH} {GIVEN} {SAME:?} {DROPPED}");
    /* what is no constant may be of what is not const */
    println!("{}", total(&[AtRun(2), AtRun(5)]));
    println!("{}", Twice(AtRun(1)).area());
    println!("{} {}", give(7, |n: u32| { println!("called"); n }), always::<Square>());
}
