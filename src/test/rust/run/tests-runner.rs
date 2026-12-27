/* rust-run-flags: --test */
/* A crate that says itself what runs its tests: what is #[test_case] goes to
   that function, wherever it is, and private or not. */
#![feature(custom_test_frameworks)]
#![test_runner(running::run)]
#![reexport_test_harness_main = "run_all"]

mod running {
    pub trait Check {
        fn check(&self) -> i32;
    }
    pub fn run(all: &[&dyn Check]) {
        println!("{} tests", all.len());
        for one in all {
            println!("{}", one.check());
        }
    }
}

struct Number(i32);
impl running::Check for Number {
    fn check(&self) -> i32 {
        self.0
    }
}
impl<F: Fn() -> i32> running::Check for F {
    fn check(&self) -> i32 {
        self()
    }
}

#[test_case]
const FIRST: Number = Number(1);

mod inner {
    mod deeper {
        #[test_case]
        static SECOND: super::super::Number = super::super::Number(2);
        #[test_case]
        fn third() -> i32 {
            3
        }
    }
}

#[allow(dead_code)]
fn again() {
    run_all();
}

fn main() {
    unreachable!();
}
