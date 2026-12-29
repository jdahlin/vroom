/* rust-run-needs: newer std */
/* What is wanted of `&f(..)` is not wanted of f's result, a function that never
   returns may be given where a value is, and branches that all end give a type
   to nothing (reference.type-coercions, reference.expressions.if). */
use std::future::Future;
use std::task::{Context, Poll, Waker};

fn call_it<T>(f: Box<dyn FnOnce() -> T>) -> T {
    f()
}

fn same<T>(value: T) -> T {
    value
}

fn call_another<T, F: FnOnce() -> T>(f: F) -> T {
    f()
}

fn ends() -> ! {
    std::panic::panic_any(7u8)
}

fn unsized_behind_a_reference() {
    let s = "hello".to_owned();
    let u: &str = &call_it(Box::new(move || s));
    let v: &[u8] = &same(vec![1u8, 2, 3]);
    let w = &same("again".to_owned()) as &str;
    println!("{u} {v:?} {w}");
}

fn function_that_ends() {
    let caught = std::panic::catch_unwind(|| {
        let x: i32 = call_another(ends);
        x
    });
    println!("{:?}", caught.unwrap_err().downcast_ref::<u8>());
}

fn branches_that_end(a: bool, x: u8) {
    let closure = || {
        if a { std::panic::panic_any(1u8) } else { std::panic::panic_any(2u8) }
    };
    let caught = std::panic::catch_unwind(closure);
    println!("{:?}", caught.unwrap_err().downcast_ref::<u8>());
    let caught = std::panic::catch_unwind(|| {
        let mut future = Box::pin(async {
            match x {
                0 => std::panic::panic_any(3u8),
                _ => std::panic::panic_any(4u8),
            }
        });
        let mut context = Context::from_waker(Waker::noop());
        let _: Poll<()> = future.as_mut().poll(&mut context);
    });
    println!("{:?}", caught.unwrap_err().downcast_ref::<u8>());
}

fn main() {
    std::panic::set_hook(Box::new(|_| {}));
    unsized_behind_a_reference();
    function_that_ends();
    branches_that_end(true, 0);
    branches_that_end(false, 1);
}
