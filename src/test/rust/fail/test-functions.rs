/* rust-fail-flags: --test */
#[test]
fn takes(_: i32) {}
#[test]
fn generic<T>() {}
#[test]
fn returns() -> i32 { 1 }
