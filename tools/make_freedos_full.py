#!/usr/bin/env python3
"""Build dist/freedos-full.html: FreeDOS 1.4 + DOSBox VM fully embedded.

No CDN, no network: js-dos player, emulators.js, wdosbox.js/.wasm and the
FreeDOS bundle are all inline. A fetch interceptor serves the embedded
emulator files, and the DOSBox backend runs on the main thread
(workerThread: false) so no worker script loading is needed.
"""
import base64
import pathlib
import re

root = pathlib.Path(__file__).resolve().parent.parent
emu = root / "freedos" / "emu"

def text(name):
    return (emu / name).read_text(errors="replace").replace("</script", "<\\/script")

def b64(path):
    return base64.b64encode(path.read_bytes()).decode()

bundle_b64 = re.search(
    r'const b64 = "([A-Za-z0-9+/=]+)"',
    (root / "dist" / "freedos.html").read_text(),
).group(1)

html = """<!DOCTYPE html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>FreeDOS 1.4 (original, embedded VM)</title>
<style>__CSS__</style>
<style>
  html, body { margin: 0; height: 100%; background: #0a0e12; color: #c9d4e0;
    font-family: ui-monospace, Consolas, Menlo, monospace; }
  header { padding: 10px 14px; font-size: 14px; }
  header b { color: #57c785; }
  #dos { width: 100%; height: calc(100% - 44px); }
</style>
</head>
<body>
<header><b>FreeDOS 1.4</b> original boot floppy, DOSBox VM embedded, no network needed.</header>
<div id="dos"></div>
<script>
  // Embedded emulator files, served through a fetch interceptor.
  const EMBEDDED = {
    "wdosbox.js": "__WDOSBOX_JS_B64__",
    "wdosbox.wasm": "__WDOSBOX_WASM_B64__",
    "emulators.js": "__EMULATORS_JS_B64__"
  };
  function b64bytes(b64) {
    const bin = atob(b64);
    const bytes = new Uint8Array(bin.length);
    for (let i = 0; i < bin.length; i++) bytes[i] = bin.charCodeAt(i);
    return bytes;
  }
  const realFetch = window.fetch.bind(window);
  window.fetch = function (input, init) {
    const url = typeof input === "string" ? input : input.url;
    for (const name of Object.keys(EMBEDDED)) {
      if (url && url.indexOf(name) !== -1) {
        const type = name.endsWith(".wasm")
          ? "application/wasm" : "text/javascript";
        return Promise.resolve(new Response(b64bytes(EMBEDDED[name]),
          { status: 200, headers: { "Content-Type": type } }));
      }
    }
    return realFetch(input, init);
  };
</script>
<script>__EMULATORS_JS__</script>
<script>__JSDOS_JS__</script>
<script>
  const bundleUrl = URL.createObjectURL(new Blob(
    [b64bytes("__BUNDLE_B64__")], { type: "application/zip" }));
  Dos(document.getElementById("dos"), {
    url: bundleUrl,
    workerThread: false,
    backend: "dosbox",
    pathPrefix: "embedded/",
    autoStart: true
  });
</script>
</body>
</html>
"""
html = html.replace("__CSS__", text("js-dos.css"))
html = html.replace("__EMULATORS_JS__", text("emulators.js"))
html = html.replace("__JSDOS_JS__", text("js-dos.js"))
html = html.replace("__WDOSBOX_JS_B64__", b64(emu / "wdosbox.js"))
html = html.replace("__WDOSBOX_WASM_B64__", b64(emu / "wdosbox.wasm"))
html = html.replace("__EMULATORS_JS_B64__", b64(emu / "emulators.js"))
html = html.replace("__BUNDLE_B64__", bundle_b64)

out = root / "dist" / "freedos-full.html"
out.write_text(html)
print(f"dist/freedos-full.html: {out.stat().st_size} bytes")
