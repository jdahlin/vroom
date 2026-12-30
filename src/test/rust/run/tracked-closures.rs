/* rust-run-needs: newer std */
/* rust-run-edition: 2024 */
/* A closure, a coroutine and an async function with #[track_caller] are told where the
call is, or what goes on with them, however they are called. */
#![feature(stmt_expr_attributes, closure_track_caller, async_fn_track_caller)]
#![feature(coroutines, coroutine_trait)]
use std::future::Future;
use std::ops::{Coroutine, CoroutineState};
use std::panic::Location;
use std::pin::{Pin, pin};
use std::task::{Context, Poll, Waker};

fn here(of: &Location) -> String {
    if of.file() == file!() {
        format!("{}:{}", of.line(), of.column())
    } else {
        String::from("elsewhere")
    }
}

#[track_caller]
fn place() -> String {
    here(Location::caller())
}

fn shared(f: impl Fn(u32) -> String) -> String {
    f(1)
}

#[track_caller]
fn passed_on(f: impl Fn(u32) -> String) -> String {
    f(1)
}

fn mutably(mut f: impl FnMut(u32) -> String) -> String {
    f(1)
}

fn once(f: impl FnOnce(u32) -> String) -> String {
    f(1)
}

fn through(f: &dyn Fn(u32) -> String) -> String {
    f(1)
}

fn referred(f: &&impl Fn(u32) -> String) -> String {
    f(1)
}

struct Noisy(&'static str);

impl Drop for Noisy {
    fn drop(&mut self) {
        println!("drop {}", self.0);
    }
}

fn closures() {
    let kept = String::from("kept");
    let f = #[track_caller]
    |n: u32| format!("{} {} {}", place(), kept, n);
    println!("{}", f(0));
    println!("{}", shared(&f));
    println!("{}", passed_on(&f));
    println!("{}", mutably(&f));
    println!("{}", once(&f));
    println!("{}", through(&f));
    println!("{}", referred(&&f));
    println!("{}", (&&f)(2));
    println!("{}", once(f));
    let none = #[track_caller]
    |n: u32| format!("{} {}", place(), n);
    println!("{}", none(0));
    println!("{}", shared(none));
    println!("{}", shared(none));
    /* one that is called once drops what it has */
    let noisy = Noisy("once");
    let g = #[track_caller]
    move |n: u32| {
        let own = noisy;
        format!("{} {} {}", place(), own.0, n)
    };
    println!("{}", once(g));
    let mut count = 0;
    let mut h = #[track_caller]
    |large: [u64; 40]| {
        count += large[39];
        format!("{} {}", place(), count)
    };
    println!("{}", h([1; 40]));
    println!("{}", h([2; 40]));
    let boxed: Box<dyn FnOnce(u32) -> String> = Box::new(
        #[track_caller]
        |_| place(),
    );
    println!("{}", boxed(1));
    /* another closure in it is its own */
    let outer = #[track_caller]
    || {
        let inner = || place();
        (inner(), place())
    };
    println!("{:?}", outer());
    println!(
        "{:?}",
        [1u32].map(
            #[track_caller]
            |n| (n, place())
        )
    );
}

#[track_caller]
fn next<C: Coroutine<u32, Yield = String, Return = String>>(of: Pin<&mut C>) -> String {
    match of.resume(3) {
        CoroutineState::Yielded(v) => v,
        CoroutineState::Complete(v) => v + " done",
    }
}

fn through_object(of: Pin<&mut dyn Coroutine<u32, Yield = String, Return = String>>) -> String {
    match of.resume(4) {
        CoroutineState::Yielded(v) => v,
        CoroutineState::Complete(v) => v + " done",
    }
}

fn coroutines() {
    let mut c = pin!(
        #[track_caller]
        #[coroutine]
        |a: u32| {
            let _noisy = Noisy("coroutine");
            let b = yield format!("{} {}", place(), a);
            let c = yield format!("{} {}", place(), b);
            yield format!("{} {}", place(), c);
            place()
        }
    );
    println!("{}", next(c.as_mut()));
    println!("{}", next(c.as_mut()));
    println!("{}", through_object(c.as_mut()));
    println!("{}", next(c.as_mut()));
}

struct Twice(bool);

impl Future for Twice {
    type Output = ();
    fn poll(mut self: Pin<&mut Self>, _: &mut Context<'_>) -> Poll<()> {
        let ready = std::mem::replace(&mut self.0, true);
        if ready {
            Poll::Ready(())
        } else {
            Poll::Pending
        }
    }
}

#[track_caller]
async fn tracked(n: u32) -> String {
    let first = place();
    Twice(false).await;
    format!("{} {} {}", first, place(), n)
}

async fn not_tracked() -> String {
    place()
}

struct Of;

impl Of {
    #[track_caller]
    async fn method(&self) -> String {
        inner().await
    }
}

#[track_caller]
async fn inner() -> String {
    place()
}

async fn all() {
    println!("{}", tracked(5).await);
    println!("{}", not_tracked().await);
    println!("{}", Of.method().await);
    let block = #[track_caller]
    async {
        place()
    };
    println!("{}", block.await);
    let plain = async { place() };
    println!("{}", plain.await);
    let closure = #[track_caller]
    async |n: u32| format!("{} {}", place(), n);
    println!("{}", closure(6).await);
}

fn block_on(f: impl Future<Output = ()>) {
    let mut f = pin!(f);
    let mut c = Context::from_waker(Waker::noop());
    while f.as_mut().poll(&mut c).is_pending() {}
}

fn main() {
    closures();
    coroutines();
    block_on(all());
}
