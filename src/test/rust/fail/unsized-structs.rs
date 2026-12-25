// where a type without a size may not be: only a struct's last field is one

struct First {
    a: [u8],
    b: u8,
}
enum Choice<T: ?Sized> {
    One(T),
    None,
}
struct Pair(Option<[u8]>);
fn main() {}
