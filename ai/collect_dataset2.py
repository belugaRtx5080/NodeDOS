#!/usr/bin/env python3
"""Collect Hankyu 2M looped dataset v2 (~40M byte tokens).

Composition target:
  code+docs          20M  MDN, permissive GitHub projects, man pages, NodeDOS
  conversation/SFT   10M  OASST1 (Apache-2.0), Dolly (CC-BY-SA), synthetic
                          varied dialogues + coding help with <think> tags
  math                4M  synthetic, step-by-step, many with <think> tags
  general English     6M  Project Gutenberg public-domain books

Output: ai/data2/train.txt + ai/data2/STATS.md
Downloads are cached in /tmp/hankyu-data2-cache (not in the repo).
No TinyStories. DailyDialog/EmpatheticDialogues are CC-BY-NC and are
deliberately NOT used. MDN prose is CC-BY-SA 2.5+ (attribution kept in
headers), MDN code samples CC0/MIT. GitHub repos are MIT/Apache/BSD.
"""
import gzip
import hashlib
import io
import json
import pathlib
import random
import re
import tarfile
import urllib.request

ROOT = pathlib.Path(__file__).resolve().parent.parent
OUT_DIR = ROOT / "ai" / "data2"
OUT = OUT_DIR / "train.txt"
STATS = OUT_DIR / "STATS.md"
CACHE = pathlib.Path("/tmp/hankyu-data2-cache")
UA = {"User-Agent": "Hankyu-dataset-collector/0.2 (NodeDOS project)"}

TARGETS = {"code+docs": 20_000_000, "conversation/SFT": 10_000_000,
           "math": 4_000_000, "general English": 6_000_000}

stats = []          # (category, source, bytes)
blocks = []         # (category, text)
seen_hashes = set()
notes = []


def clean(text):
    text = text.encode("ascii", "ignore").decode("ascii")
    text = text.replace("\r\n", "\n").replace("\t", "  ")
    lines = []
    for line in text.split("\n"):
        if len(line) > 2000:            # minified / base64 blobs
            continue
        lines.append(line.rstrip())
    text = "\n".join(lines)
    text = re.sub(r"\n{4,}", "\n\n\n", text)
    return text.strip()


def add(category, source, text, cap):
    """Clean, dedupe whole block, truncate at a blank-line boundary."""
    text = clean(text)
    if len(text) > cap:
        cut = text.rfind("\n\n", 0, cap)
        text = text[:cut if cut > cap * 0.8 else cap]
    h = hashlib.sha1(text[:4096].encode()).hexdigest()
    if h in seen_hashes or len(text) < 50:
        stats.append((category, source + " (skipped/dupe)", 0))
        return 0
    seen_hashes.add(h)
    blocks.append((category, text))
    stats.append((category, source, len(text) + 2))
    print(f"{category:18s} {source:55s} {len(text)+2:>9,}")
    return len(text) + 2


def fetch(url, name, timeout=120):
    CACHE.mkdir(parents=True, exist_ok=True)
    path = CACHE / name
    if path.exists() and path.stat().st_size > 0:
        return path.read_bytes()
    req = urllib.request.Request(url, headers=UA)
    with urllib.request.urlopen(req, timeout=timeout) as resp:
        data = resp.read()
    path.write_bytes(data)
    print(f"downloaded {name}: {len(data):,} bytes")
    return data


# ---------------------------------------------------------------- MDN
def collect_mdn(cap=5_700_000):
    """MDN en-US HTML/CSS/JS/API docs from mdn/content tarball."""
    try:
        data = fetch("https://codeload.github.com/mdn/content/tar.gz/refs/heads/main",
                     "mdn-content.tar.gz", timeout=300)
    except Exception as exc:
        notes.append(f"MDN download failed: {exc}")
        return 0
    wanted = ("files/en-us/web/html/", "files/en-us/web/css/",
              "files/en-us/web/javascript/", "files/en-us/web/api/",
              "files/en-us/learn_web_development/", "files/en-us/glossary/")
    total, chunks = 0, []
    with tarfile.open(fileobj=io.BytesIO(data), mode="r|gz") as tf:
        for m in tf:
            if total >= cap:
                break
            if not m.isfile() or not m.name.endswith("/index.md"):
                continue
            if not any(w in m.name for w in wanted) or m.size >= 120_000:
                continue
            # Deterministic ~1-in-2 sample so we span all sections.
            if int(hashlib.sha1(m.name.encode()).hexdigest(), 16) % 2:
                continue
            raw = tf.extractfile(m).read().decode("utf-8", "ignore")
            raw = re.sub(r"^---\n.*?\n---\n", "", raw, flags=re.S)
            if "```" not in raw and len(raw) < 800:
                continue
            title = m.name.split("files/en-us/")[-1].replace("/index.md", "")
            chunk = f"# MDN: {title}\n\n{raw}"
            chunks.append(chunk)
            total += len(chunk)
    header = ("<!-- MDN Web Docs by Mozilla Contributors, CC-BY-SA 2.5+; "
              "code samples CC0/MIT. Source: github.com/mdn/content -->\n\n")
    return add("code+docs", "MDN Web Docs (HTML/CSS/JS/API, CC-BY-SA)",
               header + "\n\n".join(chunks), cap)


# ------------------------------------------------------- GitHub projects
# (repo, branch, license, cap, path hints to prefer)
REPOS = [
    ("preactjs/preact", "main", "MIT", 700_000, ("src/", "README")),
    ("lit/lit", "main", "BSD-3", 900_000, ("packages/lit-html/src/", "packages/lit-element/src/", "README")),
    ("expressjs/express", "master", "MIT", 700_000, ("lib/", "examples/", "README")),
    ("sveltejs/svelte", "main", "MIT", 1_200_000, ("packages/svelte/src/", "documentation/", "README")),
    ("vuejs/core", "main", "MIT", 1_200_000, ("packages/runtime-core/src/", "packages/reactivity/src/", "packages/compiler-core/src/", "README")),
    ("facebook/react", "main", "MIT", 1_200_000, ("packages/react/src/", "packages/react-dom/src/", "README")),
    ("tailwindlabs/tailwindcss", "main", "MIT", 900_000, ("packages/tailwindcss/src/", "README")),
    ("microsoft/TypeScript", "main", "Apache-2.0", 1_200_000, ("src/lib/", "src/compiler/checker.ts", "README")),
    ("pallets/flask", "main", "BSD-3", 700_000, ("src/flask/", "examples/", "README", "docs/")),
    ("psf/requests", "main", "Apache-2.0", 500_000, ("src/requests/", "README", "docs/")),
    ("BurntSushi/ripgrep", "master", "MIT/Unlicense", 800_000, ("crates/core/", "crates/searcher/src/", "README", "GUIDE")),
    ("sharkdp/fd", "master", "MIT/Apache-2.0", 500_000, ("src/", "README")),
    ("hyprwm/Hyprland", "main", "BSD-3", 800_000, ("src/", "README")),
    ("neovim/neovim", "master", "Apache-2.0", 800_000, ("src/nvim/", "README", "runtime/doc/")),
]
CODE_EXT = (".js", ".ts", ".tsx", ".jsx", ".mjs", ".css", ".html", ".py",
            ".rs", ".c", ".h", ".cpp", ".hpp", ".md", ".txt", ".vim", ".lua")
SKIP = ("node_modules/", "dist/", "build/", ".min.", "snapshot", "fixture",
        "testdata", "__snapshots__", "package-lock", "yarn.lock", ".map")


def collect_github():
    total = 0
    for repo, branch, lic, cap, hints in REPOS:
        name = repo.replace("/", "-") + ".tar.gz"
        try:
            data = fetch(f"https://codeload.github.com/{repo}/tar.gz/refs/heads/{branch}",
                         name, timeout=300)
        except Exception as exc:
            notes.append(f"GitHub {repo} failed: {exc}")
            continue
        chunks, got = [], 0
        try:
            with tarfile.open(fileobj=io.BytesIO(data), mode="r:gz") as tf:
                members = []
                for m in tf.getmembers():
                    if not m.isfile() or m.size > 150_000 or m.size < 200:
                        continue
                    rel = "/".join(m.name.split("/")[1:])
                    if not rel.lower().endswith(CODE_EXT):
                        continue
                    if any(s_ in rel for s_ in SKIP):
                        continue
                    score = sum(2 for h in hints if h in rel)
                    if "/test" in rel or rel.startswith("test"):
                        score -= 1
                    members.append((score, rel, m.name, m.size))
            members.sort(key=lambda x: (-x[0], x[1]))
            selected, est = {}, 0
            for score, rel, name, size in members:
                if est >= cap:
                    break
                if score <= 0 and est > cap * 0.7:
                    continue
                selected[name] = rel
                est += size
            with tarfile.open(fileobj=io.BytesIO(data), mode="r|gz") as tf:
                for m in tf:
                    if m.name not in selected or not m.isfile():
                        continue
                    text = tf.extractfile(m).read().decode("utf-8", "ignore")
                    if text.count("\n") < 5:
                        continue
                    chunk = f"// {repo} ({lic}) {selected[m.name]}\n{text}"
                    chunks.append(chunk)
                    got += len(chunk)
        except Exception as exc:
            notes.append(f"GitHub {repo} extract failed: {exc}")
            continue
        total += add("code+docs", f"GitHub {repo} ({lic})",
                     "\n\n".join(chunks), cap)
    return total


# ------------------------------------------------------------- man pages
def strip_roff(text):
    lines = []
    for line in text.splitlines():
        m = re.match(r"^\.[A-Z][A-Za-z]*\s+(.*)$", line)
        if m:
            arg = m.group(1).strip().strip('"')
            if arg and not arg.replace(" ", "").isdigit():
                lines.append(arg)
            continue
        if line.startswith(".") or line.startswith("'"):
            continue
        line = re.sub(r"\\f[BIRP]|\\&|\\\*\(\w\w|\\.", "", line)
        lines.append(line.replace("\\-", "-"))
    return "\n".join(lines)


def collect_man(cap=2_000_000, salt=""):
    man_dir = pathlib.Path("/usr/share/man")
    chunks, total = [], 0
    files = sorted(man_dir.glob("man[1-8]/*.gz"),
                   key=lambda p: hashlib.sha1((salt+p.name).encode()).hexdigest())
    for path in files:
        if total >= cap:
            break
        try:
            raw = gzip.open(path, "rt", errors="ignore").read()
        except OSError:
            continue
        text = strip_roff(raw)
        if len(text) < 300:
            continue
        chunks.append(f"$ man {path.name.split('.')[0]}\n{text}")
        total += len(text)
    return add("code+docs", "Linux man pages (local system)", "\n\n".join(chunks), cap)


def collect_nodedos(cap=500_000):
    parts = []
    for p in [ROOT / "README.md", *sorted((ROOT / "docs").glob("*.md")),
              ROOT / "host" / "index.html", ROOT / "host" / "host.js",
              ROOT / "host" / "desktop.js", ROOT / "host" / "desktop.css",
              ROOT / "kernel" / "kernel.c"]:
        if p.exists():
            parts.append(f"// NodeDOS {p.relative_to(ROOT)}\n" +
                         p.read_text(errors="ignore"))
    text = "\n\n".join(parts)
    reps = max(1, cap // max(1, len(text)))
    return add("code+docs", f"NodeDOS own code/docs x{reps}", (text + "\n\n") * reps, cap)


def collect_python_stdlib(cap=800_000):
    base = pathlib.Path("/usr/lib/python3.12")
    chunks, total = [], 0
    files = sorted(base.glob("*.py"),
                   key=lambda p: hashlib.sha1(p.name.encode()).hexdigest())
    for p in files:
        if total >= cap:
            break
        if p.stat().st_size > 120_000 or p.name.startswith("test"):
            continue
        text = p.read_text(errors="ignore")
        chunks.append(f"# Python stdlib (PSF license) {p.name}\n{text}")
        total += len(text)
    return add("code+docs", "Python stdlib source (PSF)", "\n\n".join(chunks), cap)


# ------------------------------------------------------------ OASST1
def collect_oasst(cap=4_500_000):
    """English assistant conversations from OpenAssistant/oasst1 (Apache-2.0)."""
    try:
        meta = json.loads(fetch(
            "https://huggingface.co/api/datasets/OpenAssistant/oasst1/tree/main",
            "oasst1-tree.json"))
        names = [x["path"] for x in meta if x["path"].endswith(".jsonl.gz")]
        if not names:
            raise RuntimeError(f"no jsonl.gz in {names}")
        data = fetch("https://huggingface.co/datasets/OpenAssistant/oasst1/resolve/main/"
                     + names[0], "oasst1.jsonl.gz", timeout=300)
    except Exception as exc:
        notes.append(f"OASST1 failed: {exc}")
        return 0
    # File may be flat messages (parent_id links) rather than trees.
    msgs = {}
    children = {}
    for line in gzip.decompress(data).decode("utf-8", "ignore").splitlines():
        try:
            o = json.loads(line)
        except json.JSONDecodeError:
            continue
        if o.get("lang") != "en" or o.get("deleted"):
            continue
        if o.get("review_result") is False:
            continue
        text = (o.get("text") or "").strip()
        if not text or len(text) > 4000:
            continue
        msgs[o["message_id"]] = o
        if o.get("parent_id"):
            children.setdefault(o["parent_id"], []).append(o)
    convs = []
    roots = [o for o in msgs.values() if not o.get("parent_id")]
    for root in roots:
        path, node = [], root
        while node is not None and len(path) < 8:
            role = "user" if node.get("role") == "prompter" else "assistant"
            path.append((role, node["text"].strip()))
            kids = children.get(node["message_id"], [])
            if not kids:
                break
            # Best-ranked reply first (rank 0 is best in OASST).
            kids.sort(key=lambda k: (k.get("rank") is None, k.get("rank") or 0))
            node = kids[0]
        if len(path) >= 2:
            convs.append(path)
    rng = random.Random(3)
    rng.shuffle(convs)
    chunks, total = [], 0
    for conv in convs:
        if total >= cap:
            break
        turns = []
        for role, text in conv[:8]:
            text = clean(text)
            if 0 < len(text) <= 3000:
                turns.append(f"{'User' if role == 'prompter' or role == 'user' else 'Assistant'}: {text}")
        if len(turns) >= 2:
            chunk = "\n".join(turns)
            chunks.append(chunk)
            total += len(chunk)
    notes.append(f"OASST1 English conversations found: {len(convs)}, used {len(chunks)}")
    return add("conversation/SFT", "OpenAssistant OASST1 English (Apache-2.0)",
               "\n\n".join(chunks), cap)


def collect_dolly(cap=1_500_000):
    try:
        data = fetch("https://huggingface.co/datasets/databricks/databricks-dolly-15k/"
                     "resolve/main/databricks-dolly-15k.jsonl", "dolly.jsonl", timeout=180)
    except Exception as exc:
        notes.append(f"Dolly failed: {exc}")
        return 0
    chunks, total = [], 0
    for line in data.decode("utf-8", "ignore").splitlines():
        if total >= cap:
            break
        try:
            o = json.loads(line)
        except json.JSONDecodeError:
            continue
        q = (o.get("instruction") or "").strip()
        ctx = (o.get("context") or "").strip()
        a = (o.get("response") or "").strip()
        if not q or not a or len(a) > 3000:
            continue
        chunk = f"User: {q}" + (f"\nContext: {ctx}" if ctx else "") + f"\nAssistant: {a}"
        chunks.append(chunk)
        total += len(chunk)
    return add("conversation/SFT", "Databricks Dolly 15k (CC-BY-SA 3.0)",
               "\n\n".join(chunks), cap)


# ------------------------------------------- synthetic conversation/SFT
TOPICS = [
    ("CSS flexbox", "align items in a row or column with justify-content and align-items",
     "display: flex; justify-content: space-between; align-items: center;"),
    ("CSS grid", "place items in rows and columns with grid-template-columns",
     "display: grid; grid-template-columns: repeat(3, 1fr); gap: 16px;"),
    ("JavaScript fetch", "request data over HTTP and parse the JSON response",
     "const r = await fetch(url); const data = await r.json();"),
    ("JavaScript arrays", "transform lists with map, filter and reduce",
     "const doubled = nums.map(n => n * 2).filter(n => n > 10);"),
    ("HTML forms", "collect user input with label, input and button elements",
     '<form><label>Name <input name="name"></label><button>Send</button></form>'),
    ("the DOM", "find and change page elements from JavaScript",
     "document.querySelector('#title').textContent = 'Hello';"),
    ("Rust ownership", "each value has one owner and moves invalidate the old binding",
     "let s = String::from(\"hi\"); let t = s; // s moved into t"),
    ("Python lists", "store ordered items and iterate with a for loop",
     "for item in items:\n    print(item)"),
    ("C pointers", "store the address of a variable and dereference it with *",
     "int x = 42; int *p = &x; printf(\"%d\", *p);"),
    ("WebAssembly", "compile C or Rust to a compact binary the browser runs fast",
     "clang --target=wasm32 -nostdlib -Wl,--no-entry -o kernel.wasm kernel.c"),
    ("Linux pipes", "connect the output of one command to the input of the next",
     "ps aux | grep python | wc -l"),
    ("git branches", "develop a feature without touching the main branch",
     "git switch -c feature && git commit -am 'work'"),
    ("HTTP status codes", "200 means success, 404 not found, 500 server error",
     "curl -I https://example.com"),
    ("JSON", "exchange structured data as objects, arrays, strings and numbers",
     '{"name": "Hankyu", "params": 2000000}'),
    ("recursion", "a function that calls itself on a smaller problem until a base case",
     "def fact(n):\n    return 1 if n <= 1 else n * fact(n - 1)"),
    ("binary search", "halve a sorted range each step, O(log n) comparisons",
     "while lo <= hi:\n    mid = (lo + hi) // 2"),
    ("neural networks", "layers of weighted sums and nonlinearities trained by gradient descent",
     "loss.backward(); optimizer.step()"),
    ("transformers", "attention lets each token look at earlier tokens and mix information",
     "attn = softmax(Q @ K.T / sqrt(d)) @ V"),
    ("tokenizers", "split text into pieces a model can embed; byte-level uses 256 symbols",
     "ids = list(text.encode())"),
    ("the kernel journal", "a ring buffer of timestamped events sorted by level",
     "journal --errors --sort=level"),
]
EVERYDAY = [
    ("planning a trip to Japan", "book transport first, keep one free day, and carry cash for small shops"),
    ("learning a language", "practice a little every day, speak early, and review words with spaced repetition"),
    ("cooking rice", "rinse the rice, use a 1 to 1.2 water ratio, rest it ten minutes after cooking"),
    ("sleeping better", "keep a fixed wake time, dim lights in the evening, and avoid screens in bed"),
    ("saving money", "track spending for a month, automate a small transfer, and cut one subscription"),
    ("staying fit without a gym", "walk daily, do bodyweight squats and push-ups, and sleep enough"),
    ("choosing a laptop", "decide the main workload first, then compare screen, keyboard, battery and weight"),
    ("reading more books", "keep a book visible, read ten pages after breakfast, and stop mid-chapter"),
    ("making friends in a new city", "join a regular group around a hobby and show up every week"),
    ("dealing with a noisy neighbor", "talk politely first, note the times, and contact the landlord if it continues"),
]


def collect_synthetic_conversation(cap, seed=17, category="conversation/SFT"):
    rng = random.Random(seed)
    names = ["Alex", "Maria", "Ken", "Yuki", "Ivan", "Sara", "Tom", "Anna", "Leo", "Mia"]
    chunks, total, i = [], 0, 0
    while total < cap:
        i += 1
        kind = i % 5
        if kind in (0, 1):  # coding help with think tag
            topic, explain, code = TOPICS[rng.randrange(len(TOPICS))]
            q = rng.choice([
                f"How does {topic} work? I keep getting confused.",
                f"Can you explain {topic} with a small example?",
                f"I'm learning {topic}. Where should I start?",
                f"Why would I use {topic} in a real project?",
            ])
            a = (f"<think>The user asks about {topic}. Give the core idea first, "
                 f"then a tiny example, then one practical tip.</think>\n"
                 f"The core idea: {explain}. A minimal example:\n\n{code}\n\n"
                 f"Tip: change one value at a time and observe the result; "
                 f"that is the fastest way to build intuition for {topic}.")
            follow = rng.choice([
                "What is a common beginner mistake here?",
                "How can I practice this today?",
                "Does this also work on a phone browser?",
            ])
            a2 = rng.choice([
                "The common mistake is changing many things at once, so you cannot tell what fixed or broke it. Small steps, check after each one.",
                "Build a tiny page or script that uses only this idea, then break it on purpose and fix it. Twenty focused minutes beat two passive hours.",
                "Yes, modern phone browsers support it. Keep the layout simple, use large tap targets, and test with the keyboard open.",
            ])
            chunk = f"User: {q}\nAssistant: {a}\nUser: {follow}\nAssistant: {a2}"
        elif kind == 2:  # everyday advice
            topic, advice = EVERYDAY[rng.randrange(len(EVERYDAY))]
            name = rng.choice(names)
            chunk = (f"User: Hi, I'm {name}. Any advice on {topic}?\n"
                     f"Assistant: Hi {name}. The short version: {advice}. "
                     f"Start with the smallest step today and repeat it for a week before adding more.\n"
                     f"User: What if I only have ten minutes a day?\n"
                     f"Assistant: Ten minutes daily beats two hours once a month. "
                     f"Attach it to an existing habit, like after breakfast, so you do not rely on motivation.")
        elif kind == 3:  # explanation / reasoning
            a, b = rng.randint(3, 90), rng.randint(3, 90)
            chunk = (f"User: A train travels {a} km in {b} minutes. How fast is it in km per hour?\n"
                     f"Assistant: <think>Speed is distance over time. Convert minutes to hours: "
                     f"{b} minutes is {b}/60 hours. Then {a} divided by {b}/60 equals {a}*60/{b}.</think>\n"
                     f"Speed = {a} km / ({b}/60 h) = {a * 60 / b:.1f} km/h.")
        else:  # opinion / discussion, no greeting-only filler
            topic, explain, _ = TOPICS[rng.randrange(len(TOPICS))]
            chunk = (f"User: Some people say {topic} is overrated. What do you think?\n"
                     f"Assistant: It depends on the problem. {topic.capitalize()} helps because you can {explain}. "
                     f"For a tiny script it may be overhead; for a growing project it usually pays for itself.\n"
                     f"User: So when should I avoid it?\n"
                     f"Assistant: Avoid it when a simpler tool already solves the whole problem and the team would have to learn it only for this one task.")
        chunks.append(chunk)
        total += len(chunk) + 2
    return add(category,
               "Synthetic varied dialogues + coding help (think tags)",
               "\n\n".join(chunks), cap)


# ------------------------------------------------------------------ math
def collect_math(cap=4_000_000, seed=23):
    rng = random.Random(seed)
    chunks, total = [], 0
    while total < cap:
        kind = rng.randrange(10)
        think = rng.random() < 0.6
        if kind == 0:
            a, b = rng.randint(12, 9999), rng.randint(12, 999)
            op = rng.choice("+-*")
            val = {"+" : a + b, "-": a - b, "*": a * b}[op]
            body = f"{a} {op} {b} = {val}."
            q = f"What is {a} {op} {b}?"
            why = f"Compute directly, aligning place values: {body}"
        elif kind == 1:
            x = rng.randint(-80, 80); a = rng.randint(2, 30); b = rng.randint(-60, 60)
            c = a * x + b
            q = f"Solve {a}x + {b} = {c}."
            why = f"Subtract {b} from both sides: {a}x = {c-b}. Divide by {a}: x = {x}."
            body = f"x = {x}."
        elif kind == 2:
            r1, r2 = rng.randint(-20, 20), rng.randint(-20, 20)
            b, c = -(r1 + r2), r1 * r2
            q = f"Solve x^2 + {b}x + {c} = 0."
            why = f"Find two numbers with sum {-b} and product {c}: {r1} and {r2}. Factor (x - {r1})(x - {r2}) = 0."
            body = f"x = {r1} or x = {r2}."
        elif kind == 3:
            a, b, c, d = (rng.randint(1, 40) for _ in range(4))
            q = f"What is {a}/{b} + {c}/{d}?"
            why = f"Common denominator {b*d}: {a*d}/{b*d} + {c*b}/{b*d} = {a*d+c*b}/{b*d}."
            body = f"{a*d+c*b}/{b*d}."
        elif kind == 4:
            p = rng.choice([5, 8, 12, 15, 20, 25, 30, 40, 60, 75, 90])
            n = rng.randint(40, 5000)
            q = f"A jacket costs {n} and is discounted by {p}%. What is the new price?"
            why = f"{p}% of {n} is {n*p/100:g}. Subtract: {n} - {n*p/100:g} = {n*(100-p)/100:g}."
            body = f"{n*(100-p)/100:g}."
        elif kind == 5:
            a, d, n = rng.randint(1, 50), rng.randint(2, 15), rng.randint(5, 40)
            s = n * (2 * a + (n - 1) * d) // 2
            q = f"An arithmetic sequence starts at {a} and increases by {d}. What is the sum of the first {n} terms?"
            why = f"Last term is {a} + {n-1}*{d} = {a+(n-1)*d}. Sum = n*(first+last)/2 = {n}*({a}+{a+(n-1)*d})/2 = {s}."
            body = f"{s}."
        elif kind == 6:
            r = rng.randint(2, 30)
            q = f"A circle has radius {r}. What are its circumference and area? Use pi = 3.14159."
            why = f"Circumference = 2*pi*r = {2*3.14159*r:.2f}. Area = pi*r^2 = {3.14159*r*r:.2f}."
            body = f"Circumference {2*3.14159*r:.2f}, area {3.14159*r*r:.2f}."
        elif kind == 7:
            red, blue = rng.randint(1, 12), rng.randint(1, 12)
            q = f"A bag has {red} red and {blue} blue balls. What is the probability of drawing red?"
            why = f"Favorable outcomes {red}, total {red+blue}, so probability is {red}/{red+blue} = {red/(red+blue):.3f}."
            body = f"{red}/{red+blue}, about {red/(red+blue)*100:.1f}%."
        elif kind == 8:
            v, t = rng.randint(20, 120), rng.randint(2, 12)
            q = f"A car drives at {v} km/h for {t} hours, then at {v//2} km/h for {t} more hours. How far does it go?"
            why = f"First leg {v}*{t} = {v*t} km. Second leg {v//2}*{t} = {v//2*t} km. Total {v*t+v//2*t} km."
            body = f"{v*t+v//2*t} km."
        else:
            n = rng.randint(6, 60)
            q = f"What is the sum of the first {n} positive integers?"
            why = f"Pair 1 with {n}, 2 with {n-1}, and so on. Sum = {n}*{n+1}/2 = {n*(n+1)//2}."
            body = f"{n*(n+1)//2}."
        if think:
            chunk = f"User: {q}\nAssistant: <think>{why}</think>\n{body}"
        else:
            chunk = f"User: {q}\nAssistant: {why} Answer: {body}"
        chunks.append(chunk)
        total += len(chunk) + 2
    return add("math", "Synthetic math with reasoning (think tags)",
               "\n\n".join(chunks), cap)


# ------------------------------------------------------- general English
BOOKS = [
    ("Pride and Prejudice (Jane Austen)", "https://www.gutenberg.org/files/1342/1342-0.txt"),
    ("Alice's Adventures in Wonderland (Lewis Carroll)", "https://www.gutenberg.org/files/11/11-0.txt"),
    ("The Adventures of Sherlock Holmes (Arthur Conan Doyle)", "https://www.gutenberg.org/files/1661/1661-0.txt"),
    ("Frankenstein (Mary Shelley)", "https://www.gutenberg.org/files/84/84-0.txt"),
    ("A Tale of Two Cities (Charles Dickens)", "https://www.gutenberg.org/files/98/98-0.txt"),
    ("The Picture of Dorian Gray (Oscar Wilde)", "https://www.gutenberg.org/files/174/174-0.txt"),
    ("Great Expectations (Charles Dickens)", "https://www.gutenberg.org/files/1400/1400-0.txt"),
    ("Jane Eyre (Charlotte Bronte)", "https://www.gutenberg.org/files/1260/1260-0.txt"),
    ("Dracula (Bram Stoker)", "https://www.gutenberg.org/files/345/345-0.txt"),
    ("Treasure Island (Robert Louis Stevenson)", "https://www.gutenberg.org/files/120/120-0.txt"),
    ("Little Women (Louisa May Alcott)", "https://www.gutenberg.org/files/514/514-0.txt"),
    ("Emma (Jane Austen)", "https://www.gutenberg.org/files/158/158-0.txt"),
    ("Moby Dick (Herman Melville)", "https://www.gutenberg.org/files/2701/2701-0.txt"),
    ("Dubliners (James Joyce)", "https://www.gutenberg.org/files/2814/2814-0.txt"),
]


def collect_books(cap=6_000_000):
    total = 0
    for title, url in BOOKS:
        if cap - total < 10_000:
            break
        per = cap - total
        try:
            data = fetch(url, "gutenberg-" + url.split("/")[-2] + ".txt", timeout=180)
        except Exception as exc:
            notes.append(f"Gutenberg {title} failed: {exc}")
            continue
        text = data.decode("utf-8", "ignore")
        start = text.find("*** START OF")
        if start >= 0:
            text = text[text.find("\n", start):]
        end = text.find("*** END OF")
        if end >= 0:
            text = text[:end]
        total += add("general English", f"Project Gutenberg: {title} (public domain)",
                     f"# {title}\n\n{text}", per)
    return total


def main():
    got = {}
    got["code+docs"] = collect_mdn() + collect_github() + collect_man() \
        + collect_nodedos() + collect_python_stdlib()
    # Top code+docs up to target with more man pages if a download failed.
    if got["code+docs"] < TARGETS["code+docs"]:
        need = TARGETS["code+docs"] - got["code+docs"]
        notes.append(f"code+docs short by {need:,}; topped up with extra man pages")
        got["code+docs"] += collect_man(cap=need, salt="extra-")
    conv = collect_oasst() + collect_dolly()
    synth_cap = max(500_000, TARGETS["conversation/SFT"] - conv)
    got["conversation/SFT"] = conv + collect_synthetic_conversation(synth_cap)
    got["math"] = collect_math()
    got["general English"] = collect_books()
    if got["general English"] < TARGETS["general English"] * 0.9:
        need = TARGETS["general English"] - got["general English"]
        notes.append(f"general English short by {need:,}; synthetic dialogues top-up")
        got["general English"] += collect_synthetic_conversation(need, seed=99, category="general English")

    # Interleave: split into ~6KB chunks, shuffle deterministically so the
    # model sees code, dialogue, math and prose mixed throughout training.
    pieces = []
    for category, text in blocks:
        for i in range(0, len(text), 6000):
            pieces.append(text[i:i + 6000])
    random.Random(42).shuffle(pieces)
    full = "\n\n".join(pieces) + "\n"
    OUT_DIR.mkdir(parents=True, exist_ok=True)
    OUT.write_text(full)
    total = len(full.encode())

    rows = "\n".join(f"| {c} | {s} | {n:,} |" for c, s, n in stats)
    cat_rows = "\n".join(
        f"| {c} | {sum(n for cc, _, n in stats if cc == c):,} | {TARGETS[c]:,} |"
        for c in TARGETS)
    note_lines = "\n".join(f"- {n}" for n in notes) or "- none"
    STATS.write_text(
        "# Hankyu 2M looped dataset v2 stats\n\n"
        f"Total: **{total:,} bytes** (byte tokens) in `train.txt`\n\n"
        "## By category\n\n| Category | Bytes | Target |\n|---|---:|---:|\n"
        f"{cat_rows}\n\n## By source\n\n| Category | Source | Bytes |\n|---|---|---:|\n"
        f"{rows}\n\n## Notes / caveats\n\n{note_lines}\n"
        "- No TinyStories. DailyDialog/EmpatheticDialogues (CC-BY-NC) not used.\n"
        "- MDN prose CC-BY-SA 2.5+ with attribution header; code samples CC0/MIT.\n"
        "- GitHub code from MIT/Apache/BSD repos only, per-file source headers kept.\n"
        "- OASST1 Apache-2.0 English only; Dolly CC-BY-SA 3.0.\n"
        "- Gutenberg books are public domain; headers/footers stripped.\n"
        "- Synthetic dialogues/math are template-generated with <think> tags;\n"
        "  they teach format and reasoning shape, not new facts.\n"
        "- Text is ASCII-cleaned, long/minified lines dropped, blocks shuffled\n"
        "  in ~6KB pieces (seed 42). train.txt is large; do not commit it.\n")
    print(f"\nTOTAL: {total:,} bytes -> {OUT}")
    for c in TARGETS:
        print(c, f"{sum(n for cc, _, n in stats if cc == c):,}", "/", f"{TARGETS[c]:,}")


if __name__ == "__main__":
    main()
