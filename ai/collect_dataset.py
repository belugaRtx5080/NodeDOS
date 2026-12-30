#!/usr/bin/env python3
"""Collect the NodeDOS AI training dataset into ai/data/train.txt.

Sources (permissive or factual text only):
  1. Local man pages (factual command documentation).
  2. TinyStories slice from Hugging Face (CDLA-Sharing).
  3. README files of popular MIT/Apache/BSD projects on GitHub.
  4. Synthetic math/algebra with step-by-step solutions (generated).
  5. Synthetic English dialogues (generated templates).
  6. NodeDOS own docs, repeated for style.
Typo augmentation is applied to 12% of lines (see augment.py).
Output is mostly printable ASCII, target 15-25 MB of byte tokens.
"""
import gzip
import pathlib
import random
import re
import sys
import urllib.request

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
from augment import augment_lines

ROOT = pathlib.Path(__file__).resolve().parent.parent
OUT = ROOT / "ai" / "data" / "train.txt"
STATS = ROOT / "ai" / "data" / "STATS.md"
UA = {"User-Agent": "NodeDOS-dataset-collector/0.1"}

stats = {}


def clean(text):
    """Keep printable ASCII plus newline, collapse blank lines."""
    text = text.encode("ascii", "ignore").decode("ascii")
    text = re.sub(r"[ \t]+", " ", text)
    text = re.sub(r"\n{3,}", "\n\n", text)
    return text.strip() + "\n"


def add_source(name, text, cap):
    text = clean(text)[:cap]
    stats[name] = len(text)
    print(f"{name}: {len(text)} chars")
    return text


# --- 1. Man pages -------------------------------------------------------
def strip_roff(text):
    lines = []
    for line in text.splitlines():
        if len(line) > 1 and line[0] in ".'" and line[1] == chr(92):
            continue
        # Drop macro lines, keep their argument text when present.
        m = re.match(r"^\.[A-Z][A-Za-z]*\s+(.*)$", line)
        if m:
            arg = m.group(1).strip().strip('"')
            if arg and not arg.replace(" ", "").isdigit():
                lines.append(arg)
            continue
        if line.startswith("."):
            continue
        line = re.sub(r"\\f[BIRP]", "", line)
        line = re.sub(r"\\&", "", line)
        line = re.sub(r"\\-", "-", line)
        line = re.sub(r"\\\(..", " ", line)
        line = re.sub(r"\\\*\(\w\w", "", line)
        line = re.sub(r"\\.", "", line)
        lines.append(line)
    return "\n".join(lines)


def collect_man(cap=4_000_000):
    man_dir = pathlib.Path("/usr/share/man/man1")
    chunks, total = [], 0
    # Prefer core shell utilities first, then everything else.
    preferred = ["ls", "cp", "mv", "rm", "cat", "grep", "find", "sort",
                 "uniq", "head", "tail", "wc", "echo", "mkdir", "chmod",
                 "ps", "kill", "tar", "sed", "awk", "bash", "sh", "git",
                 "curl", "ssh", "df", "du", "free", "top", "date"]
    files = sorted(man_dir.glob("*.1.gz"))
    files.sort(key=lambda p: (p.name.split(".")[0] not in preferred, p.name))
    for path in files:
        if total >= cap:
            break
        try:
            raw = gzip.open(path, "rt", errors="ignore").read()
        except OSError:
            continue
        text = strip_roff(raw)
        if len(text) < 200:
            continue
        chunks.append(text)
        total += len(text)
    return "\n\n".join(chunks)


# --- 2. TinyStories -----------------------------------------------------
def collect_tinystories(cap=8_000_000):
    url = ("https://huggingface.co/datasets/roneneldan/TinyStories/"
           "resolve/main/TinyStoriesV2-GPT4-train.txt")
    try:
        req = urllib.request.Request(url, headers=UA)
        with urllib.request.urlopen(req, timeout=60) as resp:
            data = resp.read(cap)
        return data.decode("utf-8", "ignore")
    except Exception as exc:  # network may be unreachable; report and skip
        print(f"TinyStories skipped: {exc}")
        return ""


# --- 3. GitHub READMEs (permissive licenses) ----------------------------
REPOS = [
    ("facebook/react", "main"), ("microsoft/vscode", "main"),
    ("rust-lang/rust", "master"), ("golang/go", "master"),
    ("python/cpython", "main"), ("nodejs/node", "main"),
    ("vuejs/core", "main"), ("sveltejs/svelte", "main"),
    ("tailwindlabs/tailwindcss", "main"), ("oven-sh/bun", "main"),
    ("denoland/deno", "main"), ("ziglang/zig", "master"),
    ("neovim/neovim", "master"), ("tmux/tmux", "master"),
    ("hyprwm/Hyprland", "main"), ("swaywm/sway", "master"),
    ("alacritty/alacritty", "master"), ("kovidgoyal/kitty", "master"),
    ("BurntSushi/ripgrep", "master"), ("sharkdp/fd", "master"),
    ("junegunn/fzf", "master"), ("microsoft/TypeScript", "main"),
    ("vercel/next.js", "canary"), ("pytorch/pytorch", "main"),
    ("tensorflow/tensorflow", "master"), ("kubernetes/kubernetes", "master"),
    ("docker/compose", "main"), ("redis/redis", "unstable"),
    ("sqlite/sqlite", "trunk"), ("llvm/llvm-project", "main"),
]


def collect_readmes(cap=1_500_000):
    chunks, total, ok = [], 0, 0
    for repo, branch in REPOS:
        if total >= cap:
            break
        url = f"https://raw.githubusercontent.com/{repo}/{branch}/README.md"
        try:
            req = urllib.request.Request(url, headers=UA)
            with urllib.request.urlopen(req, timeout=30) as resp:
                text = resp.read(120_000).decode("utf-8", "ignore")
        except Exception as exc:
            print(f"README skipped {repo}: {exc}")
            continue
        # Strip badge/image markdown noise.
        text = re.sub(r"!\[[^\]]*\]\([^)]*\)", "", text)
        text = re.sub(r"\[([^\]]+)\]\([^)]*\)", r"\1", text)
        chunks.append(f"# {repo}\n\n{text}")
        total += len(text)
        ok += 1
    print(f"READMEs fetched: {ok}/{len(REPOS)}")
    return "\n\n".join(chunks)


# --- 4. Synthetic math --------------------------------------------------
def collect_math(cap=3_000_000, seed=7):
    rng = random.Random(seed)
    out, total = [], 0
    while total < cap:
        kind = rng.randrange(6)
        if kind == 0:
            a, b = rng.randint(2, 999), rng.randint(2, 999)
            op = rng.choice("+-*")
            val = {"+" : a + b, "-": a - b, "*": a * b}[op]
            text = f"Q: What is {a} {op} {b}?\nA: {a} {op} {b} = {val}."
        elif kind == 1:
            x = rng.randint(-50, 50)
            a, b = rng.randint(2, 20), rng.randint(-30, 30)
            c = a * x + b
            text = (f"Q: Solve {a}x + {b} = {c}.\n"
                    f"A: Subtract {b}: {a}x = {c - b}. Divide by {a}: x = {x}.")
        elif kind == 2:
            r1, r2 = rng.randint(-15, 15), rng.randint(-15, 15)
            b, c = -(r1 + r2), r1 * r2
            text = (f"Q: Solve x^2 + {b}x + {c} = 0.\n"
                    f"A: Factor: (x - {r1})(x - {r2}) = 0, so x = {r1} or x = {r2}.")
        elif kind == 3:
            a, b, c, d = (rng.randint(1, 30) for _ in range(4))
            text = (f"Q: What is {a}/{b} + {c}/{d}?\n"
                    f"A: Common denominator {b*d}: {a*d}/{b*d} + {c*b}/{b*d} "
                    f"= {a*d + c*b}/{b*d}.")
        elif kind == 4:
            p = rng.choice([5, 10, 15, 20, 25, 30, 40, 50, 75])
            n = rng.randint(20, 2000)
            text = (f"Q: What is {p}% of {n}?\n"
                    f"A: {p}% means {p}/100, so {n} * {p} / 100 = {n * p / 100:g}.")
        else:
            a = rng.randint(2, 60)
            text = (f"Q: A rectangle has sides {a} and {a + rng.randint(1, 40)}. "
                    f"What is its area?\nA: Area = length * width.")
            w = int(text.split("sides ")[1].split(" and ")[1].split(".")[0])
            text = text.replace("length * width", f"{a} * {w} = {a * w}")
        out.append(text)
        total += len(text) + 2
    return "\n\n".join(out)


# --- 5. Synthetic English dialogues -------------------------------------
def collect_dialogues(cap=1_500_000, seed=11):
    rng = random.Random(seed)
    topics = ["the terminal", "Linux", "programming", "the kernel",
              "files", "the shell", "computers", "music", "Japan",
              "the weather", "school", "games", "the internet"]
    openers = ["Hello!", "Hi there.", "Good morning.", "Hey, how are you?",
               "Good evening.", "Hello, friend."]
    questions = ["What do you think about {t}?",
                 "Can you explain {t} to me?",
                 "Why is {t} interesting?",
                 "How do I learn more about {t}?",
                 "What is your favorite thing about {t}?"]
    answers = ["I think {t} is very interesting and useful.",
               "Sure. {t} is easy to start with if you practice every day.",
               "Because {t} helps people solve real problems.",
               "Start with the basics, read the documentation, and ask questions.",
               "My favorite thing is how much you can build with {t}."]
    closers = ["Thank you!", "That helps a lot.", "See you tomorrow.",
               "Goodbye!", "Thanks for your help."]
    out, total = [], 0
    while total < cap:
        t = rng.choice(topics)
        text = (f"User: {rng.choice(openers)}\n"
                f"Assistant: {rng.choice(openers)} How can I help you?\n"
                f"User: {rng.choice(questions).format(t=t)}\n"
                f"Assistant: {rng.choice(answers).format(t=t)}\n"
                f"User: {rng.choice(closers)}\n"
                f"Assistant: You are welcome.")
        out.append(text)
        total += len(text) + 2
    return "\n\n".join(out)


# --- 6. NodeDOS docs ----------------------------------------------------
def collect_nodedos(repeat=50):
    parts = []
    readme = ROOT / "README.md"
    if readme.exists():
        parts.append(readme.read_text(errors="ignore"))
    for doc in sorted((ROOT / "docs").glob("*.md")):
        parts.append(doc.read_text(errors="ignore"))
    return ("\n\n".join(parts) + "\n\n") * repeat


def main():
    sources = [
        ("man pages", collect_man(), 4_000_000),
        ("TinyStories", collect_tinystories(), 8_000_000),
        ("GitHub READMEs", collect_readmes(), 1_500_000),
        ("synthetic math", collect_math(), 3_000_000),
        ("synthetic dialogues", collect_dialogues(), 1_500_000),
        ("NodeDOS docs x50", collect_nodedos(), 600_000),
    ]
    blocks = [add_source(name, text, cap) for name, text, cap in sources if text]
    full = "\n\n".join(blocks)
    lines = full.split("\n")
    lines = augment_lines(lines, fraction=0.12, seed=42)
    full = "\n".join(lines)
    OUT.parent.mkdir(parents=True, exist_ok=True)
    OUT.write_text(full)
    total = len(full)
    rows = "\n".join(f"| {name} | {size} |" for name, size in stats.items())
    STATS.write_text(
        "# NodeDOS AI dataset stats\n\n"
        "| Source | Chars (byte tokens) |\n|---|---|\n"
        f"{rows}\n| **Total** | **{total}** |\n\n"
        "Typo augmentation applied to 12% of lines (seed 42).\n"
        "train.txt is gitignored and not committed.\n")
    print(f"TOTAL: {total} chars -> {OUT}")


if __name__ == "__main__":
    main()
