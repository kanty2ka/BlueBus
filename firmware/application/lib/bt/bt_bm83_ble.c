/* BM83 Transparent UART. Only the MID and USB console may open a session. */
#include "bt_bm83.h"
#include "../config.h"
#include <stdio.h>
#include <string.h>

#define BLE_STATUS_REPORT 0x00
#define BLE_ADVERTISING_CONTROL 0x01
#define BLE_LINK_STANDBY 0x00
#define BLE_LINK_ADVERTISING 0x01
#define BLE_LINK_CONNECTED 0x03
#define BLE_TRANSPARENT_ACTIVE 0x01
#define BLE_CHANNEL_FLAG 0x04
#define BLE_DATABASE_MASK 0x03
#define BLE_SINGLE_PACKET 0x00
#define BLE_DATA_HEADER_SIZE 6
#define BLE_MAX_REQUEST 7 // VERSION or GET DSP
#define BLE_MAX_REPLY 20 // Also fits the default ATT MTU (23).

static void BM83BLEAdvertise(BT_t *bt, uint8_t enable)
{
    uint8_t cmd[] = {BM83_CMD_LE_SIGNALING_CMD, BLE_ADVERTISING_CONTROL, enable};
    BM83SendCommand(bt, cmd, sizeof(cmd));
}

void BM83SetBLEEnabled(BT_t *bt, uint8_t enable)
{
    if (bt->type != BT_BTM_TYPE_BM83) {
        return;
    }
    if (bt->bleState >= BM83_BLE_MBA) {
        // The MBA sequence serializes its 0x29 commands. Let it finish the
        // current command before restoring the ordinary profile on shutdown.
        if (!enable && bt->bleState == BM83_BLE_MBA) {
            bt->bleState = BM83_BLE_MBA_STOP;
        }
        return;
    }
    if (enable) {
        if (bt->bleState == BM83_BLE_OFF) {
            bt->bleState = BM83_BLE_STARTING;
            BM83BLEAdvertise(bt, 1);
        }
    } else if (bt->bleState != BM83_BLE_OFF) {
        // Close the local gate before requesting either radio operation.
        bt->bleState = BM83_BLE_OFF;
        BM83BLEAdvertise(bt, 0);
        BM83CommandDisconnect(bt, BM83_CMD_DISCONNECT_PARAM_BLE);
    }
}

// Do not pass wireless input to the USB CLI. Compare complete, counted bytes,
// including any embedded NULs. Only these read-only replies are available.
static void BM83BLEReply(BT_t *bt, uint8_t channel, const uint8_t *request, uint8_t size)
{
    char reply[BLE_MAX_REPLY + 1];
    if (size == 3 && (request[0] == 'E' || request[0] == 'e') &&
        request[1] == '3' && request[2] == '9'
    ) {
        strcpy(reply, "Hallo E39");
    } else if (size == 7 && memcmp(request, "VERSION", 7) == 0) {
        char version[9];
        ConfigGetFirmwareVersionString(version);
        snprintf(reply, sizeof(reply), "%s " BM83_BLE_BUILD, version);
    } else if (size == 6 && memcmp(request, "GET UI", 6) == 0) {
        snprintf(reply, sizeof(reply), "UI %u", (unsigned)ConfigGetUIMode());
    } else if (size == 7 && memcmp(request, "GET DSP", 7) == 0) {
        uint8_t source = ConfigGetSetting(CONFIG_SETTING_DSP_INPUT_SRC);
        if (source == CONFIG_SETTING_DSP_INPUT_SPDIF) {
            strcpy(reply, "DSP Digital");
        } else if (source == CONFIG_SETTING_DSP_INPUT_ANALOG) {
            strcpy(reply, "DSP Analog");
        } else {
            strcpy(reply, "DSP Default");
        }
    } else {
        return;
    }

    // Audio UART Command Set 5.2.16. Echo the channel including the database
    // index. Both 16-bit lengths are big-endian and exclude the header.
    uint8_t n = strlen(reply);
    uint8_t cmd[1 + BLE_DATA_HEADER_SIZE + BLE_MAX_REPLY] = {
        BM83_CMD_SEND_SPP_IAP_OR_LE_DATA, channel, BLE_SINGLE_PACKET, 0, n, 0, n
    };
    memcpy(cmd + 1 + BLE_DATA_HEADER_SIZE, reply, n);
    BM83SendCommand(bt, cmd, 1 + BLE_DATA_HEADER_SIZE + n);
}

void BM83ProcessBLEEvent(BT_t *bt, uint8_t event, const uint8_t *data, uint16_t length)
{
    if (bt->bleState == BM83_BLE_OFF || bt->bleState >= BM83_BLE_MBA) {
        return;
    }
    if (event == BM83_EVT_COMMAND_ACK) {
        // A rejected start may have no subsequent advertising report.
        if (bt->bleState == BM83_BLE_STARTING && length == 2 &&
            data[0] == BM83_CMD_LE_SIGNALING_CMD && data[1] != 0
        ) {
            bt->bleState = BM83_BLE_OFF;
        }
        return;
    }
    if (event == BM83_EVT_LE_SIGNALING_EVENT) {
        // 7.43. Connection parameter reports (subevent 02) do not change
        // notification state. ANCS may be active alongside Transparent UART.
        if (length == 3 && data[0] == BLE_STATUS_REPORT) {
            if (data[1] == BLE_LINK_CONNECTED) {
                bt->bleState = (data[2] & BLE_TRANSPARENT_ACTIVE) ?
                    BM83_BLE_READY : BM83_BLE_CONNECTED;
            } else if (data[1] == BLE_LINK_ADVERTISING) {
                bt->bleState = BM83_BLE_ADVERTISING;
            } else if (data[1] == BLE_LINK_STANDBY) {
                // Resume after a disconnect. Never queue another start while
                // the module is still processing the previous one.
                if (bt->bleState != BM83_BLE_STARTING) {
                    bt->bleState = BM83_BLE_STARTING;
                    BM83BLEAdvertise(bt, 1);
                }
            } else {
                bt->bleState = BM83_BLE_OFF;
            }
        } else if (length == 2 && data[0] == BLE_ADVERTISING_CONTROL &&
            bt->bleState == BM83_BLE_STARTING
        ) {
            bt->bleState = data[1] == 0 ? BM83_BLE_ADVERTISING : BM83_BLE_OFF;
        }
        return;
    }
    // 7.29. The same event also carries Classic SPP and iAP traffic.
    if (event != BM83_EVT_REPORT_SPP_IAP_DATA || bt->bleState != BM83_BLE_READY ||
        length <= BLE_DATA_HEADER_SIZE || length > BLE_DATA_HEADER_SIZE + BLE_MAX_REQUEST ||
        (data[0] & ~BLE_DATABASE_MASK) != BLE_CHANNEL_FLAG ||
        data[1] != BLE_SINGLE_PACKET
    ) {
        return;
    }
    uint8_t size = length - BLE_DATA_HEADER_SIZE;
    if (data[2] != 0 || data[3] != size || data[4] != 0 || data[5] != size) {
        return;
    }
    BM83BLEReply(bt, data[0], data + BLE_DATA_HEADER_SIZE, size);
}
