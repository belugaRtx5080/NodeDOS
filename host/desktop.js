// NodeDOS desktop layer: window manager, taskbar, workspaces and apps.
// Host-side UI only; the kernel still owns shell, filesystem and commands.
// Apps talk to the kernel by sending shell commands through the terminal.
"use strict";

(function () {
  const desktopEl = document.getElementById("desktop");
  if (!desktopEl) return;

  /* --- settings (persisted) --- */
  const SETTINGS_KEY = "nodedos-settings";
  // Tiny storage shim: durable widget state when embedded, memory otherwise.
  const memStore = {};
  const store = {
    get(key) {
      if (window.hatchWidget) return window.hatchWidget.getState({})[key] || null;
      try { return localStorage.getItem(key); } catch (e) {}
      return memStore[key] || null;
    },
    set(key, value) {
      if (window.hatchWidget) {
        const st = window.hatchWidget.getState({});
        st[key] = value;
        window.hatchWidget.setState(st);
      } else {
        memStore[key] = value;
        try { localStorage.setItem(key, value); } catch (e) {}
      }
    }
  };
  const settings = Object.assign(
    { accent: "#ffffff", glass: false, shade: "#000000", shader: "aurora" },
    JSON.parse(store.get(SETTINGS_KEY) || "{}")
  );
  function tones(hex) {
    const [r, g, b] = [1, 3, 5].map(i => parseInt(hex.slice(i, i + 2), 16) / 255);
    const mx = Math.max(r, g, b), mn = Math.min(r, g, b), d = mx - mn;
    const h = !d ? 0 : 60 * (mx === r ? ((g - b) / d + 6) % 6 : mx === g ? (b - r) / d + 2 : (r - g) / d + 4);
    const s = d ? d / (1 - Math.abs(mx + mn - 1)) : 0;
    const c = (k, l) => `hsl(${Math.round(h)} ${Math.round(s * k)}% ${l}%)`;
    return { "--accent": s < 0.08 ? "#ffffff" : c(90, 74), "--on-accent": "#000000",
      "--accent-container": c(45, 22), "--tone-1": c(14, 6), "--tone-2": c(16, 10),
      "--tone-3": c(18, 16), "--outline": c(16, 28) };
  }
  function applySettings() {
    for (const [k, v] of Object.entries(tones(settings.accent)))
      document.documentElement.style.setProperty(k, v);
    document.documentElement.style.setProperty("--desk-shade", settings.shade);
    document.body.classList.toggle("liquid-glass", !!settings.glass);
    store.set(SETTINGS_KEY, JSON.stringify(settings));
  }

  /* --- terminal bridge --- */
  function sendToTerminal(text) {
    openApp("terminal");
    if (window.NodeDOSHost && window.NodeDOSHost.sendText) {
      window.NodeDOSHost.sendText(text);
    }
  }

  /* --- app registry --- */
  const APPS = [
    { id: "terminal", title: "Terminal", glyph: ">_", build: buildTerminal },
    { id: "files", title: "Files", glyph: "▦", build: buildFiles },
    { id: "ide", title: "IDE", glyph: "{ }", build: buildIde },
    { id: "calculator", title: "Calculator", glyph: "=", build: buildCalculator },
    { id: "notes", title: "Notes", glyph: "≡", build: buildNotes },
    { id: "monitor", title: "System Monitor", glyph: "∿", build: buildMonitor },
    { id: "journal", title: "Journal", glyph: "☰", build: buildJournal },
    { id: "tasks", title: "Task Manager", glyph: "▤", build: buildTasks },
    { id: "settings", title: "Settings", glyph: "⚙", build: buildSettings },
    { id: "about", title: "About", glyph: "ⓘ", build: buildAbout },
  ];
  const appById = {};
  for (const app of APPS) appById[app.id] = app;

  /* --- window manager state --- */
  const windows = new Map(); // appId -> {el, workspace, minimized, maximized, prevRect}
  let currentWorkspace = 0;
  let zCounter = 10;
  let cascade = 0;

  const iconsEl = document.createElement("div");
  iconsEl.id = "desk-icons";
  const launcherEl = document.createElement("section");
  launcherEl.id = "launcher";
  launcherEl.hidden = true;
  launcherEl.setAttribute("aria-label", "Launcher");
  const taskbarEl = document.createElement("nav");
  taskbarEl.id = "taskbar";
  taskbarEl.setAttribute("aria-label", "Taskbar");
  desktopEl.append(iconsEl, launcherEl, taskbarEl);

  for (const app of APPS.slice(0, 5)) {
    const btn = document.createElement("button");
    btn.type = "button";
    btn.className = "desk-icon";
    btn.innerHTML = '<span class="glyph"></span><span></span>';
    btn.children[0].textContent = app.glyph;
    btn.children[1].textContent = app.title;
    btn.addEventListener("click", () => openApp(app.id));
    iconsEl.appendChild(btn);
  }

  /* --- taskbar --- */
  const startBtn = document.createElement("button");
  startBtn.id = "start-btn";
  startBtn.type = "button";
  startBtn.innerHTML = '<span class="glyph">◆</span><span>Menu</span>';
  startBtn.addEventListener("click", () => {
    launcherEl.hidden = !launcherEl.hidden;
    if (launcherEl.hidden) return;
    search.value = "";
    filterApps();
    if (matchMedia("(pointer: fine)").matches) search.focus();
  });

  const taskAppsEl = document.createElement("div");
  taskAppsEl.id = "task-apps";

  const wsSwitchEl = document.createElement("div");
  wsSwitchEl.id = "ws-switch";
  wsSwitchEl.setAttribute("aria-label", "Workspaces");
  const wsButtons = [];
  for (let i = 0; i < 4; i++) {
    const b = document.createElement("button");
    b.type = "button";
    b.textContent = String(i + 1);
    b.title = "Workspace " + (i + 1);
    // Phones show only the active workspace; tapping it cycles.
    b.addEventListener("click", () => switchWorkspace(innerWidth <= 640 ? (currentWorkspace + 1) % 4 : i));
    wsButtons.push(b);
    wsSwitchEl.appendChild(b);
  }

  const clockEl = document.createElement("div");
  clockEl.id = "clock";
  function tickClock() {
    const now = new Date();
    const hh = String(now.getHours()).padStart(2, "0");
    const mm = String(now.getMinutes()).padStart(2, "0");
    clockEl.innerHTML = hh + ":" + mm + "<br>" +
      now.toLocaleDateString(undefined, { day: "numeric", month: "short" });
  }
  tickClock();
  setInterval(tickClock, 10000);

  taskbarEl.append(startBtn, taskAppsEl, wsSwitchEl, clockEl);

  /* --- launcher --- */
  const launcherTitle = document.createElement("h2");
  launcherTitle.textContent = "NodeDOS 0.3.2 — applications";
  const launcherGrid = document.createElement("div");
  launcherGrid.className = "launcher-grid";
  for (const app of APPS) {
    const b = document.createElement("button");
    b.type = "button";
    b.className = "launcher-app";
    b.innerHTML = '<span class="glyph"></span><span></span>';
    b.children[0].textContent = app.glyph;
    b.children[1].textContent = app.title;
    b.addEventListener("click", () => {
      launcherEl.hidden = true;
      openApp(app.id);
    });
    launcherGrid.appendChild(b);
  }
  const search = document.createElement("input");
  search.type = "search";
  search.id = "launch-search";
  search.placeholder = "Search apps";
  search.setAttribute("aria-label", "Search apps");
  const items = [...launcherGrid.children];
  const filterApps = () => {
    const q = search.value.trim().toLowerCase();
    for (const b of items) b.hidden = !b.lastChild.textContent.toLowerCase().includes(q);
  };
  search.addEventListener("input", filterApps);
  search.addEventListener("keydown", (e) => {
    if (e.key === "Escape") launcherEl.hidden = true;
    const first = items.find(b => !b.hidden);
    if (e.key === "Enter" && first) first.click();
  });
  launcherEl.append(search, launcherTitle, launcherGrid);
  desktopEl.addEventListener("pointerdown", (e) => {
    if (!launcherEl.hidden && !launcherEl.contains(e.target) &&
        !taskbarEl.contains(e.target)) {
      launcherEl.hidden = true;
    }
  });

  /* --- window operations --- */
  function focusWindow(win) {
    for (const w of windows.values()) w.el.classList.remove("focused");
    win.el.classList.add("focused");
    win.el.style.zIndex = String(++zCounter);
    refreshTaskbar();
  }

  function refreshTaskbar() {
    wsButtons.forEach((b, i) => b.classList.toggle("active", i === currentWorkspace));
    taskAppsEl.textContent = "";
    for (const [id, win] of windows) {
      if (win.closed) continue;
      const app = appById[id];
      const b = document.createElement("button");
      b.type = "button";
      b.className = "task-btn" +
        (win.el.classList.contains("focused") && !win.minimized ? " active" : "") +
        (win.minimized ? " minimized" : "");
      b.innerHTML = '<span class="glyph"></span><span></span>';
      b.children[0].textContent = app.glyph;
      b.children[1].textContent = app.title;
      b.title = app.title + " (workspace " + (win.workspace + 1) + ")";
      b.addEventListener("click", () => {
        if (win.workspace !== currentWorkspace) switchWorkspace(win.workspace);
        if (win.minimized) {
          win.minimized = false;
          win.el.hidden = false;
          focusWindow(win);
        } else if (win.el.classList.contains("focused")) {
          win.minimized = true;
          win.el.hidden = true;
          refreshTaskbar();
        } else {
          focusWindow(win);
        }
      });
      taskAppsEl.appendChild(b);
    }
  }

  function switchWorkspace(index) {
    currentWorkspace = index;
    for (const win of windows.values()) {
      win.el.hidden = win.closed || win.minimized || win.workspace !== index;
    }
    refreshTaskbar();
  }

  function closeWindow(id) {
    const win = windows.get(id);
    if (!win) return;
    win.closed = true;
    win.minimized = false;
    win.el.hidden = true;
    refreshTaskbar();
    refreshTaskManager();
  }

  function openApp(id) {
    let win = windows.get(id);
    if (!win) {
      win = createWindow(appById[id]);
      windows.set(id, win);
    }
    if (win.closed) {
      win.closed = false;
      win.workspace = currentWorkspace;
    }
    if (win.workspace !== currentWorkspace) switchWorkspace(win.workspace);
    win.minimized = false;
    win.el.hidden = false;
    focusWindow(win);
    refreshTaskManager();
    if (id === "terminal" && window.NodeDOSHost) window.NodeDOSHost.focusKbd();
    return win;
  }

  function createWindow(app) {
    const el = document.createElement("section");
    el.className = "win";
    el.setAttribute("aria-label", app.title);
    const small = window.innerWidth <= 640;
    cascade = (cascade + 1) % 6;
    el.style.left = (small ? 6 : 90 + cascade * 34) + "px";
    el.style.top = (small ? 10 : 50 + cascade * 30) + "px";
    el.style.width = (small ? window.innerWidth - 12 : Math.min(640, window.innerWidth - 160)) + "px";
    el.style.height = (small ? Math.round(window.innerHeight * 0.72) : Math.min(480, window.innerHeight - 160)) + "px";

    const head = document.createElement("div");
    head.className = "win-head";
    const traffic = document.createElement("div");
    traffic.className = "traffic";
    const mkBtn = (cls, label, glyph) => {
      const b = document.createElement("button");
      b.type = "button";
      b.className = cls;
      b.title = label;
      b.setAttribute("aria-label", label);
      b.textContent = glyph;
      return b;
    };
    const closeBtn = mkBtn("tl-close", "Close", "×");
    const minBtn = mkBtn("tl-min", "Minimize", "−");
    const maxBtn = mkBtn("tl-max", "Maximize", "+");
    traffic.append(closeBtn, minBtn, maxBtn);
    const title = document.createElement("span");
    title.className = "win-title";
    title.textContent = app.title;
    head.append(traffic, title);

    const body = document.createElement("div");
    body.className = "win-body";
    app.build(body);

    el.append(head, body);
    desktopEl.insertBefore(el, launcherEl);

    const win = {
      el, body, workspace: currentWorkspace,
      minimized: false, maximized: false, closed: false, prevRect: null,
    };

    closeBtn.addEventListener("click", () => closeWindow(app.id));
    minBtn.addEventListener("click", () => {
      win.minimized = true;
      el.hidden = true;
      refreshTaskbar();
      refreshTaskManager();
    });
    maxBtn.addEventListener("click", () => {
      if (win.maximized) {
        win.maximized = false;
        el.classList.remove("maximized");
        if (win.prevRect) {
          el.style.left = win.prevRect.left;
          el.style.top = win.prevRect.top;
          el.style.width = win.prevRect.width;
          el.style.height = win.prevRect.height;
        }
      } else {
        win.prevRect = {
          left: el.style.left, top: el.style.top,
          width: el.style.width, height: el.style.height,
        };
        win.maximized = true;
        el.classList.add("maximized");
      }
      focusWindow(win);
    });
    el.addEventListener("pointerdown", () => focusWindow(win));

    // Dragging via pointer events; works with mouse and touch.
    head.addEventListener("pointerdown", (e) => {
      if (e.target.closest(".traffic") || win.maximized) return;
      focusWindow(win);
      const rect = el.getBoundingClientRect();
      const dx = e.clientX - rect.left;
      const dy = e.clientY - rect.top;
      head.setPointerCapture(e.pointerId);
      const move = (ev) => {
        const maxLeft = window.innerWidth - 80;
        const maxTop = window.innerHeight - 90;
        el.style.left = Math.min(Math.max(ev.clientX - dx, -rect.width + 90), maxLeft) + "px";
        el.style.top = Math.min(Math.max(ev.clientY - dy, 0), maxTop) + "px";
      };
      const up = () => {
        head.removeEventListener("pointermove", move);
        head.removeEventListener("pointerup", up);
        head.removeEventListener("pointercancel", up);
      };
      head.addEventListener("pointermove", move);
      head.addEventListener("pointerup", up);
      head.addEventListener("pointercancel", up);
    });

    return win;
  }

  /* --- small DOM helpers for apps --- */
  function note(body, text) {
    const p = document.createElement("p");
    p.className = "app-note";
    p.textContent = text;
    body.appendChild(p);
    return p;
  }
  function cmdButton(body, label, command) {
    const b = document.createElement("button");
    b.type = "button";
    b.className = "app-btn";
    b.textContent = label;
    b.addEventListener("click", () => sendToTerminal(command + "\n"));
    body.appendChild(b);
    return b;
  }
  function meter(body, label) {
    const wrap = document.createElement("div");
    wrap.className = "meter";
    const lab = document.createElement("label");
    const name = document.createElement("span");
    name.textContent = label;
    const value = document.createElement("span");
    lab.append(name, value);
    const track = document.createElement("div");
    track.className = "track";
    const fill = document.createElement("div");
    fill.className = "fill";
    track.appendChild(fill);
    wrap.append(lab, track);
    body.appendChild(wrap);
    return {
      set(pct, text) {
        fill.style.width = Math.min(100, Math.max(0, pct)) + "%";
        value.textContent = text;
      },
    };
  }

  /* --- apps --- */
  function buildTerminal(body) {
    body.classList.add("term-body");
    // Reuse the existing terminal elements owned by host.js.
    const screen = document.getElementById("screen");
    const keys = document.getElementById("keys");
    if (screen) body.appendChild(screen);
    if (keys) body.appendChild(keys);
  }

  function buildFiles(body) {
    note(body, "Files live in the kernel RAMFS. These buttons run shell commands in the terminal.");
    cmdButton(body, "List files (ls)", "ls");
    cmdButton(body, "Tree", "tree");
    cmdButton(body, "Home", "cd /home/user && ls");
    cmdButton(body, "Root", "cd / && ls");
    cmdButton(body, "Up one level", "cd .. && pwd");
    cmdButton(body, "Read readme", "cat /home/user/readme.txt");
    cmdButton(body, "Disk usage (free)", "free");
  }

  function buildIde(body) {
    note(body, "Syntax highlight, autocomplete and symbol bar by file extension.");
    const nameInput = document.createElement("input");
    nameInput.className = "app-input";
    nameInput.value = "index.html";
    nameInput.setAttribute("aria-label", "File name");
    nameInput.style.marginBottom = "8px";
    const langLabel = document.createElement("div");
    langLabel.className = "ide-lang";
    const wrap = document.createElement("div");
    wrap.className = "ide-wrap";
    const lines = document.createElement("div");
    lines.className = "ide-lines";
    const code = document.createElement("textarea");
    code.className = "app-area ide-code";
    code.value = "<!DOCTYPE html>\n<html>\n<body>\n<h1>Hello NodeDOS</h1>\n</body>\n</html>";
    code.spellcheck = false;
    const preview = document.createElement("pre");
    preview.className = "ide-preview";
    const suggest = document.createElement("div");
    suggest.className = "ide-suggest";
    const symbols = document.createElement("div");
    symbols.className = "ide-symbols";
    const LANGS = {
      html: { name: "HTML", words: ["html","head","body","div","span","h1","p","a","button","input","script","style","link","meta","title","section","header","footer","nav","main","ul","li","img","form","label","table","canvas"],
              symbols: ["<",">","</","/>","=",'"',"'","!","-","/","&",";","#","."] },
      css: { name: "CSS", words: ["color","background","display","flex","grid","margin","padding","border","border-radius","font-size","width","height","position","absolute","relative","justify-content","align-items","gap","transition","transform","opacity","box-shadow"],
             symbols: ["{","}",":",";",".","#","(",")","%","px","rem","var(--)",">","+","~"] },
      js: { name: "JavaScript", words: ["const","let","function","return","if","else","for","while","document","querySelector","addEventListener","console.log","await","async","new","class","import","export","=>","true","false","null"],
            symbols: ["{","}","(",")","[","]","=>","=","===","!==","&&","||",";",".",",","`","${}"] },
      c: { name: "C", words: ["int","char","void","return","if","else","for","while","struct","static","const","sizeof","printf","include","define","unsigned","NULL"],
           symbols: ["{","}","(",")","[","]",";","*","&","->","#","<",">","=","++","--"] },
      rs: { name: "Rust", words: ["fn","let","mut","pub","struct","impl","match","if","else","for","while","return","println!","use","mod","enum","Option","Result","Some","None","Ok","Err"],
            symbols: ["{","}","(",")","[","]",";","::","->","=>","&","*","<",">","!","?"] },
      py: { name: "Python", words: ["def","return","if","elif","else","for","while","import","from","class","print","len","range","True","False","None","lambda","with","as"],
            symbols: [":","(",")","[","]","{","}","=","==","!=","#",".",",","'"] },
      txt: { name: "Text", words: [], symbols: [".",",","!","?","-",":",";"] }
    };
    const lang = () => LANGS[(nameInput.value.split(".").pop() || "txt").toLowerCase()] || LANGS.txt;
    const esc = (t) => t.replace(/&/g,"&amp;").replace(/</g,"&lt;").replace(/>/g,"&gt;");
    function highlight() {
      const L = lang();
      langLabel.textContent = "Language: " + L.name;
      let html = esc(code.value);
      html = html.replace(/(&lt;\/?)([a-zA-Z][\w-]*)/g, '$1<span class="tok-tag">$2</span>');
      html = html.replace(/(&quot;[^&]*?&quot;|"[^"\n]*"|'[^'\n]*')/g, '<span class="tok-str">$1</span>');
      for (const w of L.words) {
        const re = new RegExp("\\b(" + w.replace(/[.*+?^${}()|[\]\\]/g, "\\$&") + ")\\b", "g");
        html = html.replace(re, '<span class="tok-kw">$1</span>');
      }
      html = html.replace(/\b(\d+)\b/g, '<span class="tok-num">$1</span>');
      preview.innerHTML = html;
      // autocomplete: current word prefix
      const pos = code.selectionStart || 0;
      const before = code.value.slice(0, pos);
      const m = before.match(/[\w-]+$/);
      suggest.innerHTML = "";
      if (m && m[0].length >= 1) {
        for (const w of L.words.filter(x => x.startsWith(m[0]) && x !== m[0]).slice(0, 8)) {
          const b = document.createElement("button");
          b.type = "button"; b.textContent = w;
          b.addEventListener("click", () => {
            code.value = code.value.slice(0, pos - m[0].length) + w + code.value.slice(pos);
            code.focus(); syncLines();
          });
          suggest.appendChild(b);
        }
      }
      symbols.innerHTML = "";
      for (const sym of L.symbols) {
        const b = document.createElement("button");
        b.type = "button"; b.textContent = sym;
        b.addEventListener("click", () => {
          const p0 = code.selectionStart || code.value.length;
          code.value = code.value.slice(0, p0) + sym + code.value.slice(p0);
          code.focus(); code.selectionStart = code.selectionEnd = p0 + sym.length;
          syncLines();
        });
        symbols.appendChild(b);
      }
    }
    const syncLines = () => {
      const count = code.value.split("\n").length;
      let text = "";
      for (let i = 1; i <= count; i++) text += i + "\n";
      lines.textContent = text;
      lines.scrollTop = code.scrollTop;
      highlight();
    };
    code.addEventListener("input", syncLines);
    code.addEventListener("scroll", syncLines);
    nameInput.addEventListener("input", syncLines);
    code.addEventListener("keydown", (e) => {
      const pairs = { "(": ")", "[": "]", "{": "}", '"': '"', "'": "'" };
      if (e.key === "Tab") {
        e.preventDefault();
        const p0 = code.selectionStart;
        code.value = code.value.slice(0, p0) + "  " + code.value.slice(p0);
        code.selectionStart = code.selectionEnd = p0 + 2;
        syncLines();
      } else if (pairs[e.key]) {
        e.preventDefault();
        const p0 = code.selectionStart;
        code.value = code.value.slice(0, p0) + e.key + pairs[e.key] + code.value.slice(p0);
        code.selectionStart = code.selectionEnd = p0 + 1;
        syncLines();
      } else if (e.key === "Enter") {
        const p0 = code.selectionStart;
        const lineStart = code.value.lastIndexOf("\n", p0 - 1) + 1;
        const indent = (code.value.slice(lineStart, p0).match(/^\s*/) || [""])[0];
        if (indent) {
          e.preventDefault();
          code.value = code.value.slice(0, p0) + "\n" + indent + code.value.slice(p0);
          code.selectionStart = code.selectionEnd = p0 + 1 + indent.length;
          syncLines();
        }
      }
    });
    wrap.append(lines, code);
    const save = document.createElement("button");
    save.type = "button";
    save.className = "app-btn";
    save.textContent = "Save to RAMFS + sync";
    save.style.marginTop = "10px";
    save.addEventListener("click", () => {
      const file = (nameInput.value || "hello.txt").replace(/[^\w.\/-]/g, "_");
      code.value.split("\n").forEach((row, i) => {
        const clean = row.replace(/["\\$`]/g, "'");
        sendToTerminal('echo "' + clean + '" ' + (i === 0 ? ">" : ">>") + " " + file + "\n");
      });
      sendToTerminal("sync\ncat " + file + "\n");
    });
    body.append(nameInput, langLabel, wrap, preview, suggest, symbols, save);
    syncLines();
  }

  function buildCalculator(body) {
    const display = document.createElement("div");
    display.className = "calc-display";
    display.textContent = "0";
    const grid = document.createElement("div");
    grid.className = "calc-grid";
    let expr = "";
    const keys = ["C", "(", ")", "/",
                  "7", "8", "9", "*",
                  "4", "5", "6", "-",
                  "1", "2", "3", "+",
                  "0", ".", "%", "="];
    for (const key of keys) {
      const b = document.createElement("button");
      b.type = "button";
      b.textContent = key;
      if (key === "=") b.className = "eq";
      b.addEventListener("click", () => {
        if (key === "C") expr = "";
        else if (key === "=") {
          const result = evaluate(expr);
          expr = result === null ? "" : String(result);
          display.textContent = result === null ? "Error" : expr;
          return;
        } else expr += key;
        display.textContent = expr || "0";
      });
      grid.appendChild(b);
    }
    body.append(display, grid);

    // Small recursive-descent evaluator: + - * / % and parentheses.
    function evaluate(src) {
      let pos = 0;
      function parseExpr() {
        let value = parseTerm();
        while (src[pos] === "+" || src[pos] === "-") {
          const op = src[pos++];
          const rhs = parseTerm();
          value = op === "+" ? value + rhs : value - rhs;
        }
        return value;
      }
      function parseTerm() {
        let value = parseFactor();
        while (src[pos] === "*" || src[pos] === "/" || src[pos] === "%") {
          const op = src[pos++];
          const rhs = parseFactor();
          value = op === "*" ? value * rhs : op === "/" ? value / rhs : value % rhs;
        }
        return value;
      }
      function parseFactor() {
        if (src[pos] === "(") {
          pos++;
          const value = parseExpr();
          if (src[pos] === ")") pos++;
          return value;
        }
        if (src[pos] === "-") { pos++; return -parseFactor(); }
        let num = "";
        while (pos < src.length && /[0-9.]/.test(src[pos])) num += src[pos++];
        return parseFloat(num);
      }
      if (!src) return null;
      const value = parseExpr();
      if (pos !== src.length || !isFinite(value)) return null;
      return Math.round(value * 1e10) / 1e10;
    }
  }

  function buildNotes(body) {
    note(body, "Notes are stored locally in this browser.");
    const area = document.createElement("textarea");
    area.className = "app-area";
    area.placeholder = "Write something...";
    area.value = store.get("nodedos-notes") || "";
    area.addEventListener("input", () => {
      store.set("nodedos-notes", area.value);
    });
    body.appendChild(area);
  }

  function buildMonitor(body) {
    note(body, "Live host metrics. Kernel RAMFS figures come from the `free` command.");
    const cpu = meter(body, "CPU (frame-time estimate)");
    const heap = meter(body, "JS heap");
    const ram = meter(body, "RAMFS nodes (placeholder)");
    const disk = meter(body, "Disk image (placeholder)");
    cmdButton(body, "Kernel free", "free");
    cmdButton(body, "Kernel ps", "ps");
    cmdButton(body, "Uptime", "uptime");

    // Estimate load from requestAnimationFrame frame times.
    let last = performance.now();
    let frameMs = 16.7;
    function sample(now) {
      frameMs = frameMs * 0.9 + (now - last) * 0.1;
      last = now;
      const win = windows.get("monitor");
      if (win && !win.closed && !win.minimized &&
          win.workspace === currentWorkspace && !desktopEl.hidden) {
        requestAnimationFrame(sample);
      }
    }
    requestAnimationFrame(sample);
    setInterval(() => {
      const win = windows.get("monitor");
      if (!win || win.closed || win.minimized || desktopEl.hidden) return;
      const fps = Math.min(240, Math.round(1000 / Math.max(frameMs, 0.1)));
      cpu.set(Math.min(100, frameMs / 33.4 * 100),
              frameMs.toFixed(1) + " ms/frame, ~" + fps + " fps");
      if (performance.memory) {
        const used = performance.memory.usedJSHeapSize;
        const limit = performance.memory.jsHeapSizeLimit;
        heap.set(used / limit * 100,
                 (used / 1048576).toFixed(1) + " / " + (limit / 1048576).toFixed(0) + " MB");
      } else {
        heap.set(0, "not exposed by this browser");
      }
      ram.set(18, "see `free` in terminal");
      disk.set(4, "OPFS NodeFS arrives in a later version");
    }, 600);
  }

  function buildJournal(body) {
    note(body, "The kernel journal records boot events, commands and errors " +
               "with timestamps and severity. More entries per second as the " +
               "kernel grows means more of it is instrumented.");
    cmdButton(body, "Show journal", "journal");
    cmdButton(body, "Errors only", "journal --errors");
    cmdButton(body, "Warnings", "journal --sort=level");
    cmdButton(body, "Entry count", "journal | wc");
    cmdButton(body, "Last 20", "journal --tail=20");
    cmdButton(body, "Stats", "journal --stats");
    cmdButton(body, "Rate (keeps history)", "journal --rate");
    cmdButton(body, "Boot log (dmesg)", "dmesg");
  }

  let taskListEl = null;
  function buildTasks(body) {
    note(body, "Open windows across all workspaces.");
    taskListEl = document.createElement("div");
    body.appendChild(taskListEl);
    refreshTaskManager();
  }
  function refreshTaskManager() {
    if (!taskListEl) return;
    taskListEl.textContent = "";
    let any = false;
    for (const [id, win] of windows) {
      if (win.closed) continue;
      any = true;
      const row = document.createElement("div");
      row.className = "task-row";
      const label = document.createElement("span");
      label.textContent = appById[id].title + " — workspace " + (win.workspace + 1) +
        (win.minimized ? " (minimized)" : "");
      const close = document.createElement("button");
      close.type = "button";
      close.className = "app-btn";
      close.textContent = "Close";
      close.style.margin = "0";
      close.addEventListener("click", () => closeWindow(id));
      row.append(label, close);
      taskListEl.appendChild(row);
    }
    if (!any) note(taskListEl, "No open windows.");
  }

  function buildSettings(body) {
    const row = (labelText, control) => {
      const r = document.createElement("div");
      r.className = "setting-row";
      const lab = document.createElement("span");
      lab.textContent = labelText;
      r.append(lab, control);
      body.appendChild(r);
    };

    const accent = document.createElement("input");
    accent.type = "color";
    accent.value = settings.accent;
    accent.addEventListener("input", () => {
      settings.accent = accent.value;
      applySettings();
    });
    accent.id = "seed-input";
    row("Seed color", accent);
    const preview = document.createElement("div");
    preview.id = "tones";
    for (const k of ["--accent", "--accent-container", "--tone-3", "--tone-2", "--tone-1"]) {
      const dot = document.createElement("i");
      dot.style.background = `var(${k})`;
      preview.appendChild(dot);
    }
    row("Tonal palette", preview);

    const shade = document.createElement("select");
    for (const [name, value] of [["Graphite", "#10151c"], ["Slate", "#141a22"],
                                 ["Charcoal", "#0c0d10"], ["Deep blue-grey", "#101722"]]) {
      const opt = document.createElement("option");
      opt.value = value;
      opt.textContent = name;
      shade.appendChild(opt);
    }
    shade.value = settings.shade;
    shade.addEventListener("change", () => {
      settings.shade = shade.value;
      applySettings();
    });
    row("Wallpaper shade", shade);

    const glassWrap = document.createElement("label");
    glassWrap.className = "switch";
    const glass = document.createElement("input");
    glass.type = "checkbox";
    glass.checked = !!settings.glass;
    const knob = document.createElement("span");
    knob.className = "knob";
    glassWrap.append(glass, knob);
    glass.addEventListener("change", () => {
      settings.glass = glass.checked;
      applySettings();
    });
    row("Liquid glass (joke)", glassWrap);

    const shader = document.createElement("select");
    for (const [name, value] of [["Aurora shader", "aurora"],
                                 ["Grid shader", "grid"], ["Off", "off"]]) {
      const opt = document.createElement("option");
      opt.value = value;
      opt.textContent = name;
      shader.appendChild(opt);
    }
    shader.value = settings.shader || "aurora";
    shader.addEventListener("change", () => {
      settings.shader = shader.value;
      applySettings();
      startShader();
    });
    row("Wallpaper shader", shader);
    note(body, "Settings persist in this browser.");
  }

  function buildAbout(body) {
    const lines = [
      ["NodeDOS", "0.3.2 (wasm32)"],
      ["Kernel", "C, freestanding, compiled to WebAssembly"],
      ["Shell", "built-in, pipes and redirects"],
      ["Filesystem", "RAMFS in-kernel; journaling NodeFS in progress"],
      ["Desktop", "minimal window manager, 4 workspaces"],
      ["Team", "user + Muse + Claude + ChatGPT + Mistral + Kimi"],
    ];
    for (const [key, value] of lines) {
      const r = document.createElement("div");
      r.className = "task-row";
      const k = document.createElement("span");
      k.textContent = key;
      k.style.color = "var(--dim)";
      const v = document.createElement("span");
      v.textContent = value;
      v.style.textAlign = "right";
      r.append(k, v);
      body.appendChild(r);
    }
    cmdButton(body, "neofetch", "neofetch");
    cmdButton(body, "clawd", "clawd");
    cmdButton(body, "mus", "mus");
  }


  /* --- WebGL wallpaper shader (aurora / grid), pauses when hidden --- */
  const shaderCanvas = document.createElement("canvas");
  shaderCanvas.id = "desk-shader";
  desktopEl.prepend(shaderCanvas);
  let shaderRaf = 0;
  function startShader() {
    cancelAnimationFrame(shaderRaf);
    const mode = settings.shader || "aurora";
    shaderCanvas.style.display = mode === "off" ? "none" : "block";
    if (mode === "off") return;
    const gl = shaderCanvas.getContext("webgl", { antialias: false });
    if (!gl) { shaderCanvas.style.display = "none"; return; }
    const vs = "attribute vec2 p; void main(){ gl_Position = vec4(p,0.,1.); }";
    const fsAurora = `precision mediump float;
      uniform float t; uniform vec2 r; uniform vec3 accent;
      void main(){
        vec2 uv = gl_FragCoord.xy / r;
        float wave = sin(uv.x*4.0 + t*0.25) * 0.12
                   + sin(uv.x*9.0 - t*0.17) * 0.05;
        float band = smoothstep(0.55, 0.0, abs(uv.y - 0.72 - wave));
        float band2 = smoothstep(0.4, 0.0, abs(uv.y - 0.45 + wave*1.4));
        vec3 base = vec3(0.0);
        vec3 col = base + accent * band * 0.20
                 + accent * band2 * 0.07;
        float vig = smoothstep(1.25, 0.35, length(uv - 0.5));
        gl_FragColor = vec4(col * (0.55 + 0.45*vig), 1.0);
      }`;
    const fsGrid = `precision mediump float;
      uniform float t; uniform vec2 r; uniform vec3 accent;
      void main(){
        vec2 uv = gl_FragCoord.xy / r;
        vec2 g = abs(fract(uv * vec2(28.0, 18.0)) - 0.5);
        float line = smoothstep(0.48, 0.5, max(g.x, g.y));
        float pulse = 0.5 + 0.5 * sin(t*0.6 + uv.x*6.0 + uv.y*4.0);
        vec3 base = vec3(0.0);
        gl_FragColor = vec4(base + accent * line * (0.05 + 0.07*pulse), 1.0);
      }`;
    function compile(type, src) {
      const sh = gl.createShader(type);
      gl.shaderSource(sh, src);
      gl.compileShader(sh);
      return sh;
    }
    const prog = gl.createProgram();
    gl.attachShader(prog, compile(gl.VERTEX_SHADER, vs));
    gl.attachShader(prog, compile(gl.FRAGMENT_SHADER,
                                   mode === "grid" ? fsGrid : fsAurora));
    gl.linkProgram(prog);
    gl.useProgram(prog);
    const buf = gl.createBuffer();
    gl.bindBuffer(gl.ARRAY_BUFFER, buf);
    gl.bufferData(gl.ARRAY_BUFFER,
                  new Float32Array([-1,-1, 1,-1, -1,1, 1,1]), gl.STATIC_DRAW);
    const loc = gl.getAttribLocation(prog, "p");
    gl.enableVertexAttribArray(loc);
    gl.vertexAttribPointer(loc, 2, gl.FLOAT, false, 0, 0);
    const tLoc = gl.getUniformLocation(prog, "t");
    const rLoc = gl.getUniformLocation(prog, "r");
    const aLoc = gl.getUniformLocation(prog, "accent");
    const t0 = performance.now();
    let last = 0;
    function frame(now) {
      shaderRaf = requestAnimationFrame(frame);
      if (desktopEl.hidden || document.hidden) return;
      if (now - last < 33) return; /* cap at ~30 fps to save battery */
      last = now;
      const dpr = Math.min(window.devicePixelRatio || 1, 1.5);
      const w = Math.floor(innerWidth * dpr), h = Math.floor(innerHeight * dpr);
      if (shaderCanvas.width !== w || shaderCanvas.height !== h) {
        shaderCanvas.width = w;
        shaderCanvas.height = h;
        gl.viewport(0, 0, w, h);
      }
      gl.uniform1f(tLoc, (now - t0) / 1000);
      gl.uniform2f(rLoc, w, h);
      gl.uniform3fv(aLoc, [1, 3, 5].map(i => parseInt(settings.accent.slice(i, i + 2), 16) / 255));
      gl.drawArrays(gl.TRIANGLE_STRIP, 0, 4);
    }
    shaderRaf = requestAnimationFrame(frame);
  }

  window.addEventListener("nodedos:theme", (e) => {
    const v = e.detail === "mono" ? "#ffffff" : String(e.detail);
    if (!/^#[0-9a-f]{6}$/i.test(v)) return;
    settings.accent = v.toLowerCase();
    applySettings();
    const input = document.getElementById("seed-input");
    if (input) input.value = settings.accent;
  });

  /* --- boot integration --- */
  applySettings();
  refreshTaskbar();
  window.addEventListener("nodedos:boot", () => {
    desktopEl.hidden = false;
    const bar = document.getElementById("bar");
    if (bar) bar.style.display = "none";
    openApp("terminal");
    startShader();
  });

  // Exposed for debugging and future host integration.
  window.NodeDOSDesktop = { openApp, switchWorkspace, closeWindow };
})();

