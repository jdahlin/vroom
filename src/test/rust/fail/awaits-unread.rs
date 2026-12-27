// the body that is awaited has a syntax error, and is read all the same
async fn broken() -> u64 {
    let = 1;
    2
}

async fn waits() -> u64 {
    broken().await + 1
}

fn main() {
    let _ = waits();
}
