/* Tests for export-crmt-layers (rUGP/tests/tools/images/test_export_crmt_layers.py).
 *
 * export_crmt_layers_cli.json holds both Python tests as CLI cases (layer PNGs,
 * manifest.json bytes, stdout report, create-only and SHA-256 refusals, see
 * "python_test") plus all five audited parent layouts, damaged CRmt records,
 * output paths that exist, are files or need parents, and the uncaught
 * ImageExtractError paths. Decoder-level CRmti cases are in test_decode_record.c.
 */

void rugp_test_export_crmt_layers(void) {
    rugp_test_cli_file("../images/export_crmt_layers_cli.json", rugp_cmd_export_crmt_layers);
}
