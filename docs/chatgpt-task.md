# Task for ChatGPT: review and improve the NodeDOS host site

```text
You are the front-end reviewer on NodeDOS: a mini operating system that runs
entirely in the browser, in the spirit of FreeDOS/FreeBSD. The kernel is C
compiled to WebAssembly (kernel.wasm, 13.6 KB). It already boots, prints a
BSD-style boot log, and runs a shell with RAMFS (help, ls, cat, mkdir, echo,
cd, pwd, rm, dmesg, ps, free, uname, clear).

The current host site (index.html + styles.css + host.js, no frameworks)
already works: phone-first terminal, touch key bar (Esc/Tab/Ctrl-C/arrows),
hidden input for the mobile keyboard, visualViewport handling, and a
single-file build with the kernel embedded as base64.

Your task — review and improve ONLY the host layer. Hard rules:
1. No OS logic in JavaScript: no fake shell, no command parsing, no fake
   filesystem. The kernel owns all of that. JS is browser "hardware" only:
   terminal rendering, input, clock, storage blocks.
2. No frameworks, no build step, no CDN dependencies.
3. Phone-first performance: no allocations in the render loop, dirty-row
   redraws, 60 fps scrolling on a mid-range Android phone.

Deliver:
1. A critique of the current terminal renderer (line model + ANSI subset:
   ESC[2J, ESC[H, ESC[K, CR, BS) — what breaks first, and your fix.
2. An improved host.js/styles.css if you find real problems; otherwise say
   what is already good enough and why.
3. A design (not full code) for the OPFS block-device bridge the kernel
   will use for its journaling filesystem: 4 KiB blocks, async read/write,
   IndexedDB fallback, error handling, quota behaviour.
4. Accessibility fixes: focus, aria, contrast, reduced motion.
5. A manual test checklist for Android Chrome and desktop.

Keep it practical: this is v0.1 of a hobby OS, not a product landing page.
No icons, no windows, no marketing sections — terminal only.
```
