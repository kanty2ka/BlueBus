/*
 * File: mid.c
 * Author: Ted Salmon <tass2001@gmail.com>
 * Description:
 *     Implement the MID UI Mode handler
 */
#include "mid.h"
#include "action_guard.h"
#include <stdio.h>
#include <string.h>
#include "menu/menu_singleline.h"
#include "../lib/bt/bt_bm83.h"
#include "../lib/bt/bt_common.h"
#include "../lib/bt.h"
#include "../lib/config.h"
#include "../lib/event.h"
#include "../lib/ibus.h"
#include "../lib/timer.h"
#include "../lib/utils.h"
static MIDContext_t Context;

#define MID_BUTTON_BT 0x4A
#define MID_BUTTON_MODE 0x4B
#define MID_BUTTON_MODE_PRESS 0x0B
#define MID_BUTTON_MODE_RELEASE 0x4B

static void MIDHide(MIDContext_t *c, uint8_t mode)
{
    MIDMenuHome(c);
    c->mode = mode;
    c->drawn = 0;
}

static void MIDRefresh(MIDContext_t *c)
{
    if (c->mode != MID_MODE_ACTIVE) return;
    IBus_t *bus = c->ibus;
    // Keep headroom for CDC replies. Never partially queue a confirmation page.
    uint8_t queued = (bus->txBufferWriteIdx + IBUS_TX_BUFFER_SIZE -
        bus->txBufferReadIdx) % IBUS_TX_BUFFER_SIZE;
    if (queued >= IBUS_TX_BUFFER_SIZE - 8) {
        c->pressed = MID_NO_KEY;
        c->drawn = 0;
        return;
    }
    MIDFrame frame;
    memset(&frame, 0, sizeof(frame));
    MIDMenuFrame(c, &frame);
    if (!c->drawn || strcmp(c->shown.top, frame.top)) {
        IBusCommandMIDDisplayText(bus, frame.top);
    }
    // Send a complete radio-style row with the continuation bit on the
    // first two frames, or refresh individual fields using TEL's 0x80..8B.
    char halves[12][5];
    uint8_t changed[12], count = 0;
    for (uint8_t i = 0; i < 12; i++) {
        const char *label = frame.key[i/2];
        uint8_t offset = 4 * (i % 2);
        memset(halves[i], ' ', 4);
        halves[i][4] = 0;
        for (uint8_t j = 0; j < 4 && offset + j < strlen(label); j++) {
            halves[i][j] = label[offset + j];
        }
        if (!c->drawn || memcmp(label + offset, c->shown.key[i/2] + offset, 4))
            changed[count++] = i;
    }
    if (count < 3) {
        for (uint8_t i = 0; i < count; i++) {
            uint8_t k = changed[i];
            IBusCommandMIDMenuWriteSingle(bus, 0x40+k, halves[k]);
        }
    } else {
        for (uint8_t i = 0; i < 12; i += 4) {
            uint8_t bytes[19];
            for (uint8_t k = 0; k < 4; k++) {
                memcpy(bytes + 5*k, halves[i+k], 4);
                if (k < 3) bytes[5*k+4] = 0x05;
            }
            IBusCommandMIDMenuWriteMany(bus, (i < 8 ? 0x40 : 0) + i, bytes, sizeof(bytes));
        }
    }
    c->shown = frame;
    c->drawn = 1;
}

static void MIDTimerMenuWrite(void *ctx)
{
    MIDContext_t *c = ctx;
    if (c->mode == MID_MODE_REBOOT) {
        if (TimerGetMillis() - c->actionStarted >= MID_TIMER_MENU_WRITE_INT) {
            MIDHide(c, MID_MODE_DISPLAY_OFF);
            if (!UIActionBlocked(c->bt, c->ibus) && (c->ibus->ignitionStatus == IBUS_IGNITION_KLR ||
                c->ibus->ignitionStatus == IBUS_IGNITION_KL15)) UtilsReset();
        }
        return;
    }
    MIDMenuTick(c);
    MIDRefresh(c);
}

static void MIDMetadata(void *ctx, uint8_t *data)
{
    (void)data;
    MIDContext_t *c = ctx;
    c->scrollStarted = TimerGetMillis();
}

static void MIDPlayback(void *ctx, uint8_t *data)
{
    MIDContext_t *c = ctx;
    MIDMetadata(ctx, data);
    if (c->mode == MID_MODE_ACTIVE && c->bt->playbackStatus == BT_AVRCP_STATUS_PLAYING &&
        ConfigGetSetting(CONFIG_SETTING_METADATA_MODE)) BTCommandGetMetadata(c->bt);
}

static void MIDParking(void *ctx, uint8_t *data)
{
    (void)data;
    MIDOverlayEnd(ctx);
}

static void MIDParkingText(void *ctx, uint8_t *data)
{
    MIDContext_t *c = ctx;
    snprintf(c->pdcText, sizeof(c->pdcText), "%.20s", data ? (char *)data : "");
}

static void MIDIBusIgnitionStatus(void *ctx, uint8_t *pkt)
{
    MIDContext_t *c = ctx;
    if (pkt[0] == IBUS_IGNITION_OFF) {
        if (c->mode == MID_MODE_ACTIVE) IBusCommandMIDSetMode(c->ibus, IBUS_DEVICE_TEL, 0);
        MIDOverlayEnd(c);
        MIDHide(c, MID_MODE_OFF);
        c->pdcText[0] = 0;
        c->modeChangeStatus = MID_MODE_CHANGE_OFF;
    }
}

static void MIDIBusMIDButtonPress(void *ctx, uint8_t *pkt)
{
    MIDContext_t *c = ctx;
    if (pkt[IBUS_PKT_LEN] < 6 || c->mode == MID_MODE_REBOOT) return;
    uint8_t key = pkt[IBUS_PKT_DB3];
    if (pkt[IBUS_PKT_DST] == IBUS_DEVICE_RAD) {
        if (key == MID_BUTTON_MODE && c->modeChangeStatus == MID_MODE_CHANGE_RELEASE) {
            IBusCommandMIDButtonPress(c->ibus, IBUS_DEVICE_RAD, MID_BUTTON_MODE_RELEASE);
            c->modeChangeStatus = MID_MODE_CHANGE_OFF;
        }
        if ((key == MID_BUTTON_BT || key == MID_BUTTON_MODE) &&
            ConfigGetSetting(CONFIG_SETTING_SELF_PLAY) == CONFIG_SETTING_ON) {
            IBusCommandRADCDCRequest(c->ibus, IBUS_CDC_CMD_START_PLAYING);
        }
        return;
    }
    if (pkt[IBUS_PKT_DST] != IBUS_DEVICE_TEL || c->mode != MID_MODE_ACTIVE || !c->drawn) return;
    if (key < 12) {
        c->pressed = key;
        return;
    }
    uint8_t pressed = c->pressed;
    c->pressed = MID_NO_KEY;
    if (key >= 0x40 && key <= 0x4B) {
        MIDMenuKey(c, key - 0x40, pressed == key - 0x40);
        MIDRefresh(c);
    } else if (c->ibus->cdChangerFunction != IBUS_CDC_FUNC_NOT_PLAYING) {
        if (key == IBUS_MID_BTN_TEL_RIGHT_RELEASE) BTCommandPlaybackTrackNext(c->bt);
        if (key == IBUS_MID_BTN_TEL_LEFT_RELEASE) BTCommandPlaybackTrackPrevious(c->bt);
    }
}

static void MIDIBusCDChangerStatus(void *ctx, unsigned char *pkt)
{
    MIDContext_t *context = (MIDContext_t *) ctx;
    if (context->mode == MID_MODE_REBOOT || pkt[IBUS_PKT_LEN] < 4) return;
    unsigned char requestedCommand = pkt[IBUS_PKT_DB1];
    if (requestedCommand == IBUS_CDC_CMD_STOP_PLAYING) {
        if (context->mode != MID_MODE_DISPLAY_OFF &&
            context->mode != MID_MODE_OFF
        ) {
            IBusCommandMIDSetMode(context->ibus, IBUS_DEVICE_TEL, 0x00);
        }
        // Stop Playing
        MIDHide(context, MID_MODE_OFF);
        context->modeChangeStatus = MID_MODE_CHANGE_OFF;
    } else if (requestedCommand == IBUS_CDC_CMD_START_PLAYING) {
        context->modeChangeStatus = MID_MODE_CHANGE_OFF;
        // Start Playing
        if (context->mode == MID_MODE_OFF) {
            IBusCommandMIDSetMode(context->ibus, IBUS_DEVICE_TEL, 0x02);
        }
    } else if (
        requestedCommand == IBUS_CDC_CMD_CD_CHANGE &&
        context->mode == MID_MODE_DISPLAY_OFF
    ) {
        IBusCommandMIDSetMode(context->ibus, IBUS_DEVICE_TEL, 0x02);
    } else if (requestedCommand == IBUS_CDC_CMD_GET_STATUS) {
        // Reset the UI if the user has chosen not to
        // continue with the mode change
        if (context->mode == MID_MODE_DISPLAY_OFF &&
            context->modeChangeStatus == MID_MODE_CHANGE_RELEASE
        ) {
            context->modeChangeStatus = MID_MODE_CHANGE_OFF;
            IBusCommandMIDSetMode(context->ibus, IBUS_DEVICE_TEL, 0x02);
        }
    } else if (
        requestedCommand == IBUS_CDC_CMD_CHANGE_TRACK ||
        requestedCommand == IBUS_CDC_CMD_CHANGE_TRACK_BLAUPUNKT
    ) {
        if (pkt[IBUS_PKT_LEN] < 5) return;
        if (pkt[IBUS_PKT_DB2] == 0x00) {
            BTCommandPlaybackTrackNext(context->bt);
        } else {
            BTCommandPlaybackTrackPrevious(context->bt);
        }
    }
}

static void MIDIIBusRADMIDDisplayUpdate(void *ctx, unsigned char *pkt)
{
    MIDContext_t *context = (MIDContext_t *) ctx;
    unsigned char watermark = pkt[pkt[IBUS_PKT_LEN]];
    if (watermark == IBUS_RAD_MAIN_AREA_WATERMARK) {
        return;
    }
    if (
        (context->mode == MID_MODE_ACTIVE || context->mode == MID_MODE_DISPLAY_OFF) &&
        context->modeChangeStatus == MID_MODE_CHANGE_OFF
    ) {
        IBusCommandMIDDisplayRADTitleText(context->ibus, "Bluetooth");
    }
}

/**
 * MIDIBusMIDModeChange()
 *     Description:
 *
 *     Params:
 *         void *context - A void pointer to the MIDContext_t struct
 *         unsigned char *pkt - The IBus packet
 *     Returns:
 *         void
 */
static void MIDIBusMIDModeChange(void *ctx, unsigned char *pkt)
{
    MIDContext_t *context = (MIDContext_t *) ctx;
    if (context->mode == MID_MODE_REBOOT) {
        return;
    }
    if (pkt[IBUS_PKT_LEN] < 5) return;
    if (pkt[IBUS_PKT_DB2] == IBUS_MID_UI_TEL_OPEN) {
        if (pkt[IBUS_PKT_DB1] == IBUS_MID_MODE_REQUEST_TYPE_PHYSICAL) {
            if (ConfigGetSetting(CONFIG_SETTING_SELF_PLAY) == CONFIG_SETTING_ON) {
                IBusCommandRADCDCRequest(context->ibus, IBUS_CDC_CMD_START_PLAYING);
            }
        } else {
            if (context->mode != MID_MODE_ACTIVE) MIDMenuHome(context);
            context->mode = MID_MODE_ACTIVE;
            context->drawn = 0;
            context->pressed = MID_NO_KEY;
        }
    } else if (pkt[IBUS_PKT_DB2] != IBUS_MID_UI_TEL_CLOSE) {
        if (pkt[IBUS_PKT_DB2] == 0x00) {
            if (context->mode != MID_MODE_DISPLAY_OFF &&
                context->mode != MID_MODE_OFF
            ) {
                IBusCommandMIDSetMode(context->ibus, IBUS_DEVICE_TEL, 0x02);
            }
        } else if (context->mode != MID_MODE_OFF) {
            MIDHide(context, MID_MODE_DISPLAY_OFF);
        }
        if (
            pkt[IBUS_PKT_DB2] == IBUS_MID_UI_RADIO_OPEN &&
            context->modeChangeStatus == MID_MODE_CHANGE_PRESS
        ) {
            IBusCommandMIDButtonPress(context->ibus, IBUS_DEVICE_RAD, MID_BUTTON_MODE_PRESS);
            context->modeChangeStatus = MID_MODE_CHANGE_RELEASE;
        }
        if (pkt[IBUS_PKT_DB2] == IBUS_MID_UI_RADIO_OPEN &&
            context->ibus->cdChangerFunction == IBUS_CDC_FUNC_NOT_PLAYING &&
            ConfigGetSetting(CONFIG_SETTING_SELF_PLAY) == CONFIG_SETTING_ON
        ) {
            IBusCommandMIDMenuWriteSingle(context->ibus, MID_BUTTON_BT, "BT");
        }
    } else {
        if (context->mode == MID_MODE_ACTIVE) MIDHide(context, MID_MODE_DISPLAY_OFF);
        if (ConfigGetSetting(CONFIG_SETTING_SELF_PLAY) == CONFIG_SETTING_ON) {
            IBusCommandRADCDCRequest(context->ibus, IBUS_CDC_CMD_STOP_PLAYING);
        }
    }
}

void MIDInit(BT_t *bt, IBus_t *ibus)
{
    memset(&Context, 0, sizeof(Context));
    Context.bt = bt;
    Context.ibus = ibus;
    Context.menu.bt = bt;
    Context.menu.ibus = ibus;
    Context.menu.uiMode = CONFIG_UI_MID;
    Context.lastTempRequest = TimerGetMillis() - MID_TEMP_REQUEST_MS;
    MIDMenuInit(&Context);
    EventRegisterCallback(BT_EVENT_METADATA_UPDATE, MIDMetadata, &Context);
    EventRegisterCallback(BT_EVENT_PLAYBACK_STATUS_CHANGE, MIDPlayback, &Context);
    EventRegisterCallback(IBUS_EVENT_CD_STATUS_REQUEST, MIDIBusCDChangerStatus, &Context);
    EventRegisterCallback(IBUS_EVENT_IKE_IGNITION_STATUS, MIDIBusIgnitionStatus, &Context);
    EventRegisterCallback(IBUS_EVENT_MID_BUTTON_PRESS, MIDIBusMIDButtonPress, &Context);
    EventRegisterCallback(IBUS_EVENT_RAD_MID_DISPLAY_TEXT, MIDIIBusRADMIDDisplayUpdate, &Context);
    EventRegisterCallback(IBUS_EVENT_MID_MODE_CHANGE, MIDIBusMIDModeChange, &Context);
    EventRegisterCallback(IBUS_EVENT_IKE_BC_KEY, MIDBCPress, &Context);
    EventRegisterCallback(IBUS_EVENT_PDC_STATUS, MIDParking, &Context);
    EventRegisterCallback(IBUS_EVENT_PDC_TEXT, MIDParkingText, &Context);
    TimerRegisterScheduledTask(MIDTimerMenuWrite, &Context, MID_TIMER_MENU_WRITE_INT);
}

void MIDDestroy(void)
{
    MIDOverlayEnd(&Context);
    TimerUnregisterScheduledTask(MIDTimerMenuWrite);
    EventUnregisterCallback(BT_EVENT_METADATA_UPDATE, MIDMetadata);
    EventUnregisterCallback(BT_EVENT_PLAYBACK_STATUS_CHANGE, MIDPlayback);
    EventUnregisterCallback(IBUS_EVENT_CD_STATUS_REQUEST, MIDIBusCDChangerStatus);
    EventUnregisterCallback(IBUS_EVENT_IKE_IGNITION_STATUS, MIDIBusIgnitionStatus);
    EventUnregisterCallback(IBUS_EVENT_MID_BUTTON_PRESS, MIDIBusMIDButtonPress);
    EventUnregisterCallback(IBUS_EVENT_RAD_MID_DISPLAY_TEXT, MIDIIBusRADMIDDisplayUpdate);
    EventUnregisterCallback(IBUS_EVENT_MID_MODE_CHANGE, MIDIBusMIDModeChange);
    EventUnregisterCallback(IBUS_EVENT_IKE_BC_KEY, MIDBCPress);
    EventUnregisterCallback(IBUS_EVENT_PDC_STATUS, MIDParking);
    EventUnregisterCallback(IBUS_EVENT_PDC_TEXT, MIDParkingText);
    memset(&Context, 0, sizeof(Context));
}
