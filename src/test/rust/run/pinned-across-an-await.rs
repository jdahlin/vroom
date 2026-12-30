/* rust-run-needs: newer std */
/* what pin! binds, a `super let` behind a labeled block's break, is still there
   when the coroutine goes on */
use std::future::{Future, poll_fn};
use std::pin::pin;
use std::task::{Context, Poll, Waker};

async fn pause() {
    let mut is_first = true;
    poll_fn(move |_| {
        if std::mem::take(&mut is_first) { Poll::Pending } else { Poll::Ready(()) }
    })
    .await
}

async fn times(by: u32, n: &u32) -> u32 {
    pause().await;
    by * n
}

async fn number(n: u32) -> u32 {
    let a = pin!(n + 1);
    let to: &u32 = &a;
    pause().await;
    *to
}

async fn awaited(n: u32) -> u32 {
    let a = pin!(times(4, &n));
    a.await
}

async fn two(n: u32) -> u32 {
    let (mut a, mut b) = (pin!(times(4, &n)), pin!(times(5, &n)));
    let first = poll_fn(|c| a.as_mut().poll(c)).await;
    first + poll_fn(move |c| b.as_mut().poll(c)).await
}

/* (what is on the stack between two polls is another's) */
#[inline(never)]
fn overwrite(with: u8) -> u8 {
    std::hint::black_box([with; 4000])[7]
}

fn finish<F: Future>(f: F) -> F::Output {
    let mut f = Box::pin(f);
    let mut c = Context::from_waker(Waker::noop());
    loop {
        if let Poll::Ready(v) = f.as_mut().poll(&mut c) {
            return v;
        }
        overwrite(9);
    }
}

fn main() {
    println!("{} {} {}", finish(number(10)), finish(awaited(10)), finish(two(10)));
}
