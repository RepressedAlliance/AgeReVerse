#include "../../include/rugp/args.h"
#include "../../include/rugp/io.h"
#include "../../include/rugp/pyint.h"
#include "../../include/rugp/utf.h"

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#else
#include <sys/ioctl.h>
#include <unistd.h>
#endif

#define RUGP_ACT_NONE (-1)
#define RUGP_ACT_HELP (-2)

typedef struct rugp_opt_tuple {
    int action;
    const char *option;
    const char *sep; /* NULL = None */
    char *explicit_arg;
} rugp_opt_tuple;

typedef struct rugp_opt_entry {
    const char *string;
    int action;
} rugp_opt_entry;

typedef struct rugp_args_state {
    rugp_argparser *p;
    rugp_opt_entry *map;
    size_t nmap;
    char **args;
    size_t nargs;
    char *pattern;
    rugp_opt_tuple **tuples;
    size_t *ntuples;
    int *seen;
    rugp_sb extras;
    size_t nextras;
    size_t *pending;
    size_t npending;
    int stop;
    int status;
} rugp_args_state;

/* ---------- small helpers ---------- */

int rugp_args_check_int(const char *value) {
    rugp_pyint parsed = RUGP_PYINT_INIT;
    int result = rugp_pyint_parse(value, strlen(value), 10, &parsed);
    rugp_pyint_free(&parsed);
    return result;
}

int rugp_args_check_int0(const char *value) {
    rugp_pyint parsed = RUGP_PYINT_INIT;
    int result = rugp_pyint_parse(value, strlen(value), 0, &parsed);
    rugp_pyint_free(&parsed);
    return result;
}

static int rugp_args_columns(void) {
    const char *env = getenv("COLUMNS");
    if (env) {
        rugp_pyint value = RUGP_PYINT_INIT;
        if (rugp_pyint_parse(env, strlen(env), 10, &value) == 0) {
            int columns = value.mag ? (value.neg ? 0 : 1 << 30) : (value.small > (1 << 30) ? 1 << 30 : (int)value.small);
            rugp_pyint_free(&value);
            if (columns > 0) return columns;
        }
    }
#ifdef _WIN32
    HANDLE handle = GetStdHandle(STD_OUTPUT_HANDLE);
    CONSOLE_SCREEN_BUFFER_INFO info;
    if (handle && handle != INVALID_HANDLE_VALUE && GetConsoleScreenBufferInfo(handle, &info)) {
        int columns = info.srWindow.Right - info.srWindow.Left + 1;
        if (columns > 0) return columns;
    }
#else
    struct winsize size;
    if (ioctl(STDOUT_FILENO, TIOCGWINSZ, &size) == 0 && size.ws_col > 0) return size.ws_col;
#endif
    return 80;
}

static char *rugp_args_default_metavar(const rugp_arg_spec *spec) {
    if (spec->metavar) return rugp_xstrdup(spec->metavar);
    if (spec->kind == RUGP_ARG_POSITIONAL) return rugp_xstrdup(spec->name);
    const char *dest = spec->name;
    while (*dest == '-') dest++;
    char *upper = rugp_xstrdup(dest);
    for (char *c = upper; *c; c++) {
        if (*c == '-') *c = '_';
        else if (*c >= 'a' && *c <= 'z') *c = (char)(*c - 'a' + 'A');
    }
    return upper;
}

static void rugp_args_action_name(const rugp_argparser *p, int action, rugp_sb *out) {
    if (action == RUGP_ACT_HELP) rugp_sb_puts(out, "-h/--help");
    else if (p->specs[action].kind == RUGP_ARG_POSITIONAL)
        rugp_sb_puts(out, p->specs[action].metavar ? p->specs[action].metavar : p->specs[action].name);
    else rugp_sb_puts(out, p->specs[action].name);
}

/* ---------- usage (HelpFormatter._format_usage) ---------- */

static int rugp_is_ws(char c) {
    return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\v' || c == '\f';
}

/* re.findall(r'\(.*?\)+(?=\s|$)|\[.*?\]+(?=\s|$)|\S+', text) */
static void rugp_args_split_parts(const char *text, char ***parts, size_t *count) {
    size_t len = strlen(text), i = 0;
    *parts = NULL;
    *count = 0;
    while (i < len) {
        size_t end = 0;
        int found = 0;
        if (text[i] == '(' || text[i] == '[') {
            char close = text[i] == '(' ? ')' : ']';
            for (size_t k = i + 1; k < len && !found; k++) {
                if (text[k] == close) {
                    size_t run = 0;
                    while (k + run < len && text[k + run] == close) run++;
                    for (size_t m = run; m >= 1 && !found; m--) {
                        size_t e = k + m;
                        if (e == len || rugp_is_ws(text[e])) {
                            end = e;
                            found = 1;
                        }
                    }
                }
                if (text[k] == '\n') break;
            }
        }
        if (!found && !rugp_is_ws(text[i])) {
            end = i;
            while (end < len && !rugp_is_ws(text[end])) end++;
            found = 1;
        }
        if (!found) {
            i++;
            continue;
        }
        *parts = (char **)rugp_xrealloc(*parts, (*count + 1) * sizeof(char *));
        char *part = (char *)rugp_xmalloc(end - i + 1);
        memcpy(part, text + i, end - i);
        part[end - i] = '\0';
        (*parts)[(*count)++] = part;
        i = end;
    }
}

static void rugp_args_get_lines(char **parts, size_t nparts, size_t indent, const char *prefix, long text_width,
                                rugp_sb *lines, size_t *nlines) {
    long line_len = prefix ? (long)strlen(prefix) - 1 : (long)indent - 1;
    rugp_sb line;
    rugp_sb_init(&line);
    int line_has = 0, first = 1;
    for (size_t k = 0; k <= nparts; k++) {
        int flush = k == nparts ? line_has : (line_len + 1 + (long)strlen(parts[k]) > text_width && line_has);
        if (flush) {
            if (*nlines) rugp_sb_putc(lines, '\n');
            if (!(first && prefix))
                for (size_t s = 0; s < indent; s++) rugp_sb_putc(lines, ' ');
            rugp_sb_put(lines, line.data, line.len);
            (*nlines)++;
            first = 0;
            line.len = 0;
            line_has = 0;
            line_len = (long)indent - 1;
        }
        if (k == nparts) break;
        if (line_has) rugp_sb_putc(&line, ' ');
        rugp_sb_puts(&line, parts[k]);
        line_has = 1;
        line_len += (long)strlen(parts[k]) + 1;
    }
    rugp_sb_free(&line);
}

static char *rugp_args_usage(const rugp_argparser *p) {
    rugp_sb opt, pos;
    rugp_sb_init(&opt);
    rugp_sb_init(&pos);
    rugp_sb_puts(&opt, "[-h]");
    for (size_t i = 0; i < p->nspecs; i++) {
        const rugp_arg_spec *spec = &p->specs[i];
        char *metavar = rugp_args_default_metavar(spec);
        if (spec->kind == RUGP_ARG_POSITIONAL) {
            if (pos.len) rugp_sb_putc(&pos, ' ');
            rugp_sb_puts(&pos, metavar);
        } else if (spec->kind == RUGP_ARG_STORE_TRUE) {
            rugp_sb_printf(&opt, " [%s]", spec->name);
        } else if (spec->required) {
            rugp_sb_printf(&opt, " %s %s", spec->name, metavar);
        } else {
            rugp_sb_printf(&opt, " [%s %s]", spec->name, metavar);
        }
        free(metavar);
    }
    const char *prefix = "usage: ";
    rugp_sb usage;
    rugp_sb_init(&usage);
    rugp_sb_printf(&usage, "%s %s", p->prog, opt.data);
    if (pos.len) rugp_sb_printf(&usage, " %s", pos.data);
    long text_width = (long)rugp_args_columns() - 2;
    if (text_width < 11) text_width = 11;
    if ((long)(strlen(prefix) + usage.len) > text_width) {
        char **opt_parts, **pos_parts;
        size_t nopt, npos;
        rugp_args_split_parts(opt.data, &opt_parts, &nopt);
        rugp_args_split_parts(pos.data ? pos.data : "", &pos_parts, &npos);
        rugp_sb lines;
        rugp_sb_init(&lines);
        size_t nlines = 0;
        size_t prog_len = strlen(p->prog);
        if (4 * (long)(strlen(prefix) + prog_len) <= 3 * text_width) {
            size_t indent = strlen(prefix) + prog_len + 1;
            char **first = (char **)rugp_xmalloc((nopt + npos + 1) * sizeof(char *));
            first[0] = (char *)p->prog;
            if (nopt) {
                memcpy(first + 1, opt_parts, nopt * sizeof(char *));
                rugp_args_get_lines(first, nopt + 1, indent, prefix, text_width, &lines, &nlines);
                rugp_args_get_lines(pos_parts, npos, indent, NULL, text_width, &lines, &nlines);
            } else if (npos) {
                memcpy(first + 1, pos_parts, npos * sizeof(char *));
                rugp_args_get_lines(first, npos + 1, indent, prefix, text_width, &lines, &nlines);
            } else {
                rugp_sb_puts(&lines, p->prog);
            }
            free(first);
        } else {
            size_t indent = strlen(prefix);
            char **all = (char **)rugp_xmalloc((nopt + npos + 1) * sizeof(char *));
            memcpy(all, opt_parts, nopt * sizeof(char *));
            if (npos) memcpy(all + nopt, pos_parts, npos * sizeof(char *));
            rugp_sb trial;
            rugp_sb_init(&trial);
            size_t ntrial = 0;
            rugp_args_get_lines(all, nopt + npos, indent, NULL, text_width, &trial, &ntrial);
            rugp_sb_puts(&lines, p->prog);
            nlines = 1;
            if (ntrial > 1) {
                rugp_args_get_lines(opt_parts, nopt, indent, NULL, text_width, &lines, &nlines);
                rugp_args_get_lines(pos_parts, npos, indent, NULL, text_width, &lines, &nlines);
            } else if (ntrial == 1) {
                rugp_sb_putc(&lines, '\n');
                rugp_sb_put(&lines, trial.data, trial.len);
            }
            rugp_sb_free(&trial);
            free(all);
        }
        for (size_t k = 0; k < nopt; k++) free(opt_parts[k]);
        for (size_t k = 0; k < npos; k++) free(pos_parts[k]);
        free(opt_parts);
        free(pos_parts);
        rugp_sb_free(&usage);
        usage = lines;
    }
    char *result = rugp_strprintf("%s%s\n", prefix, usage.data ? usage.data : "");
    rugp_sb_free(&usage);
    rugp_sb_free(&opt);
    rugp_sb_free(&pos);
    return result;
}

int rugp_args_error(const rugp_argparser *parser, const char *format, ...) {
    char *usage = rugp_args_usage(parser);
    rugp_sb sb;
    rugp_sb_init(&sb);
    rugp_sb_puts(&sb, usage);
    rugp_sb_printf(&sb, "%s: error: ", parser->prog);
    va_list args;
    va_start(args, format);
    rugp_sb_vprintf(&sb, format, args);
    va_end(args);
    rugp_sb_putc(&sb, '\n');
    rugp_io_write(RUGP_STDERR, sb.data, sb.len);
    rugp_sb_free(&sb);
    free(usage);
    return 2;
}

static void rugp_args_print_help(const rugp_argparser *p) {
    char *usage = rugp_args_usage(p);
    rugp_sb sb;
    rugp_sb_init(&sb);
    rugp_sb_puts(&sb, usage);
    if (p->description) rugp_sb_printf(&sb, "\n%s\n", p->description);
    int any_pos = 0;
    for (size_t i = 0; i < p->nspecs; i++) any_pos |= p->specs[i].kind == RUGP_ARG_POSITIONAL;
    if (any_pos) {
        rugp_sb_puts(&sb, "\npositional arguments:\n");
        for (size_t i = 0; i < p->nspecs; i++)
            if (p->specs[i].kind == RUGP_ARG_POSITIONAL) rugp_sb_printf(&sb, "  %s\n", p->specs[i].name);
    }
    rugp_sb_puts(&sb, "\noptions:\n  -h, --help            show this help message and exit\n");
    for (size_t i = 0; i < p->nspecs; i++) {
        const rugp_arg_spec *spec = &p->specs[i];
        if (spec->kind == RUGP_ARG_POSITIONAL) continue;
        char *metavar = rugp_args_default_metavar(spec);
        if (spec->kind == RUGP_ARG_STORE_TRUE) rugp_sb_printf(&sb, "  %s", spec->name);
        else rugp_sb_printf(&sb, "  %s %s", spec->name, metavar);
        if (spec->help) rugp_sb_printf(&sb, "\n                        %s", spec->help);
        rugp_sb_putc(&sb, '\n');
        free(metavar);
    }
    rugp_io_write(RUGP_STDOUT, sb.data, sb.len);
    rugp_sb_free(&sb);
    free(usage);
}

/* ---------- parsing (ArgumentParser._parse_known_args) ---------- */

static void rugp_args_fail(rugp_args_state *s, int action, const char *format, ...) {
    if (s->stop) return;
    rugp_sb message;
    rugp_sb_init(&message);
    if (action != RUGP_ACT_NONE) {
        rugp_sb_puts(&message, "argument ");
        rugp_args_action_name(s->p, action, &message);
        rugp_sb_puts(&message, ": ");
    }
    va_list args;
    va_start(args, format);
    rugp_sb_vprintf(&message, format, args);
    va_end(args);
    s->status = rugp_args_error(s->p, "%s", message.data);
    s->stop = 1;
    rugp_sb_free(&message);
}

static int rugp_args_find(const rugp_args_state *s, const char *text, size_t len) {
    for (size_t i = 0; i < s->nmap; i++)
        if (strlen(s->map[i].string) == len && memcmp(s->map[i].string, text, len) == 0) return (int)i;
    return -1;
}

static void rugp_args_add_tuple(rugp_opt_tuple **list, size_t *count, int action, const char *option, const char *sep,
                                const char *explicit_arg, size_t explicit_len) {
    *list = (rugp_opt_tuple *)rugp_xrealloc(*list, (*count + 1) * sizeof(rugp_opt_tuple));
    rugp_opt_tuple *t = &(*list)[(*count)++];
    t->action = action;
    t->option = option;
    t->sep = sep;
    t->explicit_arg = NULL;
    if (explicit_arg) {
        t->explicit_arg = (char *)rugp_xmalloc(explicit_len + 1);
        memcpy(t->explicit_arg, explicit_arg, explicit_len);
        t->explicit_arg[explicit_len] = '\0';
    }
}

static size_t rugp_utf8_char_len(const char *p) {
    unsigned char c = (unsigned char)p[0];
    if (!c) return 0;
    if (c < 0x80) return 1;
    size_t n = c >= 0xF0 ? 4 : c >= 0xE0 ? 3 : c >= 0xC0 ? 2 : 1;
    for (size_t k = 1; k < n; k++)
        if (!p[k]) return k;
    return n;
}

/* '^-\d+$|^-\d*\.\d+$' with Unicode \d and '$' also before a final "\n". */
static int rugp_args_negative_number(const char *arg) {
    size_t len = strlen(arg);
    if (len && arg[len - 1] == '\n') len--;
    if (!len || arg[0] != '-') return 0;
    size_t i = 1, before = 0, after = 0;
    int dot = 0;
    while (i < len) {
        uint32_t c = rugp_wtf8_next(arg, len, &i);
        if (c == '.' && !dot) {
            dot = 1;
            continue;
        }
        if (rugp_uc_decimal(c) < 0) return 0;
        if (dot) after++;
        else before++;
    }
    return dot ? after > 0 : before > 0;
}

static size_t rugp_args_parse_optional(rugp_args_state *s, const char *arg, rugp_opt_tuple **out) {
    size_t count = 0;
    *out = NULL;
    if (!arg[0] || arg[0] != '-') return 0;
    int exact = rugp_args_find(s, arg, strlen(arg));
    if (exact >= 0) {
        rugp_args_add_tuple(out, &count, s->map[exact].action, s->map[exact].string, NULL, NULL, 0);
        return count;
    }
    if (!arg[1]) return 0;
    const char *eq = strchr(arg, '=');
    if (eq) {
        int found = rugp_args_find(s, arg, (size_t)(eq - arg));
        if (found >= 0) {
            rugp_args_add_tuple(out, &count, s->map[found].action, s->map[found].string, "=", eq + 1, strlen(eq + 1));
            return count;
        }
    }
    /* _get_option_tuples */
    size_t prefix_len = eq ? (size_t)(eq - arg) : strlen(arg);
    const char *sep = eq ? "=" : NULL;
    const char *explicit_arg = eq ? eq + 1 : NULL;
    size_t explicit_len = eq ? strlen(eq + 1) : 0;
    if (arg[1] == '-') {
        for (size_t i = 0; i < s->nmap; i++)
            if (strncmp(s->map[i].string, arg, prefix_len) == 0)
                rugp_args_add_tuple(out, &count, s->map[i].action, s->map[i].string, sep, explicit_arg, explicit_len);
    } else {
        size_t short_len = 1 + rugp_utf8_char_len(arg + 1);
        for (size_t i = 0; i < s->nmap; i++) {
            if (strlen(s->map[i].string) == short_len && memcmp(s->map[i].string, arg, short_len) == 0)
                rugp_args_add_tuple(out, &count, s->map[i].action, s->map[i].string, "", arg + short_len,
                                    strlen(arg + short_len));
            else if (strncmp(s->map[i].string, arg, prefix_len) == 0)
                rugp_args_add_tuple(out, &count, s->map[i].action, s->map[i].string, sep, explicit_arg, explicit_len);
        }
    }
    if (count) return count;
    if (rugp_args_negative_number(arg)) return 0;
    if (strchr(arg, ' ')) return 0;
    rugp_args_add_tuple(out, &count, RUGP_ACT_NONE, arg, NULL, NULL, 0);
    return count;
}

static int rugp_args_nargs0(const rugp_args_state *s, int action) {
    return action == RUGP_ACT_HELP || s->p->specs[action].kind == RUGP_ARG_STORE_TRUE;
}

static void rugp_args_add_extra(rugp_args_state *s, const char *text) {
    if (s->nextras) rugp_sb_putc(&s->extras, ' ');
    rugp_sb_puts(&s->extras, text);
    s->nextras++;
}

static void rugp_args_take(rugp_args_state *s, int action, const char *value) {
    if (s->stop) return;
    if (action == RUGP_ACT_HELP) {
        s->seen[s->p->nspecs] = 1;
        rugp_args_print_help(s->p);
        s->status = 0;
        s->stop = 1;
        return;
    }
    const rugp_arg_spec *spec = &s->p->specs[action];
    rugp_arg_value *v = &s->p->values[action];
    s->seen[action] = 1;
    int check = spec->kind != RUGP_ARG_STORE_TRUE && spec->check ? spec->check(value) : 0;
    if (check != 0) {
        rugp_sb repr;
        rugp_sb_init(&repr);
        rugp_py_repr_str(&repr, value, strlen(value));
        if (check == RUGP_ARG_BAD_CHOICE)
            rugp_args_fail(s, action, "invalid choice: %s (choose from %s)", repr.data, spec->type_name);
        else rugp_args_fail(s, action, "invalid %s value: %s", spec->type_name, repr.data);
        rugp_sb_free(&repr);
        return;
    }
    v->seen = 1;
    if (spec->kind == RUGP_ARG_STORE_TRUE) {
        v->flag = 1;
    } else if (spec->kind == RUGP_ARG_APPEND) {
        v->values = (const char **)rugp_xrealloc((void *)v->values, (v->count + 1) * sizeof(char *));
        v->values[v->count++] = value;
    } else {
        v->value = value;
    }
}

static size_t rugp_args_consume_optional(rugp_args_state *s, size_t start) {
    rugp_opt_tuple *tuples = s->tuples[start];
    size_t ntuples = s->ntuples[start];
    if (ntuples > 1) {
        rugp_sb options;
        rugp_sb_init(&options);
        for (size_t i = 0; i < ntuples; i++) {
            if (i) rugp_sb_puts(&options, ", ");
            rugp_sb_puts(&options, tuples[i].option);
        }
        rugp_args_fail(s, RUGP_ACT_NONE, "ambiguous option: %s could match %s", s->args[start], options.data);
        rugp_sb_free(&options);
        return start + 1;
    }
    int action = tuples[0].action;
    const char *option = tuples[0].option;
    const char *sep = tuples[0].sep;
    char *explicit_owned = tuples[0].explicit_arg ? rugp_xstrdup(tuples[0].explicit_arg) : NULL;
    const char *explicit_arg = explicit_owned;
    char option_buf[16];
    int queued_actions[64];
    const char *queued_values[64];
    size_t nqueued = 0, stop = start + 1;
    for (;;) {
        if (action == RUGP_ACT_NONE) {
            rugp_args_add_extra(s, s->args[start]);
            free(explicit_owned);
            return start + 1;
        }
        if (explicit_arg) {
            int arg_count = rugp_args_nargs0(s, action) ? 0 : 1;
            if (arg_count == 0 && option[1] != '-' && explicit_arg[0]) {
                if ((sep && sep[0]) || explicit_arg[0] == '-') {
                    rugp_sb repr;
                    rugp_sb_init(&repr);
                    rugp_py_repr_str(&repr, explicit_arg, strlen(explicit_arg));
                    rugp_args_fail(s, action, "ignored explicit argument %s", repr.data);
                    rugp_sb_free(&repr);
                    free(explicit_owned);
                    return start + 1;
                }
                if (nqueued < 64) {
                    queued_actions[nqueued] = action;
                    queued_values[nqueued++] = NULL;
                }
                size_t clen = rugp_utf8_char_len(explicit_arg);
                if (clen + 2 > sizeof option_buf) clen = sizeof option_buf - 2;
                option_buf[0] = option[0];
                memcpy(option_buf + 1, explicit_arg, clen);
                option_buf[clen + 1] = '\0';
                int found = rugp_args_find(s, option_buf, clen + 1);
                if (found >= 0) {
                    action = s->map[found].action;
                    option = s->map[found].string;
                    explicit_arg += clen;
                    if (!explicit_arg[0]) {
                        sep = NULL;
                        explicit_arg = NULL;
                    } else if (explicit_arg[0] == '=') {
                        sep = "=";
                        explicit_arg++;
                    } else {
                        sep = "";
                    }
                } else {
                    rugp_sb extra;
                    rugp_sb_init(&extra);
                    rugp_sb_putc(&extra, option[0]);
                    rugp_sb_puts(&extra, explicit_arg);
                    rugp_args_add_extra(s, extra.data);
                    rugp_sb_free(&extra);
                    stop = start + 1;
                    break;
                }
            } else if (arg_count == 1) {
                stop = start + 1;
                if (nqueued < 64) {
                    queued_actions[nqueued] = action;
                    queued_values[nqueued++] = explicit_arg;
                }
                break;
            } else {
                rugp_sb repr;
                rugp_sb_init(&repr);
                rugp_py_repr_str(&repr, explicit_arg, strlen(explicit_arg));
                rugp_args_fail(s, action, "ignored explicit argument %s", repr.data);
                rugp_sb_free(&repr);
                free(explicit_owned);
                return start + 1;
            }
        } else {
            size_t next = start + 1;
            if (rugp_args_nargs0(s, action)) {
                stop = next;
                if (nqueued < 64) {
                    queued_actions[nqueued] = action;
                    queued_values[nqueued++] = NULL;
                }
            } else {
                if (next >= s->nargs || s->pattern[next] != 'A') {
                    rugp_args_fail(s, action, "expected one argument");
                    free(explicit_owned);
                    return start + 1;
                }
                stop = next + 1;
                if (nqueued < 64) {
                    queued_actions[nqueued] = action;
                    queued_values[nqueued++] = s->args[next];
                }
            }
            break;
        }
    }
    for (size_t i = 0; i < nqueued && !s->stop; i++) {
        /* explicit values live in explicit_owned; keep a stable copy for the namespace */
        const char *value = queued_values[i];
        if (value && value >= explicit_owned && explicit_owned && value <= explicit_owned + strlen(explicit_owned))
            value = rugp_xstrdup(value); /* leaked into the namespace on purpose (lives until exit) */
        rugp_args_take(s, queued_actions[i], value);
    }
    free(explicit_owned);
    return stop;
}

static size_t rugp_args_consume_positionals(rugp_args_state *s, size_t start) {
    size_t counts[64];
    size_t matched = 0;
    const char *pat = s->pattern + start;
    for (size_t want = s->npending; want >= 1 && !matched; want--) {
        size_t pos = 0, k;
        for (k = 0; k < want; k++) {
            size_t begin = pos;
            while (pat[pos] == '-') pos++;
            if (pat[pos] != 'A') break;
            pos++;
            while (pat[pos] == '-') pos++;
            counts[k] = pos - begin;
        }
        if (k == want) matched = want;
    }
    for (size_t k = 0; k < matched && !s->stop; k++) {
        const char *value = NULL;
        for (size_t j = start; j < start + counts[k]; j++)
            if (s->pattern[j] == 'A') value = s->args[j];
        start += counts[k];
        rugp_args_take(s, (int)s->pending[k], value);
    }
    memmove(s->pending, s->pending + matched, (s->npending - matched) * sizeof(size_t));
    s->npending -= matched;
    return start;
}

int rugp_args_parse(rugp_argparser *parser, int argc, char **argv, int *status) {
    rugp_args_state s;
    memset(&s, 0, sizeof s);
    s.p = parser;
    parser->values = (rugp_arg_value *)rugp_xcalloc(parser->nspecs ? parser->nspecs : 1, sizeof(rugp_arg_value));
    s.map = (rugp_opt_entry *)rugp_xmalloc((parser->nspecs + 2) * sizeof(rugp_opt_entry));
    s.map[s.nmap].string = "-h";
    s.map[s.nmap++].action = RUGP_ACT_HELP;
    s.map[s.nmap].string = "--help";
    s.map[s.nmap++].action = RUGP_ACT_HELP;
    s.pending = (size_t *)rugp_xmalloc((parser->nspecs + 1) * sizeof(size_t));
    for (size_t i = 0; i < parser->nspecs; i++) {
        if (parser->specs[i].kind == RUGP_ARG_POSITIONAL) {
            s.pending[s.npending++] = i;
        } else {
            s.map[s.nmap].string = parser->specs[i].name;
            s.map[s.nmap++].action = (int)i;
        }
    }
    s.args = argv;
    s.nargs = argc > 0 ? (size_t)argc : 0;
    s.pattern = (char *)rugp_xcalloc(s.nargs + 1, 1);
    s.tuples = (rugp_opt_tuple **)rugp_xcalloc(s.nargs + 1, sizeof(rugp_opt_tuple *));
    s.ntuples = (size_t *)rugp_xcalloc(s.nargs + 1, sizeof(size_t));
    s.seen = (int *)rugp_xcalloc(parser->nspecs + 1, sizeof(int));
    rugp_sb_init(&s.extras);
    long max_option = -1;
    for (size_t i = 0; i < s.nargs; i++) {
        if (strcmp(argv[i], "--") == 0) {
            s.pattern[i] = '-';
            for (size_t j = i + 1; j < s.nargs; j++) s.pattern[j] = 'A';
            break;
        }
        s.ntuples[i] = rugp_args_parse_optional(&s, argv[i], &s.tuples[i]);
        s.pattern[i] = s.ntuples[i] ? 'O' : 'A';
        if (s.ntuples[i]) max_option = (long)i;
    }
    size_t start = 0;
    while (!s.stop && (long)start <= max_option) {
        size_t next = start;
        while (next < s.nargs && s.pattern[next] != 'O') next++;
        if (start != next) {
            size_t end = rugp_args_consume_positionals(&s, start);
            if (s.stop) break;
            if (end > start) {
                start = end;
                continue;
            }
            start = end;
        }
        if (s.pattern[start] != 'O') {
            for (size_t j = start; j < next; j++) rugp_args_add_extra(&s, argv[j]);
            start = next;
        }
        start = rugp_args_consume_optional(&s, start);
    }
    if (!s.stop) {
        size_t stop_index = rugp_args_consume_positionals(&s, start);
        for (size_t j = stop_index; j < s.nargs && !s.stop; j++) rugp_args_add_extra(&s, argv[j]);
    }
    if (!s.stop) {
        rugp_sb missing;
        rugp_sb_init(&missing);
        for (size_t i = 0; i < parser->nspecs; i++) {
            const rugp_arg_spec *spec = &parser->specs[i];
            int required = spec->kind == RUGP_ARG_POSITIONAL || spec->required;
            if (!s.seen[i] && required) {
                if (missing.len) rugp_sb_puts(&missing, ", ");
                rugp_args_action_name(parser, (int)i, &missing);
            }
        }
        if (missing.len) rugp_args_fail(&s, RUGP_ACT_NONE, "the following arguments are required: %s", missing.data);
        rugp_sb_free(&missing);
    }
    if (!s.stop && s.nextras) rugp_args_fail(&s, RUGP_ACT_NONE, "unrecognized arguments: %s", s.extras.data);
    for (size_t i = 0; i < s.nargs; i++) {
        for (size_t k = 0; k < s.ntuples[i]; k++) free(s.tuples[i][k].explicit_arg);
        free(s.tuples[i]);
    }
    free(s.tuples);
    free(s.ntuples);
    free(s.pattern);
    free(s.seen);
    free(s.map);
    free(s.pending);
    rugp_sb_free(&s.extras);
    *status = s.status;
    return s.stop ? 1 : 0;
}

void rugp_args_free(rugp_argparser *parser) {
    if (!parser->values) return;
    for (size_t i = 0; i < parser->nspecs; i++) free((void *)parser->values[i].values);
    free(parser->values);
    parser->values = NULL;
}
