/* rust-run-needs: newer std */
/* rust-run-edition: 2021 */
// a static whose value is a union with a function's address in it, and a macro
// that one of many `use a::*` gives
use std::borrow::*;
use std::cell::*;
use std::collections::*;
use std::future::*;
use std::ops::*;
use std::pin::*;
use std::sync::*;
use std::task::*;

static NUMBER: LazyLock<i32> = LazyLock::new(|| {
    println!("once");
    let add = |x: i32| x + 1;
    add(4)
});
fn seven() -> i32 {
    7
}
static OF_FUNCTION: LazyLock<i32> = LazyLock::new(seven);
static MAP: LazyLock<Mutex<HashMap<String, Vec<u8>>>> = LazyLock::new(|| Mutex::new(HashMap::new()));
struct Both {
    a: LazyLock<String>,
    b: Option<LazyLock<u8>>,
}
static BOTH: Both = Both {
    a: LazyLock::new(|| "x".to_string()),
    b: Some(LazyLock::new(|| 3)),
};
thread_local! {
    static OWN: LazyCell<i32> = LazyCell::new(|| 9);
}

fn main() {
    println!("{} {} {}", *NUMBER, *NUMBER, *OF_FUNCTION);
    MAP.lock().unwrap().insert("a".into(), vec![1]);
    println!("{:?}", MAP.lock().unwrap());
    println!("{} {:?}", *BOTH.a, BOTH.b.as_ref().map(|b| **b));
    OWN.with(|own| println!("{}", **own));
    let made = pin!(ready(5));
    if let Poll::Ready(five) = made.poll(&mut Context::from_waker(Waker::noop())) {
        println!("{five}");
    }
}
