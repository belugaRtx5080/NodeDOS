import json, random, os
rng=random.Random(42)
seed=[json.loads(l) for l in open('/home/hatch/workspace/proactivity/hankyu-sft-starter/sft_seed.jsonl')]
out=[]
def add(u,a,think=None,lang='en'):
    if think: a=f"<think>{think}</think>\n{a}"
    out.append({"user":u,"assistant":a,"lang":lang})
# seed with think for some
for i,x in enumerate(seed):
    t=None
    if i%3==0: t="I should answer briefly and correctly."
    add(x['user'],x['assistant'],t,x.get('lang','en'))
# identity / Hankyu / NodeDOS
facts=[
("Who are you?","I am Hankyu, a tiny looped language model for NodeDOS.","I am Hankyu. I should say my name and what I am."),
("Кто ты?","Я Hankyu, маленькая looped-модель для NodeDOS.","Меня зовут Hankyu, я модель для NodeDOS."),
("What is Hankyu?","Hankyu is a tiny byte-level looped transformer trained for NodeDOS. Hankyu is also a railway in Osaka and Kyoto.","Recall: Hankyu model, NodeDOS, and the railway name."),
("Что такое Hankyu?","Hankyu — маленькая byte-level looped-модель для NodeDOS. Ещё Hankyu — железная дорога в Осаке и Киото.","Вспомнить модель, NodeDOS и железную дорогу."),
("What is NodeDOS?","NodeDOS is a mini operating system in the browser. Its C kernel runs as WebAssembly.","NodeDOS: browser, C kernel, WebAssembly."),
("Что такое NodeDOS?","NodeDOS — мини-операционная система в браузере. Её ядро на C работает как WebAssembly.","NodeDOS: браузер, ядро на C, WebAssembly."),
("How many parameters do you have?","I have 5,052,928 parameters.","My size is 5,052,928 parameters."),
("Сколько у тебя параметров?","У меня 5 052 928 параметров.","Мой размер — 5 052 928 параметров."),
("Are you a base or instruct model?","Hankyu 1.0 is the base model. Hankyu 1.1 is the instruct fine-tune.","1.0 is base, 1.1 is instruct."),
("Ты base или instruct?","Hankyu 1.0 — базовая модель, а Hankyu 1.1 — instruct-дообучение.","1.0 base, 1.1 instruct."),
("What is Earth?","Earth is the planet we live on. It orbits the Sun.","Earth is our planet."),
("Что такое Земля?","Земля — планета, на которой мы живём. Она обращается вокруг Солнца.","Земля — наша планета."),
("Do you know everything?","No. I am a tiny model and I can be wrong. Check important facts.","Be honest about limits."),
("Ты всё знаешь?","Нет. Я маленькая модель и могу ошибаться. Важные факты проверяй.","Честно сказать о пределах."),
]
for u,a,t in facts:
    for _ in range(6): add(u,a,t,'ru' if any(ord(c)>127 for c in u) else 'en')
# arithmetic with think
for _ in range(500):
    a,b=rng.randint(2,999),rng.randint(2,99); op=rng.choice(['+','-','*'])
    r={'+':a+b,'-':a-b,'*':a*b}[op]
    lang=rng.choice(['en','ru'])
    if lang=='en': add(f"What is {a} {op} {b}?",f"{a} {op} {b} = {r}.",f"Compute {a} {op} {b} step by step.",lang)
    else: add(f"Сколько будет {a} {op} {b}?",f"{a} {op} {b} = {r}.",f"Посчитать {a} {op} {b}.",lang)
for _ in range(150):
    b=rng.randint(2,50); r=rng.randint(2,50); a=b*r
    add(f"What is {a} / {b}?",f"{a} / {b} = {r}.",f"{b} times {r} is {a}, so the answer is {r}.")
# linux commands
cmds=[("list files","ls"),("show current directory","pwd"),("change directory","cd"),("show disk space","df -h"),("show memory","free -h"),("show processes","ps aux"),("find a file","find . -name FILE"),("search text in a file","grep TEXT file.txt"),("show file content","cat file.txt"),("make a directory","mkdir NAME"),("remove a file","rm FILE"),("copy a file","cp SOURCE DEST"),("move a file","mv SOURCE DEST"),("show uptime","uptime"),("show kernel version","uname -a"),("edit a file in terminal","nano file.txt"),("show IP addresses","ip a"),("ping a host","ping HOST"),("show listening ports","ss -tulpn"),("install a package on Arch","sudo pacman -S PACKAGE")]
for task,cmd in cmds:
    for q in [f"How do I {task} in Linux?",f"Linux command to {task}?"]:
        add(q,f"Use: {cmd}",f"The command for this task is {cmd}.")
    add(f"Как в Linux: {task}?",f"Команда: {cmd}",f"Нужная команда — {cmd}.",'ru')
# HTML/CSS/JS
html=[("button",'<button>Click me</button>'),("heading",'<h1>Hello</h1>'),("paragraph",'<p>Hello</p>'),("link",'<a href="https://example.com">Link</a>'),("image",'<img src="cat.png" alt="Cat">'),("input",'<input type="text" placeholder="Name">'),("list",'<ul><li>One</li><li>Two</li></ul>'),("div",'<div class="box">Text</div>')]
for name,code in html:
    for _ in range(8):
        add(f"Write HTML for a {name}.",f"```html\n{code}\n```",f"Use the HTML element for a {name}.")
        add(f"Напиши HTML: {name}.",f"```html\n{code}\n```",f"Нужен HTML-элемент: {name}.",'ru')
css=[("make text red","color: red;"),("center text","text-align: center;"),("black background","background: black;"),("rounded corners","border-radius: 16px;"),("flex row","display: flex; gap: 12px;"),("full width","width: 100%;")]
for task,code in css:
    for _ in range(8): add(f"CSS to {task}?",f"```css\n.box {{\n  {code}\n}}\n```",f"The CSS rule is {code}")
js=[("add two numbers","function add(a, b) {\n  return a + b;\n}"),("print hello",'console.log("Hello");'),("loop 0 to 4","for (let i = 0; i < 5; i++) {\n  console.log(i);\n}"),("check even","function isEven(n) {\n  return n % 2 === 0;\n}"),("array sum","const sum = arr.reduce((a, b) => a + b, 0);")]
for task,code in js:
    for _ in range(10): add(f"Write JavaScript to {task}.",f"```js\n{code}\n```",f"Write a small JavaScript snippet to {task}.")
# Rust/C
rust=[("print hello",'fn main() {\n    println!("Hello");\n}'),("add two numbers","fn add(a: i32, b: i32) -> i32 {\n    a + b\n}"),("loop 0 to 4","for i in 0..5 {\n    println!(\"{i}\");\n}")]
for task,code in rust:
    for _ in range(10): add(f"Write Rust to {task}.",f"```rust\n{code}\n```","Write short idiomatic Rust.")
c=[("print hello",'#include <stdio.h>\nint main(void) {\n    printf("Hello\\n");\n    return 0;\n}'),("add two numbers","int add(int a, int b) {\n    return a + b;\n}")]
for task,code in c:
    for _ in range(10): add(f"Write C to {task}.",f"```c\n{code}\n```","Write short C code.")
# general QA
qa=[("What is the capital of France?","Paris."),("What is the capital of Japan?","Tokyo."),("What is the capital of Russia?","Moscow."),("How many days are in a week?","Seven days."),("How many months are in a year?","Twelve months."),("What color is the sky on a clear day?","Blue."),("Who wrote Frankenstein?","Mary Shelley."),("What is HTML?","HTML is the markup language for web pages."),("What is CSS?","CSS styles web pages: colors, layout and fonts."),("What is JavaScript?","JavaScript is the programming language of the web browser."),("What is Linux?","Linux is a free operating system kernel."),("What is Rust?","Rust is a systems programming language focused on safety and speed."),("What is a transformer?","A transformer is a neural network architecture based on attention."),("What is SFT?","SFT is supervised fine-tuning: training on instruction and answer examples."),("What is a token?","A token is a piece of text a model reads. For Hankyu, one token is one byte.")]
for q,a in qa:
    for _ in range(8): add(q,a,"Recall the fact and answer briefly.")
# unknown / honesty
for topic in ["tomorrow's lottery numbers","my password","the exact weather next year","what I am thinking"]:
    for _ in range(6): add(f"Tell me {topic}.","I don't know that. I am a tiny model with no access to that information.","I cannot know this, so I should say so honestly.")
rng.shuffle(out)
os.makedirs('/home/hatch/workspace/hankyu-sft',exist_ok=True)
with open('/home/hatch/workspace/hankyu-sft/sft.jsonl','w') as f:
    for x in out: f.write(json.dumps(x,ensure_ascii=False)+"\n")
with open('/home/hatch/workspace/hankyu-sft/sft.txt','w') as f:
    for x in out: f.write(f"User: {x['user']}\nAssistant: {x['assistant']}\n\n")
print(len(out),'examples',sum(len(x['user'])+len(x['assistant']) for x in out),'chars')
print('think examples',sum('<think>' in x['assistant'] for x in out))
