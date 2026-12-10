#include "../../include/rugp/path.h"
#include "../../include/rugp/utf.h"

#ifdef _WIN32
#define RUGP_PATH_SEP '\\'
#define RUGP_IS_SEP(c) ((c) == '\\' || (c) == '/')
#else
#define RUGP_PATH_SEP '/'
#define RUGP_IS_SEP(c) ((c) == '/')
#endif

#ifdef _WIN32
static size_t rugp_path_char_len(const char *p) {
    unsigned char c = (unsigned char)p[0];
    if (c < 0x80) return 1;
    if (c >= 0xF0) return 4;
    if (c >= 0xE0) return 3;
    if (c >= 0xC0) return 2;
    return 1;
}
#endif

/* os.path.splitroot: lengths of the drive and root parts. */
static void rugp_path_splitroot(const char *p, size_t *drive, size_t *root) {
    size_t n = strlen(p);
#ifdef _WIN32
    if (n >= 1 && RUGP_IS_SEP(p[0])) {
        if (n >= 2 && RUGP_IS_SEP(p[1])) {
            size_t start = 2;
            if (n >= 8 && p[2] == '?' && RUGP_IS_SEP(p[3]) && (p[4] == 'U' || p[4] == 'u') &&
                (p[5] == 'N' || p[5] == 'n') && (p[6] == 'C' || p[6] == 'c') && RUGP_IS_SEP(p[7]))
                start = 8;
            size_t index = start;
            while (index < n && !RUGP_IS_SEP(p[index])) index++;
            if (index >= n) {
                *drive = n;
                *root = 0;
                return;
            }
            size_t index2 = index + 1;
            while (index2 < n && !RUGP_IS_SEP(p[index2])) index2++;
            if (index2 >= n) {
                *drive = n;
                *root = 0;
                return;
            }
            *drive = index2;
            *root = 1;
            return;
        }
        *drive = 0;
        *root = 1;
        return;
    }
    if (n >= 1) {
        size_t k = rugp_path_char_len(p);
        if (k < n && p[k] == ':') {
            *drive = k + 1;
            *root = (k + 1 < n && RUGP_IS_SEP(p[k + 1])) ? 1 : 0;
            return;
        }
    }
    *drive = 0;
    *root = 0;
#else
    *drive = 0;
    if (n >= 1 && p[0] == '/') {
        if (n >= 2 && p[1] == '/' && !(n >= 3 && p[2] == '/')) *root = 2;
        else *root = 1;
    } else {
        *root = 0;
    }
#endif
}

typedef struct rugp_path_parts {
    char **items;
    size_t len;
} rugp_path_parts;

static void rugp_path_parts_split(const char *rel, rugp_path_parts *parts) {
    parts->items = NULL;
    parts->len = 0;
    size_t n = strlen(rel), start = 0;
    size_t cap = 0;
    for (size_t i = 0; i <= n; i++) {
        if (i == n || RUGP_IS_SEP(rel[i])) {
            size_t len = i - start;
            if (len && !(len == 1 && rel[start] == '.')) {
                if (parts->len == cap) {
                    cap = cap ? cap * 2 : 8;
                    parts->items = (char **)rugp_xrealloc(parts->items, cap * sizeof(char *));
                }
                char *item = (char *)rugp_xmalloc(len + 1);
                memcpy(item, rel + start, len);
                item[len] = '\0';
                parts->items[parts->len++] = item;
            }
            start = i + 1;
        }
    }
}

static void rugp_path_parts_free(rugp_path_parts *parts) {
    for (size_t i = 0; i < parts->len; i++) free(parts->items[i]);
    free(parts->items);
}

char *rugp_path_display(const char *arg) {
    rugp_sb sb;
    rugp_sb_init(&sb);
    char *p = rugp_xstrdup(arg);
#ifdef _WIN32
    for (size_t i = 0; p[i]; i++)
        if (p[i] == '/') p[i] = '\\';
#endif
    size_t drive, root;
    rugp_path_splitroot(p, &drive, &root);
#ifdef _WIN32
    int add_root = 0;
    if (!root && drive && p[0] == '\\' && p[drive - 1] != '\\') {
        size_t seps = 0;
        size_t sep_pos[8];
        for (size_t i = 0; i < drive; i++) {
            if (p[i] == '\\') {
                if (seps < 8) sep_pos[seps] = i;
                seps++;
            }
        }
        if (seps == 3) {
            size_t s = sep_pos[1] + 1, e = sep_pos[2];
            const char *server = p + s;
            size_t len = e - s;
            int special = len == 0 || (len == 1 && (server[0] == '?' || server[0] == '.')) ||
                          (len == 2 && server[0] == '?' && server[1] == '.');
            if (!special) add_root = 1;
        } else if (seps == 5) {
            add_root = 1;
        }
    }
#endif
    rugp_path_parts parts;
    rugp_path_parts_split(p + drive + root, &parts);
    if (drive || root) {
        rugp_sb_put(&sb, p, drive + root);
#ifdef _WIN32
        if (add_root) rugp_sb_putc(&sb, '\\');
#endif
    }
#ifdef _WIN32
    else if (parts.len) {
        size_t d2, r2;
        rugp_path_splitroot(parts.items[0], &d2, &r2);
        if (d2) rugp_sb_puts(&sb, ".\\");
    }
#endif
    for (size_t i = 0; i < parts.len; i++) {
        if (i) rugp_sb_putc(&sb, RUGP_PATH_SEP);
        rugp_sb_puts(&sb, parts.items[i]);
    }
    rugp_path_parts_free(&parts);
    free(p);
    if (sb.len == 0) rugp_sb_putc(&sb, '.');
    return rugp_sb_take(&sb);
}

const char *rugp_path_name(const char *display) {
    size_t drive, root;
    rugp_path_splitroot(display, &drive, &root);
    const char *rel = display + drive + root;
    const char *last = rel + strlen(rel);
    const char *start = last;
    while (start > rel && !RUGP_IS_SEP(start[-1])) start--;
    if (start == last) return "";
    if (last - start == 1 && start[0] == '.') return "";
    return start;
}

int rugp_path_equal(const char *a, const char *b) {
#ifdef _WIN32
    rugp_sb la, lb;
    rugp_sb_init(&la);
    rugp_sb_init(&lb);
    rugp_py_lower_utf8(&la, a, strlen(a));
    rugp_py_lower_utf8(&lb, b, strlen(b));
    int equal = la.len == lb.len && (la.len == 0 || memcmp(la.data, lb.data, la.len) == 0);
    rugp_sb_free(&la);
    rugp_sb_free(&lb);
    return equal;
#else
    return strcmp(a, b) == 0;
#endif
}

char *rugp_path_normpath(const char *path) {
#ifdef _WIN32
    char *p = rugp_xstrdup(path);
    size_t n = strlen(p);
    for (size_t i = 0; i < n; i++)
        if (p[i] == '/') p[i] = '\\';
    size_t drive, root;
    rugp_path_splitroot(p, &drive, &root);
    /* split remaining components keeping empty/'.' handling of ntpath.normpath */
    const char *rest = p + drive + root;
    size_t rn = strlen(rest);
    char **comps = NULL;
    size_t count = 0, cap = 0, start = 0;
    for (size_t i = 0; i <= rn; i++) {
        if (i == rn || rest[i] == '\\') {
            size_t len = i - start;
            if (count == cap) {
                cap = cap ? cap * 2 : 8;
                comps = (char **)rugp_xrealloc(comps, cap * sizeof(char *));
            }
            char *item = (char *)rugp_xmalloc(len + 1);
            memcpy(item, rest + start, len);
            item[len] = '\0';
            comps[count++] = item;
            start = i + 1;
        }
    }
    size_t i = 0;
    while (i < count) {
        if (!comps[i][0] || strcmp(comps[i], ".") == 0) {
            free(comps[i]);
            memmove(comps + i, comps + i + 1, (count - i - 1) * sizeof(char *));
            count--;
        } else if (strcmp(comps[i], "..") == 0) {
            if (i > 0 && strcmp(comps[i - 1], "..") != 0) {
                free(comps[i - 1]);
                free(comps[i]);
                memmove(comps + i - 1, comps + i + 1, (count - i - 1) * sizeof(char *));
                count -= 2;
                i--;
            } else if (i == 0 && root) {
                free(comps[i]);
                memmove(comps + i, comps + i + 1, (count - i - 1) * sizeof(char *));
                count--;
            } else {
                i++;
            }
        } else {
            i++;
        }
    }
    rugp_sb sb;
    rugp_sb_init(&sb);
    rugp_sb_put(&sb, p, drive + root);
    if (drive + root == 0 && count == 0) rugp_sb_putc(&sb, '.');
    for (i = 0; i < count; i++) {
        if (i) rugp_sb_putc(&sb, '\\');
        rugp_sb_puts(&sb, comps[i]);
        free(comps[i]);
    }
    free(comps);
    free(p);
    if (sb.len == 0) rugp_sb_putc(&sb, '.');
    return rugp_sb_take(&sb);
#else
    if (!path[0]) return rugp_xstrdup(".");
    size_t drive, root;
    rugp_path_splitroot(path, &drive, &root);
    rugp_path_parts parts;
    rugp_path_parts_split(path + root, &parts);
    char **kept = (char **)rugp_xmalloc((parts.len + 1) * sizeof(char *));
    size_t count = 0;
    for (size_t i = 0; i < parts.len; i++) {
        const char *comp = parts.items[i];
        if (strcmp(comp, "..") != 0 || (!root && count == 0) || (count && strcmp(kept[count - 1], "..") == 0))
            kept[count++] = parts.items[i];
        else if (count)
            count--;
    }
    rugp_sb sb;
    rugp_sb_init(&sb);
    rugp_sb_put(&sb, path, root);
    for (size_t i = 0; i < count; i++) {
        if (i) rugp_sb_putc(&sb, '/');
        rugp_sb_puts(&sb, kept[i]);
    }
    free(kept);
    rugp_path_parts_free(&parts);
    if (sb.len == 0) rugp_sb_putc(&sb, '.');
    return rugp_sb_take(&sb);
#endif
}

int rugp_path_isabs(const char *path) {
#ifdef _WIN32
    char s[4] = {0, 0, 0, 0};
    for (int i = 0; i < 3 && path[i]; i++) s[i] = path[i] == '/' ? '\\' : path[i];
    return s[0] == '\\' || (s[1] == ':' && s[2] == '\\');
#else
    return path[0] == '/';
#endif
}

char *rugp_path_join2(const char *a, const char *b) {
#ifdef _WIN32
    size_t ad, ar, bd, br;
    rugp_path_splitroot(a, &ad, &ar);
    rugp_path_splitroot(b, &bd, &br);
    rugp_sb drive, rootsb, rest;
    rugp_sb_init(&drive);
    rugp_sb_init(&rootsb);
    rugp_sb_init(&rest);
    rugp_sb_put(&drive, a, ad);
    rugp_sb_put(&rootsb, a + ad, ar);
    rugp_sb_puts(&rest, a + ad + ar);
    int relative = 1;
    if (br) {
        if (bd || !drive.len) {
            drive.len = 0;
            rugp_sb_put(&drive, b, bd);
        }
        rootsb.len = 0;
        rugp_sb_put(&rootsb, b + bd, br);
        rest.len = 0;
        rugp_sb_puts(&rest, b + bd + br);
        relative = 0;
    } else if (bd) {
        rugp_sb ld, lb;
        rugp_sb_init(&ld);
        rugp_sb_init(&lb);
        rugp_py_lower_utf8(&ld, drive.data ? drive.data : "", drive.len);
        rugp_py_lower_utf8(&lb, b, bd);
        int same = ld.len == lb.len && (ld.len == 0 || memcmp(ld.data, lb.data, ld.len) == 0);
        rugp_sb_free(&ld);
        rugp_sb_free(&lb);
        if (!(drive.len == bd && memcmp(drive.data, b, bd) == 0)) {
            if (!same) {
                drive.len = 0;
                rugp_sb_put(&drive, b, bd);
                rootsb.len = 0;
                rest.len = 0;
                rugp_sb_puts(&rest, b + bd);
                relative = 0;
            } else {
                drive.len = 0;
                rugp_sb_put(&drive, b, bd);
            }
        }
    }
    if (relative) {
        if (rest.len && !RUGP_IS_SEP(rest.data[rest.len - 1])) rugp_sb_putc(&rest, '\\');
        rugp_sb_puts(&rest, b + bd + br);
    }
    rugp_sb out;
    rugp_sb_init(&out);
    rugp_sb_put(&out, drive.data ? drive.data : "", drive.len);
    if (rest.len && !rootsb.len && drive.len && drive.data[drive.len - 1] != ':' &&
        !RUGP_IS_SEP(drive.data[drive.len - 1]))
        rugp_sb_putc(&out, '\\');
    else
        rugp_sb_put(&out, rootsb.data ? rootsb.data : "", rootsb.len);
    rugp_sb_put(&out, rest.data ? rest.data : "", rest.len);
    rugp_sb_free(&drive);
    rugp_sb_free(&rootsb);
    rugp_sb_free(&rest);
    if (!out.data) rugp_sb_puts(&out, "");
    return rugp_sb_take(&out);
#else
    if (b[0] == '/') return rugp_xstrdup(b);
    size_t n = strlen(a);
    if (n == 0 || a[n - 1] == '/') return rugp_strprintf("%s%s", a, b);
    return rugp_strprintf("%s/%s", a, b);
#endif
}

void rugp_path_split(const char *path, char **head, char **tail) {
#ifdef _WIN32
    size_t drive, root;
    rugp_path_splitroot(path, &drive, &root);
    const char *rel = path + drive + root;
    size_t i = strlen(rel);
    while (i && !RUGP_IS_SEP(rel[i - 1])) i--;
    *tail = rugp_xstrdup(rel + i);
    size_t h = i;
    while (h && RUGP_IS_SEP(rel[h - 1])) h--;
    rugp_sb sb;
    rugp_sb_init(&sb);
    rugp_sb_put(&sb, path, drive + root);
    rugp_sb_put(&sb, rel, h);
    if (!sb.data) rugp_sb_puts(&sb, "");
    *head = rugp_sb_take(&sb);
#else
    const char *slash = strrchr(path, '/');
    size_t i = slash ? (size_t)(slash - path) + 1 : 0;
    *tail = rugp_xstrdup(path + i);
    size_t h = i;
    int all_slash = 1;
    for (size_t k = 0; k < i; k++)
        if (path[k] != '/') all_slash = 0;
    if (i && !all_slash)
        while (h && path[h - 1] == '/') h--;
    char *result = (char *)rugp_xmalloc(h + 1);
    memcpy(result, path, h);
    result[h] = '\0';
    *head = result;
#endif
}
