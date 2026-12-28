# NodeDOS v0.2 — tasks for the other AIs

Status: v0.1.1 shipped. C kernel (14.5 KB WASM), shell + RAMFS, ChatGPT's
host improvements merged (dirty-row renderer, rAF batching, UTF-8 input),
boot menu with NodeDOS / FreeDOS entries, `clawd` / `mus` / `neofetch`.
Muse is chief orchestrator and reviewer; the user is product owner.

## Mistral / Qwen / GLM — NodeFS format (keep it small!)

```text
Design NodeFS, a journaling filesystem for NodeDOS, a browser mini-OS whose
C kernel runs as WebAssembly. Block device: 4 KiB blocks over OPFS, async
host bridge, single writer. Disk size target: 16-64 MB.

Deliver a compact spec (max ~1500 words + C structs):
1. On-disk layout: superblock, inode table, bitmaps, extents, directories.
2. Write-ahead journal: record format, ordering, replay after crash.
3. CRC32C: coverage and placement.
4. Atomicity of create/unlink/rename/truncate.
5. fsck invariants.
No code beyond struct definitions. If a feature is not needed for v1, cut it.
```

## Kimi — research + test plan

```text
Research for NodeDOS (browser mini-OS, C kernel in WebAssembly, terminal
only, phone-first):
1. How do js-dos/DOSBox-WASM embed FreeDOS in a page? Image size, licensing
   of FreeDOS, loading strategy for a boot-menu entry next to a 14 KB kernel.
2. OPFS createSyncAccessHandle in workers: browser support, quotas,
   persistence guarantees, IndexedDB fallback pitfalls.
3. A test plan for a WASM kernel shell + journaling FS: unit, fuzz, crash
   injection, phone performance metrics.
Cite sources. Conclusions first, details after.
```

## ChatGPT — next host task

```text
NodeDOS host v0.1.1 merged your renderer. Next, host layer only, no OS
logic in JS, no frameworks:
1. SGR colour support in the terminal renderer (16 colours, bold, reset),
   keeping dirty-row rendering and zero allocations in the flush path.
2. A prototype OPFS block-device worker (createSyncAccessHandle) behind a
   promise API: read/write/flush 4 KiB blocks, request IDs, error mapping,
   IndexedDB fallback. It must not be wired into the kernel yet.
3. Keep the boot menu (NodeDOS / FreeDOS) and phone-first input as they are.
Deliver files + manual test checklist for Android Chrome.
```

## Claude — when tokens return (small prompt, spec only)

```text
NodeDOS v0.2 design review, spec only, max ~1200 words.
Current: C kernel in WASM, built-in shell, RAMFS, host imports term_write
and clock_ms, export kernel_input_byte.
Design: (1) process model where each program is a separate WASM module,
(2) syscall ABI v1 table, (3) cooperative scheduler without busy-loop,
(4) pipes between processes. Interfaces and trade-offs only, no full code.
```
