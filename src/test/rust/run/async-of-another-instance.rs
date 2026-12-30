/* rust-run-needs: newer std */
/* an async function that awaits another instance of itself, whose body is made
   first: how large it is, is part of this one */
use std::future::Future;
use std::pin::{Pin, pin};
use std::task::{Context, Poll, Waker};

trait Step {
    async fn run(self, by: &u32) -> u32;
}

struct Leaf(u32);
impl Step for Leaf {
    async fn run(self, by: &u32) -> u32 {
        pause().await;
        self.0 * by
    }
}

struct Then<A, F> {
    first: A,
    next: F,
}
impl<A: Step, B: Step, F: FnOnce(u32) -> B> Step for Then<A, F> {
    async fn run(self, by: &u32) -> u32 {
        let first = self.first.run(by).await;
        let label = format!("{first}+");
        let second = (self.next)(first).run(by).await;
        println!("{label}{second}");
        first + second
    }
}

struct Both<A, B>(A, B);
impl<A: Step, B: Step> Step for Both<A, B> {
    async fn run(self, by: &u32) -> u32 {
        let (mut a, mut b) = (pin!(self.0.run(by)), pin!(self.1.run(by)));
        let (mut x, mut y) = (None, None);
        std::future::poll_fn(move |c| {
            if x.is_none() {
                if let Poll::Ready(v) = a.as_mut().poll(c) {
                    x = Some(v);
                }
            }
            if y.is_none() {
                if let Poll::Ready(v) = b.as_mut().poll(c) {
                    y = Some(v);
                }
            }
            match (x, y) {
                (Some(x), Some(y)) => Poll::Ready(x + y),
                _ => Poll::Pending,
            }
        })
        .await
    }
}

/* a block of a function that is not async, and one that is boxed */
fn block<T: Default + std::fmt::Debug, F: Future<Output = u32>>(f: F) -> impl Future<Output = u32> {
    async move {
        let had = T::default();
        let v = f.await;
        println!("{had:?} {v}");
        v + 1
    }
}

async fn count<T: std::fmt::Debug + Copy>(left: u32, of: T) -> u32 {
    if left == 0 {
        println!("{of:?}");
        return 0;
    }
    let deeper: Pin<Box<dyn Future<Output = u32>>> = Box::pin(count(left - 1, of));
    1 + deeper.await
}

async fn both_counts() -> u32 {
    count(2, 'c').await + count(3, count(1, 1u8).await).await
}

async fn pause() {
    let mut is_first = true;
    std::future::poll_fn(move |c| {
        if std::mem::take(&mut is_first) {
            c.waker().wake_by_ref();
            return Poll::Pending;
        }
        Poll::Ready(())
    })
    .await
}

fn finish<F: Future>(f: F) -> F::Output {
    let mut f = pin!(f);
    let mut c = Context::from_waker(Waker::noop());
    let mut polls = 0;
    loop {
        polls += 1;
        if let Poll::Ready(v) = f.as_mut().poll(&mut c) {
            println!("{polls} polls");
            return v;
        }
    }
}

fn main() {
    let one = Then { first: Leaf(1), next: |x| Leaf(x + 1) };
    let two = Then { first: one, next: |x| Then { first: Leaf(x), next: Leaf } };
    println!("{}", finish(two.run(&3)));
    println!("{}", finish(Both(Both(Leaf(1), Both(Leaf(2), Leaf(3))), Leaf(4)).run(&10)));
    println!("{}", finish(block::<u8, _>(block::<String, _>(block::<Option<u8>, _>(Leaf(5).run(&1))))));
    println!("{}", finish(both_counts()));
}
