/* Host-side BM83 Transparent UART tests. No hardware or USB port needed. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "bt/bt_bm83.h"
#include "config.h"

static BT_t bt;
static uint8_t input;
static uint8_t sent[32];
static size_t sentSize;
static unsigned sends, disconnects;

void BM83SendCommand(BT_t *module, uint8_t *cmd, size_t size)
{
    assert(module == &bt && size <= sizeof(sent));
    memcpy(sent, cmd, size);
    sentSize = size;
    sends++;
}

void BM83CommandDisconnect(BT_t *module, uint8_t flags)
{
    assert(module == &bt && module->bleState == BM83_BLE_OFF && flags == 0x20);
    disconnects++;
}

void ConfigGetFirmwareVersionString(char *version) { strcpy(version, "1.4.43"); }
uint8_t ConfigGetUIMode(void) { return CONFIG_UI_MID; }
uint8_t ConfigGetSetting(uint8_t setting)
{
    assert(setting == CONFIG_SETTING_DSP_INPUT_SRC);
    return input;
}

static void status(uint8_t state, uint8_t services)
{
    uint8_t data[] = {0, state, services};
    BM83ProcessBLEEvent(&bt, 0x32, data, sizeof(data));
}

static void check(const uint8_t *data, size_t n, const char *expected)
{
    unsigned before = sends;
    BM83ProcessBLEEvent(&bt, 0x22, data, n);
    if (!expected) {
        assert(sends == before);
        return;
    }
    size_t len = strlen(expected);
    assert(sends == before + 1 && len <= 20 && sentSize == len + 7);
    uint8_t header[] = {0x12, data[0], 0, 0, len, 0, len};
    assert(memcmp(sent, header, sizeof(header)) == 0);
    assert(memcmp(sent + sizeof(header), expected, len) == 0);
}

static void command(const char *text, const char *expected)
{
    size_t n = strlen(text);
    uint8_t data[24] = {4, 0, 0, n, 0, n};
    assert(n <= sizeof(data) - 6);
    memcpy(data + 6, text, n);
    check(data, n + 6, expected);
}

int main(void)
{
    BM83SetBLEEnabled(&bt, 1); // BC127
    assert(!sends && !bt.bleState);
    bt.type = BT_BTM_TYPE_BM83;
    status(3, 1);
    command("e39", NULL);
    BM83SetBLEEnabled(&bt, 1);
    assert(sends == 1 && sentSize == 3 && memcmp(sent, "\x29\x01\x01", 3) == 0);
    uint8_t rejected[] = {0x29, 1};
    BM83ProcessBLEEvent(&bt, 0, rejected, sizeof(rejected));
    assert(!bt.bleState);
    BM83SetBLEEnabled(&bt, 1);
    uint8_t failed[] = {1, 0x0c};
    BM83ProcessBLEEvent(&bt, 0x32, failed, sizeof(failed));
    assert(!bt.bleState);
    BM83SetBLEEnabled(&bt, 1);
    uint8_t success[] = {1, 0};
    BM83ProcessBLEEvent(&bt, 0x32, success, sizeof(success));
    assert(bt.bleState == BM83_BLE_ADVERTISING);
    command("e39", NULL);
    status(3, 0);
    command("e39", NULL);
    status(3, 2); // ANCS alone
    command("e39", NULL);
    status(3, 1);
    // Data bytes from a captured BM83 event. Framing and ACK are handled upstream.
    uint8_t sample[] = {4, 0, 0, 3, 0, 3, 0x65, 0x33, 0x39};
    check(sample, sizeof(sample), "Hallo E39");
    status(3, 3);
    command("E39", "Hallo E39");
    command("VERSION", "1.4.43 E39 CLI5");
    command("MENU", NULL);
    command("BT BLE MBA ON", NULL);
    command("BT BLE MBA CONNECT", NULL);
    command("AUDIO SYNC", NULL);
    command("AUDIO SYNC OK", NULL);
    command("BT VOICE TEST", NULL);
    command("BT VOICE DIRECT", NULL);
    command("BT TONE TEST", NULL);
    command("BT VERSION", NULL);
    command("GET AUDIO", NULL);
    command("GET KEY", NULL);
    command("GET UI", "UI 3");
    command("GET DSP", "DSP Default");
    input = CONFIG_SETTING_DSP_INPUT_SPDIF;
    command("GET DSP", "DSP Digital");
    input = CONFIG_SETTING_DSP_INPUT_ANALOG;
    command("GET DSP", "DSP Analog");

    for (unsigned i = 0; i < 256; i++) {
        sample[0] = i;
        check(sample, sizeof(sample), i >= 4 && i <= 7 ? "Hallo E39" : NULL);
    }
    sample[0] = 4;
    for (size_t i = 0; i < sizeof(sample); i++) {
        check(sample, i, NULL);
    }
    for (size_t i = 1; i < sizeof(sample); i++) {
        sample[i] ^= 1;
        check(sample, sizeof(sample), NULL);
        sample[i] ^= 1;
    }
    command("e39\r", NULL);
    command("E39\n", NULL);
    command("REBOOT", NULL);
    command("BOOTLOADER", NULL);
    command("RESTORE", NULL);
    command("BT BLE OFF", NULL);
    command("SET TEL OFF", NULL);
    status(3, 0);
    command("E39", NULL);
    unsigned before = sends;
    status(0, 0);
    status(0, 0);
    assert(sends == before + 1 && sentSize == 3 && memcmp(sent, "\x29\x01\x01", 3) == 0);
    status(3, 1);
    command("e39", "Hallo E39");
    BM83SetBLEEnabled(&bt, 0);
    assert(disconnects == 1 && sentSize == 3 && memcmp(sent, "\x29\x01\x00", 3) == 0);
    before = sends;
    status(3, 1); // Late reports cannot reopen a closed session.
    status(0, 0);
    BM83SetBLEEnabled(&bt, 0);
    command("e39", NULL);
    assert(!bt.bleState && sends == before && disconnects == 1);
    puts("BM83 BLE tests passed");
    return 0;
}
