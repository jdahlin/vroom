// an async function whose body is wrong is awaited by one before it, and by one behind it
async fn before() -> u64 {
    broken().await + 1
}

async fn broken() -> u64 {
    missing
}

async fn after() -> u64 {
    broken().await
}

async fn unread() -> u64 {
    let = 1;
    2
}

async fn waits() -> u64 {
    unread().await + 1
}

fn main() {
    let _ = before();
    let _ = after();
    let _ = waits();
    let _ = async { unread().await };
}
