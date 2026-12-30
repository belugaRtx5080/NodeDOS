#!/usr/bin/env python3
"""Build dist/index.html: host site + kernel.wasm embedded as base64.

One self-contained file that boots NodeDOS anywhere, including from a
phone chat attachment. The kernel is still real compiled C/WASM.
"""
import base64
import pathlib

root = pathlib.Path(__file__).resolve().parent.parent
html = (root / "host" / "index.html").read_text()
css = (root / "host" / "styles.css").read_text()
desktop_css = (root / "host" / "desktop.css").read_text()
js = (root / "host" / "host.js").read_text()
desktop_js = (root / "host" / "desktop.js").read_text()
freedos_js = (root / "host" / "freedos-bundle.js").read_text()
wasm = (root / "build" / "kernel.wasm").read_bytes()
b64 = base64.b64encode(wasm).decode()

html = html.replace(
    '<link rel="stylesheet" href="styles.css">',
    "<style>\n" + css + "\n</style>",
)
html = html.replace(
    '<link rel="stylesheet" href="desktop.css">',
    "<style>\n" + desktop_css + "\n</style>",
)
html = html.replace(
    '<script src="desktop.js"></script>',
    "<script>\n" + desktop_js + "\n</script>",
)
html = html.replace(
    '<script src="freedos-bundle.js"></script>',
    "<script>\n" + freedos_js + "\n</script>",
)
html = html.replace(
    '<script src="host.js"></script>',
    "<script>window.NODEDOS_KERNEL_B64=\"" + b64 + "\";</script>\n"
    "<script>\n" + js + "\n</script>",
)

dist = root / "dist"
dist.mkdir(exist_ok=True)
out = dist / "index.html"
out.write_text(html)
print(f"dist/index.html: {out.stat().st_size} bytes "
      f"(kernel.wasm {len(wasm)} bytes)")
