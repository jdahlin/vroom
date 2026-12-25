// derive(Default) of structs, generics and an enum; repr(u8) and its size
#[derive(Default, Debug)]
struct Point<T> {
    x: T,
    y: T,
    r#type: bool,
}
#[derive(Default, Debug, Clone, Copy, PartialEq)]
#[repr(u8)]
enum Level {
    Low = 3,
    #[default]
    Middle,
    High = 200,
}
#[derive(Default, Debug)]
struct All(Point<i32>, Level, (u8, bool), Option<u8>);
#[derive(Default, Debug)]
struct Nothing;
fn main() {
    println!("{:?} {:?}", All::default(), Nothing::default());
    println!("{} {}", Level::default() as u8, std::mem::size_of::<Level>());
    let p = Point { x: 1.5, ..Default::default() };
    println!("{} {} {}", p.x, p.y, p.r#type);
}
