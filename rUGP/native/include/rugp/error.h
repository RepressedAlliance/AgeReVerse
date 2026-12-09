/* Error reporting modelled on the Python exceptions the ported code raises.
 *
 * Every fallible function returns 0 on success or -1 after filling a rugp_err:
 *   kind  - which Python exception class the original code would raise
 *           (ValueError subclasses such as CrsaRebuildError keep their own kind
 *           so callers can reproduce `except` clauses exactly);
 *   msg   - heap string equal to str(exception) in Python; len is its length
 *           (messages may contain NUL characters taken from input data).
 * rugp_fail(err, kind, fmt, ...) sets the error (replacing an earlier one) and
 * returns -1; rugp_fail_sb(err, kind, &sb) does the same with a built message
 * (keeping embedded NULs) and consumes sb. rugp_err_clear frees the message.
 * rugp_err_is_value_error says
 * whether the kind derives from ValueError. A kind that no `except` clause of
 * the ported tool catches ends the tool like an uncaught Python exception:
 * rugp_uncaught(prog, err) prints "<prog>: internal error: <Kind>: <msg>" to
 * stderr and returns exit status 1 (Python prints a traceback there instead;
 * the traceback text is not reproduced).
 */
#ifndef RUGP_ERROR_H
#define RUGP_ERROR_H

#include "base.h"

typedef enum rugp_err_kind {
    RUGP_OK = 0,
    RUGP_E_VALUE,            /* ValueError */
    RUGP_E_TYPE,             /* TypeError */
    RUGP_E_ATTRIBUTE,        /* AttributeError */
    RUGP_E_OVERFLOW,         /* OverflowError */
    RUGP_E_RECURSION,        /* RecursionError */
    RUGP_E_RUNTIME,          /* RuntimeError */
    RUGP_E_OS,               /* OSError and subclasses */
    RUGP_E_UNICODE_DECODE,   /* UnicodeDecodeError (ValueError) */
    RUGP_E_UNICODE_ENCODE,   /* UnicodeEncodeError (ValueError) */
    RUGP_E_JSON_DECODE,      /* json.JSONDecodeError (ValueError) */
    RUGP_E_CSV,              /* _csv.Error */
    RUGP_E_ASSERT,           /* AssertionError */
    RUGP_E_CRSA,             /* CrsaRebuildError (ValueError) */
    RUGP_E_CVM_POOL,         /* CvmPoolError (ValueError) */
    RUGP_E_CRIMP,            /* CrimpDecodeError (ValueError) */
    RUGP_E_IMAGE_EXTRACT,    /* ImageExtractError (RuntimeError) */
    RUGP_E_ROUTE,            /* RouteError (RuntimeError) */
    RUGP_E_CRSA_TEXT_EXTRACT, /* CrsaTextExtractError (ValueError) */
    RUGP_E_KEY,              /* KeyError (message is repr(key)) */
    RUGP_E_INDEX,            /* IndexError */
    RUGP_E_STOP_ITERATION,   /* StopIteration (empty message) */
    RUGP_E_STRUCT,           /* struct.error */
    RUGP_E_VM_STREAM,        /* VmStreamError (ValueError) */
    RUGP_E_RIO_REBUILD,      /* RioRebuildError (ValueError) */
    RUGP_E_MEMORY,           /* MemoryError (str() is usually "") */
    RUGP_E_EOF               /* EOFError */
} rugp_err_kind;

typedef struct rugp_err {
    rugp_err_kind kind;
    char *msg;
    size_t len;
} rugp_err;

#define RUGP_ERR_INIT {RUGP_OK, NULL, 0}

int rugp_fail(rugp_err *err, rugp_err_kind kind, const char *format, ...);
int rugp_fail_owned(rugp_err *err, rugp_err_kind kind, char *message);
int rugp_fail_sb(rugp_err *err, rugp_err_kind kind, rugp_sb *message);
void rugp_err_clear(rugp_err *err);
int rugp_err_is_value_error(rugp_err_kind kind);
int rugp_uncaught(const char *prog, const rugp_err *err);

#endif
