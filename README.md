# Concurrent and network systems programming (C / POSIX, Rust)

Labs on concurrency primitives and network programming.

| Folder | Content |
|--------|---------|
| `lab3/` | Bounded buffer and blocking queues in C. There are three implementations: plain, POSIX semaphores, and mutex + condition variables. Includes producer/consumer tests. |
| `lab4-rust-connect-four/` | Networked Connect Four game in Rust |
| `lab5/` | Thread-pool **executor** pattern built on the blocking queues (C), with a Java reference version |
| `lab6/tp-sockets/` | TCP sockets in C: an iterative server, a `fork()`-based multi-client server, and a `select()`-based server turned into a chat room |

## Build
Each lab has its own `Makefile` / `build.sh` / `Cargo.toml`.

## Context
Developed for the SE205 course (concurrent systems programming) at Télécom Paris, 2025-2026. The course provided the lab statements and skeletons.
