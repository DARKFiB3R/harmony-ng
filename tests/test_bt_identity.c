/* A host's advertised Bluetooth identity (bt_identity.c, bt_identity_fields.h): the fields a
 * device stores (btVendorId, btProductId, btName), their limits, and the per-address lookup that
 * follows devices.json across a save (a new file, same path) and falls back to the defaults. */
#define _GNU_SOURCE
#define TEST_DIR "/tmp/hng_bt_identity_test"
#define TEST_DEVICES TEST_DIR "/devices.json"
#include "../payload/source/bt_identity_fields.h"
#include "../payload/source/hub_btstack/bt_identity.c"

#include <fcntl.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

static int s_fail;
#define CHECK(cond, ...) do { if (!(cond)) { printf("[-] FAIL: " __VA_ARGS__); printf("\n"); s_fail = 1; } else { printf("  ok  " __VA_ARGS__); printf("\n"); } } while (0)

static void write_devices(const char *json) {
    static time_t s_tick;
    char tmp[256];
    snprintf(tmp, sizeof(tmp), "%s.tmp", TEST_DEVICES);
    FILE *f = fopen(tmp, "w");
    if (!f) return;
    fputs(json, f);
    fclose(f);
    rename(tmp, TEST_DEVICES); /* as config_store saves it: a new file */
    /* same inode and size can come back within one second: move the time forward so the cache
     * (inode, size, modification time) sees the save */
    struct timespec ts[2];
    ts[0].tv_sec = ts[1].tv_sec = s_tick ? ++s_tick : (s_tick = time(NULL) + 10);
    ts[0].tv_nsec = ts[1].tv_nsec = 0;
    utimensat(AT_FDCWD, TEST_DEVICES, ts, 0);
}

int main(void) {
    mkdir(TEST_DIR, 0755);
    unlink(TEST_DEVICES);

    /* field parsers: what device-save and the sanitizer accept */
    uint16_t v = 0;
    CHECK(hub_bt_identity_id_from_str("0x046D", &v) == 0 && v == 0x046D, "0x046D reads as 0x046D");
    CHECK(hub_bt_identity_id_from_str("0xffff", &v) == 0 && v == 0xffff, "0xffff is the top");
    CHECK(hub_bt_identity_id_from_str(" 0x000D ", &v) == 0 && v == 0x000D, "spaces around are ignored");
    CHECK(hub_bt_identity_id_from_str("13", &v) == 0 && v == 13, "decimal digits read as decimal");
    CHECK(hub_bt_identity_id_from_str("0x10000", &v) != 0, "0x10000 is refused");
    CHECK(hub_bt_identity_id_from_str("0x000Dz", &v) != 0, "a letter after hex digits is refused");
    CHECK(hub_bt_identity_id_from_str("", &v) != 0, "an empty string is not an id");
    CHECK(hub_bt_identity_id_from_str("-1", &v) != 0, "a negative id is refused");

    cJSON *n = cJSON_CreateNumber(0x046D);
    CHECK(hub_bt_identity_json_id(n, &v) == 1 && v == 0x046D, "a number is an id");
    cJSON_Delete(n);
    n = cJSON_CreateNumber(70000);
    CHECK(hub_bt_identity_json_id(n, &v) == -1, "a number above 65535 is refused");
    cJSON_Delete(n);
    n = cJSON_CreateNumber(1.5);
    CHECK(hub_bt_identity_json_id(n, &v) == -1, "a fraction is refused");
    cJSON_Delete(n);
    n = cJSON_CreateString("");
    CHECK(hub_bt_identity_json_id(n, &v) == 0, "an empty string removes the field");
    cJSON_Delete(n);
    n = cJSON_CreateNull();
    CHECK(hub_bt_identity_json_id(n, &v) == 0, "null removes the field");
    cJSON_Delete(n);
    n = cJSON_CreateBool(1);
    CHECK(hub_bt_identity_json_id(n, &v) == -1, "a boolean is refused");
    cJSON_Delete(n);

    char name[HUB_BT_IDENTITY_NAME_MAX];
    CHECK(hub_bt_identity_clean_name("  Harmony TV  ", name, sizeof(name)) == 0 && strcmp(name, "Harmony TV") == 0,
          "the name is trimmed");
    CHECK(hub_bt_identity_clean_name("TV", name, sizeof(name)) == 0, "a short name is kept");
    CHECK(hub_bt_identity_clean_name("   ", name, sizeof(name)) != 0, "spaces alone are refused");
    CHECK(hub_bt_identity_clean_name("a\nb", name, sizeof(name)) != 0, "a control character is refused");
    CHECK(hub_bt_identity_clean_name("a\x7f" "b", name, sizeof(name)) != 0, "DEL is refused");
    char max63[64];
    memset(max63, 'x', 63);
    max63[63] = '\0';
    CHECK(hub_bt_identity_clean_name(max63, name, sizeof(name)) == 0, "63 characters are accepted");
    char max64[65];
    memset(max64, 'x', 64);
    max64[64] = '\0';
    CHECK(hub_bt_identity_clean_name(max64, name, sizeof(name)) != 0, "64 characters are refused");
    CHECK(hub_bt_identity_clean_name("Caf\xc3\xa9", name, sizeof(name)) == 0 && strcmp(name, "Caf\xc3\xa9") == 0,
          "UTF-8 is kept as is");

    /* defaults */
    bt_identity_t def, got;
    bt_identity_defaults(&def);
    CHECK(def.vendor_id == 0x046D && def.product_id == 0xC52B && strcmp(def.name, "Harmony Keyboard") == 0,
          "defaults are Logitech 0x046D:0xC52B and Harmony Keyboard");

    /* per-host lookup */
    bt_identity_clear();
    bt_identity_load(TEST_DEVICES);
    bt_identity_t in, out;
    bt_identity_defaults(&in);
    CHECK(!bt_identity_for("AA:BB:CC:DD:EE:FF", &in, &out) && out.vendor_id == 0x046D,
          "a missing file leaves the defaults");

    write_devices("{\"devices\":["
                  "{\"id\":\"1\",\"name\":\"TV\",\"type\":\"BT\",\"bdaddr\":\"AA:BB:CC:DD:EE:01\","
                  "\"btVendorId\":13,\"btProductId\":\"0x1234\",\"btName\":\"  Harmony TV  \"},"
                  "{\"id\":\"2\",\"name\":\"Box\",\"type\":\"BT\",\"btHost\":\"aa:bb:cc:dd:ee:02\","
                  "\"btName\":\"Living Box\"},"
                  "{\"id\":\"3\",\"name\":\"Plain\",\"type\":\"BT\",\"bdaddr\":\"AA:BB:CC:DD:EE:03\"}]}");
    bt_identity_load(TEST_DEVICES);
    CHECK(bt_identity_for("AA:BB:CC:DD:EE:01", &in, &out) && out.vendor_id == 13 && out.product_id == 0x1234 &&
          strcmp(out.name, "Harmony TV") == 0, "the host's vendor, product and trimmed name are served");
    CHECK(bt_identity_for("AA:BB:CC:DD:EE:02", &in, &out) && out.vendor_id == 0x046D &&
          out.product_id == 0xC52B && strcmp(out.name, "Living Box") == 0,
          "btHost is found, lower case address matches, missing ids stay the caller's");
    bt_identity_defaults(&in);
    in.vendor_id = 0x1234;
    snprintf(in.name, sizeof(in.name), "Pairing Name");
    CHECK(bt_identity_for("AA:BB:CC:DD:EE:02", &in, &out) && out.vendor_id == 0x1234 &&
          strcmp(out.name, "Living Box") == 0, "an id the host does not store keeps the caller's value");
    CHECK(bt_identity_for("AA:BB:CC:DD:EE:03", &in, &out) && out.vendor_id == 0x1234 &&
          strcmp(out.name, "Pairing Name") == 0, "a host with no fields keeps every caller value");
    CHECK(!bt_identity_for("AA:BB:CC:DD:EE:04", &in, &out) && out.vendor_id == 0x1234,
          "an unknown host keeps the caller's values");

    /* an invalid value in the file is ignored (the sanitizer would have dropped it) */
    write_devices("{\"devices\":[{\"id\":\"1\",\"name\":\"TV\",\"type\":\"BT\",\"bdaddr\":\"AA:BB:CC:DD:EE:01\","
                  "\"btVendorId\":\"0x10000\",\"btProductId\":70000,\"btName\":\"a\\nb\"}]}");
    bt_identity_defaults(&in);
    CHECK(bt_identity_for("AA:BB:CC:DD:EE:01", &in, &out) && out.vendor_id == 0x046D &&
          out.product_id == 0xC52B && strcmp(out.name, "Harmony Keyboard") == 0,
          "invalid fields leave the defaults");

    /* a save replaces the file: the next lookup sees the new values without a new load call */
    write_devices("{\"devices\":[{\"id\":\"1\",\"name\":\"TV\",\"type\":\"BT\",\"bdaddr\":\"AA:BB:CC:DD:EE:01\","
                  "\"btVendorId\":\"0x000D\",\"btProductId\":\"0x5678\",\"btName\":\"Other TV\"}]}");
    bt_identity_defaults(&in);
    CHECK(bt_identity_for("AA:BB:CC:DD:EE:01", &in, &out) && out.vendor_id == 0x000D &&
          out.product_id == 0x5678 && strcmp(out.name, "Other TV") == 0,
          "a saved devices.json is read again");

    /* per-host tap hold duration (btKeyHoldMs, 10..1000 ms, default 40 ms) */
    uint16_t hold = 0;
    n = cJSON_CreateNumber(10);
    CHECK(hub_bt_key_hold_json(n, &hold) == 1 && hold == 10, "btKeyHoldMs 10 accepted");
    cJSON_Delete(n);
    n = cJSON_CreateNumber(1000);
    CHECK(hub_bt_key_hold_json(n, &hold) == 1 && hold == 1000, "btKeyHoldMs 1000 accepted");
    cJSON_Delete(n);
    n = cJSON_CreateString(" 120 ");
    CHECK(hub_bt_key_hold_json(n, &hold) == 1 && hold == 120, "btKeyHoldMs numeric string accepted");
    cJSON_Delete(n);
    n = cJSON_CreateNumber(9);
    CHECK(hub_bt_key_hold_json(n, &hold) == -1, "btKeyHoldMs 9 refused");
    cJSON_Delete(n);
    n = cJSON_CreateNumber(1001);
    CHECK(hub_bt_key_hold_json(n, &hold) == -1, "btKeyHoldMs 1001 refused");
    cJSON_Delete(n);
    n = cJSON_CreateNumber(40.5);
    CHECK(hub_bt_key_hold_json(n, &hold) == -1, "btKeyHoldMs fraction refused");
    cJSON_Delete(n);
    n = cJSON_CreateBool(1);
    CHECK(hub_bt_key_hold_json(n, &hold) == -1, "btKeyHoldMs boolean refused");
    cJSON_Delete(n);
    n = cJSON_CreateString("abc");
    CHECK(hub_bt_key_hold_json(n, &hold) == -1, "btKeyHoldMs non-numeric string refused");
    cJSON_Delete(n);
    n = cJSON_CreateString("");
    CHECK(hub_bt_key_hold_json(n, &hold) == 0, "btKeyHoldMs empty string removes field");
    cJSON_Delete(n);
    n = cJSON_CreateNull();
    CHECK(hub_bt_key_hold_json(n, &hold) == 0, "btKeyHoldMs null removes field");
    cJSON_Delete(n);
    CHECK(hub_bt_key_hold_json(NULL, &hold) == 0, "btKeyHoldMs absent uses default");

    write_devices("{\"devices\":["
                  "{\"id\":\"1\",\"name\":\"TV\",\"type\":\"BT\",\"bdaddr\":\"AA:BB:CC:DD:EE:01\",\"btKeyHoldMs\":120},"
                  "{\"id\":\"2\",\"name\":\"Box\",\"type\":\"BT\",\"bdaddr\":\"AA:BB:CC:DD:EE:02\"},"
                  "{\"id\":\"3\",\"name\":\"Bad\",\"type\":\"BT\",\"bdaddr\":\"AA:BB:CC:DD:EE:03\",\"btKeyHoldMs\":5000}]}");
    bt_identity_load(TEST_DEVICES);
    CHECK(bt_identity_key_hold_ms("AA:BB:CC:DD:EE:01") == 120, "per-host btKeyHoldMs returned");
    CHECK(bt_identity_key_hold_ms("aa:bb:cc:dd:ee:01") == 120, "lower-case address matches btKeyHoldMs");
    CHECK(bt_identity_key_hold_ms("AA:BB:CC:DD:EE:02") == HUB_BT_KEY_HOLD_MS_DEFAULT, "unset btKeyHoldMs defaults to 40");
    CHECK(bt_identity_key_hold_ms("AA:BB:CC:DD:EE:03") == HUB_BT_KEY_HOLD_MS_DEFAULT, "invalid btKeyHoldMs defaults to 40");
    CHECK(bt_identity_key_hold_ms("AA:BB:CC:DD:EE:99") == HUB_BT_KEY_HOLD_MS_DEFAULT, "unknown host defaults to 40");

    /* reload after file update without bt_identity_load() */
    write_devices("{\"devices\":["
                  "{\"id\":\"1\",\"name\":\"TV\",\"type\":\"BT\",\"bdaddr\":\"AA:BB:CC:DD:EE:01\",\"btKeyHoldMs\":85}]}");
    CHECK(bt_identity_key_hold_ms("AA:BB:CC:DD:EE:01") == 85, "re-read devices.json updates btKeyHoldMs");

    /* btKeepBond parser and per-host lookup */
    bool kb = false;
    n = cJSON_CreateBool(1);
    CHECK(hub_bt_keep_bond_json(n, &kb) == 1 && kb, "btKeepBond true accepted");
    cJSON_Delete(n);
    n = cJSON_CreateBool(0);
    CHECK(hub_bt_keep_bond_json(n, &kb) == 1 && !kb, "btKeepBond false accepted");
    cJSON_Delete(n);
    n = cJSON_CreateNumber(1);
    CHECK(hub_bt_keep_bond_json(n, &kb) == 1 && kb, "btKeepBond 1 accepted");
    cJSON_Delete(n);
    n = cJSON_CreateNumber(0);
    CHECK(hub_bt_keep_bond_json(n, &kb) == 1 && !kb, "btKeepBond 0 accepted");
    cJSON_Delete(n);
    n = cJSON_CreateNumber(2);
    CHECK(hub_bt_keep_bond_json(n, &kb) == -1, "btKeepBond 2 refused");
    cJSON_Delete(n);
    n = cJSON_CreateString("true");
    CHECK(hub_bt_keep_bond_json(n, &kb) == 1 && kb, "btKeepBond \"true\" accepted");
    cJSON_Delete(n);
    n = cJSON_CreateString("false");
    CHECK(hub_bt_keep_bond_json(n, &kb) == 1 && !kb, "btKeepBond \"false\" accepted");
    cJSON_Delete(n);
    n = cJSON_CreateString("maybe");
    CHECK(hub_bt_keep_bond_json(n, &kb) == -1, "btKeepBond \"maybe\" refused");
    cJSON_Delete(n);
    n = cJSON_CreateString("");
    CHECK(hub_bt_keep_bond_json(n, &kb) == 0, "btKeepBond \"\" removes field");
    cJSON_Delete(n);
    n = cJSON_CreateNull();
    CHECK(hub_bt_keep_bond_json(n, &kb) == 0, "btKeepBond null removes field");
    cJSON_Delete(n);
    CHECK(hub_bt_keep_bond_json(NULL, &kb) == 0, "btKeepBond absent uses default false");

    write_devices("{\"devices\":["
                  "{\"id\":\"1\",\"name\":\"HostA\",\"type\":\"BT\",\"bdaddr\":\"AA:BB:CC:DD:EE:01\",\"btKeepBond\":true},"
                  "{\"id\":\"2\",\"name\":\"HostB\",\"type\":\"BT\",\"bdaddr\":\"AA:BB:CC:DD:EE:02\"},"
                  "{\"id\":\"3\",\"name\":\"HostC\",\"type\":\"BT\",\"bdaddr\":\"AA:BB:CC:DD:EE:03\",\"btKeepBond\":\"bad\"}]}");
    bt_identity_load(TEST_DEVICES);
    CHECK(bt_identity_keep_bond("AA:BB:CC:DD:EE:01"), "per-host btKeepBond true returned");
    CHECK(bt_identity_keep_bond("aa:bb:cc:dd:ee:01"), "lower-case address matches btKeepBond");
    CHECK(!bt_identity_keep_bond("AA:BB:CC:DD:EE:02"), "unset btKeepBond defaults to false");
    CHECK(!bt_identity_keep_bond("AA:BB:CC:DD:EE:03"), "invalid btKeepBond defaults to false");
    CHECK(!bt_identity_keep_bond("AA:BB:CC:DD:EE:99"), "unknown host defaults to false");

    unlink(TEST_DEVICES);
    if (s_fail) {
        printf("bt identity checks failed\n");
        return 1;
    }
    printf("all bt identity checks passed\n");
    return 0;
}
