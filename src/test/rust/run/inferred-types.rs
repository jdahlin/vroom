/* rust-run-needs: newer std */
/* rust-run-edition: 2024 */
#![feature(impl_trait_in_bindings)]
use std::fmt::{Debug, Display};
use std::future::Future;
use std::pin::pin;
use std::task::{Context, Poll, Waker};

/* types that are known only from what is around them */

fn ready<T>(of: impl Future<Output = T>) -> T {
    let mut of = pin!(of);
    match of.as_mut().poll(&mut Context::from_waker(Waker::noop())) {
        Poll::Ready(value) => value,
        Poll::Pending => panic!("not ready"),
    }
}

/* an async fn's value is coerced to what it is said to give */
async fn boxed(of: u32) -> Box<dyn Debug> {
    if of == 0 {
        return Box::new("none");
    }
    Box::new([of, of])
}
async fn words() -> &'static [&'static str] {
    &["a", "b"]
}
async fn pointer() -> *const u32 {
    const VALUE: &u32 = &22;
    VALUE
}

/* [a, b, c] says how long the array is */
fn made<const N: usize>() -> [usize; N] {
    let mut all = [0; N];
    for (at, of) in all.iter_mut().enumerate() {
        *of = at * N;
    }
    all
}

fn apply<A, B>(of: A, by: impl FnOnce(A) -> B, start: impl Fn() -> A) -> (B, A) {
    (by(of), start())
}

fn main() {
    println!("{:?} {:?}", ready(boxed(0)), ready(boxed(3)));
    println!("{:?}", ready(words()));
    println!("{}", unsafe { *ready(pointer()) });

    let [a, b, c] = made();
    println!("{a} {b} {c}");
    let ([x, y], z) = (made(), 1u8);
    println!("{x} {y} {z}");

    let shown: impl Display + Clone = 40 + 2;
    println!("{shown} {}", shown.clone());
    let from_text: impl Debug = "text".parse::<u8>();
    println!("{from_text:?}");

    println!("{:?}", apply("four", { |text| text.len() }, || "five"));
}
