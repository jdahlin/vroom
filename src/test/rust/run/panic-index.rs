// an index past the end panics at every level, after the output before it
fn at(items: &[i32], i: usize) -> i32 {
    items[i]
}
fn main() {
    let items = [1, 2, 3];
    println!("{}", at(&items, 2));
    println!("{}", at(&items, 3));
}
