/* rust-run-needs: newer std */
/* What a library's `type A = impl B` is, asked for by the size of a type before
anything has called the function that says it: std's Backtrace has one.  (No struct here may
have a field of it: that asks early.) */

use std::backtrace::{Backtrace, BacktraceStatus};

fn main() {
    println!("{:?}", Backtrace::disabled().status());
    let made = Backtrace::force_capture();
    println!("{}", made.status() == BacktraceStatus::Captured);
}
