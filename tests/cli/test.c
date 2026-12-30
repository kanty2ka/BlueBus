/* Simulate the two serial ports and feed actual framed BM83 and I-Bus data. */
#define DEFINE_TEST_REGISTERS
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "ui/cli.h"
#include "handler/handler_bt.h"
#include "lib/bt.h"
#include "lib/bt/bt_bm83.h"
#include "lib/bt/bt_bc127.h"
#include "lib/eeprom.h"
#include "lib/event.h"
#include "lib/log.h"
#include "lib/sfr_setters.h"

extern volatile uint32_t TimerCurrentMillis;
static UART_t usb;
static BT_t bt;
static IBus_t ibus;
static char output[8192];
static uint8_t last[64], settings[2048];
static unsigned eepromWrites, writes, acks, lastSize, syncs;
static unsigned stopAdvertising, disconnectBLE, voiceCommands;
static unsigned tones, directPrompts;
static uint8_t lastEventAck;

uint8_t EEPROMReadByte(uint32_t addr) { assert(addr < sizeof(settings)); return settings[addr]; }
void EEPROMWriteByte(uint32_t addr, uint8_t value) { assert(addr < sizeof(settings)); settings[addr] = value; eepromWrites++; }
int8_t I2CPoll(uint8_t addr) { assert(0); }
int8_t I2CWrite(uint8_t addr, uint8_t reg, uint8_t value) { assert(addr < sizeof(settings)); settings[addr] = value; eepromWrites++; }
int8_t I2CRead(uint8_t addr, uint8_t reg, uint8_t *value) { assert(0); }
void TrapWait(void) { assert(0); }
void SetTIMERIF(unsigned a, unsigned b) {}
void UARTReportErrors(UART_t *uart) {}
void UARTRXQueueReset(UART_t *uart) { CharQueueReset(&uart->rxQueue); }
UART_t *UARTGetModuleHandler(uint8_t id) { return &usb; }
void UARTSendChar(UART_t *uart, uint8_t ch) { assert(uart == &usb); }

void UARTSendString(UART_t *uart, char *text)
{
    assert(uart == &usb && strlen(output) + strlen(text) < sizeof(output));
    strcat(output, text);
}

void UARTSendData(UART_t *uart, uint8_t *frame, uint16_t length)
{
    assert(uart == &bt.uart && length <= sizeof(last));
    if (bt.type == BT_BTM_TYPE_BM83) {
        uint8_t sum = 0;
        for (size_t i = 1; i < length; i++) sum += frame[i];
        assert(!sum && frame[0] == 0xAA && frame[1] == 0 && frame[2] + 4 == length);
        if (frame[3] == BM83_CMD_EVENT_ACK) {
            assert(length == 6);
            lastEventAck = frame[4];
            acks++;
            return;
        }
        if (frame[3] == 0x33) {
            assert(length == 7 && !memcmp(frame, "\xAA\x00\x03\x33\x01\x07\xC2", 7));
            voiceCommands++;
        }
        if (frame[3] == 0x13 && frame[4] == 0x02) {
            assert(length == 7);
            if (frame[5] == 0x03) {
                assert(!memcmp(frame, "\xAA\x00\x03\x13\x02\x03\xE5", 7));
                tones++;
            } else {
                assert(!memcmp(frame, "\xAA\x00\x03\x13\x02\x85\x63", 7));
                directPrompts++;
            }
        }
        if (frame[3] == 0x29 && length == 7 && frame[4] == 1 && frame[5] == 0) {
            stopAdvertising++;
        }
        if (frame[3] == 0x18) {
            assert(length == 6 && frame[4] == 0x20);
            disconnectBLE++;
        }
    }
    memcpy(last, frame, length);
    lastSize = length;
    writes++;
}

static void command(const char *text)
{
    output[0] = 0;
    while (*text) CharQueueAdd(&usb.rxQueue, *text++);
    CharQueueAdd(&usb.rxQueue, '\r');
    CLIProcess();
}

static void expect(const char *text)
{
    if (!strstr(output, text)) {
        fprintf(stderr, "Expected [%s] in [%s]\n", text, output);
        abort();
    }
}

static void injectBT(const uint8_t *payload, size_t length, int corrupt)
{
    uint8_t sum = length;
    unsigned before = acks;
    CharQueueAdd(&bt.uart.rxQueue, 0xAA);
    CharQueueAdd(&bt.uart.rxQueue, 0);
    CharQueueAdd(&bt.uart.rxQueue, length);
    for (size_t i = 0; i < length; i++) {
        CharQueueAdd(&bt.uart.rxQueue, payload[i]);
        sum += payload[i];
    }
    CharQueueAdd(&bt.uart.rxQueue, corrupt - sum);
    BTProcess(&bt);
    assert(acks == before + (!corrupt && payload[0] != BM83_EVT_COMMAND_ACK));
}
#define reply(...) injectBT((uint8_t[]){__VA_ARGS__}, sizeof((uint8_t[]){__VA_ARGS__}), 0)

static void injectBus(const uint8_t *data, size_t length)
{
    uint8_t checksum = 0;
    for (size_t i = 0; i < length; i++) {
        checksum ^= data[i];
        CharQueueAdd(&ibus.uart.rxQueue, data[i]);
        IBusProcess(&ibus);
    }
    CharQueueAdd(&ibus.uart.rxQueue, checksum);
    IBusProcess(&ibus);
}
#define bus(...) injectBus((uint8_t[]){__VA_ARGS__}, sizeof((uint8_t[]){__VA_ARGS__}))

static void query(unsigned count, uint8_t opcode, uint8_t arg)
{
    assert(writes == count && lastSize == 6 && last[3] == opcode && last[4] == arg);
}

static void versions(void)
{
    command("vErSioN");
    expect("BlueBus Firmware: 1.4.43");
    expect("Build: E39 CLI5 VOICE2");
    assert(!writes);
    command("bt  VerSion");
    query(1, 8, 1);
    command("BT VERSION DSP");
    expect("busy");
    assert(!strstr(output, "OK"));
    reply(0, 8, 0); // ACK alone is not data
    reply(0, 0x29, 1);
    reply(0x18, 0, 2, 0x10); // another field
    injectBT((uint8_t[]){0x18, 1, 9, 9}, 4, 1);
    query(1, 8, 1);
    reply(0x18, 1, 1, 3);
    query(2, 8, 3);
    reply(0x18, 3, 1, 3, 5, 6);
    query(3, 8, 4);
    reply(0x18, 4, 1, 4, 4, 0x12);
    query(4, 8, 0);
    reply(0x18, 0, 2, 0x10);
    query(5, 0x32, 0);
    reply(0x38, 0,1,2,3,4,5,6,7,8,9,10,11,12,13, 1,2,3,4,5,6,7);
    query(6, 8, 5);
    reply(0x18, 5, 'S', 'P', 'P');
    expect("FW: 01.03");
    expect("DETAIL: 01.03.0506");
    expect("DSP: 01.04.0412");
    expect("UART: 02.10");
    expect("IC: 000102030405060708090A0B0C0D ROM=01.02 segment=03 table=04.05 DSP=06.07");
    expect("PROJECT: SPP");
    assert(writes == 6);
    command("BT VERSION PROJECT");
    reply(0x18, 5, 0x1B, 0x0D, 0);
    expect("PROJECT: 1B 0D 00");
    assert(!strchr(output, 0x1B));
}

// MSPK2 1.3, PBAP target: the project reply has no type byte.
static void versions206(void)
{
    unsigned before = writes;
    command("BT VERSION");
    reply(0, 8, 0);
    reply(0x18, 1, 1, 3);
    reply(0, 8, 0);
    reply(0x18, 3, 1, 3, 0, 8);
    reply(0, 8, 0);
    reply(0x18, 4, 1, 4, 0, 6);
    reply(0, 8, 0);
    reply(0x18, 0, 2, 6);
    query(before + 5, 0x32, 0);
    reply(0, 0x32, 0);
    // Both the padded ID and the eight trailing bytes are bounded fields.
    reply(0x38, 'B','M','8','3','_','M','S','P','K','2','0',0,0,0, 0,1,3,0,1,0,0,1);
    query(before + 6, 8, 5);
    reply(0, 8, 0);
    reply(0x18, 1, 1, 3); // stale FW reply
    reply(0x18, 0x1B, 'B', 'A');
    assert(!strstr(output, "PROJECT:"));
    reply(0x18, 0x50, 0x42, 0x41);
    TimerCurrentMillis += 1300;
    CLIProcess();
    expect("FW: 01.03");
    expect("DETAIL: 01.03.0008");
    expect("DSP: 01.04.0006");
    expect("UART: 02.06");
    expect("IC: BM83_MSPK20");
    expect("PROJECT: PBA");
    assert(!strstr(output, "timeout") && !strstr(output, "unexpected length"));
    command("BT VERSION IC");
    reply(0x38, 0x1B,1,2,3,4,5,6,7,8,9,10,11,12,13, 14,15,16,17,18,19,20,21);
    expect("IC: 1B0102030405060708090A0B0C0D");
    assert(!strchr(output, 0x1B));
    command("BT VERSION PROJECT");
    reply(0x18, 'G','F','P');
    expect("PROJECT: GFP");
    command("BT VERSION FW");
    reply(0x18, 'P','B','A');
    assert(!strstr(output, "PBA"));
    reply(0x18, 1, 1, 3);
    expect("FW: 01.03");
}

static void failures(void)
{
    unsigned before = writes;
    TimerCurrentMillis = UINT32_MAX - 100;
    command("BT VERSION ALL");
    reply(0, 8, 2);
    expect("FW: rejected");
    expect("unknown command");
    query(before + 2, 8, 3);
    TimerCurrentMillis += 1199;
    CLIProcess();
    assert(!strstr(output, "timeout"));
    TimerCurrentMillis++;
    CLIProcess();
    expect("DETAIL: timeout");
    query(before + 3, 8, 4);
    reply(0x18, 3, 9, 9, 9, 9); // late
    query(before + 3, 8, 4);
    reply(0x18, 4, 1);
    expect("DSP: unexpected length");
    reply(0x18);
    expect("UART: unexpected length");
    reply(0x38, 1,2,3);
    expect("IC: unexpected length");
    reply(0, 8, 1);
    expect("PROJECT: rejected");
    command("BT VERSION DETAIL");
    query(before + 7, 8, 3);
    reply(0x18, 3, 1, 3, 4, 6);
    expect("DETAIL: 01.03.0406");
    assert(writes == before + 7);
    command("BT VERSION DSP");
    reply(0x18, 0xFF, 0xFF, 0xFF);
    expect("DSP: unavailable");
}

static void unexpectedBoot(void *ctx, uint8_t *data) { assert(0); }

static void checkLE(const uint8_t *bytes, size_t count)
{
    assert(lastSize == count + 5 && last[3] == 0x29);
    assert(!memcmp(last + 4, bytes, count));
}
#define le(...) checkLE((uint8_t[]){__VA_ARGS__}, sizeof((uint8_t[]){__VA_ARGS__}))

static void mbaReadyToStart(int connect)
{
    command(connect ? "bt ble mba connect" : "bt ble mba on");
    le(0);
    unsigned before = writes;
    reply(0, 0x08, 0); // unrelated ACK
    reply(0x32, 0, 0, 0); // old status before the ACK
    assert(writes == before);
    reply(0, 0x29, 0);
    reply(0x32, 0, 0, 0);
    le(4, connect ? 0 : 2);
    reply(0, 0x29, 0);
    le(6,0,8,9, 'B','l','u','e','B','u','s');
    reply(0, 0x29, 0);
    le(5,0, 2,1,0x1A, 20,0x16,0xDA,0xFE, 0x10,2,0,0,
       0,0,0,0,0,0, 0,0,0,0,0,0, 0);
    assert(writes == before + 3);
}

static void mbaActive(void)
{
    mbaReadyToStart(0);
    reply(0, 0x29, 0);
    le(1,1);
    reply(0, 0x29, 0);
    reply(0x32, 1, 0);
    assert(!strstr(output, "MBA: ON"));
    TimerCurrentMillis += 300;
    CLIProcess();
    le(0);
    reply(0, 0x29, 0);
    reply(0x32, 0, 1, 0);
    expect("MBA: ON - Advertising");
    assert(bt.bleState == BM83_BLE_MBA);
}

static void mbaRestoreName(void)
{
    le(6,0,13,9, 'B','L','E','_','B','M','8','3','S','D','K',0);
    reply(0, 0x29, 0);
    le(4,0);
    reply(0, 0x29, 0);
    expect("MBA: OFF");
    assert(bt.bleState == BM83_BLE_OFF);
}

static void mbaClear(void)
{
    le(5,0, 2,1,0x1A);
    reply(0, 0x29, 0);
    mbaRestoreName();
}

static void mbaFinishStop(void)
{
    le(1,0);
    reply(0, 0x29, 0);
    reply(0x32, 0, 0, 0);
    TimerCurrentMillis += 300;
    CLIProcess();
    le(0);
    reply(0, 0x29, 0);
    reply(0x32, 0, 0, 0);
    mbaClear();
}

static void mba(void)
{
    unsigned before = writes;
    command("BT BLE MBA");
    command("BT BLE MBA BAD");
    command("BT BLE MBA ON EXTRA");
    command("BT BLE MBA STAT");
    expect("MBA: OFF");
    assert(writes == before);
    command("BT BLE STAT");
    command("BT BLE MBA ON");
    expect("MBA needs idle BLE");
    reply(0, 0x29, 0);
    reply(0x32, 0, 0, 0);
    command("BT BLE MBA ON");
    reply(0, 0x29, 0);
    reply(0x32, 0, 3, 1);
    expect("requires standby");
    assert(writes == before + 2 && bt.bleState == 0);

    TimerCurrentMillis = UINT32_MAX - 100;
    mbaActive();
    before = writes;
    command("BT BLE ADVR");
    command("BT BLE CONN");
    expect("Stop MBA first");
    reply(0x22, 4,0,0,3,0,3, 'e','3','9'); // no transparent UART bridge
    assert(writes == before);
    command("BT BLE STAT");
    le(0);
    reply(0, 0x29, 0);
    reply(0x32, 0, 1, 0);
    expect("FEDA scan only");
    command("BT BLE MBA OFF");
    mbaFinishStop();
    command("BT BLE CONN");
    le(1,1);
    reply(0x32, 1, 0);
    command("BT BLE MBA ON");
    expect("MBA needs idle BLE");
    assert(bt.bleState == BM83_BLE_ADVERTISING);
    command("BT BLE OFF");
    reply(0, 0x29, 0);
    reply(0x32, 0, 0, 0);

    // Ignition / MID cancellation while FEDA is in flight must not start radio.
    mbaReadyToStart(0);
    BM83SetBLEEnabled(&bt, 0);
    reply(0, 0x29, 0);
    mbaClear();
    mbaActive();
    BM83SetBLEEnabled(&bt, 0);
    CLIProcess();
    mbaFinishStop();

    command("BT BLE MBA ON");
    reply(0, 0x29, 0);
    reply(0x32, 0, 0, 0);
    reply(0, 0x29, 1);
    expect("scan type rejected");
    assert(bt.bleState == BM83_BLE_OFF);
    mbaReadyToStart(0);
    reply(0, 0x29, 3);
    expect("FEDA rejected");
    mbaRestoreName();
    assert(!bt.bleState);
    mbaReadyToStart(0);
    reply(0, 0x29, 0);
    le(1,1);
    reply(0, 0x29, 0);
    reply(0x32, 1, 0x0C);
    expect("control failed");
    mbaFinishStop();
    mbaReadyToStart(0);
    TimerCurrentMillis += 1201;
    CLIProcess();
    expect("FEDA timeout");
    le(0);
    before = writes;
    reply(0, 0x29, 0); // delayed SET_DATA ack cannot complete a restore
    reply(0, 0x29, 0);
    assert(writes == before && bt.bleState == BM83_BLE_MBA_STOP);
    reply(0x32, 0, 0, 0);
    mbaClear();
    command("BT BLE MBA ON");
    reply(0, 0x29, 0);
    reply(0x32, 0, 0, 0);
    TimerCurrentMillis += 1200;
    CLIProcess();
    expect("scan type timeout");
    le(0);
    reply(0, 0x29, 0);
    reply(0x32, 0, 0, 0);
    le(4,0);
    reply(0, 0x29, 0);
    assert(bt.bleState == BM83_BLE_OFF);
    mbaActive();
    command("BT BLE OFF");
    le(1,0);
    reply(0, 0x29, 1);
    expect("restore unconfirmed");
    before = writes;
    command("BT BLE CONN");
    assert(bt.bleState == BM83_BLE_MBA_FAULT && writes == before);
    command("BT BLE MBA OFF");
    mbaFinishStop();
    before = writes;
    reply(0x32, 0, 0, 0);
    reply(0, 0x29, 0);
    assert(!bt.bleState && writes == before);
    mbaActive();
    command("BT BLE MBA STAT");
    le(0);
    reply(0, 0x29, 0);
    reply(0x32, 0, 0, 0);
    expect("expected advertising");
    mbaFinishStop();
    mbaActive();
    reply(BM83_EVT_BTM_STATUS, BM83_DATA_BTM_STATUS_POWER_OFF);
    before = writes;
    TimerCurrentMillis += 5000;
    CLIProcess();
    reply(0x32, 0, 0, 0);
    assert(!bt.bleState && writes == before);
}

static void mbaSettle(void)
{
    TimerCurrentMillis += 300;
    CLIProcess();
    le(0);
    reply(0, 0x29, 0);
}

static void mbaConnect(void)
{
    unsigned stops = stopAdvertising, drops = disconnectBLE;
    mbaReadyToStart(1);
    reply(0, 0x29, 0);
    le(1,1);
    reply(0, 0x29, 0);
    reply(0x32, 1, 0);
    mbaSettle();
    reply(0x32, 0, 1, 0);
    expect("CONNECT - Advertising (01), BlueBus");
    unsigned before = writes;
    command("BT BLE MBA ON");
    expect("MBA needs idle BLE");
    command("BT BLE CONN");
    expect("Stop MBA first");
    reply(0x32, 0, 3, 0);
    expect("Connected (03), Transparent UART=inactive");
    reply(0x32, 0, 3, 1);
    expect("Transparent UART=active");
    reply(0x22, 4,0,0,3,0,3, 'e','3','9');
    reply(0x22, 0,0,0,6,0,6, 0xAA,0,2,13,0,0xF1); // Classic
    reply(0x22, 4,1,0,6,0,6, 0xAA,0,2,13,0,0xF1); // fragmented
    reply(0x22, 4,0,0,7,0,6, 0xAA,0,2,13,0,0xF1);
    reply(0x22, 4,0,0,6,0,6, 0xAA,0,2,13,0,0xF0);
    assert(!strstr(output, "Read Link Status"));
    reply(0x22, 4,0,0,6,0,6, 0xAA,0,2,13,0,0xF1);
    expect("Read Link Status received");
    output[0] = 0;
    reply(0x22, 4,0,0,6,0,6, 0xAA,0,2,13,0,0xF1);
    assert(!*output && writes == before);
    command("BT BLE MBA STAT");
    le(0);
    reply(0, 0x29, 0);
    reply(0x32, 0, 3, 3);
    expect("services=03 link query=seen");

    // Disconnect, one restart, fast reconnect before the first status query.
    before = writes;
    reply(0x32, 0, 0, 0);
    le(1,1);
    reply(0x32, 0, 0, 0);
    assert(writes == before + 1);
    reply(0, 0x29, 0);
    reply(0x32, 0, 3, 1);
    mbaSettle();
    reply(0x32, 0, 3, 1);
    expect("services=01 link query=none");
    command("BT BLE MBA OFF");
    assert(stopAdvertising == stops + 1 && disconnectBLE == drops);
    reply(0, 0x29, 0);
    assert(disconnectBLE == drops + 1);
    reply(0, 0x18, 0);
    mbaSettle();
    reply(0x32, 0, 3, 0); // Still disconnecting. No changes until standby.
    le(0);
    mbaSettle();
    reply(0x32, 0, 0, 0);
    mbaClear();
    before = writes;
    reply(0x32, 0, 0, 0);
    assert(writes == before);

    // MID / ignition OFF during an in-flight status query must win.
    mbaReadyToStart(1);
    reply(0, 0x29, 0);
    reply(0, 0x29, 0);
    mbaSettle();
    reply(0x32, 0, 3, 1);
    command("BT BLE STAT");
    BM83SetBLEEnabled(&bt, 0);
    reply(0, 0x29, 0);
    assert(stopAdvertising == stops + 2 && disconnectBLE == drops + 1);
    reply(0x32, 0, 0, 0);
    reply(0, 0x29, 1); // advertising already off while connected
    assert(disconnectBLE == drops + 2);
    reply(0, 0x18, 0);
    mbaSettle();
    reply(0x32, 0, 0, 0);
    mbaClear();

    // MSPK2 UART 2.06: an unacknowledged stop followed by standby. Neither a
    // disconnect ACK nor an early standby alone can complete the restoration.
    mbaReadyToStart(1);
    reply(0, 0x29, 0);
    reply(0, 0x29, 0);
    mbaSettle();
    reply(0x32, 0, 3, 0);
    command("BT BLE OFF");
    le(1,0);
    TimerCurrentMillis += 1200;
    CLIProcess();
    expect("stop ACK missing");
    assert(last[3] == 0x18 && last[4] == 0x20);
    reply(0, 0x18, 0);
    reply(0x32, 0, 0, 0);
    assert(bt.bleState == BM83_BLE_MBA_STOP);
    TimerCurrentMillis += 300;
    CLIProcess();
    le(0);
    reply(0x32, 0, 0, 0); // received before the query ACK
    le(0);
    reply(0, 0x29, 0);
    reply(0x32, 0, 0, 0);
    mbaClear();
    assert(!strstr(output, "restore unconfirmed"));

    // A link that refuses to close must not be reported as restored.
    mbaReadyToStart(1);
    reply(0, 0x29, 0);
    reply(0, 0x29, 0);
    mbaSettle();
    reply(0x32, 0, 3, 1);
    command("BT BLE MBA OFF");
    reply(0, 0x29, 0);
    reply(0, 0x18, 1);
    for (unsigned i = 0; i < 3; i++) {
        mbaSettle();
        reply(0x32, 0, 3, 1);
        le(0);
    }
    expect("restore unconfirmed");
    assert(bt.bleState == BM83_BLE_MBA_FAULT);
    command("BT BLE MBA OFF");
    reply(0, 0x29, 0);
    mbaSettle();
    reply(0x32, 0, 0, 0);
    mbaClear();

    // Lost scan-response ACK: resynchronize before restoring the name.
    command("BT BLE MBA CONNECT");
    reply(0, 0x29, 0);
    reply(0x32, 0, 0, 0);
    reply(0, 0x29, 0);
    TimerCurrentMillis += 1200;
    CLIProcess();
    expect("scan response timeout");
    le(0);
    reply(0, 0x29, 0);
    reply(0x32, 0, 0, 0);
    mbaRestoreName();
}

static void status(void)
{
    EventRegisterCallback(BT_EVENT_BOOT, &unexpectedBoot, NULL);
    EventRegisterCallback(BT_EVENT_BOOT_STATUS, &unexpectedBoot, NULL);
    bt.status = BT_STATUS_CONNECTED;
    command("BT STATUS");
    assert(lastSize == 5 && last[3] == 0x0D);
    reply(0x1E, 2, 0,0,0,0,0,0);
    expect("Classic: Standby");
    assert(bt.status == BT_STATUS_CONNECTED);
    command("BT STATUS");
    reply(0x1E, 0, 0,0,0,0,0,0);
    expect("Classic: Off");
    command("BT STATUS");
    reply(0x1E, 6, 7,8,1,0,1,0);
    expect("A2DP=1 AVRCP=1 HFP=1 streaming=1/0");
    command("BT STATUS");
    reply(0x1E);
    expect("unexpected length");
    command("BT BLE STAT");
    reply(0x32, 2, 0, 6, 0, 0, 1, 0xf4);
    reply(0x32, 0, 0, 0);
    expect("BLE: Standby");
    assert(bt.bleState == BM83_BLE_OFF);
    bt.bleState = BM83_BLE_ADVERTISING;
    command("bt ble stat");
    reply(0x32, 0, 3, 0);
    expect("Connected (03), Transparent UART=inactive");
    assert(bt.bleState == BM83_BLE_CONNECTED);
    command("bt ble stat");
    reply(0x32, 0, 3, 1);
    expect("Transparent UART=active ANCS=inactive");
    assert(bt.bleState == BM83_BLE_READY);
    command("bt ble stat");
    reply(0x32, 0, 3, 3);
    expect("Transparent UART=active ANCS=active");
}

static void snapshots(void)
{
    unsigned before = writes;
    command("GET DSP");
    expect("Default");
    settings[CONFIG_SETTING_DSP_INPUT_SRC] = CONFIG_SETTING_DSP_INPUT_ANALOG;
    command("get dsp");
    expect("Analog");
    ConfigSetSetting(CONFIG_SETTING_DSP_INPUT_SRC, CONFIG_SETTING_DSP_INPUT_SPDIF);
    TEL_MUTE_V2 = 1;
    ibus.cdChangerFunction = IBUS_CDC_FUNC_PLAYING;
    SPDIF_RST = 0;
    reply(0x2D, 0);
    command("GET AUDIO");
    expect("Digital");
    expect("CDC=playing");
    expect("TEL_MUTE=1");
    expect("S/PDIF=reset");
    expect("no report");
    reply(0x2D, 6, 4);
    command("GET AUDIO");
    expect("44.1 kHz");
    assert(TEL_MUTE_V2 == 1 && SPDIF_RST == 0);
    bus(0x00,3,0xBF,0x72); // too short
    bus(0x44,4,0xBF,0x74,4);
    command("GET KEY");
    expect("GM last unlock: not seen");
    expect("EWS last report: not seen");
    TimerCurrentMillis = 1234;
    bus(0,4,0xBF,0x72,0x23);
    bus(0,4,0xBF,0x72,0);
    bus(0,4,0xBF,0x72,0x14);
    bus(0x44,5,0xBF,0x74,4,3);
    command("GET KEY");
    expect("slot=1 raw=23 at 1234 ms");
    expect("status=04 raw=03 at 1234 ms (slot=3)");
    bus(0x44,5,0xBF,0x74,0,0xff);
    command("GET KEY");
    expect("(no key)");
    assert(writes == before && ibus.txBufferReadIdx == ibus.txBufferWriteIdx);
}

static void voiceTest(void)
{
    unsigned before = writes, changes = eepromWrites;
    uint8_t mute = TEL_MUTE_V2, phone = TEL_ON_V2, spdif = SPDIF_RST, amp = PAM_SHDN;
    uint8_t input = ConfigGetSetting(CONFIG_SETTING_DSP_INPUT_SRC);
    uint8_t playback = bt.playbackStatus, cdc = ibus.cdChangerFunction;
    command("BT VOICE");
    command("BT VOICE OTHER");
    command("BT VOICE TEST 07");
    const char extra[] = "BT VOICE TEST\0 EXTRA";
    for (size_t i = 0; i < sizeof(extra) - 1; i++) CharQueueAdd(&usb.rxQueue, extra[i]);
    command("");
    bt.callStatus = BT_CALL_ACTIVE;
    command("BT VOICE TEST");
    expect("Phone busy");
    bt.callStatus = BT_CALL_INACTIVE;
    bt.scoStatus = BT_CALL_SCO_OPEN;
    command("BT VOICE TEST");
    expect("Phone busy");
    bt.scoStatus = BT_CALL_SCO_CLOSE;
    bt.vrStatus = BT_VOICE_RECOG_ON;
    command("BT VOICE TEST");
    expect("Phone busy");
    bt.vrStatus = BT_VOICE_RECOG_OFF;
    ibus.ignitionStatus = IBUS_IGNITION_KL50;
    command("BT VOICE TEST");
    expect("Not ready");
    ibus.ignitionStatus = IBUS_IGNITION_OFF;
    ibus.vehicleMoving = 1;
    command("BT VOICE TEST");
    expect("Stop car first");
    ibus.vehicleMoving = 0;
    output[0] = 0;
    reply(0, 0x33, 0);
    reply(0x2A, 1, 0);
    assert(!*output && !voiceCommands && writes == before);

    command("bt  Voice test");
    expect("BM83 VOICE: sent 33 01 07 (Connected)");
    assert(!strstr(output, "OK") && voiceCommands == 1);
    command("BT VOICE TEST");
    expect("test pending");
    reply(0, 0x33); // missing status
    reply(0, 0x29, 0);
    injectBT((uint8_t[]){0, 0x33, 0}, 3, 1);
    assert(!strstr(output, "ACK 0x33"));
    reply(0, 0x33, 0);
    expect("ACK 0x33 = 0x00 (OK)");
    reply(0x2A, 1);
    expect("0x2A unexpected length 1");
    injectBT((uint8_t[]){0x2A, 1, 0}, 3, 1);
    assert(!strstr(output, "Ready"));
    reply(0x2A, 1, 0);
    expect("status 0x2A = 0x01 (Ready), reserved=0x00");
    assert(lastEventAck == 0x2A && writes == before + 1);
    TimerCurrentMillis += 3000;
    CLIProcess();
    expect("done (no 0x2D)");

    // An independent version request must survive status-before-ACK.
    command("BT VERSION UART");
    command("BT VOICE TEST");
    reply(0x2A, 0xFE, 0xAB);
    expect("0xFE (reserved), reserved=0xAB");
    reply(0, 0x33, 3);
    expect("ACK 0x33 = 0x03 (invalid parameter)");
    reply(0x18, 0, 2, 6);
    expect("UART: 02.06");
    TimerCurrentMillis += 3000;
    CLIProcess();
    expect("BM83 VOICE: done");
    assert(!strstr(output, "timeout"));

    TimerCurrentMillis = UINT32_MAX - 100;
    command("BT VOICE TEST");
    reply(0, 0x33, 0);
    TimerCurrentMillis += 3000;
    CLIProcess();
    expect("no 0x2A (optional)");
    assert(!strstr(output, "timeout"));
    command("BT VOICE TEST");
    TimerCurrentMillis += 3000;
    CLIProcess();
    expect("ACK 0x33 timeout");
    output[0] = 0;
    reply(0x2A, 1, 0);
    reply(0, 0x33, 0);
    assert(!*output && voiceCommands == 4 && writes == before + 5);
    assert(mute == TEL_MUTE_V2 && phone == TEL_ON_V2 && spdif == SPDIF_RST);
    assert(amp == PAM_SHDN && bt.playbackStatus == playback && ibus.cdChangerFunction == cdc);
    assert(eepromWrites == changes && input == ConfigGetSetting(CONFIG_SETTING_DSP_INPUT_SRC));
    assert(ibus.txBufferReadIdx == ibus.txBufferWriteIdx && bt.bleState == BM83_BLE_READY);
    puts("Manual BM83 voice prompt, ACK, optional status and timeouts passed");
}

static void voiceComparisons(void)
{
    unsigned before = writes, changes = eepromWrites;
    uint8_t phone = TEL_ON_V2, mute = TEL_MUTE_V2, amp = PAM_SHDN;
    uint8_t input = ConfigGetSetting(CONFIG_SETTING_DSP_INPUT_SRC);
    uint8_t previousVehicle = ibus.vehicleType;
    ibus.vehicleType = IBUS_VEHICLE_TYPE_E38_E39_E52_E53;
    ibus.ignitionStatus = IBUS_IGNITION_KLR;
    reply(0x2D, 6, 4); // Music at 44.1 kHz.
    assert(SPDIF_RST == 1);
    command("BT TONE");
    command("BT TONE DIRECT");
    command("BT TONE TEST EXTRA");
    command("BT VOICE DIRECT 85");
    command("BT VOICE 0x85");
    bt.scoStatus = BT_CALL_SCO_OPEN;
    command("BT VOICE DIRECT");
    expect("Phone busy");
    bt.scoStatus = BT_CALL_SCO_CLOSE;
    ibus.vehicleMoving = 1;
    command("BT TONE TEST");
    expect("Stop car first");
    ibus.vehicleMoving = 0;
    assert(!tones && !directPrompts && writes == before);

    TimerCurrentMillis = UINT32_MAX - 100;
    command("bt  tone TEST");
    expect("BM83 TONE: sent 13 02 03 (1 kHz, 100 ms)");
    command("BT VOICE DIRECT");
    expect("test pending");
    assert(tones == 1 && writes == before + 1 && SPDIF_RST == 1);
    reply(0, 0x33, 0);
    reply(0, 0x13);
    injectBT((uint8_t[]){0, 0x13, 0}, 3, 1);
    assert(!strstr(output, "ACK 0x"));
    reply(0, 0x13, 0);
    expect("BM83 TONE: ACK 0x13 = 0x00 (OK) [opcode only]");
    assert(SPDIF_RST == 1);
    // The existing E39 handler drives S/PDIF. The CLI only observes it.
    reply(0x2D, 0, 7);
    expect("0x2D 8 kHz (rate=00 mode=07) S/PDIF=reset");
    assert(SPDIF_RST == 0);
    reply(0x2D, 6, 4);
    expect("0x2D 44.1 kHz (rate=06 mode=04) S/PDIF=enabled");
    assert(SPDIF_RST == 1);
    TimerCurrentMillis += 2999;
    CLIProcess();
    assert(!strstr(output, "done"));
    TimerCurrentMillis++;
    CLIProcess();
    expect("BM83 TONE: done\r\n");

    command("bT VoIcE DiReCt");
    expect("BM83 VOICE: sent 13 02 85 (VP_CONNECTED)");
    assert(directPrompts == 1 && writes == before + 2 && SPDIF_RST == 1);
    reply(0x2A, 1, 0);
    reply(0, 0x13, 0);
    expect("status 0x2A = 0x01 (Ready)");
    expect("ACK 0x13 = 0x00 (OK)");
    reply(0x2D, 6, 8);
    expect("0x2D 44.1 kHz (rate=06 mode=08) S/PDIF=enabled");
    TimerCurrentMillis += 3000;
    CLIProcess();
    expect("BM83 VOICE: done\r\n");

    command("BT TONE TEST");
    reply(0, 0x13, 3);
    expect("ACK 0x13 = 0x03 (invalid parameter)");
    reply(0, 0x13, 0); // Same opcode can also be sent by connectability control.
    expect("[multiple ACKs]");
    TimerCurrentMillis += 3000;
    CLIProcess();
    expect("done (no 0x2D)");
    assert(!strstr(output, "timeout"));
    command("BT VOICE DIRECT");
    reply(0, 0x33, 0);
    TimerCurrentMillis += 3000;
    reply(0, 0x13, 0); // Arrived after the deadline, before CLIProcess.
    reply(0x2D, 6, 4);
    CLIProcess();
    expect("ACK 0x13 timeout");
    expect("done (no 0x2D)");
    output[0] = 0;
    reply(0, 0x13, 0);
    reply(0x2D, 6, 4);
    assert(!*output && writes == before + 4 && tones == 2 && directPrompts == 2);
    assert(phone == TEL_ON_V2 && mute == TEL_MUTE_V2 && amp == PAM_SHDN && SPDIF_RST == 1);
    assert(eepromWrites == changes && input == ConfigGetSetting(CONFIG_SETTING_DSP_INPUT_SRC));
    assert(ibus.txBufferReadIdx == ibus.txBufferWriteIdx && bt.bleState == BM83_BLE_READY);
    ibus.ignitionStatus = IBUS_IGNITION_OFF;
    ibus.vehicleType = previousVehicle;
    puts("BM83 direct voice, tone, codec transitions and E39 S/PDIF observations passed");
}

static void countSync(void *ctx, uint8_t *data)
{
    assert(!data);
    syncs++;
}

static void audioSync(void)
{
    assert(!syncs);
    unsigned before = writes;
    EventRegisterCallback(UI_EVENT_AUDIO_SYNC, &countSync, NULL);
    command("AUDIO SYNC");
    expect("Not ready");
    ibus.ignitionStatus = IBUS_IGNITION_KL99;
    command("AUDIO SYNC");
    expect("Not ready");
    ibus.ignitionStatus = IBUS_IGNITION_OFF;
    bus(0x80,4,0xBF,0x11,7); // cranking
    command("AUDIO SYNC");
    expect("Not ready");
    bus(0x80,4,0xBF,0x11,3);
    command("AUDIO SYNC OK");
    expect("No pending");
    command("AUDIO");
    expect("Usage:");
    command("AUDIO SYNC");
    expect("within 10s");
    command("AUDIO SYNC OK EXTRA");
    expect("Usage:");
    command("AUDIO SYNC OK");
    expect("No pending");
    command("AUDIO SYNC");
    command("AUDIO SYNC CANCEL");
    command("AUDIO SYNC OK");
    expect("No pending");
    command("AUDIO SYNC");
    bus(0x80,5,0xBF,0x18,2,3);
    bus(0x80,3,0xBF,0x18); // truncated speed
    command("AUDIO SYNC OK");
    expect("Stop car first");
    bus(0x80,5,0xBF,0x18,0,3);
    command("AUDIO SYNC");
    bt.callStatus = BT_CALL_INCOMING;
    CLIProcess();
    bt.callStatus = BT_CALL_INACTIVE;
    command("AUDIO SYNC OK");
    expect("No pending");
    command("AUDIO SYNC");
    bt.scoStatus = BT_CALL_SCO_OPEN;
    command("AUDIO SYNC OK");
    expect("Phone busy");
    bt.scoStatus = BT_CALL_SCO_CLOSE;
    bt.vrStatus = BT_VOICE_RECOG_ON;
    command("AUDIO SYNC");
    expect("Phone busy");
    bt.vrStatus = BT_VOICE_RECOG_OFF;
    command("AUDIO SYNC");
    bus(0x80,4,0xBF,0x11,0);
    CLIProcess();
    bus(0x80,4,0xBF,0x11,1);
    command("AUDIO SYNC OK");
    expect("No pending");
    command("AUDIO SYNC");
    command("GET AUDIO");
    command("AUDIO SYNC OK");
    expect("No pending");
    command("AUDIO SYNC");
    const char malformed[] = "AUDIO SYNC OK\0 EXTRA";
    for (size_t i = 0; i < sizeof(malformed) - 1; i++) {
        CharQueueAdd(&usb.rxQueue, malformed[i]);
    }
    command("");
    expect("Usage:");
    TimerCurrentMillis = UINT32_MAX - 100;
    command("AUDIO SYNC");
    TimerCurrentMillis += 10000;
    command("AUDIO SYNC OK");
    expect("No pending");
    assert(!syncs);
    TimerCurrentMillis = UINT32_MAX - 100;
    command("audio  sync");
    expect("AUDIO SYNC OK");
    TimerCurrentMillis += 9999;
    command("Audio Sync ok");
    expect("Audio sync requested");
    command("AUDIO SYNC OK");
    expect("No pending");
    assert(syncs == 1 && writes == before);
}

static void pumpMenu(void)
{
    for (unsigned i = 0; i < 100; ++i) CLIProcess();
}

static void keys(const char *text)
{
    output[0] = 0;
    while (*text) CharQueueAdd(&usb.rxQueue, *text++);
    pumpMenu();
    assert(!CharQueueGetSize(&usb.rxQueue));
}

static void consoleMenu(void)
{
    // DTR opens the interactive screen only after an idle terminal attach.
    unsigned before = writes, changes = eepromWrites, events = syncs;
    bt.bleState = BM83_BLE_OFF;
    bt.status = BT_STATUS_CONNECTED;
    SYS_DTR_STATUS = 1;
    CLIProcess();
    SYS_DTR_STATUS = 0;
    CLIProcess();
    output[0] = 0;
    CLITimerTerminalReady(NULL);
    pumpMenu();
    expect("Hauptmenue");
    expect("E39 CLI5");
    expect("Audio und DSP");
    expect("\033[92mverbunden");
    assert(CLIMenuActive());
    keys("1");
    keys("1");
    expect("Build: E39 CLI5");
    keys("04");
    expect("DSP Digital");
    keys("1");
    expect("Audio live");
    expect("TEL_MUTE=1");
    expect("44.1 kHz");
    output[0] = 0;
    TimerCurrentMillis += 1000;
    pumpMenu();
    assert(!output[0]); // unchanged status does not flood the terminal
    TEL_MUTE_V2 = 0;
    TimerCurrentMillis += 1000;
    pumpMenu();
    expect("TEL_MUTE=0");
    keys("2"); // also reachable from the live view
    expect("AUDIO SYNC ausfuehren?");
    bus(0x80,5,0xBF,0x18,1,1);
    keys("J");
    assert(syncs == events);
    bus(0x80,5,0xBF,0x18,0,1);
    keys("\033[3~"); // a PuTTY delete key must never select DSP Digital
    assert(!strstr(output, "ausfuehren"));
    keys("2J"); // a paste cannot confirm an unseen question
    assert(syncs == events);
    keys("2");
    expect("AUDIO SYNC ausfuehren?");
    keys("n");
    expect("Abgebrochen");
    keys("2");
    bt.callStatus = BT_CALL_INCOMING;
    keys("J");
    bt.callStatus = BT_CALL_INACTIVE;
    assert(syncs == events);
    keys("2");
    TimerCurrentMillis += 10000;
    keys("j");
    assert(syncs == events);
    keys("2");
    keys("J");
    expect("Audio sync requested");
    expect("Audio live");
    keys("J");
    assert(syncs == events + 1);
    keys("0");
    keys("4");
    expect("SET DSP INPUT ANALOG");
    keys("N");
    keys("08");
    keys("1");
    expect("REBOOT ausfuehren?");
    keys("0");
    keys("05");
    keys("1");
    expect("GM last unlock");
    keys("06");
    keys("1");
    expect("SET PWROFF ON");
    SYS_DTR_STATUS = 1;
    CLIProcess();
    assert(!CLIMenuActive());
    SYS_DTR_STATUS = 0;
    CLIProcess();
    CLITimerTerminalReady(NULL);
    pumpMenu();
    keys("J");
    assert(writes == before && eepromWrites == changes);
    keys("3");
    expect("MBA verbinden");
    keys("1");
    le(0);
    reply(0, 0x29, 0);
    reply(0x32, 0, 0, 0);
    le(4,0);
    reply(0, 0x29, 0);
    reply(0, 0x29, 0);
    reply(0, 0x29, 0);
    reply(0, 0x29, 0);
    mbaSettle();
    reply(0x32, 0, 3, 1);
    pumpMenu();
    expect("Transparent UART=active");
    keys("4");
    le(1,0);
    reply(0, 0x29, 0);
    reply(0, 0x18, 0);
    mbaSettle();
    reply(0x32, 0, 0, 0);
    le(5,0,2,1,0x1A);
    reply(0, 0x29, 0);
    reply(0, 0x29, 0);
    reply(0, 0x29, 0);
    pumpMenu();
    expect("BM83 MBA: OFF");
    keys("02");
    keys("1");
    reply(0x1E, 2, 0,0,0,0,0,0);
    pumpMenu();
    expect("BM83 Classic: Standby");
    keys("07");
    keys("2");
    expect("SET LOG BT ON");
    keys("J");
    assert(eepromWrites == changes + 1 && ConfigGetLog(LOG_SOURCE_BT));
    output[0] = 0;
    LogDebug(LOG_SOURCE_BT, "hidden debug");
    LogWarning("test warning");
    CLIWrite("remote\033[2Jtext\r\n");
    pumpMenu();
    assert(!strstr(output, "hidden debug"));
    expect("test warning");
    expect("remote?[2Jtext");
    keys("1");
    LogDebug(LOG_SOURCE_BT, "live debug");
    expect("live debug");
    keys("0");
    keys("2");
    keys("J");
    assert(eepromWrites == changes + 2 && !ConfigGetLog(LOG_SOURCE_BT));
    keys("04");
    keys("4");
    keys("j");
    expect("DSP Analog");
    assert(eepromWrites == changes + 3);
    keys("q");
    assert(!CLIMenuActive());
    command("GET DSP");
    expect("Analog");
    keys("MENU\r");
    assert(CLIMenuActive());
    keys("VERSION\r");
    expect("Build: E39 CLI5");
    assert(!CLIMenuActive());
    keys("MENU\r");
    // Check the updater's preamble and word without actually rebooting.
    keys("\r");
    const char *word = "bootloader";
    for (size_t i = 0; word[i]; ++i) {
        CharQueueAdd(&usb.rxQueue, word[i]);
        CLIProcess();
    }
    assert(!CLIMenuActive() && CharQueueGetSize(&usb.rxQueue) == strlen(word));
    for (size_t i = 0; word[i]; ++i) assert(CharQueueGetOffset(&usb.rxQueue, i) == word[i]);
    command("?");
    expect("Command not found");
    SYS_DTR_STATUS = 1;
    CLIProcess();
    SYS_DTR_STATUS = 0;
    command("VERSION");
    CLITimerTerminalReady(NULL);
    assert(!CLIMenuActive()); // no takeover of an early text session
}

#include "mid_tests.h"

int main(void)
{
    BOARD_VERSION_STATUS = BOARD_VERSION_TWO;
    bt.type = BT_BTM_TYPE_BM83;
    settings[CONFIG_SETTING_LOG_ADDRESS] = 1; // Normal initialized EEPROM, debug logs disabled
    settings[CONFIG_FIRMWARE_VERSION_MAJOR_ADDRESS] = 1;
    settings[CONFIG_FIRMWARE_VERSION_MINOR_ADDRESS] = 4;
    settings[CONFIG_FIRMWARE_VERSION_PATCH_ADDRESS] = 43;
    // Match main.c registration order so the CLI sees the actual output latch.
    HandlerContext_t context = {.bt = &bt, .ibus = &ibus};
    EventRegisterCallback(BT_EVENT_DSP_STATUS, &HandlerBTBM83DSPStatus, &context);
    CLIInit(&usb, &bt, &ibus);
    command("HELP");
    expect("MENU - USB menu");
    expect("AUDIO SYNC OK");
    expect("BT BLE MBA ON/CONNECT/OFF/STAT");
    expect("BT VERSION");
    expect("BT VOICE TEST");
    expect("BT VOICE DIRECT");
    expect("BT TONE TEST");
    expect("GET KEY");
    command("GET");
    expect("Command not found");
    command("BT INFO");
    expect("Command not found");
    command("BT VERSION INVALID");
    expect("Usage:");
    command("BT VERSION DSP EXTRA");
    expect("Command not found");
    versions();
    versions206();
    failures();
    mba();
    mbaConnect();
    status();
    snapshots();
    voiceTest();
    voiceComparisons();
    audioSync();
    assert(eepromWrites == 1); // only our explicit ConfigSetSetting in snapshots()
    consoleMenu();
    bt.type = BT_BTM_TYPE_BC127;
    unsigned before = writes;
    command("HELP");
    assert(!strstr(output, "BT VOICE") && !strstr(output, "BT TONE"));
    command("BT TONE TEST");
    expect("Command not found");
    command("BT VOICE DIRECT");
    expect("Command not found");
    command("BT VOICE TEST");
    expect("Command not found");
    assert(writes == before);
    command("BT VERSION");
    assert(lastSize == 8 && !memcmp(last, "VERSION", 7) && last[7] == BC127_MSG_END_CHAR);
    puts("USB CLI, PuTTY menu and BM83 diagnostics passed");
    midTests();
    assert(voiceCommands == 4 && directPrompts == 2 && tones == 2);
    return 0;
}
