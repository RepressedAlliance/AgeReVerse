/* Tests for build-crsa-native-increment (rUGP/tests/text/test_build_crsa_native_increment.py).
 *
 * build_crsa_native_increment_cli.json runs the command on the Python test's
 * layout: sample.rio with the edit fixture's CRsa record at two offsets, and
 * base.ruo holding a protected image route plus the second record. Cases cover
 * the five Python tests (output and report, the inherited route kept, hash and
 * duplicate checks, the logical extent check, existing outputs) and further
 * spec, argument and edit errors; candidate RUOs are compared by SHA-256 and
 * reports byte for byte.
 */

void rugp_test_build_crsa_native_increment(void) {
    rugp_test_use_data(RUGP_TEST_WRITEBACK_DATA, RUGP_TEST_WRITEBACK_TMP);
    rugp_test_cli_file("build_crsa_native_increment_cli.json", rugp_cmd_build_crsa_native_increment);
    rugp_test_use_data(NULL, NULL);
}
