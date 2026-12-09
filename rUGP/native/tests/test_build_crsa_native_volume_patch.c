/* Tests for build-crsa-native-volume-patch (rUGP/tests/text/test_build_crsa_native_volume_patch.py).
 *
 * build_crsa_native_volume_patch_cli.json stages patched copies of synthetic
 * volumes (one.rio with two records, two.rio with one, unused.rio untouched).
 * Cases cover the four Python tests (staged volumes and report, extent-changing
 * edits, inherited-RUO specs, existing output directories) and further spec,
 * location, overlap and argument errors; staged volumes are compared by SHA-256
 * and the stage report byte for byte.
 */

void rugp_test_build_crsa_native_volume_patch(void) {
    rugp_test_use_data(RUGP_TEST_WRITEBACK_DATA, RUGP_TEST_WRITEBACK_TMP);
    rugp_test_cli_file("build_crsa_native_volume_patch_cli.json", rugp_cmd_build_crsa_native_volume_patch);
    rugp_test_use_data(NULL, NULL);
}
