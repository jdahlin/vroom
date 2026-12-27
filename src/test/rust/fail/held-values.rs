// what a coroutine has where it stops
#![feature(must_not_suspend)]
#![deny(must_not_suspend)]

#[must_not_suspend]
struct Guard {
    n: u32,
}
impl Drop for Guard {
    fn drop(&mut self) {}
}
struct Plain;

async fn other() {}

async fn direct() {
    let g = Guard { n: 1 };
    other().await;
    let _ = g.n;
}
async fn in_a_tuple() {
    let _both = (Plain, Guard { n: 1 });
    other().await;
}
async fn gone() {
    {
        let _g = Guard { n: 1 };
    }
    other().await;
    let _g = Guard { n: 2 };
}

fn main() {
    let _a = direct();
    let _b = in_a_tuple();
    let _c = gone();
}
