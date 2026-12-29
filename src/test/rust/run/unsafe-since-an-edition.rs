/* rust-run-needs: newer std */
/* rust-run-edition: 2021 */
/* a method that is unsafe to call from edition 2024 on only */
#![allow(deprecated)]
use std::os::unix::process::CommandExt;
use std::process::Command;

fn main() {
    let status = Command::new("/bin/true").before_exec(|| Ok(())).status();
    println!("{}", status.is_ok());
}
