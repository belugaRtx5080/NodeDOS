#!/usr/bin/env python3
"""Hankyu 1.1 Instruct SFT from Hankyu 1.0 Base checkpoint.
Loss only on Assistant tokens, replay slice from pretrain data.
Checkpoints to --out every 500 steps (use Google Drive path in Colab).
"""
import argparse, json, os, time
import numpy as np
import torch, torch.nn as nn, torch.nn.functional as F
p=argparse.ArgumentParser()
p.add_argument('--sft',default='sft.jsonl'); p.add_argument('--replay',default='train.txt')
p.add_argument('--init',required=True); p.add_argument('--out',default='ckpt-sft')
p.add_argument('--steps',type=int,default=3000); p.add_argument('--batch',type=int,default=8)
p.add_argument('--ctx',type=int,default=1024); p.add_argument('--lr',type=float,default=2e-4)
args=p.parse_args()
D,LAYERS,LOOPS,HEADS=256,6,3,8
device='cuda' if torch.cuda.is_available() else 'cpu'
print('device',device,torch.cuda.get_device_name(0) if device=='cuda' else '',flush=True)
class Block(nn.Module):
    def __init__(self):
        super().__init__();self.ln1=nn.LayerNorm(D);self.ln2=nn.LayerNorm(D)
        self.qkv=nn.Linear(D,3*D,bias=False);self.proj=nn.Linear(D,D,bias=False)
        self.fc=nn.Linear(D,4*D,bias=False);self.fc2=nn.Linear(4*D,D,bias=False)
    def forward(self,x):
        h=self.ln1(x);B,T,_=h.shape
        q,k,v=self.qkv(h).chunk(3,dim=-1)
        q=q.view(B,T,HEADS,D//HEADS).transpose(1,2);k=k.view(B,T,HEADS,D//HEADS).transpose(1,2);v=v.view(B,T,HEADS,D//HEADS).transpose(1,2)
        y=F.scaled_dot_product_attention(q,k,v,is_causal=True)
        x=x+self.proj(y.transpose(1,2).reshape(B,T,D))
        return x+self.fc2(F.gelu(self.fc(self.ln2(x))))
class Hankyu(nn.Module):
    def __init__(self):
        super().__init__();self.tok=nn.Embedding(256,D);self.pos=nn.Embedding(args.ctx,D)
        self.blocks=nn.ModuleList([Block() for _ in range(LAYERS)]);self.lnf=nn.LayerNorm(D)
        self.head=nn.Linear(D,256,bias=False);self.head.weight=self.tok.weight
    def forward(self,idx):
        x=self.tok(idx)+self.pos(torch.arange(idx.shape[1],device=idx.device))
        for _ in range(LOOPS):
            for b in self.blocks: x=b(x)
        return self.head(self.lnf(x))
model=Hankyu().to(device);print('params',sum(p.numel() for p in model.parameters()),flush=True)
ck=torch.load(args.init,map_location=device)
model.load_state_dict(ck['model'] if isinstance(ck,dict) and 'model' in ck else ck)
print('init from',args.init,'step',ck.get('step') if isinstance(ck,dict) else '?',flush=True)
examples=[json.loads(l) for l in open(args.sft,encoding='utf-8')]
print('sft examples',len(examples),flush=True)
replay=np.frombuffer(open(args.replay,'rb').read(),dtype=np.uint8) if os.path.exists(args.replay) else None
print('replay bytes',0 if replay is None else len(replay),flush=True)
opt=torch.optim.AdamW(model.parameters(),lr=args.lr,weight_decay=0.01)
sched=torch.optim.lr_scheduler.CosineAnnealingLR(opt,T_max=args.steps,eta_min=args.lr*0.1)
rng=np.random.default_rng(123);os.makedirs(args.out,exist_ok=True)
def save(step):
    path=f"{args.out}/hankyu-sft-{step}.pt"
    torch.save({'model':model.state_dict(),'opt':opt.state_dict(),'step':step,'base_step':17000},path)
    print('saved',path,flush=True)
def sft_batch():
    xs=[];ys=[]
    for _ in range(args.batch):
        ex=examples[rng.integers(len(examples))]
        prompt=f"User: {ex['user']}\nAssistant: ".encode()
        answer=(ex['assistant']+"\n\n").encode()
        ids=list(prompt+answer)[:args.ctx]
        labels=[-100]*len(prompt)+list(answer)
        labels=labels[:args.ctx]
        pad=args.ctx-len(ids)
        xs.append(ids+[10]*pad);ys.append(labels+[-100]*pad)
    return torch.tensor(xs,device=device),torch.tensor(ys,device=device)
def replay_batch():
    ix=rng.integers(0,len(replay)-args.ctx-1,size=args.batch)
    x=torch.stack([torch.from_numpy(replay[i:i+args.ctx].astype(np.int64)) for i in ix]).to(device)
    y=torch.stack([torch.from_numpy(replay[i+1:i+args.ctx+1].astype(np.int64)) for i in ix]).to(device)
    return x,y
t0=time.time()
for step in range(args.steps+1):
    if replay is not None and step%4==3:
        x,y=replay_batch();kind='replay'
        with torch.autocast(device,dtype=torch.bfloat16,enabled=device=='cuda'):
            logits=model(x);loss=F.cross_entropy(logits[:,:-1].reshape(-1,256),y[:,:-1].reshape(-1))
    else:
        x,y=sft_batch();kind='sft'
        with torch.autocast(device,dtype=torch.bfloat16,enabled=device=='cuda'):
            logits=model(x);loss=F.cross_entropy(logits[:,:-1].reshape(-1,256),y[:,1:].reshape(-1),ignore_index=-100)
    if step%50==0: print(f"step {step} loss {loss.item():.4f} {kind} elapsed {time.time()-t0:.0f}s",flush=True)
    if step>0 and step%500==0: save(step)
    if step==args.steps: break
    opt.zero_grad();loss.backward();torch.nn.utils.clip_grad_norm_(model.parameters(),1.0);opt.step();sched.step()
save(args.steps);print('done',flush=True)
