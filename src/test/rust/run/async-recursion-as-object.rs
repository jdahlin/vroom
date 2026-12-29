/* rust-run-needs: newer std */
/* rust-run-edition: 2021 */
/* an async function whose future is made a `dyn Future` in its own body */
use std::future::Future;
use std::pin::{pin, Pin};
use std::task::{Context, Poll, Waker};

async fn sum(count: u32) -> u32 {
    if count > 0 {
        let rest: Pin<Box<dyn Future<Output = u32>>> = Box::pin(sum(count - 1));
        return count + rest.await;
    }
    0
}

async fn in_steps(count: u32) -> u32 {
    if count > 0 {
        let first = in_steps(count - 1);
        let boxed = Box::pin(first);
        let rest: Pin<Box<dyn Future<Output = u32>>> = boxed;
        return 2 * rest.await;
    }
    1
}

fn run<F: Future>(future: F) -> F::Output {
    let mut future = pin!(future);
    let mut context = Context::from_waker(Waker::noop());
    loop {
        if let Poll::Ready(value) = future.as_mut().poll(&mut context) {
            return value;
        }
    }
}

fn main() {
    println!("{} {}", run(sum(10)), run(in_steps(10)));
}
