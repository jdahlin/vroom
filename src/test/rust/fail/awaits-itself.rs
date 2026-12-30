// it is a part of itself, for whichever type
async fn one<T>(x: T) {
    one(x).await
}

fn main() {
    let _ = one(1);
}
