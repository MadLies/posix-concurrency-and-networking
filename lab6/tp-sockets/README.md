# ECE_SE05_TP -- Lab 6 -- Network programming: sockets

This lab session covers usage of the C standard library to write client/server binaries interacting
via sockets. It is split into three sections:

- The first section focuses on the client and a single-threaded server version.
- The second section introduces a naive way to handle multiple connections using `fork`
- The third section improves the multiple connections setup using the `select` API.

After the server is refactored to use `select`, it will be possible to change the message handling
logic to make a chatting app.

The lab isn't graded but the exam may contain questions about sockets.

## Compilation

```shell
sh build.sh
```

If you need to use the debugger, you'll want to edit `build.sh` to disable optimizations & link
debug information (using flags that you should know by now).

If the compiler is too old to support the C11 standard, just remove the option. It is meant
as an upper bound anyway.


## Resources

- [Course material](https://se205.wp.imt.fr/)
- [Man pages](https://www.man7.org/linux/man-pages/)
  - reminder: you access different pages in the terminal using `man 1 <entry>`, `man 2 <entry>`
- [libc manual on address formats](https://www.gnu.org/software/libc/manual/html_node/Address-Formats.html)
  - `AF_*` and `PF_*` prefix can both be found in docs, both work, choose one.
