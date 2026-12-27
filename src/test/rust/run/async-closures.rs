/* Async closures, and calls by the bounds AsyncFn, AsyncFnMut and AsyncFnOnce:
   of closures that lend what they captured, of functions and of closures that
   return futures. */
/* rust-run-needs: newer std */
use std::future::Future;
use std::pin::pin;
use std::task::{Context, Poll, Waker};

fn run<F: Future>(f: F) -> F::Output {
    let mut f = pin!(f);
    let mut cx = Context::from_waker(Waker::noop());
    loop {
        if let Poll::Ready(v) = f.as_mut().poll(&mut cx) {
            return v;
        }
    }
}

struct Said(&'static str);
impl Drop for Said {
    fn drop(&mut self) {
        println!("drop {}", self.0);
    }
}

async fn shared(f: impl AsyncFn(u32) -> u32) -> u32 {
    f(1).await + f(2).await
}
async fn unique(mut f: impl AsyncFnMut(u32)) {
    f(3).await;
    f(4).await;
}
async fn once<T>(f: impl AsyncFnOnce(&str) -> T) -> T {
    let own = String::from("own");
    f(&own).await
}
async fn through(f: &mut impl AsyncFnMut(u32)) {
    f(5).await;
    unique(&mut *f).await;
}
async fn double(x: u32) -> u32 {
    x * 2
}

fn main() {
    run(async {
        let k = 10;
        println!("{}", shared(async |x| x + k).await);
        println!("{}", shared(double).await);
        println!("{}", shared(|x| async move { x * 3 }).await);

        let mut all = vec![];
        unique(async |x| all.push(x)).await;
        through(&mut async |x| all.push(x * 10)).await;
        println!("{all:?}");

        let owned = Said("owned");
        let lends = async move |s: &str| {
            println!("{s} {}", owned.0);
            s.len()
        };
        println!("{}", lends("borrowed").await);
        println!("{}", once(lends).await);
        println!("called once");

        let given = Said("given");
        let said = once(async move |_: &str| given).await;
        println!("back {}", said.0);

        let x = async |x: &str| -> String { x.to_owned() };
        println!("{}", x("hello").await);
    });
}
