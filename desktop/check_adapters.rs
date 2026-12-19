#![allow(dead_code)]
// Host-side type check only. No linking or target SDK/ABI validation.

#[path = "src/state.rs"] mod state;
#[path = "src/profile.rs"] mod profile;
#[path = "src/speech.rs"] mod speech;
#[path = "src/vault.rs"] mod vault;
mod native { pub use super::windows::credential; pub fn wake() {} }
#[path = "src/windows.rs"] mod windows;
#[path = "src/linux.rs"] mod linux;
use state::{Event, Phase};
use std::{env, io, path::PathBuf};
fn dispatch(_: Option<Event>) {}
fn root() -> io::Result<PathBuf> { unreachable!() }
fn main() {}
