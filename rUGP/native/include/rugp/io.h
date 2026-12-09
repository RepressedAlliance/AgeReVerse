/* Standard output/error with Python text-mode behaviour.
 *
 * All tool output goes through rugp_io_write(RUGP_STDOUT or RUGP_STDERR, ...)
 * as UTF-8 text using "\n" line ends. On Windows the bytes written to a file or
 * pipe have "\n" translated to "\r\n" (Python's text-mode stdout/stderr); on a
 * console the text is written as UTF-16 with WriteConsoleW. Elsewhere bytes pass
 * through unchanged. rugp_io_capture(out, err) redirects both streams into
 * builders without any translation (tests); rugp_io_capture(NULL, NULL)
 * restores the real streams. rugp_io_init must run once at program start.
 */
#ifndef RUGP_IO_H
#define RUGP_IO_H

#include "base.h"

#define RUGP_STDOUT 1
#define RUGP_STDERR 2

void rugp_io_init(void);
void rugp_io_write(int stream, const char *data, size_t size);
void rugp_io_puts(int stream, const char *text);
void rugp_io_printf(int stream, const char *format, ...);
void rugp_io_capture(rugp_sb *out, rugp_sb *err);
void rugp_io_flush(void);

#endif
