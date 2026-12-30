"""Typo augmentation for the NodeDOS AI dataset.

Adds realistic user typos (letter swaps, drops, duplicates) to a seeded
fraction of lines so the model understands misspelled input without
learning to write with errors itself.
"""
import random

LETTERS = "abcdefghijklmnopqrstuvwxyz"


def typo_word(word, rng):
    """Apply one typo operation to a word of length >= 4."""
    if len(word) < 4:
        return word
    op = rng.choice(("swap", "drop", "dup", "replace"))
    i = rng.randrange(1, len(word) - 1)
    if op == "swap":
        return word[:i] + word[i + 1] + word[i] + word[i + 2:]
    if op == "drop":
        return word[:i] + word[i + 1:]
    if op == "dup":
        return word[:i] + word[i] + word[i:]
    return word[:i] + rng.choice(LETTERS) + word[i + 1:]


def typo_line(line, rng):
    """Apply typos to about a third of the words in a line."""
    words = line.split(" ")
    out = []
    for word in words:
        core = word.strip(".,;:!?()[]{}\"'")
        if len(core) >= 4 and rng.random() < 0.35:
            word = word.replace(core, typo_word(core, rng), 1)
        out.append(word)
    return " ".join(out)


def augment_lines(lines, fraction=0.12, seed=42):
    """Return lines with typos applied to a seeded fraction of them."""
    rng = random.Random(seed)
    return [typo_line(line, rng) if rng.random() < fraction else line
            for line in lines]
