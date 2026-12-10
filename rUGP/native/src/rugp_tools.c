/* rugp-tools: one executable for the C ports of the rUGP Python command-line
 * tools. This file is the whole build (a unity build): it includes the shared
 * code in common/, the format code ported from rUGP/formats, and one file per
 * tool in tools/. Each tool defines `int rugp_cmd_<name>(int argc, char **argv)`
 * where argv[0] is the subcommand name and the remaining arguments are UTF-8
 * (WTF-8 on Windows, so unpaired surrogates survive).
 *
 * Adding a tool: write src/tools/<name>.c, add one #include below and one row
 * to rugp_commands.
 *
 * Define RUGP_NO_MAIN to include everything without main() (tests/run_tests.c).
 */
#ifndef _WIN32
#ifndef _POSIX_C_SOURCE
#define _POSIX_C_SOURCE 200809L
#endif
#endif

#include "common/base.c"
#include "common/io.c"
#include "common/utf.c"
#include "common/pyint.c"
#include "common/json.c"
#include "common/pyjson.c"
#include "common/path.c"
#include "common/sha256.c"
#include "common/fileio.c"
#include "common/args.c"
#include "common/csv.c"

#include "images/crimp.c"
#include "images/png_write.c"
#include "images/cr6ti_decode.c"
#include "images/crip007_decode.c"
#include "images/crip008_decode.c"
#include "images/crmti_decode.c"
#include "rio/crsa.c"
#include "rio/cvm_msg3_pool.c"
#include "rio/crsa_text.c"
#include "rio/crypto.c"
#include "rio/ruo.c"
#include "rio/crsa_vm_stream.c"
#include "rio/crsa_vm_fields.c"
#include "rio/crsa_vm_edit.c"

#include "tools/verify_route_closure.c"
#include "tools/inspect_crimp.c"
#include "tools/extract_crsa_text.c"
#include "tools/build_crsa_native_increment.c"
#include "tools/build_crsa_native_volume_patch.c"
#include "tools/rebase_speaker_prefix_repairs.c"
#include "tools/decode_record.c"
#include "tools/decode_crmti.c"
#include "tools/export_crmt_layers.c"
#include "tools/existing_binding.c"
#include "tools/build_crsa_display_increment.c"
#include "tools/audit_crsa_display_gaps.c"

typedef struct rugp_command {
    const char *name;
    int (*run)(int argc, char **argv);
} rugp_command;

static const rugp_command rugp_commands[] = {
    {"verify-route-closure", rugp_cmd_verify_route_closure},
    {"inspect-crimp", rugp_cmd_inspect_crimp},
    {"extract-crsa-text", rugp_cmd_extract_crsa_text},
    {"build-crsa-native-increment", rugp_cmd_build_crsa_native_increment},
    {"build-crsa-native-volume-patch", rugp_cmd_build_crsa_native_volume_patch},
    {"rebase-speaker-prefix-repairs", rugp_cmd_rebase_speaker_prefix_repairs},
    {"decode-record", rugp_cmd_decode_record},
    {"decode-crmti", rugp_cmd_decode_crmti},
    {"export-crmt-layers", rugp_cmd_export_crmt_layers},
    {"existing-binding", rugp_cmd_existing_binding},
    {"build-crsa-display-increment", rugp_cmd_build_crsa_display_increment},
    {"audit-crsa-display-gaps", rugp_cmd_audit_crsa_display_gaps},
};

#define RUGP_COMMAND_COUNT (sizeof rugp_commands / sizeof rugp_commands[0])

static void rugp_tools_usage(int stream) {
    rugp_io_puts(stream, "usage: rugp-tools <command> [arguments...]\n\ncommands:\n");
    for (size_t i = 0; i < RUGP_COMMAND_COUNT; i++) rugp_io_printf(stream, "  %s\n", rugp_commands[i].name);
}

/* argv[0] is the program, argv[1] the subcommand. */
static int rugp_tools_dispatch(int argc, char **argv) {
    if (argc < 2) {
        rugp_tools_usage(RUGP_STDERR);
        return 2;
    }
    if (strcmp(argv[1], "-h") == 0 || strcmp(argv[1], "--help") == 0) {
        rugp_tools_usage(RUGP_STDOUT);
        return 0;
    }
    for (size_t i = 0; i < RUGP_COMMAND_COUNT; i++)
        if (strcmp(argv[1], rugp_commands[i].name) == 0) return rugp_commands[i].run(argc - 1, argv + 1);
    rugp_io_printf(RUGP_STDERR, "rugp-tools: unknown command '%s'\n", argv[1]);
    rugp_tools_usage(RUGP_STDERR);
    return 2;
}

#ifndef RUGP_NO_MAIN
#ifdef _WIN32
int wmain(int argc, wchar_t **wargv) {
    rugp_io_init();
    char **argv = (char **)rugp_xcalloc((size_t)argc + 1, sizeof(char *));
    for (int i = 0; i < argc; i++) argv[i] = rugp_win_narrow(wargv[i], wcslen(wargv[i]));
    int status = rugp_tools_dispatch(argc, argv);
    rugp_io_flush();
    for (int i = 0; i < argc; i++) free(argv[i]);
    free(argv);
    return status;
}
#else
int main(int argc, char **argv) {
    rugp_io_init();
    int status = rugp_tools_dispatch(argc, argv);
    rugp_io_flush();
    return status;
}
#endif
#endif
