/* rust-run-needs: std */
/* rust-run-edition: 2018 */
/* until 2021 what is alone in a panic! is a value, whatever its type, and a
   string there is no format */
use std::process::Command;
const fn small(n: u8) -> u8 { if n > 9 { panic!("{} is not a format") } n }
const N: u8 = small(3);
struct Own(u8);
fn main() {
    let which = std::env::args().nth(1);
    match which.as_deref() {
        None => for i in 0..9 {
            let out = Command::new(std::env::current_exe().unwrap()).arg(i.to_string()).output().unwrap();
            let text = String::from_utf8(out.stderr).unwrap();
            println!("{} {:?} {:?}", N, out.status.code(), text.lines().skip_while(|l| !l.contains("panicked at")).nth(1));
        },
        Some("0") => panic!("plain {}"),
        Some("1") => panic!(String::from("a string {}")),
        Some("2") => { let s: &'static str = "text"; panic!(s) }
        Some("3") => panic!("{} {}", 1, 2),
        Some("4") => panic!(Own(1)),
        Some("5") => panic!(),
        Some("6") => assert!(N == 4, String::from("asserted {}")),
        Some("7") => assert!(N == 4, "asserted {}"),
        _ => { small(10); }
    }
}
