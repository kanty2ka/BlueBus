/* USB-initiated Microchip Bluetooth Audio discovery and connection tests.
 * Volatile LE settings and BLE disconnect only. No wireless command bridge.
 */
#include "cli.h"
#include "../lib/bt/bt_bm83.h"
#include "../lib/event.h"
#include "../lib/timer.h"
#include "../lib/utils.h"
#include <string.h>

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
static uint8_t originalName[] = {
    LE, 0x06, 0, 0x0D, 0x09, 'B','L','E','_','B','M','8','3','S','D','K',0
};
static uint8_t testName[] = {LE, 0x06, 0, 8, 0x09, 'B','l','u','e','B','u','s'};
static uint8_t flags[] = {LE, 0x05, 0, 2, 1, 0x1A};
static uint8_t scanOnly[] = {LE, 4, 2}; // ADV_SCAN_IND, non-connectable
static uint8_t normal[]   = {LE, 4, 0}; // ADV_IND
static uint8_t query[]    = {LE, 0};
static uint8_t start[]    = {LE, 1, 1};
static uint8_t stop[]     = {LE, 1, 0};

typedef enum {
    IDLE, PROBE, SET_TYPE, SET_NAME, SET_DATA, ENABLE, WAIT_ON, CHECK_ON,
    ACTIVE, DISABLE, WAIT_OFF, CHECK_OFF, RESTORE_DATA, RESTORE_NAME, RESTORE_TYPE, FAULT
} Step;
static Step step, restoreStep;
static uint32_t sentAt;
static uint8_t acked, connectable, linked, services, requestSeen, stopChecks;

// BM83 acknowledgements carry only the opcode. Serialize all 0x29 commands.
// The main loop supplies the settling delay and timeouts, never a busy wait.
static void Send(BT_t *bt, Step next)
{
    step = next;
    sentAt = TimerGetMillis();
    acked = 0;
    switch (step) {
        case PROBE:
        case CHECK_ON:
        case CHECK_OFF: BM83SendCommand(bt, query, sizeof(query)); break;
        case SET_TYPE:
            BM83SendCommand(bt, connectable ? normal : scanOnly, sizeof(normal));
            break;
        case SET_NAME: BM83SendCommand(bt, testName, sizeof(testName)); break;
        case SET_DATA: BM83SendCommand(bt, beacon, sizeof(beacon)); break;
        case ENABLE: BM83SendCommand(bt, start, sizeof(start)); break;
        case DISABLE:
            stopChecks = 0;
            BM83SendCommand(bt, stop, sizeof(stop));
            break;
        case WAIT_OFF:
            if (connectable && !stopChecks) {
                // Serialize the two commands on MSPK2. A central may connect
                // just before OFF. Only the BLE link should be disconnected.
                BM83CommandDisconnect(bt, BM83_CMD_DISCONNECT_PARAM_BLE);
            }
            break;
        case RESTORE_DATA: BM83SendCommand(bt, flags, sizeof(flags)); break;
        case RESTORE_NAME: BM83SendCommand(bt, originalName, sizeof(originalName)); break;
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

// On cancellation, undo only the changes already attempted. After a start,
// require standby before restoring the ordinary profile.
static void Restore(BT_t *bt)
{
    bt->bleState = BM83_BLE_MBA_STOP;
    if (step == PROBE) {
        Done(bt);
    } else if (step == SET_TYPE) {
        Send(bt, RESTORE_TYPE);
    } else if (step == SET_NAME) {
        Send(bt, RESTORE_NAME);
    } else if (step == SET_DATA) {
        Send(bt, RESTORE_DATA);
    } else {
        restoreStep = RESTORE_DATA;
        Send(bt, DISABLE);
    }
}

static void Fail(BT_t *bt, const char *why, uint8_t code)
{
    static const char *const labels[] = {
        "idle", "probe", "scan type", "scan response", "FEDA", "start", "starting",
        "check on", "active", "stop", "stopping", "check off", "clear FEDA", "restore name", "restore type", "fault"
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
    } else if ((step == SET_NAME || step == SET_DATA) && code) {
        // A rejected setting is unchanged. Undo only the previous ones.
        bt->bleState = BM83_BLE_MBA_STOP;
        Send(bt, step == SET_NAME ? RESTORE_TYPE : RESTORE_NAME);
    } else if (!code && (step == SET_TYPE || step == SET_NAME || step == SET_DATA)) {
        // After a timeout, a late 0x29 ACK must not complete a restore.
        // First require an independent 32 00 standby report from a fresh query.
        bt->bleState = BM83_BLE_MBA_STOP;
        restoreStep = step == SET_DATA ? RESTORE_DATA :
            step == SET_NAME ? RESTORE_NAME : RESTORE_TYPE;
        Send(bt, CHECK_OFF);
    } else {
        Restore(bt);
    }
}

// A central may connect before the first status query, or change its
// notification subscriptions at any time. A status query still needs its ACK.
static void LinkStatus(BT_t *bt, uint8_t state, uint8_t mask)
{
    uint8_t queried = step == CHECK_ON && acked;
    if (bt->bleState == BM83_BLE_MBA_STOP) {
        if (queried || step == ACTIVE || step == WAIT_ON) {
            Restore(bt);
        }
        return;
    }
    if (connectable && state == 3) {
        uint8_t changed = !linked || services != mask;
        linked = 1;
        services = mask;
        if (queried) {
            step = ACTIVE;
        }
        if (changed || queried) {
            EventTriggerCallback(UI_EVENT_CLI_WRITE_BEFORE, NULL);
            CLIWrite("BM83 MBA: Connected (03), Transparent UART=%s services=%02X link query=%s\r\n",
                mask & 1 ? "active" : "inactive", mask, requestSeen ? "seen" : "none");
            EventTriggerCallback(UI_EVENT_CLI_WRITE_COMPLETE, NULL);
        }
    } else if (queried || step == ACTIVE) {
        if (state == 1 && mask == 0) {
            if (queried || linked) {
                Report(connectable ? "CONNECT - Advertising (01), BlueBus" :
                    "ON - Advertising (01), FEDA scan only, BlueBus");
            }
            linked = requestSeen = 0;
            step = ACTIVE;
        } else if (state == 0 && !mask && linked) {
            // Only re-arm after a real connection, never on a failed start.
            linked = requestSeen = 0;
            Report("Disconnected - restarting advertising");
            Send(bt, ENABLE);
        } else {
            Fail(bt, "expected advertising", state);
        }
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
    if (event == BM83_EVT_REPORT_SPP_IAP_DATA) {
        // iOS MBA 1.6.4 MyPeripheral.sendReadLinkStatus. Match only a complete
        // LE single packet with both lengths and the exact six-byte request.
        // Do not execute, forward, echo or retain any wireless payload.
        static const uint8_t request[] = {0, 0,6, 0,6, 0xAA,0,2,0x0D,0,0xF1};
        if (connectable && linked && !requestSeen && n == 1 + sizeof(request) &&
            (d[0] & 0xFC) == 4 && !memcmp(d + 1, request, sizeof(request))) {
            requestSeen = 1;
            Report("Read Link Status received");
        }
        return;
    }
    if (event == BM83_EVT_LE_SIGNALING_EVENT && n == 2 && d[0] == 1 &&
        d[1] != 0 && step == WAIT_ON) {
        Fail(bt, "control failed", d[1]);
        return;
    }
    if (event == BM83_EVT_LE_SIGNALING_EVENT && n == 3 && d[0] == 0) {
        if (step == ACTIVE || step == WAIT_ON || step == CHECK_ON) {
            LinkStatus(bt, d[1], d[2]);
        } else if (acked && step == PROBE) {
            if (bt->bleState == BM83_BLE_MBA_STOP) {
                Done(bt);
            } else if (d[1] != 0 || d[2] != 0) {
                Fail(bt, "requires standby, disconnect BLE first", d[1]);
            } else {
                Send(bt, SET_TYPE);
            }
        } else if (acked && step == CHECK_OFF) {
            if (d[1] == 0 && d[2] == 0) {
                Send(bt, restoreStep);
            } else if (connectable && d[1] == 3 && ++stopChecks < 3) {
                Send(bt, WAIT_OFF); // Allow a pending disconnect to complete.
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
    if (step == DISABLE && connectable && d[1] == 1) {
        // While connected, stopping advertising may be disallowed. The BLE
        // disconnect is independent. Require a fresh standby report either way.
        Send(bt, WAIT_OFF);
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
        case RESTORE_DATA: Send(bt, RESTORE_NAME); break;
        case RESTORE_NAME: Send(bt, RESTORE_TYPE); break;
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
    } else if (step == DISABLE && elapsed >= MBA_TIMEOUT_MS) {
        // UART 2.06 can omit 00 29 00 on stop. Still disconnect BLE, then
        // require a new query ACK and 32 00 00 00 before touching the profile.
        Report("stop ACK missing - checking standby");
        Send(bt, WAIT_OFF);
    } else if (step == WAIT_ON || step == WAIT_OFF) {
        if (elapsed >= MBA_SETTLE_MS) {
            Send(bt, step == WAIT_ON ? CHECK_ON : CHECK_OFF);
        }
    } else if (step != ACTIVE && elapsed >= MBA_TIMEOUT_MS) {
        Fail(bt, "timeout", 0);
    }
}

// For the local menu only. Do not query or change the radio on refresh.
const char *CLIMBAState(void)
{
    if (linked && step >= WAIT_ON && step <= ACTIVE) {
        return services & 1 ? "MBA UART aktiv" : "MBA verbunden";
    }
    return connectable ? "MBA Connect" : "MBA Scan";
}

uint8_t CLIMBACommand(BT_t *bt, const char *action)
{
    uint8_t allowConnection = !UtilsStricmp(action, "CONNECT");
    if (allowConnection || !UtilsStricmp(action, "ON")) {
        if (bt->bleState != BM83_BLE_OFF || CLIBLEQueryPending()) {
            CLIWrite("MBA needs idle BLE. Finish the query or use BT BLE OFF first.\r\n");
            return CLI_ERROR_REPORTED;
        }
        connectable = allowConnection;
        linked = requestSeen = stopChecks = 0;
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
        CLIWrite("Usage: BT BLE MBA ON/CONNECT/OFF/STAT\r\n");
        return CLI_ERROR_REPORTED;
    }
    return 1;
}
