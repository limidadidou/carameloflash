/* kernel.c — CarameloFlash v0.5 (16-bit DOSBox Kernel) */

/* Declarações do Hardware / I/O */
static void outb(unsigned short port, unsigned char val);
static unsigned char inb(unsigned short port);
static void delay_ms(unsigned short ms);

/* Audio PC Speaker */
static void play_sound(unsigned short freq);
static void sound_stop(void);
static void beep(unsigned short freq, unsigned short duration);

/* Teclado e Texto */
static void putchar(char c);
static char getchar(void);
static unsigned short get_key_raw(void);
static void print(const char* s);
static void print_uint(unsigned int n);
static void set_cursor(unsigned char x, unsigned char y);
static void clear_screen(void);
static int strcmp(const char* s1, const char* s2);
static int strncmp(const char* s1, const char* s2, int n);
static int strlen(const char* s);
static void strcpy(char* dst, const char* src);
static void read_line(char* buffer, int max_len);

/* Comandos / Parser */
static void exec_command(const char* raw);
static void cmd_se_else(const char* line);

/* Tema / UI */
static unsigned char attr_bg = 0x07; /* Dark mode por omissão */
static unsigned char box_attr = 0x1F; /* Azul com branco */

/* Estado simples de variáveis e formulários */
#define MAX_VARS 8
#define MAX_FORMS 4
#define MAX_FIELDS 4

typedef struct {
    int active;
    char name[16];
    char value[48];
} VarEntry;

typedef struct {
    int used;
    char title[32];
    int field_count;
    char labels[MAX_FIELDS][24];
    char values[MAX_FIELDS][32];
} Form;

static VarEntry vars[MAX_VARS];
static Form forms[MAX_FORMS];
static int active_form = -1;
static int running = 1;

/* --- UTILITÁRIOS DE STRING E ESTADO --- */

static int strlen(const char* s) {
    int n = 0;
    while (s[n]) n++;
    return n;
}

static void strcpy(char* dst, const char* src) {
    int i = 0;
    while (src[i]) { dst[i] = src[i]; i++; }
    dst[i] = '\0';
}

static int strncmp(const char* s1, const char* s2, int n) {
    int i = 0;
    while (i < n && s1[i] && s2[i]) {
        if (s1[i] != s2[i]) return (unsigned char)s1[i] - (unsigned char)s2[i];
        i++;
    }
    if (i == n) return 0;
    return (unsigned char)s1[i] - (unsigned char)s2[i];
}

static const char* skip_spaces(const char* s) {
    while (*s == ' ' || *s == '\t') s++;
    return s;
}

static void set_var(const char* name, const char* val) {
    int i, free_idx = -1;
    for (i = 0; i < MAX_VARS; i++) {
        if (vars[i].active && strcmp(vars[i].name, name) == 0) {
            strcpy(vars[i].value, val);
            return;
        }
        if (!vars[i].active && free_idx == -1) free_idx = i;
    }
    if (free_idx != -1) {
        vars[free_idx].active = 1;
        strcpy(vars[free_idx].name, name);
        strcpy(vars[free_idx].value, val);
    }
}

static const char* get_var(const char* name) {
    int i;
    for (i = 0; i < MAX_VARS; i++) {
        if (vars[i].active && strcmp(vars[i].name, name) == 0) {
            return vars[i].value;
        }
    }
    return "";
}

static unsigned int parse_uint(const char* s) {
    unsigned int r = 0;
    s = skip_spaces(s);
    while (*s >= '0' && *s <= '9') {
        r = r * 10 + (unsigned int)(*s - '0');
        s++;
    }
    return r;
}

/* --- MSGBOX E FORMULÁRIOS (BIOS VGA) --- */

static void draw_box(unsigned char x1, unsigned char y1, unsigned char x2, unsigned char y2, unsigned char attr) {
    unsigned char x, y;
    for (y = y1; y <= y2; y++) {
        for (x = x1; x <= x2; x++) {
            char ch = ' ';
            unsigned short ax_val;
            unsigned short bx_val = (unsigned short)attr;

            if (y == y1 && x == x1) ch = '+';
            else if (y == y1 && x == x2) ch = '+';
            else if (y == y2 && x == x1) ch = '+';
            else if (y == y2 && x == x2) ch = '+';
            else if (y == y1 || y == y2) ch = '-';
            else if (x == x1 || x == x2) ch = '|';

            ax_val = (unsigned short)(0x0900 | (unsigned char)ch);
            set_cursor(x, y);
            __asm__ __volatile__(
                "movw $1, %%cx\n\t"
                "int $0x10"
                : "+a"(ax_val), "+b"(bx_val)
                :
                : "cx"
            );
        }
    }
}

static void msgbox(const char* title, const char* text) {
    int len = strlen(text);
    int w = len + 6;
    if (w < 28) w = 28;
    if (w > 70) w = 70;

    unsigned char x1 = (unsigned char)((80 - w) / 2);
    unsigned char y1 = 8;
    unsigned char x2 = (unsigned char)(x1 + w - 1);
    unsigned char y2 = 15;

    draw_box(x1, y1, x2, y2, box_attr);

    set_cursor((unsigned char)(x1 + 2), y1);
    print("[ ");
    print(title);
    print(" ]");

    set_cursor((unsigned char)(x1 + 2), (unsigned char)(y1 + 2));
    {
        int i = 0;
        int max_chars = w - 4;
        while (text[i] && i < max_chars) {
            putchar(text[i]);
            i++;
        }
    }

    set_cursor((unsigned char)(x1 + (w / 2) - 6), (unsigned char)(y2 - 1));
    print("[ OK - tecla ]");
    getchar();
    clear_screen();
}

static int find_free_form(void) {
    int i;
    for (i = 0; i < MAX_FORMS; i++) {
        if (!forms[i].used) return i;
    }
    return 0;
}

static void cmd_formcreator(const char* arg) {
    int idx = find_free_form();
    Form* f = &forms[idx];
    char buf[32];
    int i;

    f->used = 1;
    arg = skip_spaces(arg);
    if (*arg) {
        int k = 0;
        while (arg[k] && k < 31) { f->title[k] = arg[k]; k++; }
        f->title[k] = '\0';
    }
    else {
        strcpy(f->title, "Formulario CarameloFlash");
    }

    print("Quantos campos (1-4)? ");
    read_line(buf, 8);
    f->field_count = (int)parse_uint(buf);
    if (f->field_count < 1) f->field_count = 1;
    if (f->field_count > MAX_FIELDS) f->field_count = MAX_FIELDS;

    for (i = 0; i < f->field_count; i++) {
        print("Campo ");
        print_uint((unsigned int)(i + 1));
        print(" nome: ");
        read_line(f->labels[i], 24);
        f->values[i][0] = '\0';
    }

    active_form = idx;
    print("Formulario criado com ID ");
    print_uint((unsigned int)idx);
    print(".\r\n");
}

static void cmd_showform(const char* arg) {
    int idx = active_form;
    arg = skip_spaces(arg);
    if (*arg >= '0' && *arg <= '9') {
        idx = (int)parse_uint(arg);
    }
    if (idx < 0 || idx >= MAX_FORMS || !forms[idx].used) {
        msgbox("Erro", "Nenhum formulario encontrado. Usa formcreator.");
        return;
    }

    Form* f = &forms[idx];
    int i;
    clear_screen();
    draw_box(6, 3, 73, 20, box_attr);
    set_cursor(9, 3);
    print("FORM: ");
    print(f->title);

    for (i = 0; i < f->field_count; i++) {
        unsigned char row = (unsigned char)(6 + i * 3);
        set_cursor(9, row);
        print(f->labels[i]);
        print(": ");
        read_line(f->values[i], 32);
        set_var(f->labels[i], f->values[i]);
    }

    set_cursor(9, 19);
    print("Guardado! Prima uma tecla...");
    getchar();
    clear_screen();
}

static void cmd_forms_list(void) {
    int i, any = 0;
    for (i = 0; i < MAX_FORMS; i++) {
        if (forms[i].used) {
            print("  [");
            print_uint((unsigned int)i);
            print("] ");
            print(forms[i].title);
            print(" (");
            print_uint((unsigned int)forms[i].field_count);
            print(" campos)\r\n");
            any = 1;
        }
    }
    if (!any) print("Sem formularios criados.\r\n");
}

/* Avalia: se <var> == <valor> : <cmd_sim> else <cmd_nao> */
static void cmd_se_else(const char* line) {
    const char* p = skip_spaces(line + 2); /* após "se" */
    char var_name[16];
    char expected[32];
    int i = 0;

    while (*p && *p != ' ' && *p != '=' && i < 15) {
        var_name[i++] = *p++;
    }
    var_name[i] = '\0';

    p = skip_spaces(p);
    if (p[0] == '=' && p[1] == '=') p += 2;

    p = skip_spaces(p);
    i = 0;
    while (*p && *p != ':' && i < 31) {
        expected[i++] = *p++;
    }
    while (i > 0 && (expected[i - 1] == ' ' || expected[i - 1] == '\t')) i--;
    expected[i] = '\0';

    const char* branch_true = "";
    const char* branch_false = "";

    if (*p == ':') {
        p = skip_spaces(p + 1);
        branch_true = p;
        const char* el = p;
        while (*el) {
            if (strncmp(el, " else ", 6) == 0) {
                int len_t = (int)(el - branch_true);
                char tmp_t[64];
                int k;
                if (len_t > 63) len_t = 63;
                for (k = 0; k < len_t; k++) tmp_t[k] = branch_true[k];
                tmp_t[len_t] = '\0';
                branch_false = skip_spaces(el + 6);
                if (strcmp(get_var(var_name), expected) == 0) {
                    exec_command(tmp_t);
                }
                else if (*branch_false) {
                    exec_command(branch_false);
                }
                return;
            }
            el++;
        }
    }

    if (strcmp(get_var(var_name), expected) == 0 && *branch_true) {
        exec_command(branch_true);
    }
}

static void exec_command(const char* raw) {
    const char* line = skip_spaces(raw);
    if (*line == '\0') return;
    if (strcmp(line, "exit") == 0) {
        beep(600, 60);
        print("A sair do CarameloFlash para o DOSBox...\r\n");
    }
    else if (strcmp(line, "help") == 0) {
        print("Comandos CarameloFlash:\r\n");
        print("  help                - Lista comandos\r\n");
        print("  cls                 - Limpa ecra\r\n");
        print("  ver                 - Versao do sistema\r\n");
        print("  msgbox <texto>      - Mostra caixa de mensagem\r\n");
        print("  input <pergunta>    - Guarda resposta em $resposta\r\n");
        print("  se <v> == <x> : <c1> else <c2> - Condicional\r\n");
        print("  beep [freq] [ms]    - Toca som no PC Speaker\r\n");
        print("  tone                - Pequena melodia\r\n");
        print("  formcreator [tit]   - Cria formulario\r\n");
        print("  showform [id]       - Mostra formulario\r\n");
        print("  forms               - Lista formularios\r\n");
        print("  dark / light        - Alterna tema\r\n");
        print("  unlock              - Desbloqueio rapido\r\n");
    }
    else if (strcmp(line, "cls") == 0) {
        clear_screen();
    }
    else if (strcmp(line, "ver") == 0) {
        print("CarameloFlash v0.5 (16-bit DOSBox Kernel)\r\n");
    }
    else if (strncmp(line, "msgbox ", 7) == 0) {
        const char* txt = skip_spaces(line + 7);
        if (txt[0] == '$' && txt[1] != '\0') txt = get_var(txt + 1);
        msgbox("CarameloFlash", txt);
    }
    else if (strncmp(line, "input ", 6) == 0) {
        char ans[48];
        print(skip_spaces(line + 6));
        print(" ");
        read_line(ans, 48);
        set_var("resposta", ans);
    }
    else if (strncmp(line, "se ", 3) == 0) {
        cmd_se_else(line);
    }
    else if (strcmp(line, "beep") == 0 || strncmp(line, "beep ", 5) == 0) {
        unsigned short freq = 1200, dur = 120;
        const char* p = skip_spaces(line + 4);
        if (*p >= '0' && *p <= '9') {
            freq = (unsigned short)parse_uint(p);
            while (*p && *p != ' ') p++;
            p = skip_spaces(p);
            if (*p >= '0' && *p <= '9') dur = (unsigned short)parse_uint(p);
        }
        beep(freq, dur);
    }
    else if (strcmp(line, "tone") == 0) {
        beep(523, 90);
        beep(659, 90);
        beep(784, 140);
    }
    else if (strcmp(line, "formcreator") == 0 || strncmp(line, "formcreator ", 12) == 0) {
        const char* p = line + 11;
        cmd_formcreator(skip_spaces(p));
    }
    else if (strcmp(line, "showform") == 0 || strncmp(line, "showform ", 9) == 0) {
        const char* p = line + 8;
        cmd_showform(skip_spaces(p));
    }
    else if (strcmp(line, "forms") == 0) {
        cmd_forms_list();
    }
    else if (strcmp(line, "dark") == 0) {
        attr_bg = 0x07;
        box_attr = 0x1F;
        clear_screen();
        print("Tema Dark ativado.\r\n");
    }
    else if (strcmp(line, "light") == 0) {
        attr_bg = 0x70;
        box_attr = 0x30;
        clear_screen();
        print("Tema Light ativado.\r\n");
    }
    else if (strcmp(line, "unlock") == 0) {
        set_var("unlocked", "1");
        beep(1800, 120);
        msgbox("Unlock", "CarameloFlash desbloqueado!");
    }
    else if (strncmp(line, "setvar ", 7) == 0) {
        const char* p = skip_spaces(line + 7);
        char name[16];
        char val[48];
        int i = 0;

        while (*p && *p != ' ' && *p != '\t' && i < 15) name[i++] = *p++;
        name[i] = '\0';

        p = skip_spaces(p);
        i = 0;
        while (*p && i < 47) val[i++] = *p++;
        val[i] = '\0';

        if (!name[0]) {
            print("Uso: setvar <nome> <valor>\r\n");
        }
        else {
            set_var(name, val);
            print("OK\r\n");
        }
    }
    else if (strcmp(line, "getvar") == 0 || strncmp(line, "getvar ", 7) == 0) {
        const char* p = skip_spaces(line + 6);
        char name[16];
        int i = 0;

        if (*p == '$') p++;
        while (*p && *p != ' ' && *p != '\t' && i < 15) name[i++] = *p++;
        name[i] = '\0';

        if (!name[0]) {
            print("Uso: getvar <nome>\r\n");
        }
        else {
            print(get_var(name));
            print("\r\n");
        }
    }
    else {
        print("Comando invalido: '");
        print(line);
        print("'\r\n");
    }
}

/* Ponto de Entrada do Kernel */
__attribute__((section(".text._start")))
void _start(void) {
    char input[128];

    clear_screen();
    beep(1000, 50);
    beep(1500, 80);

    print("==================================================\r\n");
    print("  CarameloFlash v0.5 (VGA + Som + Forms + Logic)\r\n");
    print("==================================================\r\n");
    print("Ex: input nome | se resposta == ana : msgbox Ola! else msgbox Quem?\r\n\r\n");

    while (running) {
        print("CarameloFlash> ");
        read_line(input, 128);
        exec_command(input);
    }
}

/* --- HARDWARE I/O, SOM & SISTEMA --- */

static void outb(unsigned short port, unsigned char val) {
    __asm__ __volatile__("outb %%al, %%dx" : : "a"(val), "d"(port));
}

static unsigned char inb(unsigned short port) {
    unsigned char val;
    __asm__ __volatile__("inb %%dx, %%al" : "=a"(val) : "d"(port));
    return val;
}

static void delay_ms(unsigned short ms) {
    while (ms--) {
        __asm__ __volatile__(
            "movb $0x86, %%ah\n\t"
            "movw $0x0000, %%cx\n\t"
            "movw $0x03E8, %%dx\n\t"
            "int $0x15"
            : : : "ax", "cx", "dx"
        );
    }
}

static void play_sound(unsigned short freq) {
    if (freq == 0) return;
    unsigned short div = (unsigned short)(1193180 / freq);
    outb(0x43, 0xB6);
    outb(0x42, (unsigned char)(div & 0xFF));
    outb(0x42, (unsigned char)((div >> 8) & 0xFF));
    unsigned char tmp = inb(0x61);
    if ((tmp & 3) != 3) {
        outb(0x61, tmp | 3);
    }
}

static void sound_stop(void) {
    unsigned char tmp = inb(0x61);
    outb(0x61, tmp & 0xFC);
}

static void beep(unsigned short freq, unsigned short duration) {
    play_sound(freq);
    delay_ms(duration);
    sound_stop();
}

/* --- OUTRAS FUNÇÕES E UTILITÁRIOS --- */

static void putchar(char c) {
    unsigned short ax_val = (unsigned short)(0x0e00 | (unsigned char)c);
    unsigned short bx_val = 0;
    __asm__ __volatile__(
        "int $0x10"
        : "+a"(ax_val), "+b"(bx_val)
    );
}

static unsigned short get_key_raw(void) {
    unsigned short ax;
    __asm__ __volatile__("movb $0x00, %%ah\n\tint $0x16" : "=a"(ax));
    return ax;
}

static char getchar(void) { return (char)(get_key_raw() & 0xFF); }

static void print(const char* s) { while (*s) putchar(*s++); }

static void print_uint(unsigned int n) {
    char buf[12];
    int i = 0;
    if (n == 0) { putchar('0'); return; }
    while (n > 0 && i < 11) {
        buf[i++] = (char)('0' + (n % 10));
        n /= 10;
    }
    while (i > 0) putchar(buf[--i]);
}

static void set_cursor(unsigned char x, unsigned char y) {
    unsigned short dx_val = (unsigned short)((y << 8) | x);
    unsigned short bx_val = 0;
    __asm__ __volatile__(
        "movb $0x02, %%ah\n\t"
        "int $0x10"
        : "+d"(dx_val), "+b"(bx_val)
        :
        : "ax"
    );
}

static void clear_screen(void) {
    unsigned short ax_val = 0x0600;
    unsigned short bx_val = (unsigned short)attr_bg << 8;
    unsigned short cx_val = 0x0000;
    unsigned short dx_val = 0x184f;
    __asm__ __volatile__(
        "int $0x10"
        : "+a"(ax_val), "+b"(bx_val), "+c"(cx_val), "+d"(dx_val)
    );
    set_cursor(0, 0);
}

static int strcmp(const char* s1, const char* s2) {
    while (*s1 && (*s1 == *s2)) { s1++; s2++; }
    return *(unsigned char*)s1 - *(unsigned char*)s2;
}

static void read_line(char* buffer, int max_len) {
    int i = 0;
    while (i < max_len - 1) {
        char c = getchar();
        if (c == '\r' || c == '\n') { putchar('\r'); putchar('\n'); break; }
        else if (c == 8 || c == 127) { if (i > 0) { i--; print("\b \b"); } }
        else if (c >= 32 && c <= 126) { buffer[i++] = c; putchar(c); }
    }
    buffer[i] = '\0';
}