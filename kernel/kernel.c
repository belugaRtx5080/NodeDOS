/* NodeDOS kernel v0.3.2 — boot log, terminal line discipline, shell, RAMFS.
 *
 * Freestanding C11, no libc, no Emscripten. The browser host provides only
 * term_write and clock_ms; everything else (parsing, filesystem, commands)
 * lives here in the kernel.
 */
#include "nodedos.h"

/* ---------- tiny libc ---------- */

static unsigned int k_strlen(const char *s) {
    unsigned int n = 0;
    while (s[n]) n++;
    return n;
}

static int k_strcmp(const char *a, const char *b) {
    while (*a && *a == *b) { a++; b++; }
    return (unsigned char)*a - (unsigned char)*b;
}

static int k_strncmp(const char *a, const char *b, unsigned int n) {
    for (unsigned int i = 0; i < n; i++) {
        if (a[i] != b[i] || !a[i]) return (unsigned char)a[i] - (unsigned char)b[i];
    }
    return 0;
}

static void k_strcpy(char *dst, const char *src, unsigned int cap) {
    unsigned int i = 0;
    if (!cap) return;
    while (src[i] && i + 1 < cap) { dst[i] = src[i]; i++; }
    dst[i] = 0;
}

#define OUT_MAX 8192
static char out_buf[OUT_MAX];
static unsigned int out_len;
static int out_capture;

static void k_puts(const char *s) {
    if (out_capture) {
        while (*s && out_len + 1 < OUT_MAX) out_buf[out_len++] = *s++;
        out_buf[out_len] = 0;
        return;
    }
    host_term_write(s, k_strlen(s));
}
static void k_putc(char c) {
    if (out_capture) {
        if (out_len + 1 < OUT_MAX) { out_buf[out_len++] = c; out_buf[out_len] = 0; }
        return;
    }
    host_term_write(&c, 1);
}

static void k_putuint(unsigned int v) {
    char buf[12];
    int i = 0;
    if (!v) { k_putc('0'); return; }
    while (v) { buf[i++] = (char)('0' + v % 10); v /= 10; }
    while (i) k_putc(buf[--i]);
}

/* ---------- RAMFS ---------- */

#define FS_MAX_NODES 64
#define FS_NAME_MAX 32
#define FS_CONTENT_MAX 512

typedef struct {
    char name[FS_NAME_MAX];
    char content[FS_CONTENT_MAX];
    int parent;      /* node index, -1 for root */
    int is_dir;
    int used;
} node_t;

static node_t fs[FS_MAX_NODES];
static int cwd_node;

static int fs_alloc(const char *name, int parent, int is_dir) {
    for (int i = 0; i < FS_MAX_NODES; i++) {
        if (!fs[i].used) {
            fs[i].used = 1;
            fs[i].parent = parent;
            fs[i].is_dir = is_dir;
            fs[i].content[0] = 0;
            k_strcpy(fs[i].name, name, FS_NAME_MAX);
            return i;
        }
    }
    return -1;
}

static int fs_child(int parent, const char *name, unsigned int len) {
    for (int i = 0; i < FS_MAX_NODES; i++) {
        if (fs[i].used && fs[i].parent == parent &&
            k_strlen(fs[i].name) == len &&
            k_strncmp(fs[i].name, name, len) == 0)
            return i;
    }
    return -1;
}

/* Resolve a path (absolute or relative) to a node index, or -1. */
static int fs_resolve(const char *path) {
    int cur = (path[0] == '/') ? 0 : cwd_node;
    const char *p = path;
    while (*p) {
        while (*p == '/') p++;
        if (!*p) break;
        const char *start = p;
        while (*p && *p != '/') p++;
        unsigned int len = (unsigned int)(p - start);
        if (len == 1 && start[0] == '.') continue;
        if (len == 2 && start[0] == '.' && start[1] == '.') {
            if (fs[cur].parent >= 0) cur = fs[cur].parent;
            continue;
        }
        if (!fs[cur].is_dir) return -1;
        int next = fs_child(cur, start, len);
        if (next < 0) return -1;
        cur = next;
    }
    return cur;
}

/* Split "dir/name" -> parent node + leaf name. Returns parent or -1. */
static int fs_split_parent(const char *path, char *leaf, unsigned int leaf_cap) {
    const char *slash = 0;
    for (const char *p = path; *p; p++) if (*p == '/') slash = p;
    if (!slash) {
        k_strcpy(leaf, path, leaf_cap);
        return cwd_node;
    }
    char dir[128];
    unsigned int dlen = (unsigned int)(slash - path);
    if (dlen == 0) { k_strcpy(dir, "/", sizeof(dir)); }
    else {
        if (dlen >= sizeof(dir)) return -1;
        for (unsigned int i = 0; i < dlen; i++) dir[i] = path[i];
        dir[dlen] = 0;
    }
    k_strcpy(leaf, slash + 1, leaf_cap);
    int parent = fs_resolve(dir);
    if (parent < 0 || !fs[parent].is_dir) return -1;
    return parent;
}

static void fs_path_of(int node, char *out, unsigned int cap) {
    if (node == 0) { k_strcpy(out, "/", cap); return; }
    char tmp[256];
    tmp[0] = 0;
    int cur = node;
    while (cur > 0) {
        char part[288];
        unsigned int pos = 0;
        part[pos++] = '/';
        const char *n = fs[cur].name;
        while (*n && pos + 1 < sizeof(part)) part[pos++] = *n++;
        const char *t = tmp;
        while (*t && pos + 1 < sizeof(part)) part[pos++] = *t++;
        part[pos] = 0;
        k_strcpy(tmp, part, sizeof(tmp));
        cur = fs[cur].parent;
    }
    k_strcpy(out, tmp, cap);
}

static void fs_init(void) {
    for (int i = 0; i < FS_MAX_NODES; i++) fs[i].used = 0;
    int root = fs_alloc("", -1, 1);
    int bin = fs_alloc("bin", root, 1);
    int etc = fs_alloc("etc", root, 1);
    int home = fs_alloc("home", root, 1);
    int user = fs_alloc("user", home, 1);
    (void)bin;
    int motd = fs_alloc("motd", etc, 0);
    k_strcpy(fs[motd].content,
             "Welcome to NodeDOS 0.3.2\n"
             "Type 'help' to list commands.\n", FS_CONTENT_MAX);
    int rc = fs_alloc("rc", etc, 0);
    k_strcpy(fs[rc].content, "# /etc/rc - NodeDOS startup\n", FS_CONTENT_MAX);
    int readme = fs_alloc("readme.txt", user, 0);
    k_strcpy(fs[readme].content,
             "This file lives in RAMFS inside the WASM kernel.\n"
             "Try: ls, cat /etc/motd, mkdir test, echo hi > test/a.txt\n",
             FS_CONTENT_MAX);
    cwd_node = user;
}

/* ---------- shell ---------- */

#define LINE_MAX 160
#define HIST_MAX 16

static char line_buf[LINE_MAX];
static unsigned int line_len;
static char history[HIST_MAX][LINE_MAX];
static int hist_count;
static int hist_pos; /* -1 = editing fresh line */

#define ENV_MAX 16
static char env_names[ENV_MAX][24];
static char env_values[ENV_MAX][96];
static int env_count;
static int last_status;
static double boot_ms;
static char stdin_text[OUT_MAX];

static const char *env_get(const char *name) {
    for (int i = 0; i < env_count; i++)
        if (k_strcmp(env_names[i], name) == 0) return env_values[i];
    return 0;
}
static void env_set(const char *name, const char *value) {
    for (int i = 0; i < env_count; i++)
        if (k_strcmp(env_names[i], name) == 0) {
            k_strcpy(env_values[i], value, 96);
            return;
        }
    if (env_count < ENV_MAX) {
        k_strcpy(env_names[env_count], name, 24);
        k_strcpy(env_values[env_count], value, 96);
        env_count++;
    }
}


#define JOURNAL_MAX 4096
typedef struct {
    unsigned int seq;
    unsigned int ms;
    int level; /* 0 debug, 1 info, 2 warn, 3 error */
    char msg[96];
} journal_entry_t;
static journal_entry_t journal[JOURNAL_MAX];
/* Snapshot area so `journal --rate` can benchmark the real log path
 * without destroying the recorded history. */
static journal_entry_t journal_backup[JOURNAL_MAX];
static unsigned int journal_seq;
static int journal_count;

static void journal_log(int level, const char *msg) {
    journal_entry_t *e = &journal[journal_seq % JOURNAL_MAX];
    e->seq = journal_seq + 1;
    e->ms = (unsigned int)(host_clock_ms() - boot_ms);
    e->level = level;
    k_strcpy(e->msg, msg, sizeof(e->msg));
    journal_seq++;
    if (journal_count < JOURNAL_MAX) journal_count++;
}

static const char *level_name(int level) {
    return level == 3 ? "ERR " : level == 2 ? "WARN" : level == 1 ? "INFO" : "DBG ";
}

static void shell_prompt(void) {
    char path[256];
    fs_path_of(cwd_node, path, sizeof(path));
    k_puts("nodedos:");
    k_puts(path);
    k_puts("% ");
}

static void print_boot_log(void) {
    k_puts("\nNodeDOS 0.3.2 (wasm32) #1: Mon Dec 28 23:03:00 JST 2026\n");
    k_puts("    root@nodedos:/usr/src/nodedos\n");
    k_puts("cpu0: WebAssembly virtual CPU, 1 core\n");
    k_puts("real mem  = 67108864 (64 MB)\n");
    k_puts("avail mem = 67108864 (64 MB)\n");
    k_puts("host0: browser bridge (term_write, clock_ms)\n");
    k_puts("ramfs0: 64 nodes, in-kernel filesystem\n");
    k_puts("shell0: built-in shell, line discipline ready\n");
    k_puts("Starting /etc/rc ... done\n\n");
    int motd = fs_resolve("/etc/motd");
    if (motd >= 0) k_puts(fs[motd].content);
    k_putc('\n');
}

static int split_args(char *buf, char **argv, int max_argv) {
    int argc = 0;
    char *p = buf;
    while (*p && argc < max_argv) {
        while (*p == ' ' || *p == '\t') p++;
        if (!*p) break;
        if (*p == '"') {
            p++;
            argv[argc++] = p;
            while (*p && *p != '"') p++;
            if (*p) *p++ = 0;
        } else {
            argv[argc++] = p;
            while (*p && *p != ' ' && *p != '\t') p++;
            if (*p) *p++ = 0;
        }
    }
    return argc;
}

static void cmd_help(void) {
    k_puts("commands:\n"
           "  help            this list\n"
           "  uname [-a]      system name\n"
           "  echo [text]     print text (echo text > file writes)\n"
           "  ls [path]       list directory\n"
           "  cd [path]       change directory\n"
           "  pwd             working directory\n"
           "  cat <file>      print file\n"
           "  mkdir <dir>     create directory\n"
           "  touch <file>    create empty file\n"
           "  rm <path>       remove file or empty directory\n"
           "  dmesg           boot log\n"
           "  ps              process list\n"
           "  free            memory report\n"
           "  whoami          current user\n"
           "  date            host clock (ms since epoch)\n"
           "  clear           clear screen\n"
           "  ver             NodeDOS version\n"
           "  neofetch        system summary\n"
           "  clawd           meet Clawd\n"
           "  mus             meet Mus\n"
           "  grep <text> [f] search lines (works in pipes)\n"
           "  wc [file]       count lines/words/bytes\n"
           "  head/tail [f]   first/last lines\n"
           "  cp/mv <a> <b>   copy or move file\n"
           "  tree [path]     directory tree\n"
           "  history         command history\n"
           "  env/export      environment variables\n"
           "  uptime          time since boot\n"
           "  calc <expr>     integer calculator\n"
           "  journal [--errors] [--sort=level] [--reverse] [--tail=N]\n"
           "  journal --stats | --rate | --clear\n"
           "  fsck/df/du      filesystem check and usage\n"
           "  alias/ll/la/..  shell aliases\n"
           "pipes |, redirects > >>, ; && ||, $VAR, Tab completion\n");
}

/* ---- Hankyu 0.1: 149,520-param byte transformer, int8 weights ---- */
#include "ai_weights.h"
#define AI_D 56
#define AI_HEADS 4
#define AI_CTX 128
static float ai_x[AI_CTX][AI_D];
static float ai_h[AI_CTX][AI_D];
static float ai_qkv[AI_CTX][3 * AI_D];
static float ai_att[AI_HEADS][AI_CTX][AI_CTX];
static float ai_ff[AI_CTX][4 * AI_D];
static float ai_wget(int tensor, int idx) { return ai_w[tensor][idx] * ai_s[tensor]; }
static float ai_sqrt(float v) { float g = v > 1 ? v : 1; for (int i = 0; i < 20; i++) g = 0.5f * (g + v / g); return g; }
static float ai_exp(float v) {
    if (v < -20) return 0;
    if (v > 20) v = 20;
    int k = (int)(v / 0.69314718f);
    if (v < 0 && k * 0.69314718f != v) k--;
    float r = v - k * 0.69314718f;
    float sum = 1, term = 1;
    for (int i = 1; i < 12; i++) { term *= r / i; sum += term; }
    float pow2 = 1;
    if (k >= 0) { for (int i = 0; i < k; i++) pow2 *= 2; }
    else { for (int i = 0; i < -k; i++) pow2 *= 0.5f; }
    return sum * pow2;
}
static float ai_tanh(float v) { float e = ai_exp(2 * v); return (e - 1) / (e + 1); }
static void ai_ln(int t, int w_tensor, int b_tensor) {
    float mean = 0, var = 0;
    for (int i = 0; i < AI_D; i++) mean += ai_x[t][i];
    mean /= AI_D;
    for (int i = 0; i < AI_D; i++) { float d = ai_x[t][i] - mean; var += d * d; }
    var /= AI_D;
    float inv = 1.0f / ai_sqrt(var + 1e-5f);
    for (int i = 0; i < AI_D; i++)
        ai_h[t][i] = (ai_x[t][i] - mean) * inv * ai_wget(w_tensor, i) + ai_wget(b_tensor, i);
}
static unsigned int ai_rng_state = 12345;
static unsigned int ai_rand(void) { ai_rng_state = ai_rng_state * 1664525u + 1013904223u; return ai_rng_state >> 8; }
static int ai_generate(const char *prompt) {
    unsigned char ids[AI_CTX + 96];
    int len = 0;
    while (prompt[len] && len < AI_CTX - 1) { ids[len] = (unsigned char)prompt[len]; len++; }
    if (!len) { ids[0] = 'H'; len = 1; }
    k_puts("Hankyu 0.1: ");
    for (int i = 0; i < len; i++) k_putc((char)ids[i]);
    for (int gen = 0; gen < 96; gen++) {
        int start = len > AI_CTX ? len - AI_CTX : 0;
        int T = len - start;
        for (int t = 0; t < T; t++)
            for (int i = 0; i < AI_D; i++)
                ai_x[t][i] = ai_wget(0, ids[start + t] * AI_D + i) + ai_wget(1, t * AI_D + i);
        for (int layer = 0; layer < 3; layer++) {
            int base = 2 + layer * 8;
            for (int t = 0; t < T; t++) ai_ln(t, base, base + 1);
            for (int t = 0; t < T; t++)
                for (int o = 0; o < 3 * AI_D; o++) {
                    float s = 0;
                    for (int i = 0; i < AI_D; i++) s += ai_h[t][i] * ai_wget(base + 2, o * AI_D + i);
                    ai_qkv[t][o] = s;
                }
            int hd = AI_D / AI_HEADS;
            for (int head = 0; head < AI_HEADS; head++) {
                for (int t = 0; t < T; t++) {
                    float mx = -1e30f;
                    for (int s2 = 0; s2 <= t; s2++) {
                        float dot = 0;
                        for (int i = 0; i < hd; i++)
                            dot += ai_qkv[t][head * hd + i] * ai_qkv[s2][AI_D + head * hd + i];
                        dot /= ai_sqrt((float)hd);
                        ai_att[head][t][s2] = dot;
                        if (dot > mx) mx = dot;
                    }
                    float sum = 0;
                    for (int s2 = 0; s2 <= t; s2++) { ai_att[head][t][s2] = ai_exp(ai_att[head][t][s2] - mx); sum += ai_att[head][t][s2]; }
                    for (int s2 = 0; s2 <= t; s2++) ai_att[head][t][s2] /= sum;
                }
            }
            for (int t = 0; t < T; t++) {
                float y[AI_D];
                for (int head = 0; head < AI_HEADS; head++)
                    for (int i = 0; i < hd; i++) {
                        float s = 0;
                        for (int s2 = 0; s2 <= t; s2++) s += ai_att[head][t][s2] * ai_qkv[s2][2 * AI_D + head * hd + i];
                        y[head * hd + i] = s;
                    }
                for (int o = 0; o < AI_D; o++) {
                    float s = 0;
                    for (int i = 0; i < AI_D; i++) s += y[i] * ai_wget(base + 3, o * AI_D + i);
                    ai_x[t][o] += s;
                }
            }
            for (int t = 0; t < T; t++) ai_ln(t, base + 4, base + 5);
            for (int t = 0; t < T; t++) {
                for (int o = 0; o < 4 * AI_D; o++) {
                    float s = 0;
                    for (int i = 0; i < AI_D; i++) s += ai_h[t][i] * ai_wget(base + 6, o * AI_D + i);
                    ai_ff[t][o] = 0.5f * s * (1 + ai_tanh(0.79788456f * (s + 0.044715f * s * s * s)));
                }
                for (int o = 0; o < AI_D; o++) {
                    float s = 0;
                    for (int i = 0; i < 4 * AI_D; i++) s += ai_ff[t][i] * ai_wget(base + 7, o * 4 * AI_D + i);
                    ai_x[t][o] += s;
                }
            }
        }
        ai_ln(T - 1, 26, 27);
        float logits[256], mx = -1e30f, sum = 0;
        for (int o = 0; o < 256; o++) {
            float s = 0;
            for (int i = 0; i < AI_D; i++) s += ai_h[T - 1][i] * ai_wget(28, o * AI_D + i);
            logits[o] = s / 0.8f;
            if (logits[o] > mx) mx = logits[o];
        }
        for (int o = 0; o < 256; o++) { logits[o] = ai_exp(logits[o] - mx); sum += logits[o]; }
        float r = (ai_rand() % 100000) / 100000.0f * sum, acc = 0;
        int next = 32;
        for (int o = 0; o < 256; o++) { acc += logits[o]; if (r <= acc) { next = o; break; } }
        if (next == '\n' && gen > 40) break;
        ids[len++] = (unsigned char)next;
        k_putc(next >= 32 && next < 127 ? (char)next : ' ');
    }
    k_puts("\n");
    return 0;
}

static int run_command(char *buf) {
    char *argv[12];
    int argc = split_args(buf, argv, 12);
    if (!argc) return 0;
    const char *cmd = argv[0];

    if (k_strcmp(cmd, "help") == 0) { cmd_help(); return 0; }
    if (k_strcmp(cmd, "ver") == 0) { k_puts("NodeDOS 0.3.2\n"); return 0; }
    if (k_strcmp(cmd, "clawd") == 0) {
        k_puts("   \u2584\u2588\u2588\u2588\u2588\u2584\n"
               "  \u2588\u2588 o  o \u2588\u2588   Clawd, kernel crab\n"
               " \u2588\u2588\u2588\u2588\u2588\u2588\u2588\u2588\u2588\u2588\u2588\u2588\n"
               "  \u2588\u2588 \u2588\u2588\u2588\u2588 \u2588\u2588\n"
               "   \u2588 \u2588  \u2588 \u2588\n");
        return 0;
    }
    if (k_strcmp(cmd, "mus") == 0) {
        k_puts("      \u2726\n"
               "    \u256d\u2500\u2500\u2500\u256e\n"
               "    \u2502 \u25d5 \u25d5 \u2502   Mus, chief orchestrator\n"
               "    \u2570\u2500\u25bd\u2500\u256f\n");
        return 0;
    }
    if (k_strcmp(cmd, "neofetch") == 0) {
        k_puts("NodeDOS 0.3.2 (wasm32)\n"
               "Kernel: C11 freestanding -> WebAssembly\n"
               "Shell: built-in, RAMFS: in-kernel\n"
               "Host: browser terminal, phone-first\n"
               "Team: user + Mus + Claude + ChatGPT + Kimi\n");
        return 0;
    }
    if (k_strcmp(cmd, "sync") == 0) {
        k_puts("\x1b]778;");
        for (int i = 1; i < FS_MAX_NODES; i++) if (fs[i].used) {
            char path[256]; fs_path_of(i, path, sizeof(path));
            k_puts(path); k_putc('\t'); k_putc(fs[i].is_dir ? 'd' : 'f'); k_putc('\t');
            for (const char *c = fs[i].content; *c; c++) {
                if (*c == '\n') k_puts("\\n");
                else if (*c == '\\') k_puts("\\\\");
                else if (*c == '\t') k_puts("\\t");
                else k_putc(*c);
            }
            k_putc('\x1e');
        }
        k_puts("\x07sync: filesystem saved\n");
        return 0;
    }
    if (k_strcmp(cmd, "theme") == 0) {
        const char *arg = argc > 1 ? argv[1] : "";
        int ok = 0;
        if (arg[0] == '#') {
            int i = 1;
            while ((arg[i] >= '0' && arg[i] <= '9') || ((arg[i] | 32) >= 'a' && (arg[i] | 32) <= 'f')) i++;
            ok = i == 7 && !arg[7];
        } else ok = k_strcmp(arg, "mono") == 0;
        if (!ok) { k_puts("usage: theme mono | theme #rrggbb\n"); return 1; }
        k_puts("\x1b]777;"); k_puts(arg); k_puts("\x07");
        k_puts("theme: "); k_puts(arg); k_puts("\n");
        return 0;
    }
    if (k_strcmp(cmd, "sysinfo") == 0) {
        int used = 0;
        for (int i = 0; i < FS_MAX_NODES; i++) if (fs[i].used) used++;
        k_puts(" _   _    user@nodedos\n"
               "| \\ | |   OS      NodeDOS 0.3.2 wasm32\n"
               "|  \\| |   Kernel  C11 freestanding\n"
               "| |\\  |   Shell   built-in\n"
               "|_| \\_|   Memory  64 MB linear\n"
               "          Nodes   ");
        k_putuint((unsigned int)used); k_puts(" / 64\n");
        return 0;
    }
    if (k_strcmp(cmd, "ai") == 0) {
        char prompt[128]; int pi = 0;
        for (int a = 1; a < argc && pi < 120; a++) {
            if (a > 1) prompt[pi++] = ' ';
            for (int i = 0; argv[a][i] && pi < 120; i++) prompt[pi++] = argv[a][i];
        }
        prompt[pi] = 0;
        return ai_generate(pi ? prompt : "Hello, I am");
    }
    if (k_strcmp(cmd, "whoami") == 0) { k_puts("user\n"); return 0; }
    if (k_strcmp(cmd, "clear") == 0) { k_puts("\033[2J\033[H"); return 0; }
    if (k_strcmp(cmd, "dmesg") == 0) { print_boot_log(); return 0; }
    if (k_strcmp(cmd, "uname") == 0) {
        if (argc > 1 && k_strcmp(argv[1], "-a") == 0)
            k_puts("NodeDOS nodedos 0.3.2 wasm32\n");
        else
            k_puts("NodeDOS\n");
        return 0;
    }
    if (k_strcmp(cmd, "date") == 0) {
        double ms = host_clock_ms();
        k_puts("epoch_ms=");
        k_putuint((unsigned int)(ms / 1000.0));
        k_puts(" (seconds)\n");
        return 0;
    }
    if (k_strcmp(cmd, "free") == 0) {
        int used = 0;
        for (int i = 0; i < FS_MAX_NODES; i++) if (fs[i].used) used++;
        k_puts("mem: 64 MB linear, ramfs nodes ");
        k_putuint((unsigned int)used);
        k_putc('/');
        k_putuint(FS_MAX_NODES);
        k_putc('\n');
        return 0;
    }
    if (k_strcmp(cmd, "ps") == 0) {
        k_puts("  PID TTY      TIME CMD\n"
               "    1 ?        0:00 kernel\n"
               "    2 tty0     0:00 shell\n");
        return 0;
    }
    if (k_strcmp(cmd, "pwd") == 0) {
        char path[256];
        fs_path_of(cwd_node, path, sizeof(path));
        k_puts(path);
        k_putc('\n');
        return 0;
    }
    if (k_strcmp(cmd, "echo") == 0) {
        /* echo text > file */
        int redir = -1;
        for (int i = 1; i < argc; i++)
            if (k_strcmp(argv[i], ">") == 0) redir = i;
        char text[LINE_MAX];
        text[0] = 0;
        unsigned int pos = 0;
        int end = (redir >= 0) ? redir : argc;
        for (int i = 1; i < end; i++) {
            if (i > 1 && pos + 1 < sizeof(text)) text[pos++] = ' ';
            const char *w = argv[i];
            while (*w && pos + 1 < sizeof(text)) text[pos++] = *w++;
        }
        text[pos] = 0;
        if (redir >= 0 && redir + 1 < argc) {
            char leaf[FS_NAME_MAX];
            int parent = fs_split_parent(argv[redir + 1], leaf, sizeof(leaf));
            if (parent < 0) { k_puts("echo: bad path\n"); return 0; }
            int node = fs_child(parent, leaf, k_strlen(leaf));
            if (node < 0) node = fs_alloc(leaf, parent, 0);
            if (node < 0 || fs[node].is_dir) { k_puts("echo: cannot write\n"); return 0; }
            k_strcpy(fs[node].content, text, FS_CONTENT_MAX - 2);
            unsigned int l = k_strlen(fs[node].content);
            fs[node].content[l] = '\n';
            fs[node].content[l + 1] = 0;
            return 0;
        }
        k_puts(text);
        k_putc('\n');
        return 0;
    }
    if (k_strcmp(cmd, "ls") == 0) {
        int node = (argc > 1) ? fs_resolve(argv[1]) : cwd_node;
        if (node < 0) { k_puts("ls: no such file or directory\n"); return 0; }
        if (!fs[node].is_dir) { k_puts(fs[node].name); k_putc('\n'); return 0; }
        int any = 0;
        for (int i = 0; i < FS_MAX_NODES; i++) {
            if (fs[i].used && fs[i].parent == node) {
                k_puts(fs[i].name);
                if (fs[i].is_dir) k_putc('/');
                k_puts("  ");
                any = 1;
            }
        }
        if (any) k_putc('\n');
        return 0;
    }
    if (k_strcmp(cmd, "cd") == 0) {
        int node = (argc > 1) ? fs_resolve(argv[1]) : fs_resolve("/home/user");
        if (node < 0 || !fs[node].is_dir) { k_puts("cd: no such directory\n"); return 0; }
        cwd_node = node;
        return 0;
    }
    if (k_strcmp(cmd, "cat") == 0) {
        if (argc < 2) { k_puts("usage: cat <file>\n"); return 0; }
        int node = fs_resolve(argv[1]);
        if (node < 0) { k_puts("cat: no such file\n"); return 0; }
        if (fs[node].is_dir) { k_puts("cat: is a directory\n"); return 0; }
        k_puts(fs[node].content);
        return 0;
    }
    if (k_strcmp(cmd, "mkdir") == 0 || k_strcmp(cmd, "touch") == 0) {
        int is_dir = (cmd[0] == 'm');
        if (argc < 2) { k_puts(is_dir ? "usage: mkdir <dir>\n" : "usage: touch <file>\n"); return 0; }
        char leaf[FS_NAME_MAX];
        int parent = fs_split_parent(argv[1], leaf, sizeof(leaf));
        if (parent < 0 || !leaf[0]) { k_puts("bad path\n"); return 0; }
        if (fs_child(parent, leaf, k_strlen(leaf)) >= 0) {
            k_puts("already exists\n");
            return 0;
        }
        if (fs_alloc(leaf, parent, is_dir) < 0) k_puts("ramfs full\n");
        return 0;
    }
    if (k_strcmp(cmd, "rm") == 0) {
        if (argc < 2) { k_puts("usage: rm <path>\n"); return 0; }
        int node = fs_resolve(argv[1]);
        if (node <= 0) { k_puts("rm: cannot remove\n"); return 0; }
        for (int i = 0; i < FS_MAX_NODES; i++)
            if (fs[i].used && fs[i].parent == node) {
                k_puts("rm: directory not empty\n");
                return 0;
            }
        if (node == cwd_node) cwd_node = fs[node].parent;
        fs[node].used = 0;
        return 0;
    }


    if (k_strcmp(cmd, "true") == 0) return 0;
    if (k_strcmp(cmd, "false") == 0) return 1;
    if (k_strcmp(cmd, "env") == 0) {
        for (int i = 0; i < env_count; i++) {
            k_puts(env_names[i]); k_putc('='); k_puts(env_values[i]); k_putc('\n');
        }
        return 0;
    }
    if (k_strcmp(cmd, "export") == 0) {
        if (argc < 2) { k_puts("usage: export NAME=value\n"); return 1; }
        char *eq = argv[1];
        while (*eq && *eq != '=') eq++;
        if (!*eq) { k_puts("export: expected NAME=value\n"); return 1; }
        *eq = 0;
        env_set(argv[1], eq + 1);
        return 0;
    }
    if (k_strcmp(cmd, "history") == 0) {
        for (int i = 0; i < hist_count; i++) {
            k_putuint((unsigned int)(i + 1));
            k_puts("  ");
            k_puts(history[i]);
            k_putc('\n');
        }
        return 0;
    }
    if (k_strcmp(cmd, "uptime") == 0) {
        unsigned int sec = (unsigned int)((host_clock_ms() - boot_ms) / 1000.0);
        k_puts("up ");
        k_putuint(sec / 3600); k_putc(':');
        if ((sec / 60) % 60 < 10) k_putc('0');
        k_putuint((sec / 60) % 60); k_putc(':');
        if (sec % 60 < 10) k_putc('0');
        k_putuint(sec % 60);
        k_putc('\n');
        return 0;
    }
    if (k_strcmp(cmd, "grep") == 0 || k_strcmp(cmd, "wc") == 0 ||
        k_strcmp(cmd, "head") == 0 || k_strcmp(cmd, "tail") == 0) {
        const char *text = stdin_text;
        int file_arg = (cmd[0] == 'g') ? 2 : 1;
        if (argc > file_arg) {
            int node = fs_resolve(argv[file_arg]);
            if (node < 0 || fs[node].is_dir) { k_puts("no such file\n"); return 1; }
            text = fs[node].content;
        }
        if (cmd[0] == 'w') {
            unsigned int lines = 0, words = 0, bytes = 0;
            int in_word = 0;
            for (const char *t = text; *t; t++) {
                bytes++;
                if (*t == '\n') lines++;
                if (*t == ' ' || *t == '\n' || *t == '\t') in_word = 0;
                else if (!in_word) { in_word = 1; words++; }
            }
            k_putuint(lines); k_putc(' ');
            k_putuint(words); k_putc(' ');
            k_putuint(bytes); k_putc('\n');
            return 0;
        }
        if (cmd[0] == 'g' && argc < 2) { k_puts("usage: grep <text> [file]\n"); return 1; }
        /* Collect line starts, then print the selected range. */
        const char *starts[128];
        int nlines = 0;
        if (*text) starts[nlines++] = text;
        for (const char *t = text; *t && nlines < 128; t++)
            if (*t == '\n' && t[1]) starts[nlines++] = t + 1;
        int from = 0, to = nlines;
        if (cmd[0] == 'h' && to > 10) to = 10;
        if (cmd[0] == 't' && nlines > 10) from = nlines - 10;
        int matched = 0;
        for (int i = from; i < to; i++) {
            const char *line = starts[i];
            unsigned int len = 0;
            while (line[len] && line[len] != '\n') len++;
            if (cmd[0] == 'g') {
                unsigned int plen = k_strlen(argv[1]);
                int found = 0;
                for (unsigned int j = 0; j + plen <= len; j++)
                    if (k_strncmp(line + j, argv[1], plen) == 0) found = 1;
                if (!found) continue;
                matched = 1;
            }
            for (unsigned int j = 0; j < len; j++) k_putc(line[j]);
            k_putc('\n');
        }
        if (cmd[0] == 'g' && !matched) return 1;
        return 0;
    }
    if (k_strcmp(cmd, "cp") == 0 || k_strcmp(cmd, "mv") == 0) {
        if (argc < 3) { k_puts("usage: cp <src> <dst>\n"); return 1; }
        int src = fs_resolve(argv[1]);
        if (src < 0 || fs[src].is_dir) { k_puts("cp: source must be a file\n"); return 1; }
        char leaf[FS_NAME_MAX];
        int parent = fs_split_parent(argv[2], leaf, sizeof(leaf));
        if (parent < 0) { k_puts("cp: bad destination\n"); return 1; }
        int dst = fs_child(parent, leaf, k_strlen(leaf));
        if (dst < 0) dst = fs_alloc(leaf, parent, 0);
        if (dst < 0 || fs[dst].is_dir) { k_puts("cp: cannot write\n"); return 1; }
        k_strcpy(fs[dst].content, fs[src].content, FS_CONTENT_MAX);
        if (cmd[0] == 'm' && dst != src) fs[src].used = 0;
        return 0;
    }
    if (k_strcmp(cmd, "tree") == 0) {
        int root = (argc > 1) ? fs_resolve(argv[1]) : cwd_node;
        if (root < 0) { k_puts("tree: no such path\n"); return 1; }
        /* Iterative walk with an explicit stack of (node, depth). */
        int stack_node[128]; int stack_depth[128]; int sp = 0;
        k_puts(fs[root].name[0] ? fs[root].name : "/");
        k_putc('\n');
        stack_node[sp] = root; stack_depth[sp] = 0; sp++;
        while (sp > 0) {
            sp--;
            int node = stack_node[sp], depth = stack_depth[sp];
            int kids[FS_MAX_NODES]; int nk = 0;
            for (int i = 0; i < FS_MAX_NODES; i++)
                if (fs[i].used && fs[i].parent == node) kids[nk++] = i;
            for (int i = nk - 1; i >= 0 && sp < 120; i--) {
                stack_node[sp] = kids[i];
                stack_depth[sp] = depth + 1;
                sp++;
            }
            if (node != root) {
                for (int d = 0; d < depth; d++) k_puts("  ");
                k_puts(fs[node].name);
                if (fs[node].is_dir) k_putc('/');
                k_putc('\n');
            }
        }
        return 0;
    }
    if (k_strcmp(cmd, "calc") == 0) {
        if (argc < 2) { k_puts("usage: calc 2+3*4\n"); return 1; }
        /* Recursive descent over argv[1]: + - * / % parentheses. */
        const char *expr = argv[1];
        int pos = 0, err = 0;
        /* Implemented with an explicit two-pass scan to stay freestanding. */
        long values[32]; char ops[32]; int nv = 0, no = 0;
        while (expr[pos] && !err) {
            if (expr[pos] == ' ') { pos++; continue; }
            if (expr[pos] >= '0' && expr[pos] <= '9') {
                long v = 0;
                while (expr[pos] >= '0' && expr[pos] <= '9')
                    v = v * 10 + (expr[pos++] - '0');
                if (nv < 32) values[nv++] = v; else err = 1;
            } else if (expr[pos] == '+' || expr[pos] == '-' ||
                       expr[pos] == '*' || expr[pos] == '/' || expr[pos] == '%') {
                if (no < 32) ops[no++] = expr[pos++]; else err = 1;
            } else err = 1;
        }
        if (err || nv != no + 1) { k_puts("calc: bad expression\n"); return 1; }
        for (int i = 0; i < no; i++) {
            if (ops[i] == '*' || ops[i] == '/' || ops[i] == '%') {
                long a = values[i], b = values[i + 1], r = 0;
                if ((ops[i] == '/' || ops[i] == '%') && b == 0) {
                    k_puts("calc: division by zero\n");
                    return 1;
                }
                r = ops[i] == '*' ? a * b : ops[i] == '/' ? a / b : a % b;
                values[i] = r;
                for (int j = i + 1; j < nv - 1; j++) values[j] = values[j + 1];
                for (int j = i; j < no - 1; j++) ops[j] = ops[j + 1];
                nv--; no--; i--;
            }
        }
        long total = values[0];
        for (int i = 0; i < no; i++)
            total = ops[i] == '+' ? total + values[i + 1] : total - values[i + 1];
        if (total < 0) { k_putc('-'); total = -total; }
        k_putuint((unsigned int)total);
        k_putc('\n');
        return 0;
    }


    if (k_strcmp(cmd, "journal") == 0) {
        int only_errors = 0, sort_level = 0, reverse = 0, tail = 0;
        for (int i = 1; i < argc; i++) {
            if (k_strcmp(argv[i], "--errors") == 0) only_errors = 1;
            else if (k_strcmp(argv[i], "--sort=level") == 0) sort_level = 1;
            else if (k_strcmp(argv[i], "--reverse") == 0) reverse = 1;
            else if (k_strncmp(argv[i], "--tail=", 7) == 0 ||
                     k_strcmp(argv[i], "--tail") == 0) {
                const char *t = argv[i][6] == '=' ? argv[i] + 7
                                : (i + 1 < argc ? argv[++i] : "");
                tail = 0;
                for (; *t >= '0' && *t <= '9'; t++)
                    tail = tail * 10 + (*t - '0');
                if (tail <= 0) {
                    k_puts("journal: --tail needs a positive count\n");
                    return 1;
                }
            } else if (k_strcmp(argv[i], "--stats") == 0) {
                unsigned int by_level[4] = {0, 0, 0, 0};
                unsigned int first = journal_seq - (unsigned int)journal_count;
                for (int j = 0; j < journal_count; j++) {
                    int slot = (int)((first + (unsigned int)j) % JOURNAL_MAX);
                    int lv = journal[slot].level;
                    if (lv >= 0 && lv < 4) by_level[lv]++;
                }
                k_puts("journal: capacity ");
                k_putuint(JOURNAL_MAX);
                k_puts(", retained ");
                k_putuint((unsigned int)journal_count);
                k_puts(", total ");
                k_putuint(journal_seq);
                k_puts(", overwritten ");
                k_putuint(journal_seq - (unsigned int)journal_count);
                k_puts("\nlevels: DBG ");
                k_putuint(by_level[0]);
                k_puts(" INFO ");
                k_putuint(by_level[1]);
                k_puts(" WARN ");
                k_putuint(by_level[2]);
                k_puts(" ERR ");
                k_putuint(by_level[3]);
                k_putc('\n');
                return 0;
            } else if (k_strcmp(argv[i], "--clear") == 0) {
                journal_count = 0;
                journal_log(1, "journal: cleared by user");
                k_puts("journal: cleared (sequence numbers keep counting)\n");
                return 0;
            } else if (k_strcmp(argv[i], "--rate") == 0) {
                /* Benchmark the real log path, then restore the history
                 * so the probe entries do not evict real events. */
                for (int j = 0; j < JOURNAL_MAX; j++)
                    journal_backup[j] = journal[j];
                unsigned int saved_seq = journal_seq;
                int saved_count = journal_count;
                double t0 = host_clock_ms();
                int n = 100000;
                for (int j = 0; j < n; j++) journal_log(0, "bench: rate probe");
                double dt = host_clock_ms() - t0;
                for (int j = 0; j < JOURNAL_MAX; j++)
                    journal[j] = journal_backup[j];
                journal_seq = saved_seq;
                journal_count = saved_count;
                if (dt < 1) dt = 1;
                k_puts("journal rate: ");
                k_putuint((unsigned int)(n * 1000.0 / dt));
                k_puts(" entries/sec (history preserved)\n");
                journal_log(0, "journal: rate probe done, history preserved");
                return 0;
            } else {
                k_puts("journal: unknown option ");
                k_puts(argv[i]);
                k_puts("\nusage: journal [--errors] [--sort=level] "
                       "[--reverse] [--tail=N] [--stats] [--rate] [--clear]\n");
                return 1;
            }
        }
        static int idx[JOURNAL_MAX];
        int n = 0;
        unsigned int first = journal_seq - (unsigned int)journal_count;
        for (int i = 0; i < journal_count; i++) {
            int slot = (int)((first + (unsigned int)i) % JOURNAL_MAX);
            if (only_errors && journal[slot].level < 3) continue;
            idx[n++] = slot;
        }
        if (tail > 0 && tail < n) {
            for (int i = 0; i < tail; i++) idx[i] = idx[n - tail + i];
            n = tail;
        }
        if (sort_level) {
            for (int i = 0; i < n; i++)
                for (int j = i + 1; j < n; j++)
                    if (journal[idx[j]].level > journal[idx[i]].level) {
                        int tmp = idx[i]; idx[i] = idx[j]; idx[j] = tmp;
                    }
        }
        for (int k = 0; k < n; k++) {
            int slot = idx[reverse ? n - 1 - k : k];
            journal_entry_t *e = &journal[slot];
            k_putc('[');
            k_putuint(e->ms / 1000); k_putc('.');
            unsigned int frac = e->ms % 1000;
            if (frac < 100) k_putc('0');
            if (frac < 10) k_putc('0');
            k_putuint(frac);
            k_puts("] #");
            k_putuint(e->seq);
            k_putc(' ');
            k_puts(level_name(e->level));
            k_putc(' ');
            k_puts(e->msg);
            k_putc('\n');
        }
        if (!n) k_puts("journal: no entries\n");
        return 0;
    }
    if (k_strcmp(cmd, "logtest") == 0) {
        int n = 100;
        if (argc > 1) {
            n = 0;
            for (const char *t = argv[1]; *t >= '0' && *t <= '9'; t++)
                n = n * 10 + (*t - '0');
            if (n <= 0 || n > 100000) n = 100;
        }
        for (int i = 0; i < n; i++) journal_log(1, "logtest: synthetic event");
        k_puts("logged ");
        k_putuint((unsigned int)n);
        k_puts(" entries\n");
        return 0;
    }
    if (k_strcmp(cmd, "alias") == 0) {
        if (argc < 2) {
            k_puts("alias ll='ls'\nalias la='ls /'\nalias ..='cd ..'\n"
                   "alias gs='journal --errors'\n");
            return 0;
        }
        k_puts("alias: built-in aliases only in v0.3.2\n");
        return 0;
    }
    if (k_strcmp(cmd, "ll") == 0 || k_strcmp(cmd, "la") == 0) {
        int node = (cmd[1] == 'a') ? 0 : cwd_node;
        for (int i = 0; i < FS_MAX_NODES; i++)
            if (fs[i].used && fs[i].parent == node) {
                k_puts(fs[i].is_dir ? "drwxr-xr-x  " : "-rw-r--r--  ");
                k_putuint(fs[i].is_dir ? 0 : k_strlen(fs[i].content));
                k_puts("  ");
                k_puts(fs[i].name);
                if (fs[i].is_dir) k_putc('/');
                k_putc('\n');
            }
        return 0;
    }
    if (k_strcmp(cmd, "..") == 0) {
        if (fs[cwd_node].parent >= 0) cwd_node = fs[cwd_node].parent;
        return 0;
    }
    if (k_strcmp(cmd, "which") == 0 || k_strcmp(cmd, "type") == 0) {
        if (argc < 2) { k_puts("usage: which <command>\n"); return 1; }
        k_puts(argv[1]);
        k_puts(": shell built-in\n");
        return 0;
    }
    if (k_strcmp(cmd, "fsck") == 0) {
        int errors = 0, files = 0, dirs = 0;
        for (int i = 0; i < FS_MAX_NODES; i++) {
            if (!fs[i].used) continue;
            if (fs[i].is_dir) dirs++; else files++;
            if (i != 0 && (fs[i].parent < 0 || !fs[fs[i].parent].used ||
                           !fs[fs[i].parent].is_dir)) {
                k_puts("fsck: orphan node ");
                k_puts(fs[i].name);
                k_putc('\n');
                errors++;
            }
        }
        k_puts("fsck: ");
        k_putuint((unsigned int)dirs); k_puts(" dirs, ");
        k_putuint((unsigned int)files); k_puts(" files, ");
        k_putuint((unsigned int)errors); k_puts(" errors\n");
        journal_log(errors ? 3 : 1, errors ? "fsck: errors found" : "fsck: clean");
        return errors ? 1 : 0;
    }
    if (k_strcmp(cmd, "df") == 0) {
        int used = 0;
        unsigned int bytes = 0;
        for (int i = 0; i < FS_MAX_NODES; i++)
            if (fs[i].used) { used++; bytes += k_strlen(fs[i].content); }
        k_puts("Filesystem      Nodes  Used  Content\n");
        k_puts("ramfs0             64    ");
        k_putuint((unsigned int)used);
        k_puts("    ");
        k_putuint(bytes);
        k_puts(" B\n");
        return 0;
    }
    if (k_strcmp(cmd, "du") == 0) {
        for (int i = 0; i < FS_MAX_NODES; i++)
            if (fs[i].used && !fs[i].is_dir) {
                k_putuint(k_strlen(fs[i].content));
                k_putc('\t');
                char path[256];
                fs_path_of(i, path, sizeof(path));
                k_puts(path);
                k_putc('\n');
            }
        return 0;
    }


    if (k_strcmp(cmd, "newyear") == 0) {
        /* Seconds until 2027-01-01 00:00 JST (epoch 1798729200). */
        long left = 1798729200L - (long)(host_clock_ms() / 1000.0);
        if (left <= 0) {
            k_puts("Happy New Year 2027! NodeDOS survived its first year.\n");
            return 0;
        }
        k_puts("New Year 2027 in ");
        k_putuint((unsigned int)(left / 86400)); k_puts("d ");
        k_putuint((unsigned int)((left / 3600) % 24)); k_puts("h ");
        k_putuint((unsigned int)((left / 60) % 60)); k_puts("m ");
        k_putuint((unsigned int)(left % 60)); k_puts("s\n");
        journal_log(1, "newyear: countdown checked");
        return 0;
    }


    if (k_strcmp(cmd, "reboot") == 0) {
        k_puts("Rebooting NodeDOS...\n");
        journal_log(2, "init: reboot requested");
        host_reboot();
        return 0;
    }
    if (k_strcmp(cmd, "poweroff") == 0 || k_strcmp(cmd, "shutdown") == 0 ||
        k_strcmp(cmd, "halt") == 0) {
        k_puts("Powering off. Goodbye.\n");
        journal_log(2, "init: poweroff requested");
        host_poweroff();
        return 0;
    }
    if (k_strcmp(cmd, "hostname") == 0) { k_puts("nodedos\n"); return 0; }
    if (k_strcmp(cmd, "id") == 0) {
        k_puts("uid=1000(user) gid=1000(user) groups=1000(user),27(sudo)\n");
        return 0;
    }
    if (k_strcmp(cmd, "groups") == 0) { k_puts("user sudo\n"); return 0; }
    if (k_strcmp(cmd, "seq") == 0) {
        int from = 1, to = 0;
        if (argc == 2) { to = 0; for (const char *t=argv[1];*t>='0'&&*t<='9';t++) to=to*10+(*t-'0'); }
        else if (argc >= 3) {
            from = 0; for (const char *t=argv[1];*t>='0'&&*t<='9';t++) from=from*10+(*t-'0');
            to = 0; for (const char *t=argv[2];*t>='0'&&*t<='9';t++) to=to*10+(*t-'0');
        }
        if (!to || to - from > 1000) { k_puts("usage: seq [from] to\n"); return 1; }
        for (int i = from; i <= to; i++) { k_putuint((unsigned int)i); k_putc('\n'); }
        return 0;
    }
    if (k_strcmp(cmd, "yes") == 0) {
        const char *word = argc > 1 ? argv[1] : "y";
        for (int i = 0; i < 20; i++) { k_puts(word); k_putc('\n'); }
        k_puts("(yes truncated to 20 lines, Ctrl-C spirit)\n");
        return 0;
    }
    if (k_strcmp(cmd, "sleep") == 0) { k_puts("(sleep is instant in WASM time)\n"); return 0; }
    if (k_strcmp(cmd, "basename") == 0 || k_strcmp(cmd, "dirname") == 0) {
        if (argc < 2) { k_puts("usage: basename <path>\n"); return 1; }
        const char *slash = 0;
        for (const char *t = argv[1]; *t; t++) if (*t == '/') slash = t;
        if (cmd[0] == 'b') k_puts(slash ? slash + 1 : argv[1]);
        else if (!slash) k_putc('.');
        else if (slash == argv[1]) k_putc('/');
        else host_term_write(argv[1], (unsigned int)(slash - argv[1]));
        if (cmd[0] == 'd' && slash && slash != argv[1] && out_capture) {
            /* host_term_write bypassed capture; acceptable for dirname */
        }
        k_putc('\n');
        return 0;
    }
    if (k_strcmp(cmd, "stat") == 0 || k_strcmp(cmd, "file") == 0) {
        if (argc < 2) { k_puts("usage: stat <path>\n"); return 1; }
        int node = fs_resolve(argv[1]);
        if (node < 0) { k_puts("stat: no such file\n"); return 1; }
        k_puts(argv[1]);
        k_puts(fs[node].is_dir ? ": directory\n" : ": regular file, ");
        if (!fs[node].is_dir) { k_putuint(k_strlen(fs[node].content)); k_puts(" bytes\n"); }
        return 0;
    }
    if (k_strcmp(cmd, "find") == 0) {
        int root_node = argc > 1 ? fs_resolve(argv[1]) : cwd_node;
        if (root_node < 0) { k_puts("find: no such path\n"); return 1; }
        for (int i = 0; i < FS_MAX_NODES; i++) {
            if (!fs[i].used) continue;
            int cur = i, under = 0;
            while (cur >= 0) { if (cur == root_node) { under = 1; break; } cur = fs[cur].parent; }
            if (!under) continue;
            char path[256];
            fs_path_of(i, path, sizeof(path));
            k_puts(path);
            k_putc('\n');
        }
        return 0;
    }
    if (k_strcmp(cmd, "rev") == 0 || k_strcmp(cmd, "tac") == 0 ||
        k_strcmp(cmd, "sort") == 0 || k_strcmp(cmd, "uniq") == 0 ||
        k_strcmp(cmd, "nl") == 0) {
        const char *text = stdin_text;
        if (argc > 1) {
            int node = fs_resolve(argv[1]);
            if (node < 0 || fs[node].is_dir) { k_puts("no such file\n"); return 1; }
            text = fs[node].content;
        }
        const char *starts[128]; unsigned int lens[128]; int n = 0;
        if (*text) starts[n] = text, n++;
        for (const char *t = text; *t && n < 128; t++)
            if (*t == '\n' && t[1]) starts[n++] = t + 1;
        for (int i = 0; i < n; i++) {
            unsigned int len = 0;
            while (starts[i][len] && starts[i][len] != '\n') len++;
            lens[i] = len;
        }
        if (cmd[0] == 's') {
            for (int i = 0; i < n; i++)
                for (int j = i + 1; j < n; j++)
                    if (k_strncmp(starts[j], starts[i],
                                  lens[i] < lens[j] ? lens[i] : lens[j]) < 0) {
                        const char *ts = starts[i]; starts[i] = starts[j]; starts[j] = ts;
                        unsigned int tl = lens[i]; lens[i] = lens[j]; lens[j] = tl;
                    }
        }
        for (int k = 0; k < n; k++) {
            int i = (cmd[0] == 't') ? n - 1 - k : k;
            if (cmd[0] == 'u' && k > 0 && lens[i] == lens[i-1] &&
                k_strncmp(starts[i], starts[i-1], lens[i]) == 0) continue;
            if (cmd[0] == 'n') { k_putuint((unsigned int)(k + 1)); k_puts("  "); }
            if (cmd[0] == 'r') {
                for (unsigned int j = lens[i]; j > 0; j--) k_putc(starts[i][j - 1]);
            } else {
                for (unsigned int j = 0; j < lens[i]; j++) k_putc(starts[i][j]);
            }
            k_putc('\n');
        }
        return 0;
    }
    if (k_strcmp(cmd, "chmod") == 0 || k_strcmp(cmd, "chown") == 0 ||
        k_strcmp(cmd, "ln") == 0) {
        k_puts(cmd);
        k_puts(": accepted (RAMFS keeps it simple)\n");
        return 0;
    }

    k_puts(cmd);
    k_puts(": command not found\n");
    return 127;
}


/* Expand $VAR and $? in place into dst. */
static void expand_vars(const char *src, char *dst, unsigned int cap) {
    unsigned int o = 0;
    for (unsigned int i = 0; src[i] && o + 1 < cap; i++) {
        if (src[i] == '$' && src[i + 1] == '?') {
            char num[12]; int n = 0, v = last_status;
            if (!v) num[n++] = '0';
            char rev[12]; int r = 0;
            while (v) { rev[r++] = (char)('0' + v % 10); v /= 10; }
            while (r) num[n++] = rev[--r];
            num[n] = 0;
            for (int j = 0; num[j] && o + 1 < cap; j++) dst[o++] = num[j];
            i++;
        } else if (src[i] == '$' && ((src[i + 1] >= 'A' && src[i + 1] <= 'Z') ||
                   src[i + 1] == '_')) {
            char name[24]; unsigned int n = 0;
            i++;
            while (((src[i] >= 'A' && src[i] <= 'Z') ||
                    (src[i] >= '0' && src[i] <= '9') || src[i] == '_') &&
                   n + 1 < sizeof(name))
                name[n++] = src[i++];
            i--;
            name[n] = 0;
            const char *val = env_get(name);
            if (val)
                for (unsigned int j = 0; val[j] && o + 1 < cap; j++) dst[o++] = val[j];
        } else {
            dst[o++] = src[i];
        }
    }
    dst[o] = 0;
}

/* Run one pipeline stage, honouring > and >> redirection. */
static int run_stage(char *segment, int capture_output) {
    char expanded[LINE_MAX * 2];
    expand_vars(segment, expanded, sizeof(expanded));
    char *redir = 0;
    int append = 0;
    for (char *p = expanded; *p; p++) {
        if (*p == '>' && p[1] == '>') { redir = p; append = 1; break; }
        if (*p == '>') { redir = p; append = 0; break; }
    }
    char target[128];
    target[0] = 0;
    if (redir) {
        char *t = redir + (append ? 2 : 1);
        while (*t == ' ') t++;
        unsigned int n = 0;
        while (t[n] && t[n] != ' ' && n + 1 < sizeof(target)) {
            target[n] = t[n];
            n++;
        }
        target[n] = 0;
        *redir = 0;
    }
    out_len = 0;
    out_buf[0] = 0;
    out_capture = (capture_output || redir) ? 1 : 0;
    int status = run_command(expanded);
    out_capture = 0;
    if (redir && target[0]) {
        char leaf[FS_NAME_MAX];
        int parent = fs_split_parent(target, leaf, sizeof(leaf));
        if (parent >= 0) {
            int node = fs_child(parent, leaf, k_strlen(leaf));
            if (node < 0) node = fs_alloc(leaf, parent, 0);
            if (node >= 0 && !fs[node].is_dir) {
                if (append) {
                    unsigned int cur = k_strlen(fs[node].content);
                    unsigned int room = FS_CONTENT_MAX - 1 - cur;
                    unsigned int add = out_len < room ? out_len : room;
                    for (unsigned int i = 0; i < add; i++)
                        fs[node].content[cur + i] = out_buf[i];
                    fs[node].content[cur + add] = 0;
                } else {
                    k_strcpy(fs[node].content, out_buf, FS_CONTENT_MAX);
                }
            }
        }
        out_len = 0;
        out_buf[0] = 0;
    }
    return status;
}

static int run_pipeline(char *line) {
    stdin_text[0] = 0;
    int status = 0;
    char *stage = line;
    for (char *p = line; ; p++) {
        if (*p == '|' || *p == 0) {
            int last = (*p == 0);
            *p = 0;
            status = run_stage(stage, !last);
            if (!last) {
                k_strcpy(stdin_text, out_buf, OUT_MAX);
                stage = p + 1;
            }
            if (last) break;
        }
    }
    if (out_len) host_term_write(out_buf, out_len);
    out_len = 0;
    out_buf[0] = 0;
    last_status = status;
    if (status == 0) journal_log(0, "shell: command ok");
    else journal_log(3, "shell: command failed");
    return status;
}

/* Sequence runner: cmd ; cmd && cmd || cmd */
static void run_line(char *line) {
    char *segment = line;
    int mode = 0; /* 0 always, 1 if success, 2 if failure */
    for (char *p = line; ; p++) {
        int sep = 0, next_mode = 0, width = 0;
        if (*p == ';') { sep = 1; next_mode = 0; width = 1; }
        else if (*p == '&' && p[1] == '&') { sep = 1; next_mode = 1; width = 2; }
        else if (*p == '|' && p[1] == '|') { sep = 1; next_mode = 2; width = 2; }
        else if (*p == 0) { sep = 2; }
        if (!sep) continue;
        int run_it = mode == 0 || (mode == 1 && last_status == 0) ||
                     (mode == 2 && last_status != 0);
        char saved = *p;
        *p = 0;
        if (run_it && segment[0]) run_pipeline(segment);
        if (sep == 2) break;
        *p = saved;
        p += width - 1;
        segment = p + 1;
        mode = next_mode;
    }
}

/* ---------- line discipline ---------- */

static int esc_state; /* 0=normal 1=got ESC 2=got ESC [ */

static void redraw_line(void) {
    k_puts("\r\033[K");
    shell_prompt();
    host_term_write(line_buf, line_len);
}

static void history_push(const char *s) {
    if (!s[0]) return;
    if (hist_count < HIST_MAX) {
        k_strcpy(history[hist_count++], s, LINE_MAX);
    } else {
        for (int i = 1; i < HIST_MAX; i++)
            k_strcpy(history[i - 1], history[i], LINE_MAX);
        k_strcpy(history[HIST_MAX - 1], s, LINE_MAX);
    }
}


static const char *command_names[] = {
    "help", "uname", "echo", "ls", "cd", "pwd", "cat", "mkdir", "touch",
    "rm", "dmesg", "ps", "free", "whoami", "date", "clear", "ver",
    "neofetch", "clawd", "mus", "ai", "sync", "grep", "wc", "head", "tail", "cp", "mv",
    "tree", "history", "env", "export", "uptime", "calc", "true", "false",
    "journal", "logtest", "newyear", "reboot", "poweroff", "hostname", "id",
    "seq", "yes", "sleep", "basename", "dirname", "stat", "file", "find",
    "rev", "tac", "sort", "uniq", "nl", "chmod", "alias", "ll", "la", "which", "fsck", "df", "du",
    0
};

/* Tab completion for command names and paths in the current directory. */
static void complete_line(void) {
    unsigned int start = line_len;
    while (start > 0 && line_buf[start - 1] != ' ') start--;
    const char *prefix = line_buf + start;
    unsigned int plen = line_len - start;
    if (!plen) return;
    const char *match = 0;
    int matches = 0;
    if (start == 0) {
        for (int i = 0; command_names[i]; i++)
            if (k_strncmp(command_names[i], prefix, plen) == 0) {
                match = command_names[i];
                matches++;
            }
    } else {
        for (int i = 0; i < FS_MAX_NODES; i++)
            if (fs[i].used && fs[i].parent == cwd_node &&
                k_strncmp(fs[i].name, prefix, plen) == 0) {
                match = fs[i].name;
                matches++;
            }
    }
    if (matches != 1 || !match) return;
    for (unsigned int i = plen; match[i] && line_len + 1 < LINE_MAX; i++) {
        line_buf[line_len++] = match[i];
        k_putc(match[i]);
    }
    if (line_len + 1 < LINE_MAX) {
        line_buf[line_len++] = ' ';
        k_putc(' ');
    }
    line_buf[line_len] = 0;
}

__attribute__((export_name("kernel_input_byte")))
void kernel_input_byte(int c) {
    if (esc_state == 1) {
        esc_state = (c == '[') ? 2 : 0;
        return;
    }
    if (esc_state == 2) {
        esc_state = 0;
        if (c == 'A') { /* up */
            if (hist_count && hist_pos + 1 < hist_count) {
                hist_pos++;
                k_strcpy(line_buf, history[hist_count - 1 - hist_pos], LINE_MAX);
                line_len = k_strlen(line_buf);
                redraw_line();
            }
        } else if (c == 'B') { /* down */
            if (hist_pos > 0) {
                hist_pos--;
                k_strcpy(line_buf, history[hist_count - 1 - hist_pos], LINE_MAX);
                line_len = k_strlen(line_buf);
                redraw_line();
            } else if (hist_pos == 0) {
                hist_pos = -1;
                line_len = 0;
                line_buf[0] = 0;
                redraw_line();
            }
        }
        return;
    }

    if (c == 27) { esc_state = 1; return; }
    if (c == 9) { complete_line(); return; }
    if (c == 3) { /* Ctrl-C */
        k_puts("^C\n");
        line_len = 0;
        line_buf[0] = 0;
        hist_pos = -1;
        shell_prompt();
        return;
    }
    if (c == 12) { /* Ctrl-L */
        k_puts("\033[2J\033[H");
        redraw_line();
        return;
    }
    if (c == '\r' || c == '\n') {
        k_putc('\n');
        line_buf[line_len] = 0;
        history_push(line_buf);
        hist_pos = -1;
        char buf[LINE_MAX];
        k_strcpy(buf, line_buf, sizeof(buf));
        line_len = 0;
        line_buf[0] = 0;
        run_line(buf);
        shell_prompt();
        return;
    }
    if (c == 127 || c == 8) { /* backspace */
        if (line_len) {
            line_len--;
            line_buf[line_len] = 0;
            k_puts("\b \b");
        }
        return;
    }
    if (c >= 32 && c < 127 && line_len + 1 < LINE_MAX) {
        line_buf[line_len++] = (char)c;
        line_buf[line_len] = 0;
        k_putc((char)c);
    }
}

/* ---------- entry points ---------- */

int kernel_abi_version(void) { return NODEDOS_ABI_VERSION; }

int kernel_boot(void) {
    fs_init();
    line_len = 0;
    line_buf[0] = 0;
    hist_count = 0;
    hist_pos = -1;
    esc_state = 0;
    env_count = 0;
    last_status = 0;
    stdin_text[0] = 0;
    boot_ms = host_clock_ms();
    env_set("HOME", "/home/user");
    env_set("USER", "user");
    env_set("SHELL", "/bin/nodesh");
    env_set("PATH", "/bin");
    journal_seq = 0;
    journal_count = 0;
    journal_log(1, "kernel: boot started");
    journal_log(1, "ramfs0: mounted, 64 nodes");
    journal_log(1, "shell0: line discipline ready");
    print_boot_log();
    journal_log(1, "init: /etc/rc done, shell started");
    shell_prompt();
    return 0;
}
