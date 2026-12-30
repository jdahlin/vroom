/* rust-run-needs: newer std */
/* rust-run-edition: 2024 */
/* A large temporary that a `let` keeps from inside a block has its memory until the end of
that `let`'s block: also in a coroutine, and what pin!() binds. */
use std::future::Future;
use std::pin::{Pin, pin};
use std::task::{Context, Poll, Waker};

struct Once(bool);

impl Future for Once {
    type Output = ();
    fn poll(mut self: Pin<&mut Self>, _: &mut Context<'_>) -> Poll<()> {
        if self.0 {
            return Poll::Ready(());
        }
        self.0 = true;
        Poll::Pending
    }
}

#[inline(never)]
fn make(n: u64) -> [u64; 64] {
    [n; 64]
}

#[inline(never)]
fn sum(of: &[u64; 64]) -> u64 {
    of.iter().sum::<u64>() / 64
}

async fn kept(c: bool) -> u64 {
    let a = {
        let _x = make(1);
        &make(2)
    };
    let b = make(3);
    Once(false).await;
    let d = if c {
        let _y = make(4);
        &make(5)
    } else {
        &make(6)
    };
    let e = make(7);
    Once(false).await;
    let f = make(8);
    sum(a) * 10000 + sum(&b) * 1000 + sum(d) * 100 + sum(&e) * 10 + sum(&f)
}

fn block<T>(f: impl Future<Output = T>) -> T {
    let mut f = pin!(f);
    let mut c = Context::from_waker(Waker::noop());
    let other = make(9);
    loop {
        let more = make(10);
        if let Poll::Ready(t) = f.as_mut().poll(&mut c) {
            assert!(sum(&other) + sum(&more) == 19);
            return t;
        }
    }
}

fn main() {
    assert!(block(kept(true)) == 23578);
    assert!(block(kept(false)) == 23678);
}
