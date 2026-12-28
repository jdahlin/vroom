/* A future is Send if all that it has where it waits is: what has a value
   there and is dropped, borrowed or used later */
#![feature(negative_impls)]
struct Own(u8);
impl !Send for Own {}
impl Drop for Own {
    fn drop(&mut self) {}
}
#[derive(Clone, Copy)]
struct Plain(u8);
impl !Send for Plain {}
struct Shared(u8);
impl !Sync for Shared {}

fn send<T: Send>(_: T) {}
fn sync<T: Sync>(_: T) {}
fn look(_: &Plain) {}
async fn wait() {}

async fn dropped_later() {
    let _x = Own(1);
    wait().await;
}
async fn dropped_before() {
    let x = Own(1);
    drop(x);
    wait().await;
}
async fn ended_before() {
    {
        let _x = Own(1);
    }
    wait().await;
}
async fn unused_later() {
    let _x = Plain(1);
    wait().await;
}
async fn used_later() {
    let x = Plain(1);
    wait().await;
    look(&x);
}
async fn lent_before() {
    let x = Plain(1);
    look(&x);
    wait().await;
}
async fn reference() {
    let x = Shared(1);
    let y = &x;
    wait().await;
    let _z = y;
}
async fn takes(_: Own) {}
async fn waits_for_one() {
    takes(Own(1)).await;
}
async fn operand() {
    let _x = (Own(1), wait().await);
}
async fn scrutinee() {
    match Own(1) {
        _ => wait().await,
    }
}
async fn some(n: u8) {
    if n > 2 {
        let _x = Own(1);
    } else {
        wait().await;
    }
}
async fn any<T>(x: T) {
    wait().await;
    drop(x);
}

fn all() {
    send(dropped_later());
    send(dropped_before());
    send(ended_before());
    send(unused_later());
    send(used_later());
    send(lent_before());
    send(reference());
    sync(reference());
    send(waits_for_one());
    send(operand());
    send(scrutinee());
    send(some(1));
    send(any(1));
    send(any(Own(1)));
}
fn here<T: Send, U>(x: T, y: U) {
    send(async move {
        wait().await;
        drop(x);
    });
    send(async move {
        wait().await;
        drop(y);
    });
}

fn main() {
    all();
    here(1, 2);
}
