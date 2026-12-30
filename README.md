# NodeDOS

A mini operating system that runs entirely in the browser, in the spirit of
FreeDOS / FreeBSD / NetBSD.

- Kernel written in C11 (freestanding, no libc, no Emscripten), compiled to
  WebAssembly with `clang --target=wasm32 -nostdlib`.
- Programs are separate WASM modules, each with its own linear memory.
- Custom terminal, custom shell, custom coreutils, custom journaling
  filesystem (NodeFS).
- No GUI windows, no icons. Terminal only.
- Phone-first performance, then desktop.

## Roles

- Product owner / final reviewer: the user (phone only for now).
- Chief orchestrator / reviewer / build engineer: Muse (Мус).
- Kernel architecture: Claude.
- Filesystem: Mistral / Qwen / GLM.
- Research, docs, test plan: Kimi.
- HTML host site: ChatGPT.

## Layout

```text
kernel/     kernel in C
libc/       minimal custom libc
shell/      shell
coreutils/  user programs
fs/         NodeFS + fsck
host/       HTML/CSS/JS browser shell (no OS logic in JS)
include/    syscall ABI headers
tests/      unit tests (native + WASM under Node)
docs/       specifications
```

## Build

```sh
make        # builds build/kernel.wasm
make test   # builds and runs the smoke test under Node
```

## Roadmap

- v0.1 — boots: BSD-style boot log, terminal, shell, RAMFS.
- v0.2 — processes as WASM modules, syscall ABI v1, scheduler, pipes.
- v0.3 — NodeFS: journal, CRC32C, fsck, disk image import/export.
- v0.4 — editor, shell scripts, /etc/rc, users and permissions.
- v0.5+ — network bridge, package manager, program SDK.

## v0.2.0

Shell pipelines (`|`), redirects (`>`, `>>`), command sequences
(`;`, `&&`, `||`), environment variables (`export`, `$VAR`, `$?`),
Tab completion, and new commands: `grep`, `wc`, `head`, `tail`, `cp`,
`mv`, `tree`, `history`, `env`, `uptime`, `calc`.

## FreeDOS

`dist/freedos.html` boots the original FreeDOS 1.4 floppy image in the
js-dos (DOSBox) emulator, as a separate page from the boot menu.
Rebuild it with `python3 tools/make_freedos.py` after placing the
official `144m/x86BOOT.img` at `freedos/freedos-1.4-boot.img`.

## v0.3.0

Minimal desktop: window manager with macOS-style controls, Windows 11-style
taskbar, 4 workspaces, launcher, and apps (Terminal, Files, IDE, Calculator,
Notes, Settings, About, System Monitor, Journal, Task Manager).
Kernel journal with levels, sorting and a rate benchmark
(`journal --errors`, `--sort=level`, `--reverse`, `--rate`), plus
`fsck`, `df`, `du`, aliases and `which`. NodeFS design in
`docs/nodefs-design.md`.

## v0.3.2

Kernel journal ring grows 256 -> 4096 entries. New `journal --stats`
(capacity / retained / total / overwritten, counts per level),
`journal --tail=N`, `journal --clear`, and unknown options now error
instead of being ignored. `journal --rate` benchmarks 100,000 entries
through the real log path and then restores the recorded history, so
the probe no longer evicts real events. `uname -a` reports the real
version again. Desktop Journal app gains Last 20 / Stats / Rate buttons.
