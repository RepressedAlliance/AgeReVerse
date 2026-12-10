/* Tests for extract-crsa-text (rUGP/tests/text/test_extract_crsa_text.py).
 *
 * Every Python test drives run() or main(); each step is a CLI case in
 * extract_crsa_text_cli.json (see "python_test"), checked byte for byte
 * against Python's report, error text and written CSV files. The
 * crsa_text_payload_* cases wrap every payload that
 * rUGP/tests/formats/rio/test_crsa_text.py passes to extract_text_slots in a
 * CRsa record, so the text-slot extractor port is compared on all of them.
 */

void rugp_test_extract_crsa_text(void) {
    rugp_test_cli_file("extract_crsa_text_cli.json", rugp_cmd_extract_crsa_text);
}
