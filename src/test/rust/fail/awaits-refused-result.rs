// an async function that is wrong, handed on by one that is not async
fn hands_on() -> impl std::future::Future<Output = u64> {
    broken()
}

async fn broken() -> u64 {
    missing
}

fn hands_on_later() -> impl std::future::Future<Output = u64> {
    broken()
}

async fn waits() -> u64 {
    hands_on().await + hands_on_later().await
}

fn main() {
    let _ = waits();
}
