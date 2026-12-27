/* rust-run-needs: newer std */
// a generic async function that awaits another call of itself, boxed: its body
// is what first asks for the function
use std::future::Future;
use std::pin::{Pin, pin};
use std::task::{Context, Poll, Waker};

async fn sum<T: Copy + Into<u64>>(all: &[T], n: usize) -> u64 {
    if n == all.len() {
        return 0;
    }
    let rest = Box::pin(sum(all, n + 1)).await;
    rest + all[n].into()
}

async fn even<T: Copy>(x: T, n: u32) -> (T, bool) {
    if n == 0 {
        (x, true)
    } else {
        Box::pin(odd(x, n - 1)).await
    }
}

async fn odd<T: Copy>(x: T, n: u32) -> (T, bool) {
    if n == 0 {
        return (x, false);
    }
    let next: Pin<Box<dyn Future<Output = (T, bool)> + '_>> = Box::pin(even(x, n - 1));
    next.await
}

trait Walk {
    async fn walk<T: Clone>(&self, item: T, depth: u8) -> Vec<T>;
}

struct Tree(Vec<Tree>);

impl Walk for Tree {
    async fn walk<T: Clone>(&self, item: T, depth: u8) -> Vec<T> {
        let mut out = vec![item.clone()];
        for t in &self.0 {
            out.extend(Box::pin(t.walk(item.clone(), depth + 1)).await);
        }
        out
    }
}

fn run<F: Future>(f: F) -> F::Output {
    let mut f = pin!(f);
    let mut context = Context::from_waker(Waker::noop());
    loop {
        if let Poll::Ready(value) = f.as_mut().poll(&mut context) {
            return value;
        }
    }
}

fn main() {
    assert_eq!(run(sum(&[1u8, 2, 3], 0)), 6);
    assert_eq!(run(sum(&[1u32 << 31, 1 << 31], 0)), 1 << 32);
    assert_eq!(run(even("a", 7)), ("a", false));
    assert_eq!(run(odd(2.5, 7)), (2.5, true));
    let tree = Tree(vec![Tree(vec![]), Tree(vec![Tree(vec![])])]);
    assert_eq!(run(tree.walk(String::from("x"), 0)).len(), 4);
}
