/* Python csv module behaviour (excel dialect) as the ported tools use it.
 *
 * Writer: rugp_csv_write_row appends one row like csv.writer with
 * QUOTE_MINIMAL and lineterminator "\n": a field is quoted when it contains
 * ',', '"', '\r' or '\n', and quotes inside it are doubled.
 *
 * Reader: rugp_csv_reader_open takes the raw bytes of a file opened as
 * open(path, "r", encoding="utf-8-sig", newline="") and reproduces how
 * csv.reader sees them through TextIOWrapper: universal line splitting without
 * translation, and decoding in 8192-byte chunks. A decoding error is raised
 * only when the reader asks for a line that needs the failing chunk, so rows
 * before it are still delivered in the same order as in Python.
 * rugp_csv_next_row returns 1 with a row, 0 at the end, -1 on error
 * (UnicodeDecodeError, or _csv.Error "field larger than field limit (131072)").
 * Field values are UTF-8 slices owned by the row; rugp_csv_row_free releases them.
 */
#ifndef RUGP_CSV_H
#define RUGP_CSV_H

#include "base.h"
#include "error.h"

void rugp_csv_write_row(rugp_sb *out, const char *const *fields, const size_t *lens, size_t count);

typedef struct rugp_csv_row {
    char **fields;
    size_t *lens;
    size_t count;
} rugp_csv_row;

typedef struct rugp_csv_reader {
    rugp_sb text;          /* decoded text that the stream can deliver */
    size_t available;      /* bytes of text deliverable before a decoding error */
    int complete;          /* 1 when the whole file decoded (EOF reachable) */
    rugp_err decode_error; /* raised when a line beyond `available` is needed */
    size_t pos;            /* start of the next unread line */
} rugp_csv_reader;

void rugp_csv_reader_open(rugp_csv_reader *reader, const uint8_t *data, size_t size);
int rugp_csv_next_row(rugp_csv_reader *reader, rugp_csv_row *row, rugp_err *err);
void rugp_csv_row_free(rugp_csv_row *row);
void rugp_csv_reader_close(rugp_csv_reader *reader);

#endif
