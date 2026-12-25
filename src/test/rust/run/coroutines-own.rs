/* Coroutines and async functions without the library: what is kept while one
   stands still, in the loops and blocks of it, and what is dropped if it never
   goes on. */
/* rust-run-needs: newer */
/* rust-run-edition: 2024 */
#![feature(coroutines, coroutine_trait, stmt_expr_attributes)]
use std::future::Future;
use std::ops::{Coroutine, CoroutineState};
use std::pin::Pin;
use std::task::{Context, Poll, Waker};

struct Said(&'static str);
impl Drop for Said {
    fn drop(&mut self) {
        println!("drop {}", self.0);
    }
}

fn run<C: Coroutine<i32, Yield = i32, Return = &'static str>>(mut c: C, times: i32) {
    for i in 0..times {
        /* (it is not moved again) */
        match unsafe { Pin::new_unchecked(&mut c) }.resume(i) {
            CoroutineState::Yielded(v) => println!("yielded {}", v),
            CoroutineState::Complete(v) => {
                println!("ended with {}", v);
                return;
            }
        }
    }
    println!("left");
}

fn sums(kept: Said) -> impl Coroutine<i32, Yield = i32, Return = &'static str> {
    #[coroutine]
    move |mut x: i32| {
        let _own = Said("own");
        let mut all = [0; 4];
        for (i, slot) in [10, 20, 30].iter().enumerate() {
            {
                let _turn = Said("turn");
                x += yield *slot + x;
            }
            all[i] = x;
        }
        all[3] = yield all[0] + all[1] + all[2];
        yield all[3];
        drop(kept);
        "sums"
    }
}

/* is ready at the second poll */
struct Waits(bool, u64);
impl Future for Waits {
    type Output = u64;
    fn poll(self: Pin<&mut Self>, _: &mut Context<'_>) -> Poll<u64> {
        let own = unsafe { self.get_unchecked_mut() };
        if own.0 {
            return Poll::Ready(own.1);
        }
        own.0 = true;
        Poll::Pending
    }
}

async fn twice(x: &u64) -> u64 {
    let _own = Said("twice");
    Waits(false, *x).await + Waits(true, *x).await
}
async fn whole(x: u64, _: Said) -> [u64; 3] {
    let a = twice(&x).await;
    let b = async { twice(&a).await + x }.await;
    [x, a, b]
}

fn wait<F: Future>(mut f: F, most: u32) -> Option<F::Output> {
    let mut cx = Context::from_waker(Waker::noop());
    for i in 0..most {
        if let Poll::Ready(v) = unsafe { Pin::new_unchecked(&mut f) }.poll(&mut cx) {
            println!("ready after {}", i);
            return Some(v);
        }
    }
    None
}

fn main() {
    run(sums(Said("kept")), 10);
    run(sums(Said("kept")), 2);
    run(sums(Said("kept")), 0);
    println!("{:?}", wait(whole(5, Said("unnamed")), 10));
    println!("{:?}", wait(whole(5, Said("unnamed")), 2));
    println!("{:?}", wait(whole(5, Said("unnamed")), 0));
}
