# CLAUDE.md

**[AGENTS.md](AGENTS.md) is the source of truth for this repository.** Read it before changing
anything. It holds the two rules that are checked in every review: the clean-room boundary (no
disassembly, no decompilation, no reading machine code) and the commit standard. Its section 3
records this repository's layout, build, tests and traps; start there before editing anything.

Apple's XNU kernel sources, the header and syscall source of truth for the whole tree.

Worth knowing before you trust an answer: Only `darling/src/libsystem_kernel/` and `libkern/kxld/` are compiled; `gen/` is generated from `bsd/kern/syscalls.master`.

Nothing is built from inside this directory. The superproject pulls it in from
`../../src/CMakeLists.txt`; build from the superproject root with
`cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Debug .` then `ninja -C build`.

The global guidance in `~/src/.claude/CLAUDE.md` and `~/.claude/CLAUDE.md` also applies. This
repository's own rules in `AGENTS.md` take precedence where the two conflict.
