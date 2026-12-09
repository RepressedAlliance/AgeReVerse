/* Tests for build-crsa-display-increment (rUGP/tests/text/test_build_crsa_display_increment.py).
 *
 * build_crsa_display_increment_cli.json runs the command on synthetic CRsa
 * records: the Python test's payload (two commands sharing source slot 1 and
 * translation slot 3) and a richer payload (a U+0010-prefixed slot, a command
 * without indices, a cached command hidden in the pool), each stored in
 * source.rio with a base RUO that holds a protected unrelated route or the
 * routed record itself. The Python tests map to these cases:
 *   superseded manifest before inputs      superseded_without_inputs
 *   alias source / other translation kept  ok_python_test, ok_alias_second_command,
 *                                          ok_alias_both_commands (candidate RUO by SHA-256)
 *   binding and control changes rejected   order_zero, binding_display_slot_sha256_1,
 *                                          target_no_control
 *   cumulative build keeps routes/inputs   ok_python_test (base.ruo/source.rio hashes,
 *                                          report text), base_hash_changed
 * Further cases cover spec types (unit_size, source_raw_key, block_offset,
 * pool_base, entries, target_text), payload damage, spec-file errors and
 * argparse. Outputs come from running the current Python tool.
 */

void rugp_test_build_crsa_display_increment(void) {
    rugp_test_use_data(RUGP_TEST_DISPLAY_DATA, RUGP_TEST_DISPLAY_TMP);
    rugp_test_cli_file("build_crsa_display_increment_cli.json", rugp_cmd_build_crsa_display_increment);
    rugp_test_use_data(NULL, NULL);
}
