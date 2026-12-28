#!/usr/bin/env python3
"""Build dist/freedos.html: original FreeDOS 1.4 boot floppy in js-dos.

The official FreeDOS 1.4 floppy image (144m/x86BOOT.img from
FD14-FloppyEdition.zip, sha256 552f7cbb...) is packed into a js-dos bundle
and embedded base64, so freedos.html is one self-contained page apart from
the js-dos player CDN. The image itself stays out of git (binary).
"""
import base64
import io
import pathlib
import zipfile

root = pathlib.Path(__file__).resolve().parent.parent
img_path = root / "freedos" / "freedos-1.4-boot.img"
img = img_path.read_bytes()
assert len(img) == 1474560, f"unexpected floppy size {len(img)}"

dosbox_conf = """[sdl]
autolock=false
[dosbox]
machine=svga_s3
memsize=16
[cpu]
core=auto
cycles=max
[autoexec]
imgmount 0 freedos.img -t floppy
boot -l a
"""

bundle = io.BytesIO()
with zipfile.ZipFile(bundle, "w", zipfile.ZIP_DEFLATED, compresslevel=9) as z:
    z.writestr(".jsdos/dosbox.conf", dosbox_conf)
    z.writestr("freedos.img", img)
b64 = base64.b64encode(bundle.getvalue()).decode()

html = """<!DOCTYPE html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>FreeDOS 1.4 (original) - NodeDOS boot menu</title>
<link rel="stylesheet" href="https://v8.js-dos.com/latest/js-dos.css">
<script src="https://v8.js-dos.com/latest/js-dos.js"></script>
<style>
  html, body { margin: 0; height: 100%; background: #0a0e12; color: #c9d4e0;
    font-family: ui-monospace, Consolas, Menlo, monospace; }
  header { padding: 10px 14px; font-size: 14px; }
  header b { color: #57c785; }
  header span { color: #9aa8b8; }
  #dos { width: 100%; height: calc(100% - 44px); }
</style>
</head>
<body>
<header><b>FreeDOS 1.4</b> <span>original boot floppy, emulated by js-dos (DOSBox). Tap the screen for keyboard.</span></header>
<div id="dos"></div>
<script>
  // The bundle (FreeDOS image + dosbox.conf) is embedded as base64.
  const b64 = "__BUNDLE_B64__";
  const bin = atob(b64);
  const bytes = new Uint8Array(bin.length);
  for (let i = 0; i < bin.length; i++) bytes[i] = bin.charCodeAt(i);
  const url = URL.createObjectURL(new Blob([bytes], { type: "application/zip" }));
  Dos(document.getElementById("dos"), { url: url });
</script>
</body>
</html>
""".replace("__BUNDLE_B64__", b64)

out = root / "dist" / "freedos.html"
out.parent.mkdir(exist_ok=True)
out.write_text(html)
print(f"dist/freedos.html: {out.stat().st_size} bytes "
      f"(bundle {len(bundle.getvalue())} bytes, image {len(img)} bytes)")
