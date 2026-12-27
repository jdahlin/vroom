// two that are parts of each other
async fn first<T>(x: T)
where
    T: Copy,
{
    second(x).await
}

async fn second<T: Copy>(x: T) {
    first(x).await
}

fn main() {
    let _ = first(2);
}
