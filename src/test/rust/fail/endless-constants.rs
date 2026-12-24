// A constant that needs itself for ever larger types.
trait Tr {
    const X: (u32, u32);
}

struct P<T>(T);

impl<T> Tr for P<T> {
    const X: (u32, u32) = (<P<P<T>> as Tr>::X.0, 1);
}

fn main() {
    println!("{:?}", P::<u8>::X);
}
