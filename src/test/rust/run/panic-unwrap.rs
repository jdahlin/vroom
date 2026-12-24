// unwrap of an Err, and a slice range past the end that is never reached
fn parse(ok: bool) -> Result<i32, &'static str> {
    if ok { Ok(1) } else { Err("no") }
}
fn main() {
    println!("{}", parse(true).unwrap());
    let x: i32 = parse(false).unwrap();
    let items = [x];
    println!("{:?}", &items[2..]);
}
