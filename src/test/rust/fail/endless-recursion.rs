#![deny(unconditional_recursion)]
#![allow(dead_code, unused_variables)]

fn plain() {
    plain();
}
fn on_each_way(b: bool) {
    if b {
        on_each_way(false)
    } else {
        on_each_way(true)
    }
}
fn in_a_condition() -> bool {
    while in_a_condition() {}
    true
}
fn on_one_way(n: u32) {
    if n > 0 {
        on_one_way(n - 1);
    }
}
fn around(b: bool) {
    if b {
        around(b);
    } else {
        loop {}
    }
}

trait Named {
    fn name(&self) -> u32 {
        self.name()
    }
    fn other<T: Named>(&self, x: &T) {
        x.other(x)
    }
}
struct A;
struct B;
impl Named for A {
    fn name(&self) -> u32 {
        Named::name(self)
    }
}
impl Named for B {
    // (another's)
    fn name(&self) -> u32 {
        A.name()
    }
}
impl A {
    fn own(&self) {
        let later = || self.own();
    }
    fn mine(&self) {
        loop {
            self.mine();
        }
    }
}

fn main() {}
