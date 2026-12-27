// one that is known to be wrong, awaited by the next one
async fn broken() -> u64 {
    missing
}

async fn waits() -> u64 {
    broken().await
}

fn main() {
    let _ = waits();
}
