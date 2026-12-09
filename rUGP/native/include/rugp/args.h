/* Command-line parsing that behaves like Python 3.12 argparse for the option
 * kinds the ported tools use, so errors, exit codes and usage text match.
 *
 * A tool lists its arguments as rugp_arg_spec entries in the order of the
 * original add_argument calls (-h/--help is implicit and comes first):
 *   RUGP_ARG_POSITIONAL  positional, nargs=None (name = dest/metavar)
 *   RUGP_ARG_STORE       "--name VALUE"; required = 1 for required=True
 *   RUGP_ARG_APPEND      action="append" (repeatable)
 *   RUGP_ARG_STORE_TRUE  action="store_true"
 * type_name/check model type=: check(value) returns 0 when the conversion
 * succeeds; on failure the error is "argument --x: invalid <type_name> value:
 * '<repr>'". check = NULL means type=str/Path (never fails).
 * choices= (on an option without type=): give the option metavar "{a,b,c}" and
 * type_name "a, b, c", and let check return RUGP_ARG_BAD_CHOICE for any other
 * value; the error is then "argument --x: invalid choice: '<repr>' (choose
 * from a, b, c)" as in Python 3.12.10.
 *
 * rugp_args_parse(&parser, argc, argv, &status) follows argparse exactly:
 * option prefixes (allow_abbrev), "--opt=value", "--", negative-number
 * arguments, "expected one argument", "ambiguous option", "ignored explicit
 * argument", "the following arguments are required" and "unrecognized
 * arguments". It returns 0 when the tool should continue, or 1 when parsing
 * ended (help printed: status 0; error printed to stderr after the usage line:
 * status 2). rugp_args_error(&parser, fmt, ...) is parser.error() and returns 2.
 * Usage text is wrapped like HelpFormatter at COLUMNS / terminal width - 2
 * (80 columns when stdout is not a terminal). --help output is simplified.
 * Values: parser.values[i] for spec i (value, values/count, flag, seen).
 */
#ifndef RUGP_ARGS_H
#define RUGP_ARGS_H

#include "base.h"

typedef enum rugp_arg_kind {
    RUGP_ARG_POSITIONAL,
    RUGP_ARG_STORE,
    RUGP_ARG_APPEND,
    RUGP_ARG_STORE_TRUE
} rugp_arg_kind;

typedef struct rugp_arg_spec {
    rugp_arg_kind kind;
    const char *name;
    const char *metavar;
    int required;
    const char *type_name;
    int (*check)(const char *value);
    const char *help;
} rugp_arg_spec;

typedef struct rugp_arg_value {
    int seen;
    const char *value;
    const char **values;
    size_t count;
    int flag;
} rugp_arg_value;

typedef struct rugp_argparser {
    const char *prog;
    const char *description;
    const rugp_arg_spec *specs;
    size_t nspecs;
    rugp_arg_value *values;
} rugp_argparser;

int rugp_args_parse(rugp_argparser *parser, int argc, char **argv, int *status);
int rugp_args_error(const rugp_argparser *parser, const char *format, ...);
void rugp_args_free(rugp_argparser *parser);
int rugp_args_check_int(const char *value);
int rugp_args_check_int0(const char *value);

#define RUGP_ARG_BAD_CHOICE 2

#endif
