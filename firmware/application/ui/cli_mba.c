/* USB-initiated iOS Microchip Bluetooth Audio discovery test.
 * Only volatile LE commands (0x29). No update protocol or BLE command bridge.
 */
#include "cli.h"
#include "../lib/bt/bt_bm83.h"
#include "../lib/event.h"
#include "../lib/timer.h"
#include "../lib/utils.h"

#define MBA_TIMEOUT_MS 1200
#define MBA_SETTLE_MS 300
#define LE BM83_CMD_LE_SIGNALING_CMD

// IS2083 Turnkey 1.2.0, PIC32 demo BLE_SetAdvData, category 1.
// Advertise a single idle unit. Leave the address, group and feature bits
// empty: discovery needs no Classic address, pairing or multi-speaker mode.
static uint8_t beacon[] = {
    LE, 0x05, 0x00,             // advertising data, reserved byte
    0x02, 0x01, 0x1A,           // flags
    0x14, 0x16, 0xDA, 0xFE,     // 20-byte AD field, service data UUID FEDA
    0x10, 0x02, 0x00, 0x00,     // category 1, standby, single, idle
    0, 0, 0, 0, 0, 0,          // address not supplied
    0, 0, 0, 0, 0, 0,          // no group
    0                           // no advertised control features
};
// The E39 bench module advertises just flags and this NUL-padded name.
// Keep the full name in the scan response so both packets fit in 31 bytes.
static uint8_t name[] = {
    LE, 0x06, 0, 0x0D, 0x09, 'B','L','E','_','B','M','8','3','S','D','K',0
};
static uint8_t flags[] = {LE, 0x05, 0, 2, 1, 0x1A};
static uint8_t scanOnly[] = {LE, 4, 2}; // ADV_SCAN_IND, non-connectable
static uint8_t normal[]   = {LE, 4, 0}; // ADV_IND
static uint8_t query[]    = {LE, 0};
static uint8_t start[]    = {LE, 1, 1};
static uint8_t stop[]     = {LE, 1, 0};

typedef enum {
    IDLE, PROBE, SET_TYPE, SET_NAME, SET_DATA, ENABLE, WAIT_ON, CHECK_ON,
    ACTIVE, DISABLE, WAIT_OFF, CHECK_OFF, RESYNC_TYPE, RESTORE_DATA, RESTORE_TYPE, FAULT
} Step;
static Step step;
static uint32_t sentAt;
static uint8_t acked;

// BM83 acknowledgements carry only the opcode. Issue one command at a time.
// The main loop supplies the settling delay and timeouts, never a busy wait.
static void Send(BT_t *bt, Step next)
{
    step = next;
    sentAt = TimerGetMillis();
    acked = 0;
    switch (step) {
        case PROBE:
        case CHECK_ON:
        case RESYNC_TYPE:
        case CHECK_OFF: BM83SendCommand(bt, query, sizeof(query)); break;
        case SET_TYPE: BM83SendCommand(bt, scanOnly, sizeof(scanOnly)); break;
        case SET_NAME: BM83SendCommand(bt, name, sizeof(name)); break;
        case SET_DATA: BM83SendCommand(bt, beacon, sizeof(beacon)); break;
        case ENABLE: BM83SendCommand(bt, start, sizeof(start)); break;
        case DISABLE: BM83SendCommand(bt, stop, sizeof(stop)); break;
        case RESTORE_DATA: BM83SendCommand(bt, flags, sizeof(flags)); break;
        case RESTORE_TYPE: BM83SendCommand(bt, normal, sizeof(normal)); break;
        default: break;
    }
}

static void Report(const char *message)
{
    EventTriggerCallback(UI_EVENT_CLI_WRITE_BEFORE, NULL);
    CLIWrite("BM83 MBA: %s\r\n", message);
    EventTriggerCallback(UI_EVENT_CLI_WRITE_COMPLETE, NULL);
}

static void Done(BT_t *bt)
{
    step = IDLE;
    bt->bleState = BM83_BLE_OFF;
    Report("OFF");
}

// On cancellation, undo only the changes already attempted. Never make
// the radio connectable until advertising is off and FEDA has been removed.
static void Restore(BT_t *bt)
{
    bt->bleState = BM83_BLE_MBA_STOP;
    if (step == PROBE) {
        Done(bt);
    } else if (step == SET_TYPE || step == SET_NAME) {
        Send(bt, RESTORE_TYPE);
    } else if (step == SET_DATA) {
        Send(bt, RESTORE_DATA);
    } else {
        Send(bt, DISABLE);
    }
}

static void Fail(BT_t *bt, const char *why, uint8_t code)
{
    static const char *const labels[] = {
        "idle", "probe", "scan type", "scan response", "FEDA", "start", "starting",
        "check on", "active", "stop", "stopping", "check off", "resync", "clear FEDA", "restore type", "fault"
    };
    EventTriggerCallback(UI_EVENT_CLI_WRITE_BEFORE, NULL);
    CLIWrite("BM83 MBA: %s %s", labels[step], why);
    if (code) {
        CLIWrite(" (%02X)", code);
    }
    CLIWrite("\r\n");
    EventTriggerCallback(UI_EVENT_CLI_WRITE_COMPLETE, NULL);
    if (step >= DISABLE) {
        bt->bleState = BM83_BLE_MBA_FAULT;
        step = FAULT;
        Report("restore unconfirmed - retry BT BLE MBA OFF or power cycle");
    } else if (step == SET_TYPE && code) {
        Done(bt); // Rejected before any setting changed.
    } else if (step == SET_DATA && code) {
        // The module refused 29 05. No beacon was installed. Do not retry
        // the unsupported subcommand while restoring the previous type.
        bt->bleState = BM83_BLE_MBA_STOP;
        Send(bt, RESTORE_TYPE);
    } else if (!code && (step == SET_TYPE || step == SET_NAME || step == SET_DATA)) {
        // After a timeout, a late 0x29 ACK must not complete a restore.
        // First require an independent 32 00 standby report from a fresh query.
        bt->bleState = BM83_BLE_MBA_STOP;
        Send(bt, step == SET_DATA ? CHECK_OFF : RESYNC_TYPE);
    } else {
        Restore(bt);
    }
}

static void Reply(void *ctx, uint8_t *frame)
{
    BT_t *bt = ctx;
    if (bt->bleState < BM83_BLE_MBA || step == FAULT || step == IDLE) {
        return;
    }
    uint8_t event = frame[BM83_OFFSET_EVENT_CODE];
    uint16_t n = (((uint16_t)frame[1] << 8) | frame[2]) - 1;
    const uint8_t *d = frame + BM83_OFFSET_EVENT_DATA;
    if (event == BM83_EVT_LE_SIGNALING_EVENT && n == 2 && d[0] == 1 &&
        d[1] != 0 && step == WAIT_ON) {
        Fail(bt, "control failed", d[1]);
        return;
    }
    if (event == BM83_EVT_LE_SIGNALING_EVENT && n == 3 && d[0] == 0) {
        if (step == ACTIVE && d[1] != 1) {
            Fail(bt, "advertising interrupted", d[1]);
        } else if (acked && step == PROBE) {
            if (bt->bleState == BM83_BLE_MBA_STOP) {
                Done(bt);
            } else if (d[1] != 0 || d[2] != 0) {
                Fail(bt, "requires standby, disconnect BLE first", d[1]);
            } else {
                Send(bt, SET_TYPE);
            }
        } else if (acked && step == CHECK_ON) {
            if (bt->bleState == BM83_BLE_MBA_STOP) {
                Restore(bt);
            } else if (d[1] != 1 || d[2] != 0) {
                Fail(bt, "expected advertising", d[1]);
            } else {
                step = ACTIVE;
                Report("ON - Advertising (01), FEDA scan only");
            }
        } else if (acked && (step == CHECK_OFF || step == RESYNC_TYPE)) {
            if (d[1] == 0 && d[2] == 0) {
                Send(bt, step == CHECK_OFF ? RESTORE_DATA : RESTORE_TYPE);
            } else {
                Fail(bt, "expected standby", d[1]);
            }
        }
        return;
    }
    if (event != BM83_EVT_COMMAND_ACK || n != 2 || d[0] != LE ||
        step == ACTIVE || step == WAIT_ON || step == WAIT_OFF || acked) {
        return;
    }
    if (d[1]) {
        Fail(bt, "rejected, ACK", d[1]);
        return;
    }
    acked = 1;
    if (bt->bleState == BM83_BLE_MBA_STOP && step < DISABLE) {
        Restore(bt);
        return;
    }
    switch (step) {
        case SET_TYPE: Send(bt, SET_NAME); break;
        case SET_NAME: Send(bt, SET_DATA); break;
        case SET_DATA: Send(bt, ENABLE); break;
        case ENABLE: Send(bt, WAIT_ON); break;
        case DISABLE: Send(bt, WAIT_OFF); break;
        case RESTORE_DATA: Send(bt, RESTORE_TYPE); break;
        case RESTORE_TYPE: Done(bt); break;
        default: break; // Status queries still need a 32 00 reply.
    }
}

void CLIMBAInit(BT_t *bt)
{
    step = IDLE;
    EventRegisterCallback(BT_EVENT_BM83_REPLY, &Reply, bt);
}

void CLIMBAProcess(BT_t *bt)
{
    if (bt->bleState < BM83_BLE_MBA || step == FAULT || step == IDLE) {
        return;
    }
    uint32_t elapsed = TimerGetMillis() - sentAt;
    if ((step == ACTIVE || step == WAIT_ON || (step == CHECK_ON && acked)) &&
        bt->bleState == BM83_BLE_MBA_STOP) {
        Restore(bt);
    } else if (step == WAIT_ON || step == WAIT_OFF) {
        if (elapsed >= MBA_SETTLE_MS) {
            Send(bt, step == WAIT_ON ? CHECK_ON : CHECK_OFF);
        }
    } else if (step != ACTIVE && elapsed >= MBA_TIMEOUT_MS) {
        Fail(bt, "timeout", 0);
    }
}

uint8_t CLIMBACommand(BT_t *bt, const char *action)
{
    if (!UtilsStricmp(action, "ON")) {
        if (bt->bleState != BM83_BLE_OFF || CLIBLEQueryPending()) {
            CLIWrite("MBA needs idle BLE. Finish the query or use BT BLE OFF first.\r\n");
            return CLI_ERROR_REPORTED;
        }
        bt->bleState = BM83_BLE_MBA;
        Send(bt, PROBE);
    } else if (!UtilsStricmp(action, "OFF")) {
        if (bt->bleState == BM83_BLE_MBA_FAULT) {
            Restore(bt);
        } else if (bt->bleState == BM83_BLE_MBA) {
            BM83SetBLEEnabled(bt, 0);
            CLIMBAProcess(bt);
        } else if (bt->bleState != BM83_BLE_MBA_STOP) {
            CLIWrite("BM83 MBA: OFF\r\n");
        }
    } else if (!UtilsStricmp(action, "STAT")) {
        if (bt->bleState < BM83_BLE_MBA) {
            CLIWrite("BM83 MBA: OFF\r\n");
        } else if (step == ACTIVE) {
            Send(bt, CHECK_ON);
        } else {
            CLIWrite("BM83 MBA: %s\r\n", step == FAULT ? "restore unconfirmed" :
                bt->bleState == BM83_BLE_MBA_STOP ? "stopping" : "starting");
        }
    } else {
        CLIWrite("Usage: BT BLE MBA ON/OFF/STAT\r\n");
        return CLI_ERROR_REPORTED;
    }
    return 1;
}
