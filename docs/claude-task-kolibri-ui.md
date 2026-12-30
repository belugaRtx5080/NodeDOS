# Task for Claude: NodeDOS KolibriOS / Material You redesign

You are refining NodeDOS (github.com/belugaRtx5080/NodeDOS): a mini OS
whose C kernel compiles to WebAssembly and runs in the browser,
phone-first, with its own terminal, shell, RAMFS and desktop.
Muse is chief orchestrator/reviewer; the user is product owner.
All code and comments in English.

## Design direction (from the user)

Blend these references:
- KolibriOS / MenuetOS: tiny, fast, dense desktop, bottom taskbar with
  a Menu button, small windows, everything instant.
- Open WebUI and llama.cpp server UI: clean black surfaces, white text,
  minimal chrome, monospace accents.
- Google Pixel Material You: dynamic accent color derived from the
  wallpaper, large rounded corners (24-32px), pill buttons, tonal
  surfaces, expressive but calm.

Palette: black and white first. One dynamic accent (Material You style)
that the user can change in Settings; everything else grayscale.
No colorful palette, no gradients except subtle black tonal steps.

## Deliverables

1. DE (host/desktop.js + host/desktop.css):
   - Kolibri-style bottom taskbar: Menu button left, running apps as
     pills, workspace switcher, clock and status right.
   - Windows: 28px radius, tonal black surfaces, white title text,
     macOS traffic lights kept top-left, focus ring in accent color.
   - Launcher like Material You app drawer with search field.
   - Settings: accent picker with Material You tonal palette generation
     (derive surface/container/on-colors from one seed color in JS).
   - Keep phone-first: near-fullscreen windows, 40px+ touch targets,
     no hover-only actions.
   - Keep shader wallpapers (aurora/grid) but tinted by accent.
2. Kernel (kernel/kernel.c), small and safe:
   - `theme` command printing current accent and palette roles.
   - Journal entries for theme changes and window focus events are NOT
     kernel work; keep kernel changes to commands and stats only.
   - Add `fastfetch`-style `sysinfo` output: kernel version, uptime,
     journal rate, RAMFS nodes, AI model status line.
3. Do not break: boot menu, FreeDOS overlay, terminal, smoke tests
   (`make test`), single-file dist build (`make dist`).

## Constraints

- No frameworks, no external assets, no eval. Vanilla JS/CSS.
- Kernel stays freestanding C11, no libc, clang wasm32.
- Report: files changed, test output, dist size, screenshot notes.
- Muse reviews everything before merge; user checks on phone.
