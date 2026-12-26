/* Coroutines: what one yields, is resumed with and ends with, what is kept
   while it stands still, and what is dropped if it never goes on. */
/* rust-run-needs: newer std */
#![feature(coroutines, coroutine_trait, stmt_expr_attributes, discriminant_kind, core_intrinsics)]
#![allow(internal_features)]
use std::ops::{Coroutine, CoroutineState};
use std::panic::{catch_unwind, AssertUnwindSafe};
use std::pin::{pin, Pin};

struct Dropped(&'static str);
impl Drop for Dropped {
    fn drop(&mut self) {
        println!("drop {}", self.0);
    }
}

fn runs() {
    let mut sums = #[coroutine]
    |mut x: i32| {
        let _kept = Dropped("kept");
        for i in 0..3 {
            x += yield i * x;
        }
        let v = vec![x, 1];
        yield v.len() as i32;
        v
    };
    loop {
        match Pin::new(&mut sums).resume(5) {
            CoroutineState::Yielded(v) => println!("yielded {v}"),
            CoroutineState::Complete(v) => {
                println!("ended with {v:?}");
                break;
            }
        }
    }
    println!("{}", std::intrinsics::discriminant_value(&sums));
    std::panic::set_hook(Box::new(|_| {}));
    println!("{}", catch_unwind(AssertUnwindSafe(|| Pin::new(&mut sums).resume(1).is_done())).is_err());
}

trait IsDone {
    fn is_done(&self) -> bool;
}
impl<Y, R> IsDone for CoroutineState<Y, R> {
    fn is_done(&self) -> bool {
        matches!(self, CoroutineState::Complete(_))
    }
}

/* never run, stopped once and stopped twice */
fn left(after: u32) {
    let (first, second) = (Dropped("first"), Dropped("second"));
    let mut c = #[coroutine]
    move || {
        let _a = Dropped("a");
        {
            let _b = Dropped("b");
            yield;
        }
        drop(first);
        let _moved = second;
        yield;
    };
    for _ in 0..after {
        Pin::new(&mut c).resume(());
    }
    println!("left after {after}");
}

/* a borrow of its own variable lives while it stands still */
fn borrows() {
    let mut c = pin!(
        #[coroutine]
        static || {
            let mut a = [1u64, 2, 3];
            let r = &mut a;
            yield r[0];
            r[1] += 40;
            yield r[1];
            a[1] + a[2]
        }
    );
    while let CoroutineState::Yielded(v) = c.as_mut().resume(()) {
        println!("{v}");
    }
}

/* the blocks' variables share memory, and the last one's is needed no more */
fn sizes() {
    let c = #[coroutine]
    || {
        {
            let a = [1u8; 500];
            yield a[0];
            println!("{}", a[499]);
        }
        {
            let b = [2u8; 500];
            yield b[0];
            println!("{}", b[499]);
        }
    };
    println!("{}", std::mem::size_of_val(&c) < 600);
    let mut c = c;
    while let CoroutineState::Yielded(v) = Pin::new(&mut c).resume(()) {
        println!("yielded {v}");
    }
    println!("{}", std::mem::size_of_val(&#[coroutine] || yield));
}

fn main() {
    runs();
    left(0);
    left(1);
    left(2);
    borrows();
    sizes();
}
