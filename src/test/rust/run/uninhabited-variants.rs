/* a match needs no arm for what no value can be */
#[derive(Clone, Copy)]
enum Empty {}
struct Failure<T> { #[allow(dead_code)] data: T, #[allow(dead_code)] never: Empty }
#[allow(dead_code)]
enum Step { Go(u8), Stop((u8, Empty)), Wait { on: [Empty; 2] } }
fn sure(result: Result<u8, Empty>) -> u8 { match result { Ok(value) => value } }
fn whole(result: Result<u8, Failure<u8>>) -> u8 { let Ok(value) = result; value }
fn step(s: Step) -> u8 { match s { Step::Go(n) => n } }
fn pair(p: (Result<u8, Empty>, Option<Empty>)) -> u8 { match p { (Ok(n), None) => n } }
fn main() {
    println!("{} {} {} {}", sure(Ok(1)), whole(Ok(2)), step(Step::Go(3)), pair((Ok(4), None)));
}
