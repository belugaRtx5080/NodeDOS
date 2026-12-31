#!/usr/bin/env python3
"""Hankyu 2M looped trainer for Colab/Kaggle free GPU.
Byte-level, d=256, 6 layers x 3 loops, ctx=1024, MoE optional off by default.
Checkpoints every 500 steps to ./ckpt, resume with --init.
"""
import argparse, math, os, time
import numpy as np
import torch
import torch.nn as nn
import torch.nn.functional as F

p = argparse.ArgumentParser()
p.add_argument("--data", default="train.txt")
p.add_argument("--steps", type=int, default=20000)
p.add_argument("--batch", type=int, default=32)
p.add_argument("--ctx", type=int, default=1024)
p.add_argument("--lr", type=float, default=3e-4)
p.add_argument("--init", default="")
p.add_argument("--out", default="ckpt")
args = p.parse_args()

D, LAYERS, LOOPS, HEADS = 256, 6, 3, 8
device = "cuda" if torch.cuda.is_available() else "cpu"
print("device", device, torch.cuda.get_device_name(0) if device == "cuda" else "")

class Block(nn.Module):
    def __init__(self):
        super().__init__()
        self.ln1 = nn.LayerNorm(D); self.ln2 = nn.LayerNorm(D)
        self.qkv = nn.Linear(D, 3 * D, bias=False)
        self.proj = nn.Linear(D, D, bias=False)
        self.fc = nn.Linear(D, 4 * D, bias=False)
        self.fc2 = nn.Linear(4 * D, D, bias=False)
    def forward(self, x):
        h = self.ln1(x); B, T, _ = h.shape
        q, k, v = self.qkv(h).chunk(3, dim=-1)
        q = q.view(B, T, HEADS, D // HEADS).transpose(1, 2)
        k = k.view(B, T, HEADS, D // HEADS).transpose(1, 2)
        v = v.view(B, T, HEADS, D // HEADS).transpose(1, 2)
        y = F.scaled_dot_product_attention(q, k, v, is_causal=True)
        x = x + self.proj(y.transpose(1, 2).reshape(B, T, D))
        x = x + self.fc2(F.gelu(self.fc(self.ln2(x))))
        return x

class Hankyu(nn.Module):
    def __init__(self):
        super().__init__()
        self.tok = nn.Embedding(256, D)
        self.pos = nn.Embedding(args.ctx, D)
        self.blocks = nn.ModuleList([Block() for _ in range(LAYERS)])
        self.lnf = nn.LayerNorm(D)
        self.head = nn.Linear(D, 256, bias=False)
        self.head.weight = self.tok.weight
    def forward(self, idx):
        x = self.tok(idx) + self.pos(torch.arange(idx.shape[1], device=idx.device))
        for _ in range(LOOPS):
            for b in self.blocks:
                x = b(x)
        return self.head(self.lnf(x))

model = Hankyu().to(device)
print("params", sum(p.numel() for p in model.parameters()))
if args.init and os.path.exists(args.init):
    model.load_state_dict(torch.load(args.init, map_location=device))
    print("resumed", args.init)
data = np.frombuffer(open(args.data, "rb").read(), dtype=np.uint8)
print("data bytes", len(data))
opt = torch.optim.AdamW(model.parameters(), lr=args.lr, weight_decay=0.01)
os.makedirs(args.out, exist_ok=True)
rng = np.random.default_rng(42)
t0 = time.time()
for step in range(args.steps):
    ix = rng.integers(0, len(data) - args.ctx - 1, size=args.batch)
    x = torch.stack([torch.from_numpy(data[i:i+args.ctx].astype(np.int64)) for i in ix]).to(device)
    y = torch.stack([torch.from_numpy(data[i+1:i+args.ctx+1].astype(np.int64)) for i in ix]).to(device)
    with torch.autocast(device, dtype=torch.bfloat16, enabled=device == "cuda"):
        loss = F.cross_entropy(model(x).reshape(-1, 256), y.reshape(-1))
    opt.zero_grad(); loss.backward()
    torch.nn.utils.clip_grad_norm_(model.parameters(), 1.0)
    opt.step()
    if step % 50 == 0:
        print(f"step {step} loss {loss.item():.4f} elapsed {time.time()-t0:.0f}s", flush=True)
    if step > 0 and step % 500 == 0:
        torch.save(model.state_dict(), f"{args.out}/hankyu2m-{step}.pt")
torch.save(model.state_dict(), f"{args.out}/hankyu2m-final.pt")
print("done")
