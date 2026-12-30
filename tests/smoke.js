// NodeDOS smoke test: boot the kernel under Node, type commands, assert output.
const fs = require("fs");
const path = require("path");

const wasmPath = path.join(__dirname, "..", "build", "kernel.wasm");
const bytes = fs.readFileSync(wasmPath);

let output = "";
let instance;
const imports = {
  host: {
    term_write: (ptr, len) => {
      const mem = new Uint8Array(instance.exports.memory.buffer);
      output += Buffer.from(mem.slice(ptr, ptr + len)).toString("utf8");
    },
    clock_ms: () => Date.now(),
    reboot: () => {},
    poweroff: () => {},
  },
};

function type(text) {
  for (const ch of text) instance.exports.kernel_input_byte(ch.charCodeAt(0));
}

WebAssembly.instantiate(bytes, imports).then((result) => {
  instance = result.instance;
  const rc = instance.exports.kernel_boot();
  type("help\n");
  type("uname -a\n");
  type("ls\n");
  type("cat readme.txt\n");
  type("mkdir test\n");
  type("echo hello nodedos > test/a.txt\n");
  type("cat test/a.txt\n");
  type("cd test\n");
  type("pwd\n");
  type("ls ..\n");
  type("rm a.txt\n");
  type("cd ..\n");
  type("rm test\n");
  type("clawd\n");
  type("mus\n");
  type("neofetch\n");
  type("echo hello pipe | grep pipe\n");
  type("cat readme.txt | wc\n");
  type("export NAME=nodedos\n");
  type("echo $NAME $HOME\n");
  type("calc 2+3*4\n");
  type("false || echo recovered\n");
  type("true && echo ok-chain\n");
  type("echo one > log.txt\n");
  type("echo two >> log.txt\n");
  type("cat log.txt\n");
  type("cp log.txt copy.txt\n");
  type("tree\n");
  type("uptime\n");
  type("journal\n");
  type("journal --errors\n");
  type("journal --rate\n");
  type("journal --stats\n");
  type("journal --tail=3\n");
  type("journal --bogus\n");
  type("fsck\n");
  type("df\n");
  type("ll\n");
  type("seq 3\n");
  type("echo banana | rev\n");
  type("hostname\n");
  type("id\n");
  type("basename /home/user/readme.txt\n");
  type("find /home\n");
  type("newyear\n");
  type("nosuchcmd\n");

  process.stdout.write(output);
  console.log(`boot_rc=${rc} kernel.wasm=${bytes.length} bytes`);

  const expect = [
    "NodeDOS 0.3.2",
    "Welcome to NodeDOS",
    "nodedos:/home/user% ",
    "commands:",
    "NodeDOS nodedos 0.3.2 wasm32",
    "readme.txt",
    "hello nodedos",
    "/home/user/test",
    "Clawd, kernel crab",
    "Mus, chief orchestrator",
    "hello pipe",
    "nodedos /home/user",
    "14",
    "recovered",
    "ok-chain",
    "one",
    "two",
    "copy.txt",
    "kernel: boot started",
    "entries/sec (history preserved)",
    "journal: capacity 4096",
    "levels: DBG",
    "journal: unknown option --bogus",
    "fsck:",
    "0 errors",
    "ramfs0",
    "anana b".replace(" ", ""),
    "nodedos",
    "uid=1000(user)",
    "readme.txt",
    "/home/user/readme.txt",
    "New Year 2027 in",
    "nosuchcmd: command not found",
  ];
  let failed = false;
  for (const e of expect) {
    if (!output.includes(e)) {
      console.error(`MISSING: ${e}`);
      failed = true;
    }
  }
  if (rc !== 0 || failed) process.exit(1);
  console.log("SMOKE TEST PASSED");
});
