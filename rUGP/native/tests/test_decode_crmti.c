/* Tests for decode-crmti and the standalone CRmti decoder.
 *
 * decode_crmti_cli.json holds the CLI cases of rUGP/tests/tools/images/test_decode_crmti.py
 * (build_outputs checks are covered by the report printed on stdout) plus the
 * frame mutations of test_crmti_record.py run through the CLI.
 * image_decode_unit.json "decode" entries with codec "standalone" are
 * decode_standalone_crmti results (dimensions, RGBA SHA-256, decode stats) or
 * error texts for every record of test_crmti_record.py, and "bit_reader" holds
 * CrmtiBitWriter output that CrmtiBitReader.signed() reads back
 * (test_crmti_codec.py test_short_signed_127, both bit orders).
 * Not ported: parse_standalone_header's separate header-window API and
 * StandaloneCrmtiFrame.to_bytes/as_level (the C port has no frame object;
 * the same extent rules are checked through the full-record cases).
 */

static void rugp_test_standalone_unit(const rugp_json *cases) {
    for (size_t i = 0; i < cases->u.array.len; i++) {
        const rugp_json *c = cases->u.array.items[i];
        if (strcmp(rugp_test_str(c, "codec"), "standalone") != 0) continue;
        rugp_sb record;
        rugp_sb_init(&record);
        rugp_test_hex(rugp_test_str(c, "hex"), &record);
        rugp_crmti_level level;
        rugp_crmti_result result;
        memset(&result, 0, sizeof result);
        rugp_err err = RUGP_ERR_INIT;
        int status = rugp_crmti_standalone_level((const uint8_t *)record.data, record.len, &level, &err);
        if (status == 0) status = rugp_crmti_decode_level(&level, &result, &err);
        rugp_json *stats = status == 0 ? rugp_crmti_stats_json(&result.stats) : NULL;
        rugp_test_decode_result(c, status, &err, status == 0 ? level.width : 0, status == 0 ? level.height : 0,
                                result.rgba, result.rgba_len, stats);
        rugp_json_free(stats);
        rugp_crmti_result_free(&result);
        rugp_err_clear(&err);
        rugp_sb_free(&record);
    }
}

static void rugp_test_crmti_bit_reader(const rugp_json *cases) {
    for (size_t i = 0; i < cases->u.array.len; i++) {
        const rugp_json *c = cases->u.array.items[i];
        rugp_sb payload;
        rugp_sb_init(&payload);
        rugp_test_hex(rugp_test_str(c, "hex"), &payload);
        rugp_crmti_bits bits = {(const uint8_t *)payload.data, (uint64_t)payload.len * 8u, 0,
                                rugp_json_truthy(rugp_json_get(c, "lsb_first"))};
        int64_t value = 0;
        rugp_err err = RUGP_ERR_INIT;
        int status = rugp_crmti_signed(&bits, 0, &value, &err);
        RUGP_CHECK(status == 0 && value == rugp_test_int(c, "read"), "bit reader case %llu read %lld",
                   (unsigned long long)i, (long long)value);
        rugp_err_clear(&err);
        rugp_sb_free(&payload);
    }
}

void rugp_test_decode_crmti(void) {
    rugp_test_cli_file("../images/decode_crmti_cli.json", rugp_cmd_decode_crmti);
    rugp_json *doc = rugp_test_load("../images/image_decode_unit.json");
    if (!doc) return;
    rugp_test_standalone_unit(rugp_json_get(doc, "decode"));
    rugp_test_crmti_bit_reader(rugp_json_get(doc, "bit_reader"));
    rugp_json_free(doc);
}
