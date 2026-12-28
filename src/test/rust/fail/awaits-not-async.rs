// a method of an impl that is not async, where its trait's is, awaited by a default method
trait Counts {
    async fn count(&self) -> u64;
    async fn twice(&self) -> u64 {
        self.count().await * 2
    }
}

struct One;

impl Counts for One {
    fn count(&self) -> u64 {
        1
    }
}

async fn waits() -> u64 {
    One.twice().await
}

fn main() {
    let _ = waits();
}
