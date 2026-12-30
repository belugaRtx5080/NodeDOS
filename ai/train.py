#!/usr/bin/env python3
"""Train the NodeDOS tiny byte-level transformer with tinygrad (CPU).

About 500k parameters: 4 layers, d_model 192, 4 heads, context 192,
vocab 256 bytes. Weights are exported for int8 quantization into the
kernel later; training itself is fp32 with AdamW.
"""
import argparse
import math
import pathlib
import time

import numpy as np
from tinygrad import Tensor, nn, Context

D = 96
LAYERS = 4
HEADS = 4
CTX = 128
VOCAB = 256


class Block:
    def __init__(self):
        self.ln1 = nn.LayerNorm(D)
        self.qkv = nn.Linear(D, 3 * D, bias=False)
        self.proj = nn.Linear(D, D, bias=False)
        self.ln2 = nn.LayerNorm(D)
        self.fc = nn.Linear(D, 4 * D, bias=False)
        self.fc2 = nn.Linear(4 * D, D, bias=False)

    def __call__(self, x):
        B, T, _ = x.shape
        h = self.ln1(x)
        qkv = self.qkv(h).reshape(B, T, 3, HEADS, D // HEADS)
        q = qkv[:, :, 0].transpose(1, 2)
        k = qkv[:, :, 1].transpose(1, 2)
        v = qkv[:, :, 2].transpose(1, 2)
        att = (q @ k.transpose(2, 3)) * (1.0 / math.sqrt(D // HEADS))
        mask = Tensor.ones(T, T).tril().reshape(1, 1, T, T)
        att = (att + (1 - mask) * -1e9).softmax(axis=-1)
        y = (att @ v).transpose(1, 2).reshape(B, T, D)
        x = x + self.proj(y)
        x = x + self.fc2(self.fc(self.ln2(x)).gelu())
        return x


class GPT:
    def __init__(self):
        self.tok = nn.Embedding(VOCAB, D)
        self.pos = nn.Embedding(CTX, D)
        self.blocks = [Block() for _ in range(LAYERS)]
        self.lnf = nn.LayerNorm(D)
        self.head = nn.Linear(D, VOCAB, bias=False)

    def __call__(self, idx):
        B, T = idx.shape
        x = self.tok(idx) + self.pos(Tensor.arange(T).reshape(1, T))
        for block in self.blocks:
            x = block(x)
        return self.head(self.lnf(x))


def params_of(model):
    return nn.state.get_parameters(model)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--steps", type=int, default=20)
    ap.add_argument("--batch", type=int, default=16)
    ap.add_argument("--lr", type=float, default=3e-4)
    ap.add_argument("--out", default="ai/checkpoint.npz")
    args = ap.parse_args()

    data = np.frombuffer(pathlib.Path("ai/data/train.txt").read_bytes(),
                         dtype=np.uint8).astype(np.int64)
    print(f"dataset: {len(data)} byte tokens")
    model = GPT()
    params = params_of(model)
    print(f"parameters: {sum(p.numel() for p in params)}")
    opt = nn.optim.AdamW(params, lr=args.lr)
    rng = np.random.default_rng(42)
    ctx = Context(TRAINING=1); ctx.__enter__()
    t0 = time.time()
    for step in range(args.steps):
        starts = rng.integers(0, len(data) - CTX - 1, size=args.batch)
        xb = np.stack([data[s:s + CTX] for s in starts])
        yb = np.stack([data[s + 1:s + CTX + 1] for s in starts])
        logits = model(Tensor(xb))
        loss = logits.reshape(-1, VOCAB).cross_entropy(Tensor(yb.reshape(-1)))
        opt.zero_grad()
        loss.backward()
        opt.step()
        if step % 5 == 0 or step == args.steps - 1:
            print(f"step {step} loss {loss.item():.4f} "
                  f"elapsed {time.time() - t0:.1f}s", flush=True)
    state = {k: v.numpy() for k, v in nn.state.get_state_dict(model).items()}
    np.savez(args.out, **state)
    print(f"saved {args.out} in {time.time() - t0:.1f}s")


if __name__ == "__main__":
    main()
