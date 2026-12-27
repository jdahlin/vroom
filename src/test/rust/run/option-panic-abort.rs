/* -Cpanic=abort: a panic runs no destructor and ends the process. */
/* rust-run-needs: newer std */
/* rust-run-flags: -Cpanic=abort */
use std::os::unix::process::ExitStatusExt;
use std::process::Command;

struct Loud;
impl Drop for Loud {
    fn drop(&mut self) {
        println!("dropped");
    }
}

fn main() {
    if std::env::args().len() > 1 {
        let _loud = Loud;
        let none: Option<u8> = None;
        none.unwrap();
    }
    println!("{}", cfg!(panic = "abort"));
    let own = std::env::current_exe().unwrap();
    let child = Command::new(own).arg("panics").output().unwrap();
    println!("{:?} {:?}", child.status.signal(), child.stdout);
}
