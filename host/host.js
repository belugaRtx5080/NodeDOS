// NodeDOS host bridge: browser hardware only.
// Shell, commands, filesystem and OS policy remain in kernel.wasm.
"use strict";

const termEl = document.getElementById("term");
const screenEl = document.getElementById("screen");
const kbd = document.getElementById("kbd");

const MAX_ROWS = 500;
const encoder = new TextEncoder();
const decoder = new TextDecoder("utf-8");

/* --- terminal renderer: rows, cursor and a deliberately small ANSI subset --- */
const rows = [];
let cursorRow = 0;
let cursorCol = 0;
let escapeState = 0; // 0 normal, 1 ESC, 2 CSI (ESC [)
let csiParams = "";
let renderScheduled = false;
let followTail = true;

function makeRow() {
  const el = document.createElement("div");
  el.className = "term-row";

  const leftNode = document.createTextNode("");
  const cursorNode = document.createElement("span");
  cursorNode.className = "cursor";
  cursorNode.setAttribute("aria-hidden", "true");
  const rightNode = document.createTextNode("");
  el.append(leftNode, cursorNode, rightNode);
  termEl.appendChild(el);

  const row = {
    el,
    leftNode,
    cursorNode,
    rightNode,
    text: "",
    left: "",
    right: "",
    hasCursor: false,
    dirty: true,
  };
  rows.push(row);
  return row;
}

// A first row is needed for the host's own loading/error messages before boot.
makeRow();

function scheduleRender() {
  if (renderScheduled) return;
  renderScheduled = true;
  requestAnimationFrame(flushRender);
}

// No row creation, string joining, node creation or DOM reconstruction here.
function flushRender() {
  renderScheduled = false;
  for (let i = 0; i < rows.length; i++) {
    const row = rows[i];
    if (!row.dirty) continue;
    row.leftNode.data = row.left;
    row.rightNode.data = row.right;
    row.cursorNode.hidden = !row.hasCursor;
    row.dirty = false;
  }
  if (followTail) screenEl.scrollTop = screenEl.scrollHeight;
}

function resetTerminal() {
  while (termEl.firstChild) termEl.removeChild(termEl.firstChild);
  rows.length = 0;
  cursorRow = 0;
  cursorCol = 0;
  makeRow();
  const row = rows[0];
  row.hasCursor = true;
  row.dirty = true;
  scheduleRender();
}

function ensureCursorRow() {
  while (cursorRow >= rows.length) makeRow();
}

function lineFeed() {
  const row = rows[cursorRow];
  if (row) {
    row.left = row.text;
    row.right = "";
    row.hasCursor = false;
    row.dirty = true;
  }

  if (cursorRow === rows.length - 1 && rows.length >= MAX_ROWS) {
    // Recycle the oldest DOM row instead of allocating/removing nodes forever.
    const recycled = rows.shift();
    if (recycled.el.parentNode === termEl) termEl.removeChild(recycled.el);
    cursorRow--;
    recycled.text = "";
    recycled.left = "";
    recycled.right = "";
    recycled.hasCursor = false;
    recycled.dirty = true;
    rows.push(recycled);
    termEl.appendChild(recycled.el);
    cursorRow++;
  } else {
    cursorRow++;
    ensureCursorRow();
  }
  cursorCol = 0;
}

function previousCodePointStart(text, index) {
  let start = index - 1;
  const low = text.charCodeAt(start);
  if (low >= 0xdc00 && low <= 0xdfff && start > 0) {
    const high = text.charCodeAt(start - 1);
    if (high >= 0xd800 && high <= 0xdbff) start--;
  }
  return start;
}

function writeCharacter(ch) {
  const row = rows[cursorRow];
  if (!row) return;

  // cursorCol is a UTF-16 offset; surrogate pairs are replaced as one code point.
  const oldLength = cursorCol < row.text.length
    ? (row.text.charCodeAt(cursorCol) >= 0xd800 &&
       row.text.charCodeAt(cursorCol) <= 0xdbff &&
       row.text.charCodeAt(cursorCol + 1) >= 0xdc00 &&
       row.text.charCodeAt(cursorCol + 1) <= 0xdfff ? 2 : 1)
    : 0;
  const gap = cursorCol > row.text.length
    ? " ".repeat(cursorCol - row.text.length)
    : "";
  const offset = Math.min(cursorCol, row.text.length);
  row.text = row.text.slice(0, offset) + gap + ch + row.text.slice(offset + oldLength);
  cursorCol = offset + gap.length + ch.length;
}

function eraseLine(params) {
  const row = rows[cursorRow];
  if (!row) return false;
  const mode = params === "" ? 0 : Number(params);
  if (mode === 0) {
    row.text = row.text.slice(0, cursorCol);
    return true;
  }
  if (mode === 2) {
    // Erase the row without moving the cursor column.
    row.text = " ".repeat(cursorCol);
    return true;
  }
  return false;
}

function finalizeCursorRow() {
  const row = rows[cursorRow];
  if (!row) return;
  row.left = row.text;
  row.right = "";
  row.hasCursor = false;
  row.dirty = true;
}

function executeCSI(finalChar, params) {
  if (finalChar === "J" && params === "2") {
    // The kernel normally follows ED2 with CUP; resetting here is convenient
    // and matches the current NodeDOS clear-screen sequence.
    resetTerminal();
    return true;
  }
  if (finalChar === "H" && (params === "" || params === "1" || params === "1;1")) {
    finalizeCursorRow();
    cursorRow = 0;
    cursorCol = 0;
    ensureCursorRow();
    return true;
  }
  if (finalChar === "K") return eraseLine(params);
  return false;
}

function termWrite(text) {
  if (!text) return;
  const previousActiveRow = rows[cursorRow] || null;
  let changed = false;

  for (const ch of text) {
    if (escapeState === 1) {
      escapeState = ch === "[" ? 2 : 0;
      csiParams = "";
      continue;
    }

    if (escapeState === 2) {
      if ((ch >= "0" && ch <= "9") || ch === ";") {
        // Bound malformed escape sequences; unsupported ones are discarded.
        if (csiParams.length < 16) csiParams += ch;
        else escapeState = 0;
        continue;
      }
      escapeState = 0;
      if (executeCSI(ch, csiParams)) changed = true;
      csiParams = "";
      continue;
    }

    if (ch === "\x1b") {
      escapeState = 1;
      continue;
    }
    if (ch === "\n") {
      lineFeed();
      changed = true;
      continue;
    }
    if (ch === "\r") {
      cursorCol = 0;
      changed = true;
      continue;
    }
    if (ch === "\b") {
      if (cursorCol > 0) {
        cursorCol = previousCodePointStart(rows[cursorRow].text, cursorCol);
      }
      changed = true;
      continue;
    }
    if (ch === "\t") {
      const nextStop = (Math.floor(cursorCol / 8) + 1) * 8;
      while (cursorCol < nextStop) writeCharacter(" ");
      changed = true;
      continue;
    }
    if (ch.charCodeAt(0) < 0x20 || ch === "\x7f") continue;

    writeCharacter(ch);
    changed = true;
  }

  const activeRow = rows[cursorRow] || null;
  if (previousActiveRow && previousActiveRow !== activeRow &&
      previousActiveRow.el.parentNode === termEl) {
    previousActiveRow.left = previousActiveRow.text;
    previousActiveRow.right = "";
    previousActiveRow.hasCursor = false;
    previousActiveRow.dirty = true;
  }

  if (activeRow) {
    activeRow.left = activeRow.text.slice(0, cursorCol);
    activeRow.right = activeRow.text.slice(cursorCol);
    activeRow.hasCursor = true;
    activeRow.dirty = true;
    changed = true;
  }

  if (changed) scheduleRender();
}

/* --- WebAssembly boundary --- */
let kernel = null;
let wasmBytes = null;
let wasmBuffer = null;

function sendByte(byte) {
  if (kernel) kernel.exports.kernel_input_byte(byte & 0xff);
}

function sendText(text) {
  if (!kernel || !text) return;
  const bytes = encoder.encode(text);
  for (let i = 0; i < bytes.length; i++) {
    kernel.exports.kernel_input_byte(bytes[i]);
  }
}

async function loadKernelBytes() {
  if (window.NODEDOS_KERNEL_B64) {
    const binary = atob(window.NODEDOS_KERNEL_B64);
    const bytes = new Uint8Array(binary.length);
    for (let i = 0; i < binary.length; i++) bytes[i] = binary.charCodeAt(i);
    return bytes;
  }

  const response = await fetch("../build/kernel.wasm");
  if (!response.ok) throw new Error("kernel.wasm not found");
  return new Uint8Array(await response.arrayBuffer());
}

function focusKbd() {
  kbd.focus({ preventScroll: true });
}

kbd.addEventListener("focus", () => screenEl.classList.add("keyboard-focus"));
kbd.addEventListener("blur", () => screenEl.classList.remove("keyboard-focus"));

async function boot() {
  termWrite("NodeDOS host: loading kernel.wasm ...\n");
  try {
    const bytes = await loadKernelBytes();
    let instance;
    const imports = {
      host: {
        term_write: (ptr, len) => {
          const memoryBuffer = instance.exports.memory.buffer;
          if (memoryBuffer !== wasmBuffer) {
            wasmBuffer = memoryBuffer;
            wasmBytes = new Uint8Array(memoryBuffer);
          }
          const start = ptr >>> 0;
          const length = len >>> 0;
          if (start + length > wasmBytes.byteLength) {
            throw new RangeError("kernel term_write range is outside WASM memory");
          }
          let chunk = decoder.decode(wasmBytes.subarray(start, start + length), { stream: true });
          chunk = chunk.replace(/\x1b\]778;([^\x07]*)\x07/g, (m, value) => {
            try { localStorage.setItem("nodedos_fs", value); } catch (e) {}
            return "";
          });
          chunk = chunk.replace(/\x1b\]777;([^\x07]*)\x07/g, (m, value) => {
            window.dispatchEvent(new CustomEvent("nodedos:theme", { detail: value }));
            return "";
          });
          termWrite(chunk);
        },
        clock_ms: () => Date.now(),
        reboot: () => { location.reload(); },
        poweroff: () => {
          document.body.innerHTML =
            "<div style='height:100%;display:flex;align-items:center;" +
            "justify-content:center;background:#000;color:#57c785;" +
            "font:16px ui-monospace,monospace;text-align:center'>" +
            "NodeDOS powered off.<br>Tap to boot again.</div>";
          document.body.addEventListener("click", () => location.reload());
        },
      },
    };

    const result = await WebAssembly.instantiate(bytes, imports);
    instance = result.instance;
    kernel = instance;
    decoder.decode(); // Flush any incomplete UTF-8 sequence from the previous stream.
    resetTerminal();
    instance.exports.kernel_boot();
    try {
      const dump = localStorage.getItem("nodedos_fs");
      if (dump) {
        const entries = dump.split("\x1e").filter(Boolean).map(r => r.split("\t"))
          .sort((a, b) => a[0].split("/").length - b[0].split("/").length);
        for (const [path, kind, content] of entries) {
          if (kind === "d") sendText("mkdir " + path + "\n");
          else if (content) {
            const text = content.replace(/\\n/g, "\n").replace(/\\t/g, "\t").replace(/\\\\/g, "\\");
            const lines = text.split("\n");
            lines.forEach((ln, i) => {
              const safe = ln.replace(/'/g, "");
              sendText("echo '" + safe + "' " + (i === 0 ? ">" : ">>") + " " + path + "\n");
            });
          } else sendText("touch " + path + "\n");
        }
        sendText("clear\n");
      }
    } catch (e) {}
  } catch (error) {
    termWrite("\nPANIC: cannot load kernel: " + error.message + "\n");
    termWrite("Build it with `make` and serve the repo root over HTTP.\n");
  }

  // Avoid opening the mobile keyboard on page load; desktop gets immediate typing.
  if (!window.matchMedia || !window.matchMedia("(pointer: coarse)").matches) {
    focusKbd();
  }
}

/* --- physical and soft keyboard input --- */
screenEl.addEventListener("click", focusKbd);

kbd.addEventListener("keydown", (event) => {
  if (event.isComposing) return;
  const key = event.key;

  if (key === "Enter") {
    event.preventDefault();
    sendByte(10);
  } else if (key === "Backspace") {
    event.preventDefault();
    sendByte(127);
  } else if (key === "Tab") {
    event.preventDefault();
    sendByte(9);
  } else if (key === "Escape") {
    event.preventDefault();
    sendByte(27);
  } else if (key === "ArrowUp") {
    event.preventDefault();
    sendText("\x1b[A");
  } else if (key === "ArrowDown") {
    event.preventDefault();
    sendText("\x1b[B");
  } else if (event.ctrlKey && (key === "c" || key === "C")) {
    event.preventDefault();
    sendByte(3);
  } else if (event.ctrlKey && (key === "l" || key === "L")) {
    event.preventDefault();
    sendByte(12);
  } else if (key.length === 1 && !event.ctrlKey && !event.metaKey && !event.altKey) {
    event.preventDefault();
    sendText(key);
  }
});

// Android keyboards may emit keyCode 229 and deliver text through input instead.
kbd.addEventListener("input", (event) => {
  if (event.isComposing) {
    kbd.value = "";
    return;
  }
  if (event.inputType === "deleteContentBackward") {
    sendByte(127);
  } else if (event.inputType === "insertLineBreak" || event.inputType === "insertParagraph") {
    sendByte(10);
  } else if (event.data) {
    sendText(event.data);
  } else if (kbd.value) {
    sendText(kbd.value);
  }
  kbd.value = "";
});

for (const button of document.querySelectorAll("#keys button")) {
  button.addEventListener("click", () => {
    const key = button.dataset.key;
    if (key === "esc") sendByte(27);
    else if (key === "tab") sendByte(9);
    else if (key === "ctrl-c") sendByte(3);
    else if (key === "up") sendText("\x1b[A");
    else if (key === "down") sendText("\x1b[B");
    else if (key === "enter") sendByte(10);
    focusKbd();
  });
}

for (const button of document.querySelectorAll("#actions button")) {
  button.addEventListener("click", () => {
    sendText(button.dataset.cmd + "\n");
    focusKbd();
  });
}

/* --- visual viewport: resize the terminal above the soft keyboard --- */
function updateViewportHeight() {
  if (!window.visualViewport) return;
  document.documentElement.style.setProperty(
    "--app-height",
    window.visualViewport.height + "px",
  );
}

if (window.visualViewport) {
  window.visualViewport.addEventListener("resize", updateViewportHeight, { passive: true });
  updateViewportHeight();
}

screenEl.addEventListener("scroll", () => {
  const remaining = screenEl.scrollHeight - screenEl.scrollTop - screenEl.clientHeight;
  followTail = remaining < 24;
}, { passive: true });

/* --- boot menu: NodeDOS now, FreeDOS when the DOSBox image lands --- */
const bootMenu = document.getElementById("bootmenu");
const bootNote = document.getElementById("boot-note");
let booted = false;
function startNodeDOS() {
  if (booted) return;
  booted = true;
  bootMenu.hidden = true;
  // Let the desktop layer show itself and open the terminal window.
  window.dispatchEvent(new CustomEvent("nodedos:boot"));
  boot();
}

// Bridge for the desktop layer and its apps.
window.NodeDOSHost = { sendText, sendByte, focusKbd };
document.getElementById("boot-nodedos").addEventListener("click", startNodeDOS);
document.getElementById("boot-freedos").addEventListener("click", () => {
  // Boot original FreeDOS 1.4 in-place: js-dos player from CDN, bundle
  // embedded base64, so no GitHub Pages or separate page is needed.
  bootNote.textContent = "Loading FreeDOS 1.4 (js-dos emulator)...";
  const overlay = document.createElement("div");
  overlay.id = "freedos-overlay";
  overlay.style.cssText = "position:fixed;inset:0;z-index:10000;background:#0a0e12";
  const bar = document.createElement("div");
  bar.style.cssText = "display:flex;justify-content:space-between;align-items:center;" +
    "padding:8px 12px;color:#c9d4e0;font:14px ui-monospace,monospace";
  bar.innerHTML = "<span><b style='color:#57c785'>FreeDOS 1.4</b> original boot floppy</span>";
  const close = document.createElement("button");
  close.textContent = "Close";
  close.style.cssText = "min-height:40px;padding:6px 14px;background:#1c232e;" +
    "color:#e8f0fb;border:1px solid #3a4656;cursor:pointer";
  close.addEventListener("click", () => overlay.remove());
  bar.appendChild(close);
  const status = document.createElement("div");
  status.style.cssText = "padding:24px;color:#9aa8b8;font:14px ui-monospace,monospace";
  status.textContent = "Loading DOSBox emulator (a few MB, may take a while on roaming)...";
  const dosEl = document.createElement("div");
  dosEl.style.cssText = "width:100%;height:calc(100% - 56px)";
  overlay.append(bar, status, dosEl);
  document.body.appendChild(overlay);
  const CDNS = [
    "https://v8.js-dos.com/latest",
    "https://cdn.jsdelivr.net/npm/js-dos@8.5.4/dist",
    "https://unpkg.com/js-dos@8.5.4/dist",
  ];
  let cdnIndex = 0;
  const css = document.createElement("link");
  css.rel = "stylesheet";
  css.href = CDNS[0] + "/js-dos.css";
  document.head.appendChild(css);
  const script = document.createElement("script");
  script.src = CDNS[0] + "/js-dos.js";
  script.onload = () => {
    const bin = atob(window.FREEDOS_BUNDLE_B64);
    const bytes = new Uint8Array(bin.length);
    for (let i = 0; i < bin.length; i++) bytes[i] = bin.charCodeAt(i);
    const url = URL.createObjectURL(new Blob([bytes], { type: "application/zip" }));
    Dos(dosEl, { url: url }).then(() => { status.remove(); })
      .catch(() => { status.textContent = "Emulator failed to start. Try Chrome."; });
  };
  script.onerror = () => {
    cdnIndex++;
    if (cdnIndex < CDNS.length) {
      css.href = CDNS[cdnIndex] + "/js-dos.css";
      script.src = CDNS[cdnIndex] + "/js-dos.js";
      return;
    }
    bootNote.textContent = "FreeDOS: player blocked here. Open this file in Chrome.";
    overlay.remove();
  };
  document.head.appendChild(script);
});
document.addEventListener("keydown", (e) => {
  if (booted) return;
  if (e.key === "1" || e.key === "Enter") startNodeDOS();
  else if (e.key === "2") document.getElementById("boot-freedos").click();
});
