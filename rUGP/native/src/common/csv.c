#include "../../include/rugp/csv.h"
#include "../../include/rugp/utf.h"

/* ---------- writer ---------- */

void rugp_csv_write_row(rugp_sb *out, const char *const *fields, const size_t *lens, size_t count) {
    for (size_t i = 0; i < count; i++) {
        const char *field = fields[i] ? fields[i] : "";
        size_t len = fields[i] ? lens[i] : 0;
        if (i) rugp_sb_putc(out, ',');
        int quote = 0;
        for (size_t k = 0; k < len && !quote; k++)
            quote = field[k] == ',' || field[k] == '"' || field[k] == '\r' || field[k] == '\n';
        if (!quote) {
            rugp_sb_put(out, field, len);
            continue;
        }
        rugp_sb_putc(out, '"');
        for (size_t k = 0; k < len; k++) {
            if (field[k] == '"') rugp_sb_putc(out, '"');
            rugp_sb_putc(out, field[k]);
        }
        rugp_sb_putc(out, '"');
    }
    rugp_sb_putc(out, '\n');
}

/* ---------- TextIOWrapper(encoding="utf-8-sig", newline="") emulation ---------- */

#define RUGP_TEXT_CHUNK 8192

/* codecs.utf_8_decode(data, "strict", final): bytes consumed, or -1. */
static long long rugp_utf8_incremental(const uint8_t *data, size_t n, int final, rugp_err *err) {
    size_t i = 0;
    while (i < n) {
        uint8_t b = data[i];
        size_t need;
        uint8_t lo = 0x80, hi = 0xBF;
        if (b < 0x80) {
            i++;
            continue;
        } else if (b >= 0xC2 && b <= 0xDF) {
            need = 1;
        } else if (b >= 0xE0 && b <= 0xEF) {
            need = 2;
            if (b == 0xE0) lo = 0xA0;
            if (b == 0xED) hi = 0x9F;
        } else if (b >= 0xF0 && b <= 0xF4) {
            need = 3;
            if (b == 0xF0) lo = 0x90;
            if (b == 0xF4) hi = 0x8F;
        } else {
            goto invalid;
        }
        for (size_t k = 1; k <= need; k++) {
            if (i + k >= n) {
                if (final) goto invalid;
                return (long long)i;
            }
            uint8_t c = data[i + k];
            if (c < (k == 1 ? lo : 0x80) || c > (k == 1 ? hi : 0xBF)) goto invalid;
        }
        i += need + 1;
    }
    return (long long)n;
invalid:
    rugp_utf8_validate_py(data, n, err);
    if (!err->msg) rugp_fail(err, RUGP_E_UNICODE_DECODE, "'utf-8' codec can't decode bytes");
    return -1;
}

void rugp_csv_reader_open(rugp_csv_reader *reader, const uint8_t *data, size_t size) {
    static const uint8_t bom[3] = {0xEF, 0xBB, 0xBF};
    memset(reader, 0, sizeof *reader);
    rugp_sb_init(&reader->text);
    rugp_sb_reserve(&reader->text, size);
    reader->text.data[0] = '\0';
    uint8_t pending[8];
    size_t npending = 0, offset = 0;
    int first = 1, pendingcr = 0;
    for (;;) {
        size_t take = size - offset < RUGP_TEXT_CHUNK ? size - offset : RUGP_TEXT_CHUNK;
        int final = take == 0;
        size_t n = npending + take;
        uint8_t *input = (uint8_t *)rugp_xmalloc(n ? n : 1);
        memcpy(input, pending, npending);
        if (take) memcpy(input + npending, data + offset, take);
        offset += take;
        size_t skip = 0, consumed = 0;
        int wait = 0;
        if (first) {
            if (n < 3) {
                if (memcmp(input, bom, n) == 0) wait = 1;
                else first = 0;
            } else {
                first = 0;
                if (memcmp(input, bom, 3) == 0) skip = 3;
            }
        }
        if (!wait) {
            long long got = rugp_utf8_incremental(input + skip, n - skip, final, &reader->decode_error);
            if (got < 0) {
                free(input);
                reader->available = reader->text.len;
                return;
            }
            consumed = skip + (size_t)got;
        }
        size_t out_start = skip, out_end = wait ? skip : consumed;
        int has_output = out_end > out_start;
        if (pendingcr && (has_output || final)) {
            rugp_sb_putc(&reader->text, '\r');
            pendingcr = 0;
        }
        if (has_output) {
            if (!final && input[out_end - 1] == '\r') {
                out_end--;
                pendingcr = 1;
            }
            rugp_sb_put(&reader->text, input + out_start, out_end - out_start);
        }
        npending = n - consumed;
        if (wait) npending = n;
        memcpy(pending, input + (wait ? 0 : consumed), npending);
        free(input);
        if (final) break;
    }
    reader->complete = 1;
    reader->available = reader->text.len;
}

void rugp_csv_reader_close(rugp_csv_reader *reader) {
    rugp_sb_free(&reader->text);
    rugp_err_clear(&reader->decode_error);
}

/* TextIOWrapper.readline with universal newlines and no translation. */
static int rugp_csv_next_line(rugp_csv_reader *reader, size_t *start, size_t *end, rugp_err *err) {
    const char *text = reader->text.data;
    size_t len = reader->text.len;
    for (size_t i = reader->pos; i < len; i++) {
        if (text[i] == '\n' || text[i] == '\r') {
            size_t stop = i + 1;
            if (text[i] == '\r' && stop < len && text[stop] == '\n') stop++;
            *start = reader->pos;
            *end = stop;
            reader->pos = stop;
            return 1;
        }
    }
    if (!reader->complete) return rugp_fail(err, reader->decode_error.kind, "%s", reader->decode_error.msg);
    if (reader->pos < len) {
        *start = reader->pos;
        *end = len;
        reader->pos = len;
        return 1;
    }
    return 0;
}

/* ---------- _csv.reader state machine (excel dialect, strict=False) ---------- */

enum {
    RUGP_CSV_START_RECORD,
    RUGP_CSV_START_FIELD,
    RUGP_CSV_IN_FIELD,
    RUGP_CSV_IN_QUOTED_FIELD,
    RUGP_CSV_QUOTE_IN_QUOTED_FIELD,
    RUGP_CSV_EAT_CRNL
};

#define RUGP_CSV_EOL (-1)
#define RUGP_CSV_FIELD_LIMIT 131072

typedef struct rugp_csv_parse {
    int state;
    rugp_sb field;
    size_t field_chars;
    rugp_csv_row *row;
} rugp_csv_parse;

static void rugp_csv_save_field(rugp_csv_parse *p) {
    rugp_csv_row *row = p->row;
    row->fields = (char **)rugp_xrealloc(row->fields, (row->count + 1) * sizeof(char *));
    row->lens = (size_t *)rugp_xrealloc(row->lens, (row->count + 1) * sizeof(size_t));
    row->lens[row->count] = p->field.len;
    row->fields[row->count] = rugp_sb_take(&p->field);
    row->count++;
    p->field_chars = 0;
}

static int rugp_csv_add_char(rugp_csv_parse *p, const char *c, size_t n, rugp_err *err) {
    if (p->field_chars >= RUGP_CSV_FIELD_LIMIT)
        return rugp_fail(err, RUGP_E_CSV, "field larger than field limit (%d)", RUGP_CSV_FIELD_LIMIT);
    rugp_sb_put(&p->field, c, n);
    p->field_chars++;
    return 0;
}

static int rugp_csv_process(rugp_csv_parse *p, int c, const char *raw, size_t n, rugp_err *err) {
    int newline = c == '\n' || c == '\r';
    switch (p->state) {
    case RUGP_CSV_START_RECORD:
        if (c == RUGP_CSV_EOL) break;
        if (newline) {
            p->state = RUGP_CSV_EAT_CRNL;
            break;
        }
        p->state = RUGP_CSV_START_FIELD;
        /* fall through */
    case RUGP_CSV_START_FIELD:
        if (newline || c == RUGP_CSV_EOL) {
            rugp_csv_save_field(p);
            p->state = c == RUGP_CSV_EOL ? RUGP_CSV_START_RECORD : RUGP_CSV_EAT_CRNL;
        } else if (c == '"') {
            p->state = RUGP_CSV_IN_QUOTED_FIELD;
        } else if (c == ',') {
            rugp_csv_save_field(p);
        } else {
            if (rugp_csv_add_char(p, raw, n, err) < 0) return -1;
            p->state = RUGP_CSV_IN_FIELD;
        }
        break;
    case RUGP_CSV_IN_FIELD:
        if (newline || c == RUGP_CSV_EOL) {
            rugp_csv_save_field(p);
            p->state = c == RUGP_CSV_EOL ? RUGP_CSV_START_RECORD : RUGP_CSV_EAT_CRNL;
        } else if (c == ',') {
            rugp_csv_save_field(p);
            p->state = RUGP_CSV_START_FIELD;
        } else if (rugp_csv_add_char(p, raw, n, err) < 0) {
            return -1;
        }
        break;
    case RUGP_CSV_IN_QUOTED_FIELD:
        if (c == RUGP_CSV_EOL) {
        } else if (c == '"') {
            p->state = RUGP_CSV_QUOTE_IN_QUOTED_FIELD;
        } else if (rugp_csv_add_char(p, raw, n, err) < 0) {
            return -1;
        }
        break;
    case RUGP_CSV_QUOTE_IN_QUOTED_FIELD:
        if (c == '"') {
            if (rugp_csv_add_char(p, raw, n, err) < 0) return -1;
            p->state = RUGP_CSV_IN_QUOTED_FIELD;
        } else if (c == ',') {
            rugp_csv_save_field(p);
            p->state = RUGP_CSV_START_FIELD;
        } else if (newline || c == RUGP_CSV_EOL) {
            rugp_csv_save_field(p);
            p->state = c == RUGP_CSV_EOL ? RUGP_CSV_START_RECORD : RUGP_CSV_EAT_CRNL;
        } else {
            if (rugp_csv_add_char(p, raw, n, err) < 0) return -1;
            p->state = RUGP_CSV_IN_FIELD;
        }
        break;
    case RUGP_CSV_EAT_CRNL:
        if (newline) {
        } else if (c == RUGP_CSV_EOL) {
            p->state = RUGP_CSV_START_RECORD;
        } else {
            return rugp_fail(err, RUGP_E_CSV,
                             "new-line character seen in unquoted field - do you need to open the file with newline=''?");
        }
        break;
    }
    return 0;
}

static size_t rugp_utf8_seq_len(unsigned char b) {
    return b < 0x80 ? 1 : b >= 0xF0 ? 4 : b >= 0xE0 ? 3 : b >= 0xC0 ? 2 : 1;
}

int rugp_csv_next_row(rugp_csv_reader *reader, rugp_csv_row *row, rugp_err *err) {
    memset(row, 0, sizeof *row);
    rugp_csv_parse p;
    p.state = RUGP_CSV_START_RECORD;
    rugp_sb_init(&p.field);
    p.field_chars = 0;
    p.row = row;
    do {
        size_t start = 0, end = 0;
        int got = rugp_csv_next_line(reader, &start, &end, err);
        if (got < 0) goto fail;
        if (got == 0) {
            if (p.field_chars != 0 || p.state == RUGP_CSV_IN_QUOTED_FIELD) {
                rugp_csv_save_field(&p);
                break;
            }
            rugp_sb_free(&p.field);
            rugp_csv_row_free(row);
            return 0;
        }
        const char *text = reader->text.data;
        for (size_t i = start; i < end;) {
            size_t n = rugp_utf8_seq_len((unsigned char)text[i]);
            if (i + n > end) n = end - i;
            int c = (unsigned char)text[i];
            if (rugp_csv_process(&p, c, text + i, n, err) < 0) goto fail;
            i += n;
        }
        if (rugp_csv_process(&p, RUGP_CSV_EOL, NULL, 0, err) < 0) goto fail;
    } while (p.state != RUGP_CSV_START_RECORD);
    rugp_sb_free(&p.field);
    return 1;
fail:
    rugp_sb_free(&p.field);
    rugp_csv_row_free(row);
    return -1;
}

void rugp_csv_row_free(rugp_csv_row *row) {
    for (size_t i = 0; i < row->count; i++) free(row->fields[i]);
    free(row->fields);
    free(row->lens);
    memset(row, 0, sizeof *row);
}
