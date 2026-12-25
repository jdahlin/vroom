/* b"ab" as a slice and as an array, among slice patterns */
fn slice(x: &[u8]) -> u8 {
    match x {
        b"" => 0,
        b"ab" => 1,
        [_, ..] => 2,
    }
}
fn pair(x: (&[u8], bool)) -> u8 {
    match x {
        (b"a" | b"bc", true) => 1,
        ([], _) => 2,
        ([_], false) => 3,
        ([b'a'..=b'z', ..], _) => 4,
        ([_, ..], _) => 5,
    }
}
fn array(x: &[u8; 2]) -> u8 {
    match x {
        b"ab" => 1,
        [b'a', _] => 2,
        [_, b'b'] => 3,
        _ => 4,
    }
}
fn one(x: &[u8; 1]) -> u8 {
    match x {
        b"a" => 1,
        [b'b'..=255] => 2,
        [0..=b'`'] => 3,
    }
}
fn none(x: &[u8; 0]) -> u8 {
    match x {
        b"" => 1,
    }
}
fn main() {
    println!("{} {} {} {}", one(b"a"), one(b"z"), one(b"A"), none(b""));
    println!("{} {} {}", slice(b""), slice(b"ab"), slice(b"abc"));
    println!("{} {} {} {} {}", pair((b"bc", true)), pair((b"", true)), pair((b"a", false)), pair((b"xy", true)), pair((b"XY", true)));
    println!("{} {} {} {}", array(b"ab"), array(b"ac"), array(b"cb"), array(b"cc"));
}
