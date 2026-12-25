/* rust-run-needs: std */
use std::assert_matches;
use std::process::Command;
#[derive(Debug)]
enum Shape { Dot, Line(u8), Box { wide: u8, high: u8 } }
fn main() {
    let which = std::env::args().nth(1);
    let line = Shape::Line(4);
    match which.as_deref() {
        None => {
            assert_matches!(line, Shape::Line(1..=4) | Shape::Dot);
            assert_matches!(Shape::Box { wide: 1, high: 2 }, Shape::Box { wide, high } if wide < high, "is wide");
            std::debug_assert_matches!(Some(3), | Some(_),);
            for i in 0..3 {
                let out = Command::new(std::env::current_exe().unwrap()).arg(i.to_string()).output().unwrap();
                println!("{:?}", out.status.code());
                for text in String::from_utf8(out.stderr).unwrap().lines().skip_while(|l| !l.contains("panicked at")).skip(1).take(3) {
                    println!("{text}");
                }
            }
        }
        Some("0") => assert_matches!(line, Shape::Dot),
        Some("1") => assert_matches!(&line, Shape::Line(n) if *n > 4, "the line is {}", 4),
        _ => std::debug_assert_matches!(5u8, 1 | 2..=4),
    }
}
