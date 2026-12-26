/* async functions and blocks: what is awaited, in which order values go, and
   what is left when a future is dropped before it ends. */
/* rust-run-needs: newer std */
/* rust-run-edition: 2021 */
use std::cell::RefCell;
use std::future::Future;
use std::pin::{pin, Pin};
use std::rc::Rc;
use std::task::{Context, Poll, Waker};

/* is ready after so many polls */
struct After(u32);
impl Future for After {
    type Output = String;
    fn poll(mut self: Pin<&mut Self>, cx: &mut Context<'_>) -> Poll<String> {
        if self.0 == 0 {
            return Poll::Ready("ready".to_string());
        }
        self.0 -= 1;
        cx.waker().wake_by_ref();
        Poll::Pending
    }
}

fn run<F: Future>(f: F) -> F::Output {
    let mut f = pin!(f);
    let mut cx = Context::from_waker(Waker::noop());
    let mut waits = 0;
    loop {
        if let Poll::Ready(v) = f.as_mut().poll(&mut cx) {
            println!("after {waits}");
            return v;
        }
        waits += 1;
    }
}

async fn add(a: &str, (b, c): (u32, u32)) -> String {
    let s = After(b).await;
    format!("{a}{s}{c}")
}
async fn both(limit: usize) -> Result<usize, String> {
    let a = add("x", (2, 3)).await;
    let b = add(&a, (1, 9)).await;
    println!("{b}");
    if b.len() > limit {
        Err(b.clone())?;
    }
    Ok(b.len())
}

trait Goes {
    async fn go(&self) -> u32;
    async fn twice(&self) -> u32 {
        self.go().await + self.go().await
    }
}
impl Goes for u32 {
    async fn go(&self) -> u32 {
        After(1).await;
        *self + 1
    }
}

fn nested(n: u32) -> Pin<Box<dyn Future<Output = u32>>> {
    Box::pin(async move { if n == 0 { 0 } else { nested(n - 1).await + n } })
}

type Log = Rc<RefCell<Vec<&'static str>>>;
struct Logged(&'static str, Log);
impl Drop for Logged {
    fn drop(&mut self) {
        self.1.borrow_mut().push(self.0);
    }
}
struct Never;
impl Future for Never {
    type Output = ();
    fn poll(self: Pin<&mut Self>, _: &mut Context) -> Poll<()> {
        Poll::Pending
    }
}
async fn inner_block(l: Log) {
    let _x = Logged("x", l.clone());
    async {
        let _y = Logged("y", l.clone());
    }
    .await;
    Never.await;
}
async fn moved(l: Log) {
    let x = Logged("x", l.clone());
    let y = Logged("y", l.clone());
    async move { x }.await;
    async move {
        let _y = y;
        Never.await;
    }
    .await;
}
async fn not_run(l: Log) {
    let _x = Logged("x", l.clone());
    let y = Logged("y", l.clone());
    let _f = async move { drop(y) };
    Never.await;
}
fn cancel<F: Future>(name: &str, f: impl FnOnce(Log) -> F) {
    let l = Log::default();
    let mut f = Box::pin(f(l.clone()));
    let waits = f.as_mut().poll(&mut Context::from_waker(Waker::noop())).is_pending();
    println!("{name} {waits} {:?}", l.borrow());
    drop(f);
    println!("{:?}", l.borrow());
}

struct Said(&'static str);
impl Drop for Said {
    fn drop(&mut self) {
        println!("drop {}", self.0);
    }
}
async fn looks(_: &Said) {}
async fn tail(_x: Said, _: Said) {
    let _z = Said("z");
    println!("body");
    looks(&Said("temporary")).await
}

fn main() {
    println!("{:?}", run(both(100)));
    println!("{:?}", run(both(5)));
    println!("{}", run(5u32.twice()));
    println!("{}", run(nested(4)));
    let k = 7;
    println!("{}", run(async { After(3).await.len() + k }));
    cancel("block", inner_block);
    cancel("moved", moved);
    cancel("not run", not_run);
    run(tail(Said("x"), Said("unnamed")));
    drop(tail(Said("x"), Said("unnamed")));
    println!("{}", size_of_val(&async {}));
}
