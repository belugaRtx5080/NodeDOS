/* NodeDOS kernel v0.1 — boot log, terminal line discipline, shell, RAMFS.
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

static void k_puts(const char *s) { host_term_write(s, k_strlen(s)); }
static void k_putc(char c) { host_term_write(&c, 1); }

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
             "Welcome to NodeDOS 0.1.1\n"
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

static void shell_prompt(void) {
    char path[256];
    fs_path_of(cwd_node, path, sizeof(path));
    k_puts("nodedos:");
    k_puts(path);
    k_puts("% ");
}

static void print_boot_log(void) {
    k_puts("\nNodeDOS 0.1.1 (wasm32) #1: Mon Dec 28 23:03:00 JST 2026\n");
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
        argv[argc++] = p;
        while (*p && *p != ' ' && *p != '\t') p++;
        if (*p) *p++ = 0;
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
           "  mus             meet Mus\n");
}

static void run_command(char *buf) {
    char *argv[12];
    int argc = split_args(buf, argv, 12);
    if (!argc) return;
    const char *cmd = argv[0];

    if (k_strcmp(cmd, "help") == 0) { cmd_help(); return; }
    if (k_strcmp(cmd, "ver") == 0) { k_puts("NodeDOS 0.1.1\n"); return; }
    if (k_strcmp(cmd, "clawd") == 0) {
        k_puts("   \u2584\u2588\u2588\u2588\u2588\u2584\n"
               "  \u2588\u2588 o  o \u2588\u2588   Clawd, kernel crab\n"
               " \u2588\u2588\u2588\u2588\u2588\u2588\u2588\u2588\u2588\u2588\u2588\u2588\n"
               "  \u2588\u2588 \u2588\u2588\u2588\u2588 \u2588\u2588\n"
               "   \u2588 \u2588  \u2588 \u2588\n");
        return;
    }
    if (k_strcmp(cmd, "mus") == 0) {
        k_puts("      \u2726\n"
               "    \u256d\u2500\u2500\u2500\u256e\n"
               "    \u2502 \u25d5 \u25d5 \u2502   Mus, chief orchestrator\n"
               "    \u2570\u2500\u25bd\u2500\u256f\n");
        return;
    }
    if (k_strcmp(cmd, "neofetch") == 0) {
        k_puts("NodeDOS 0.1.1 (wasm32)\n"
               "Kernel: C11 freestanding -> WebAssembly\n"
               "Shell: built-in, RAMFS: in-kernel\n"
               "Host: browser terminal, phone-first\n"
               "Team: user + Mus + Claude + ChatGPT + Kimi\n");
        return;
    }
    if (k_strcmp(cmd, "whoami") == 0) { k_puts("user\n"); return; }
    if (k_strcmp(cmd, "clear") == 0) { k_puts("\033[2J\033[H"); return; }
    if (k_strcmp(cmd, "dmesg") == 0) { print_boot_log(); return; }
    if (k_strcmp(cmd, "uname") == 0) {
        if (argc > 1 && k_strcmp(argv[1], "-a") == 0)
            k_puts("NodeDOS nodedos 0.1.0 wasm32\n");
        else
            k_puts("NodeDOS\n");
        return;
    }
    if (k_strcmp(cmd, "date") == 0) {
        double ms = host_clock_ms();
        k_puts("epoch_ms=");
        k_putuint((unsigned int)(ms / 1000.0));
        k_puts(" (seconds)\n");
        return;
    }
    if (k_strcmp(cmd, "free") == 0) {
        int used = 0;
        for (int i = 0; i < FS_MAX_NODES; i++) if (fs[i].used) used++;
        k_puts("mem: 64 MB linear, ramfs nodes ");
        k_putuint((unsigned int)used);
        k_putc('/');
        k_putuint(FS_MAX_NODES);
        k_putc('\n');
        return;
    }
    if (k_strcmp(cmd, "ps") == 0) {
        k_puts("  PID TTY      TIME CMD\n"
               "    1 ?        0:00 kernel\n"
               "    2 tty0     0:00 shell\n");
        return;
    }
    if (k_strcmp(cmd, "pwd") == 0) {
        char path[256];
        fs_path_of(cwd_node, path, sizeof(path));
        k_puts(path);
        k_putc('\n');
        return;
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
            if (parent < 0) { k_puts("echo: bad path\n"); return; }
            int node = fs_child(parent, leaf, k_strlen(leaf));
            if (node < 0) node = fs_alloc(leaf, parent, 0);
            if (node < 0 || fs[node].is_dir) { k_puts("echo: cannot write\n"); return; }
            k_strcpy(fs[node].content, text, FS_CONTENT_MAX - 2);
            unsigned int l = k_strlen(fs[node].content);
            fs[node].content[l] = '\n';
            fs[node].content[l + 1] = 0;
            return;
        }
        k_puts(text);
        k_putc('\n');
        return;
    }
    if (k_strcmp(cmd, "ls") == 0) {
        int node = (argc > 1) ? fs_resolve(argv[1]) : cwd_node;
        if (node < 0) { k_puts("ls: no such file or directory\n"); return; }
        if (!fs[node].is_dir) { k_puts(fs[node].name); k_putc('\n'); return; }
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
        return;
    }
    if (k_strcmp(cmd, "cd") == 0) {
        int node = (argc > 1) ? fs_resolve(argv[1]) : fs_resolve("/home/user");
        if (node < 0 || !fs[node].is_dir) { k_puts("cd: no such directory\n"); return; }
        cwd_node = node;
        return;
    }
    if (k_strcmp(cmd, "cat") == 0) {
        if (argc < 2) { k_puts("usage: cat <file>\n"); return; }
        int node = fs_resolve(argv[1]);
        if (node < 0) { k_puts("cat: no such file\n"); return; }
        if (fs[node].is_dir) { k_puts("cat: is a directory\n"); return; }
        k_puts(fs[node].content);
        return;
    }
    if (k_strcmp(cmd, "mkdir") == 0 || k_strcmp(cmd, "touch") == 0) {
        int is_dir = (cmd[0] == 'm');
        if (argc < 2) { k_puts(is_dir ? "usage: mkdir <dir>\n" : "usage: touch <file>\n"); return; }
        char leaf[FS_NAME_MAX];
        int parent = fs_split_parent(argv[1], leaf, sizeof(leaf));
        if (parent < 0 || !leaf[0]) { k_puts("bad path\n"); return; }
        if (fs_child(parent, leaf, k_strlen(leaf)) >= 0) {
            k_puts("already exists\n");
            return;
        }
        if (fs_alloc(leaf, parent, is_dir) < 0) k_puts("ramfs full\n");
        return;
    }
    if (k_strcmp(cmd, "rm") == 0) {
        if (argc < 2) { k_puts("usage: rm <path>\n"); return; }
        int node = fs_resolve(argv[1]);
        if (node <= 0) { k_puts("rm: cannot remove\n"); return; }
        for (int i = 0; i < FS_MAX_NODES; i++)
            if (fs[i].used && fs[i].parent == node) {
                k_puts("rm: directory not empty\n");
                return;
            }
        if (node == cwd_node) cwd_node = fs[node].parent;
        fs[node].used = 0;
        return;
    }

    k_puts(cmd);
    k_puts(": command not found\n");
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
        run_command(buf);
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
    print_boot_log();
    shell_prompt();
    return 0;
}
