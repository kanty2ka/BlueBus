/*
 * File: mid.c
 * Author: Ted Salmon <tass2001@gmail.com>
 * Description:
 *     Implement the MID UI Mode handler
 */
#include "mid.h"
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

void MIDInit(BT_t *bt, IBus_t *ibus)
{
    memset(&Context, 0, sizeof(MIDContext_t));
    Context.bt = bt;
    Context.ibus = ibus;
    Context.mode = MID_MODE_OFF;
    Context.displayUpdate = MID_DISPLAY_NONE;
    Context.mainDisplay = UtilsDisplayValueInit("Bluetooth", MID_DISPLAY_STATUS_OFF);
    Context.tempDisplay = UtilsDisplayValueInit("", MID_DISPLAY_STATUS_OFF);
    Context.modeChangeStatus = MID_MODE_CHANGE_OFF;
    Context.lastTempRequest = TimerGetMillis() - MID_TEMP_REQUEST_MS;
    MenuSingleLineInit(&Context.menuContext, ibus, bt);
    memset(Context.mainText, 0x00, 16);
    EventRegisterCallback(
        UI_EVENT_MAIN_DISPLAY_UPDATE,
        &MIDUIDisplayUpdateText,
        &Context
    );
    EventRegisterCallback(
        BT_EVENT_DEVICE_LINK_DISCONNECTED,
        &MIDBTDeviceDisconnected,
        &Context
    );
    EventRegisterCallback(
        BT_EVENT_METADATA_UPDATE,
        &MIDBTMetadataUpdate,
        &Context
    );
    EventRegisterCallback(
        BT_EVENT_PLAYBACK_STATUS_CHANGE,
        &MIDBTPlaybackStatus,
        &Context
    );
    EventRegisterCallback(
        IBUS_EVENT_CD_STATUS_REQUEST,
        &MIDIBusCDChangerStatus,
        &Context
    );
    EventRegisterCallback(
        IBUS_EVENT_IKE_IGNITION_STATUS,
        &MIDIBusIgnitionStatus,
        &Context
    );
    EventRegisterCallback(
        IBUS_EVENT_MID_BUTTON_PRESS,
        &MIDIBusMIDButtonPress,
        &Context
    );
    EventRegisterCallback(
        IBUS_EVENT_RAD_MID_DISPLAY_TEXT,
        &MIDIIBusRADMIDDisplayUpdate,
        &Context
    );
    EventRegisterCallback(
        IBUS_EVENT_MID_MODE_CHANGE,
        &MIDIBusMIDModeChange,
        &Context
    );
    TimerRegisterScheduledTask(
        &MIDTimerMenuWrite,
        &Context,
        MID_TIMER_MENU_WRITE_INT
    );
    Context.displayUpdateTaskId = TimerRegisterScheduledTask(
        &MIDTimerDisplay,
        &Context,
        MID_TIMER_DISPLAY_INT
    );
}

/**
 * MIDDestroy()
 *     Description:
 *         Unregister all event handlers, scheduled tasks and clear the context
 *     Params:
 *         void
 *     Returns:
 *         void
 */
void MIDDestroy()
{
    EventUnregisterCallback(UI_EVENT_MAIN_DISPLAY_UPDATE, &MIDUIDisplayUpdateText);
    EventUnregisterCallback(
        BT_EVENT_DEVICE_LINK_DISCONNECTED,
        &MIDBTDeviceDisconnected
    );
    EventUnregisterCallback(
        BT_EVENT_METADATA_UPDATE,
        &MIDBTMetadataUpdate
    );
    EventUnregisterCallback(
        BT_EVENT_PLAYBACK_STATUS_CHANGE,
        &MIDBTPlaybackStatus
    );
    EventUnregisterCallback(
        IBUS_EVENT_CD_STATUS_REQUEST,
        &MIDIBusCDChangerStatus
    );
    EventUnregisterCallback(
        IBUS_EVENT_IKE_IGNITION_STATUS,
        &MIDIBusIgnitionStatus
    );
    EventUnregisterCallback(
        IBUS_EVENT_MID_BUTTON_PRESS,
        &MIDIBusMIDButtonPress
    );
    EventUnregisterCallback(
        IBUS_EVENT_RAD_MID_DISPLAY_TEXT,
        &MIDIIBusRADMIDDisplayUpdate
    );
    EventUnregisterCallback(
        IBUS_EVENT_MID_MODE_CHANGE,
        &MIDIBusMIDModeChange
    );
    TimerUnregisterScheduledTask(&MIDTimerMenuWrite);
    TimerUnregisterScheduledTask(&MIDTimerDisplay);
    MenuSingleLineDestory();
    memset(&Context, 0, sizeof(MIDContext_t));
}

static void MIDSetMainDisplayText(
    MIDContext_t *context,
    const char *str,
    int8_t timeout
) {
    char text[UTILS_DISPLAY_TEXT_SIZE] = {0};
    if (strlen(context->mainText) != 0) {
        snprintf(
            text,
            UTILS_DISPLAY_TEXT_SIZE,
            "%s %s",
            context->mainText,
            str
        );
    } else {
        snprintf(
            text,
            UTILS_DISPLAY_TEXT_SIZE,
            "%s",
            str
        );
    }
    memset(context->mainDisplay.text, 0, UTILS_DISPLAY_TEXT_SIZE);
    UtilsStrncpy(context->mainDisplay.text, text, UTILS_DISPLAY_TEXT_SIZE);
    context->mainDisplay.length = strlen(context->mainDisplay.text);
    context->mainDisplay.index = 0;
    TimerTriggerScheduledTask(context->displayUpdateTaskId);
    context->mainDisplay.timeout = timeout;
}

static void MIDSetTempDisplayText(
    MIDContext_t *context,
    const char *str,
    int8_t timeout
) {
    char text[UTILS_DISPLAY_TEXT_SIZE] = {0};
    if (strlen(context->mainText) != 0) {
        snprintf(
            text,
            UTILS_DISPLAY_TEXT_SIZE,
            "%s %s",
            context->mainText,
            str
        );
    } else {
        snprintf(
            text,
            UTILS_DISPLAY_TEXT_SIZE,
            "%s",
            str
        );
    }
    UtilsStrncpy(context->tempDisplay.text, text, UTILS_DISPLAY_TEXT_SIZE);
    context->tempDisplay.length = strlen(context->tempDisplay.text);
    context->tempDisplay.index = 0;
    context->tempDisplay.status = MID_DISPLAY_STATUS_NEW;
    // Unlike the main display, we need to set the timeout beforehand, that way
    // the timer knows how many iterations to display the text for.
    context->tempDisplay.timeout = timeout;
    TimerTriggerScheduledTask(context->displayUpdateTaskId);
}

static void MIDRequestTemperature(MIDContext_t *context)
{
    IBus_t *ibus = context->ibus;
    uint32_t now = TimerGetMillis();
    // Most clusters broadcast updates. Ask only while the OBC page is visible
    // and the last report is missing or old. Keep LCM polling independent.
    if ((ibus->ignitionStatus == IBUS_IGNITION_KLR || ibus->ignitionStatus == IBUS_IGNITION_KL15) &&
        now - context->lastTempRequest >= MID_TEMP_REQUEST_MS &&
        (ibus->coolantTemperature == IBUS_TEMP_UNSET || now - ibus->coolantLastUpdate >= MID_TEMP_REQUEST_MS)
    ) {
        context->lastTempRequest = now;
        IBusCommandIKEGetTemperature(ibus);
    }
}

static void MIDDisplayOBC(MIDContext_t *context)
{
    context->mode = MID_MODE_OBC;
    context->displayMetadata = MID_DISPLAY_OBC;
    context->tempDisplay.status = MID_DISPLAY_STATUS_OFF;
    context->mainDisplay.timeout = 0;
    context->mainText[0] = 0;
    MenuSingleLineSetUIView(&context->menuContext, MENU_SINGLELINE_VIEW_OBC);
    IBusCommandMIDMenuWriteSingle(context->ibus, MID_BUTTON_BACK, "Back");
    MIDRequestTemperature(context);
}

static void MIDLeaveOBC(MIDContext_t *context, uint8_t mode)
{
    context->mode = mode;
    context->displayMetadata = MID_DISPLAY_METADATA_ON;
    MenuSingleLineSetUIView(&context->menuContext, MENU_SINGLELINE_VIEW_METADATA);
}

static void MIDMenuDevices(MIDContext_t *context)
{
    context->mode = MID_MODE_DEVICES;
    IBusCommandMIDMenuWriteSingle(context->ibus, MID_BUTTON_OBC, "    ");
    strncpy(context->mainText, "Devices", 8);
    MenuSingleLineDevices(&context->menuContext, 0);
    IBusCommandMIDMenuWriteSingle(context->ibus, MID_BUTTON_BACK, "Back");
    IBusCommandMIDMenuWriteSingle(context->ibus, MID_BUTTON_EDIT_SAVE, " Con");
    IBusCommandMIDMenuWriteSingle(context->ibus, MID_BUTTON_PREV_VAL, "<   ");
    IBusCommandMIDMenuWriteSingle(context->ibus, MID_BUTTON_NEXT_VAL, "   >");
    IBusCommandMIDMenuWriteSingle(context->ibus, MID_BUTTON_DEVICES_R, "   ");
    IBusCommandMIDMenuWriteSingle(context->ibus, MID_BUTTON_DEVICES_L, "   ");
}

static void MIDMenuMain(MIDContext_t *context)
{
    context->mode = MID_MODE_ACTIVE;
    context->displayMetadata = MID_DISPLAY_METADATA_ON;
    MenuSingleLineSetUIView(&context->menuContext, MENU_SINGLELINE_VIEW_METADATA);
    memset(context->mainText, 0x00, 16);
    MIDSetMainDisplayText(context, "Bluetooth", 0);
    MIDBTMetadataUpdate((void *) context, 0x00);
    // This sucks
    unsigned char mainMenuText[] = {
        0x06,
        'M','e','t','a',
        0x06,
        'S', 'e', 't', 't',
        'i', 'n', 'g', 's',
        0x06,
        'D', 'e', 'v', 'i',
        'c', 'e', 's', ' ',
    };
    IBusCommandMIDMenuWriteMany(context->ibus, 0x61, mainMenuText, sizeof(mainMenuText));
    if (context->bt->playbackStatus == BT_AVRCP_STATUS_PLAYING) {
        IBusCommandMIDMenuWriteSingle(context->ibus, MID_BUTTON_PLAYBACK, "||");
    } else {
        IBusCommandMIDMenuWriteSingle(context->ibus, MID_BUTTON_PLAYBACK, "> ");
    }
    IBusCommandMIDMenuWriteSingle(context->ibus, MID_BUTTON_PAIR, "Pair");
    IBusCommandMIDMenuWriteSingle(context->ibus, MID_BUTTON_OBC, " OBC");
    IBusCommandMIDMenuWriteSingle(context->ibus, MID_BUTTON_MODE, "MODE");
}

static uint8_t MIDConfirming(MIDContext_t *context)
{
    return context->mode == MID_MODE_CONFIRM_SYNC || context->mode == MID_MODE_CONFIRM_REBOOT ||
        context->mode == MID_MODE_CONFIRM_BLE_ON || context->mode == MID_MODE_CONFIRM_BLE_OFF;
}

static void MIDSettingsButtons(MIDContext_t *context)
{
    uint8_t confirm = MIDConfirming(context);
    uint8_t editing = context->menuContext.settingMode == MENU_SINGLELINE_SETTING_MODE_SCROLL_VALUES;
    IBus_t *ibus = context->ibus;
    IBusCommandMIDMenuWriteSingle(ibus, MID_BUTTON_EDIT_SAVE, confirm ? " OK " : (editing ? "Save" : "Edit"));
    IBusCommandMIDMenuWriteSingle(ibus, MID_BUTTON_PREV_VAL, confirm ? "    " : "<   ");
    IBusCommandMIDMenuWriteSingle(ibus, MID_BUTTON_NEXT_VAL, confirm ? "    " : "   >");
    IBusCommandMIDMenuWriteSingle(ibus, MID_BUTTON_SYNC, confirm || editing ? "    " : "Sync");
    IBusCommandMIDMenuWriteSingle(ibus, MID_BUTTON_REBOOT, confirm || editing ? "    " : "Boot");
    IBusCommandMIDMenuWriteSingle(ibus, MID_BUTTON_BLE,
        !confirm && !editing && context->bt->type == BT_BTM_TYPE_BM83 ? " BLE" : "    ");
}

static void MIDMenuSettings(MIDContext_t *context)
{
    context->mode = MID_MODE_SETTINGS;
    strncpy(context->mainText, "Settings", 9);
    MenuSingleLineSettings(&context->menuContext);
    IBusCommandMIDMenuWriteSingle(context->ibus, MID_BUTTON_BACK, "Back");
    MIDSettingsButtons(context);
}

static const char *MIDActionBlocked(MIDContext_t *context)
{
    if (context->bt->callStatus != BT_CALL_INACTIVE ||
        context->bt->scoStatus == BT_CALL_SCO_OPEN ||
        context->bt->vrStatus == BT_VOICE_RECOG_ON
    ) {
        return "Phone busy";
    }
    if (context->menuContext.vehicleSpeed != 0) {
        return "Stop car first";
    }
    if (context->ibus->ignitionStatus == IBUS_IGNITION_OFF ||
        context->ibus->ignitionStatus == IBUS_IGNITION_KL50
    ) {
        return "Not ready";
    }
    return NULL;
}

static void MIDAskAction(MIDContext_t *context, uint8_t button)
{
    const char *blocked = MIDActionBlocked(context);
    if (blocked != NULL) {
        MIDSetTempDisplayText(context, blocked, 3);
        return;
    }
    const char *prompt;
    if (button == MID_BUTTON_BLE) {
        // Remember the requested action even if USB changes the state before OK.
        uint8_t start = context->bt->bleState == BM83_BLE_OFF;
        context->mode = start ? MID_MODE_CONFIRM_BLE_ON : MID_MODE_CONFIRM_BLE_OFF;
        prompt = start ? "Start BLE?" : "Stop BLE?";
    } else {
        context->mode = button == MID_BUTTON_SYNC ? MID_MODE_CONFIRM_SYNC : MID_MODE_CONFIRM_REBOOT;
        prompt = button == MID_BUTTON_SYNC ? "Sync radio+DSP?" : "Reboot BlueBus?";
    }
    context->actionStarted = TimerGetMillis();
    // Replace scrolling text immediately, before making OK available.
    context->tempDisplay.status = MID_DISPLAY_STATUS_OFF;
    context->mainDisplay.timeout = 0;
    MIDSetMainDisplayText(context, prompt, 0);
    MIDSettingsButtons(context);
}

static void MIDFinishAction(MIDContext_t *context, uint8_t confirmed)
{
    const char *blocked = MIDActionBlocked(context);
    if (blocked != NULL || TimerGetMillis() - context->actionStarted >= MID_CONFIRM_TIMEOUT_MS) {
        confirmed = 0;
    }
    if (confirmed && context->mode == MID_MODE_CONFIRM_REBOOT) {
        // Release the TEL display and let the normal I-Bus loop send it
        // before resetting the MCU. Never set the bootloader flag.
        context->mode = MID_MODE_REBOOT;
        context->actionStarted = TimerGetMillis();
        IBusCommandMIDSetMode(context->ibus, IBUS_DEVICE_TEL, 0x00);
        return;
    }
    if (confirmed && context->mode == MID_MODE_CONFIRM_SYNC) {
        EventTriggerCallback(UI_EVENT_AUDIO_SYNC, NULL);
        MIDSetTempDisplayText(context, "Sync requested", 3);
    } else if (confirmed && (context->mode == MID_MODE_CONFIRM_BLE_ON ||
        context->mode == MID_MODE_CONFIRM_BLE_OFF)
    ) {
        uint8_t start = context->mode == MID_MODE_CONFIRM_BLE_ON;
        BM83SetBLEEnabled(context->bt, start);
        MIDSetTempDisplayText(context, start ? "BLE requested" : "BLE off", 3);
    } else if (blocked != NULL) {
        MIDSetTempDisplayText(context, blocked, 3);
    }
    context->mode = MID_MODE_SETTINGS;
    MenuSingleLineSettingsNextSetting(&context->menuContext, context->menuContext.settingIdx);
    MIDSettingsButtons(context);
}

/**
 * MIDUIDisplayUpdateText()
 *     Description:
 *         Handle updates from the menu driver
 *     Params:
 *         void *ctx - A void pointer to the MIDContext_t struct
 *         uint8_t *data - The data struct disguised as a pointer
 *     Returns:
 *         void
 */
void MIDUIDisplayUpdateText(void *ctx, uint8_t *data)
{
    MIDContext_t *context = (MIDContext_t *) ctx;
    MenuSingleLineDisplayUpdate_t *update = (MenuSingleLineDisplayUpdate_t *) data;
    if (update->type == MENU_SINGLELINE_DISPLAY_UPDATE_MAIN) {
        MIDSetMainDisplayText(context, update->text, update->timeout);
    } else if (update->type == MENU_SINGLELINE_DISPLAY_UPDATE_TEMP) {
        MIDSetTempDisplayText(context, update->text, update->timeout);
    }
}

void MIDBTDeviceDisconnected(void *ctx, unsigned char *tmp)
{
    MIDContext_t *context = (MIDContext_t *) ctx;
    if (context->mode == MID_MODE_ACTIVE) {
        MIDSetMainDisplayText(context, "", 0);
    }
}


void MIDBTMetadataUpdate(void *ctx, unsigned char *tmp)
{
    MIDContext_t *context = (MIDContext_t *) ctx;
    if (
        context->mode != MID_MODE_ACTIVE ||
        context->displayMetadata != MID_DISPLAY_METADATA_ON ||
        strlen(context->bt->title) == 0 ||
        ConfigGetSetting(CONFIG_SETTING_METADATA_MODE) == MENU_SINGLELINE_SETTING_METADATA_MODE_OFF
    ) {
        return;
    }
    char text[UTILS_DISPLAY_TEXT_SIZE] = {0};
    if (strlen(context->bt->artist) > 0 && strlen(context->bt->album) > 0) {
        snprintf(
            text,
            UTILS_DISPLAY_TEXT_SIZE,
            "%s - %s on %s",
            context->bt->title,
            context->bt->artist,
            context->bt->album
        );
    } else if (strlen(context->bt->artist) > 0) {
        snprintf(
            text,
            UTILS_DISPLAY_TEXT_SIZE,
            "%s - %s",
            context->bt->title,
            context->bt->artist
        );
    } else if (strlen(context->bt->album) > 0) {
        snprintf(
            text,
            UTILS_DISPLAY_TEXT_SIZE ,
            "%s on %s",
            context->bt->title,
            context->bt->album
        );
    } else {
        snprintf(text, UTILS_DISPLAY_TEXT_SIZE, "%s", context->bt->title);
    }
    MIDSetMainDisplayText(context, text, 3000 / MID_DISPLAY_SCROLL_SPEED);
    TimerTriggerScheduledTask(context->displayUpdateTaskId);
}

void MIDBTPlaybackStatus(void *ctx, unsigned char *tmp)
{
    MIDContext_t *context = (MIDContext_t *) ctx;
    if (context->mode != MID_MODE_ACTIVE) {
        return;
    }
    if (context->bt->playbackStatus == BT_AVRCP_STATUS_PLAYING) {
        IBusCommandMIDMenuWriteSingle(context->ibus, 0, "||");
        if (
            context->displayMetadata == MID_DISPLAY_METADATA_ON &&
            ConfigGetSetting(CONFIG_SETTING_METADATA_MODE) != MENU_SINGLELINE_SETTING_METADATA_MODE_OFF
        ) {
            if (strlen(context->bt->title) > 0) {
                MIDBTMetadataUpdate((void *) context, 0x00);
            } else {
                MIDSetMainDisplayText(context, "Bluetooth", 0);
            }
        }
        BTCommandGetMetadata(context->bt);
    } else {
        if (
            context->displayMetadata == MID_DISPLAY_METADATA_ON &&
            ConfigGetSetting(CONFIG_SETTING_METADATA_MODE) != MENU_SINGLELINE_SETTING_METADATA_MODE_OFF
        ) {
            MIDSetMainDisplayText(context, "Paused", 0);
        }
        IBusCommandMIDMenuWriteSingle(context->ibus, 0, "> ");
    }
}

void MIDIBusCDChangerStatus(void *ctx, unsigned char *pkt)
{
    MIDContext_t *context = (MIDContext_t *) ctx;
    unsigned char requestedCommand = pkt[IBUS_PKT_DB1];
    if (requestedCommand == IBUS_CDC_CMD_STOP_PLAYING) {
        if (context->mode != MID_MODE_DISPLAY_OFF &&
            context->mode != MID_MODE_OFF
        ) {
            IBusCommandMIDSetMode(context->ibus, IBUS_DEVICE_TEL, 0x00);
        }
        // Stop Playing
        context->mode = MID_MODE_OFF;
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
        if (pkt[IBUS_PKT_DB2] == 0x00) {
            BTCommandPlaybackTrackNext(context->bt);
        } else {
            BTCommandPlaybackTrackPrevious(context->bt);
        }
    }
}

/**
 * MIDIBusIgnitionStatus()
 *     Description:
 *         Ensure we drop the TEL UI when the igintion is turned off
 *         if the display is still active
 *     Params:
 *         void *ctx - A void pointer to the MIDContext_t struct
 *         uint8_t *pkt - A pointer to the ignition status
 *     Returns:
 *         void
 */
void MIDIBusIgnitionStatus(void *ctx, uint8_t *pkt)
{
    MIDContext_t *context = (MIDContext_t *) ctx;
    if (pkt[0] == IBUS_IGNITION_OFF &&
        context->mode != MID_MODE_DISPLAY_OFF &&
        context->mode != MID_MODE_OFF
    ) {
        IBusCommandMIDSetMode(context->ibus, IBUS_DEVICE_TEL, 0x00);
        context->mode = MID_MODE_OFF;
        context->modeChangeStatus = MID_MODE_CHANGE_OFF;
    }
}

void MIDIBusMIDButtonPress(void *ctx, unsigned char *pkt)
{
    MIDContext_t *context = (MIDContext_t *) ctx;
    if (pkt[IBUS_PKT_LEN] < 6 || context->mode == MID_MODE_REBOOT) {
        return;
    }
    unsigned char btnPressed = pkt[IBUS_PKT_DB3];
    if (context->mode == MID_MODE_OBC || context->mode == MID_MODE_OBC_NEW) {
        if (btnPressed == MID_BUTTON_BACK || btnPressed == MID_BUTTON_META ||
            btnPressed == MID_BUTTON_OBC
        ) {
            MIDLeaveOBC(context, MID_MODE_ACTIVE_NEW);
            return;
        }
        // Keep the remaining visible main-menu keys usable on this page.
        if (btnPressed == MID_BUTTON_SETTINGS_L || btnPressed == MID_BUTTON_SETTINGS_R ||
            btnPressed == MID_BUTTON_DEVICES_L || btnPressed == MID_BUTTON_DEVICES_R ||
            btnPressed == MID_BUTTON_PAIR || btnPressed == MID_BUTTON_MODE
        ) {
            MIDLeaveOBC(context, MID_MODE_ACTIVE);
        }
    }
    if (context->mode == MID_MODE_ACTIVE) {
        if (btnPressed == MID_BUTTON_PLAYBACK) {
            if (context->bt->playbackStatus == BT_AVRCP_STATUS_PLAYING) {
                IBusCommandMIDMenuWriteSingle(context->ibus, 0, "> ");
            } else {
                IBusCommandMIDMenuWriteSingle(context->ibus, 0, "||");
            }
            BTCommandPlaybackToggle(context->bt);
        } else if ((btnPressed == MID_BUTTON_OBC && pkt[IBUS_PKT_DST] == IBUS_DEVICE_TEL) ||
            (btnPressed == MID_BUTTON_META && context->displayMetadata == MID_DISPLAY_METADATA_OFF)
        ) {
            context->mode = MID_MODE_OBC_NEW;
        } else if (btnPressed == MID_BUTTON_META) {
            context->displayMetadata = MID_DISPLAY_METADATA_OFF;
            MIDSetMainDisplayText(context, "Bluetooth", 0);
        } else if (
            btnPressed == MID_BUTTON_SETTINGS_L ||
            btnPressed == MID_BUTTON_SETTINGS_R
        ) {
            context->mode = MID_MODE_SETTINGS_NEW;
        }  else if (
            btnPressed == MID_BUTTON_DEVICES_L ||
            btnPressed == MID_BUTTON_DEVICES_R
        ) {
            context->mode = MID_MODE_DEVICES_NEW;
        } else if (btnPressed == MID_BUTTON_PAIR) {
            // Toggle the discoverable state
            uint8_t state;
            int8_t timeout = 1500 / MID_DISPLAY_SCROLL_SPEED;
            if (context->bt->discoverable == BT_STATE_ON) {
                MIDSetTempDisplayText(context, "Pairing Off", timeout);
                state = BT_STATE_OFF;
            } else {
                MIDSetTempDisplayText(context, "Pairing On", timeout);
                state = BT_STATE_ON;
                if (context->bt->activeDevice.deviceId != 0) {
                    // To pair a new device, we must disconnect the active one
                    EventTriggerCallback(UI_EVENT_CLOSE_CONNECTION, 0x00);
                }
            }
            BTCommandSetDiscoverable(context->bt, state);
            context->mode = MID_MODE_DISPLAY_OFF;
        }
    } else if (MIDConfirming(context)) {
        // Radio keys can have the same codes. Only a separate TEL soft-key
        // release may confirm, never the action key or a repeated press.
        if (pkt[IBUS_PKT_DST] == IBUS_DEVICE_TEL &&
            (btnPressed == MID_BUTTON_BACK || btnPressed == MID_BUTTON_EDIT_SAVE)
        ) {
            MIDFinishAction(context, btnPressed == MID_BUTTON_EDIT_SAVE);
        }
        if (btnPressed != MID_BUTTON_MODE) {
            return;
        }
        context->mode = MID_MODE_DISPLAY_OFF;
    } else if (context->mode == MID_MODE_SETTINGS) {
        if (btnPressed == MID_BUTTON_BACK) {
            context->mode = MID_MODE_ACTIVE_NEW;
        } else if (btnPressed == MID_BUTTON_EDIT_SAVE) {
            MenuSingleLineSettingsEditSave(&context->menuContext);
            MIDSettingsButtons(context);
        } else if ((btnPressed == MID_BUTTON_SYNC || btnPressed == MID_BUTTON_REBOOT ||
            (btnPressed == MID_BUTTON_BLE && context->bt->type == BT_BTM_TYPE_BM83)) &&
            pkt[IBUS_PKT_DST] == IBUS_DEVICE_TEL &&
            context->menuContext.settingMode == MENU_SINGLELINE_SETTING_MODE_SCROLL_SETTINGS
        ) {
            MIDAskAction(context, btnPressed);
        }  else if (btnPressed == MID_BUTTON_PREV_VAL ||
                   btnPressed == MID_BUTTON_NEXT_VAL
        ) {
            uint8_t direction = 0x00;
            if (btnPressed == MID_BUTTON_PREV_VAL) {
                direction = 0x01;
            }
            MenuSingleLineSettingsScroll(&context->menuContext, direction);
        }
    } else if (context->mode == MID_MODE_DEVICES) {
        if (btnPressed == MID_BUTTON_BACK) {
            context->mode = MID_MODE_ACTIVE_NEW;
        } else if (btnPressed == MID_BUTTON_EDIT_SAVE) {
            MenuSingleLineDevicesConnect(&context->menuContext);
        } else if (
            btnPressed == MID_BUTTON_PREV_VAL ||
            btnPressed == MID_BUTTON_NEXT_VAL
        ) {
            MenuSingleLineDevices(&context->menuContext, btnPressed);
        }
    }
    if (btnPressed == MID_BUTTON_MODE && pkt[IBUS_PKT_DST] == IBUS_DEVICE_TEL) {
        // Close TEL UI
        IBusCommandMIDSetMode(context->ibus, IBUS_DEVICE_TEL, 0x00);
        context->modeChangeStatus = MID_MODE_CHANGE_PRESS;
    }
    if (btnPressed == MID_BUTTON_MODE &&
        pkt[IBUS_PKT_DST] == IBUS_DEVICE_RAD &&
        context->modeChangeStatus == MID_MODE_CHANGE_RELEASE
    ) {
        IBusCommandMIDButtonPress(context->ibus, IBUS_DEVICE_RAD, MID_BUTTON_MODE_RELEASE);
        context->modeChangeStatus = MID_MODE_CHANGE_OFF;
    }
    // Handle Next and Previous
    if (context->ibus->cdChangerFunction != IBUS_CDC_FUNC_NOT_PLAYING) {
        if (btnPressed == IBUS_MID_BTN_TEL_RIGHT_RELEASE) {
            BTCommandPlaybackTrackNext(context->bt);
        } else if (btnPressed == IBUS_MID_BTN_TEL_LEFT_RELEASE) {
            BTCommandPlaybackTrackPrevious(context->bt);
        }
    }
    // Hijack the "TAPE/CD/MD" button
    if (ConfigGetSetting(CONFIG_SETTING_SELF_PLAY) == CONFIG_SETTING_ON) {
        if (btnPressed == MID_BUTTON_BT || btnPressed == MID_BUTTON_MODE) {
            IBusCommandRADCDCRequest(context->ibus, IBUS_CDC_CMD_START_PLAYING);
        }
    }
}

/**
 * MIDIIBusRADMIDDisplayUpdate()
 *     Description:
 *         Handle the RAD writing to the MID.
 *     Params:
 *         void *context - A void pointer to the MIDContext_t struct
 *         unsigned char *pkt - The IBus packet
 *     Returns:
 *         void
 */
void MIDIIBusRADMIDDisplayUpdate(void *ctx, unsigned char *pkt)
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
void MIDIBusMIDModeChange(void *ctx, unsigned char *pkt)
{
    MIDContext_t *context = (MIDContext_t *) ctx;
    if (context->mode == MID_MODE_REBOOT) {
        return;
    }
    if (MIDConfirming(context) && pkt[IBUS_PKT_DB2] == IBUS_MID_UI_TEL_CLOSE) {
        context->mode = MID_MODE_DISPLAY_OFF;
    }
    if ((context->mode == MID_MODE_OBC || context->mode == MID_MODE_OBC_NEW) &&
        pkt[IBUS_PKT_DB2] != IBUS_MID_UI_TEL_OPEN && pkt[IBUS_PKT_DB2] != 0x00
    ) {
        MIDLeaveOBC(context, MID_MODE_DISPLAY_OFF);
    }
    if (pkt[IBUS_PKT_DB2] == IBUS_MID_UI_TEL_OPEN) {
        if (pkt[IBUS_PKT_DB1] == IBUS_MID_MODE_REQUEST_TYPE_PHYSICAL) {
            if (ConfigGetSetting(CONFIG_SETTING_SELF_PLAY) == CONFIG_SETTING_ON) {
                IBusCommandRADCDCRequest(context->ibus, IBUS_CDC_CMD_START_PLAYING);
            }
        } else if (context->mode == MID_MODE_OBC || context->mode == MID_MODE_OBC_NEW) {
            context->mode = MID_MODE_OBC_NEW;
        } else if (context->mode != MID_MODE_ACTIVE || context->displayMetadata != MID_DISPLAY_METADATA_OFF) {
            // A repeated TEL-open acknowledgement must not reset the Meta cycle.
            context->mode = MID_MODE_ACTIVE_NEW;
        }
    } else if (pkt[IBUS_PKT_DB2] != IBUS_MID_UI_TEL_CLOSE) {
        if (pkt[IBUS_PKT_DB2] == 0x00) {
            if (context->mode != MID_MODE_DISPLAY_OFF &&
                context->mode != MID_MODE_OFF
            ) {
                IBusCommandMIDSetMode(context->ibus, IBUS_DEVICE_TEL, 0x02);
            }
        } else if (context->mode != MID_MODE_OFF) {
            context->mode = MID_MODE_DISPLAY_OFF;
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
        // This should be 0x8F, which is "close TEL UI"
        if (ConfigGetSetting(CONFIG_SETTING_SELF_PLAY) == CONFIG_SETTING_ON) {
            IBusCommandRADCDCRequest(context->ibus, IBUS_CDC_CMD_STOP_PLAYING);
        }
    }
}

void MIDTimerMenuWrite(void *ctx)
{
    MIDContext_t *context = (MIDContext_t *) ctx;
    switch (context->mode) {
        case MID_MODE_CONFIRM_SYNC:
        case MID_MODE_CONFIRM_REBOOT:
        case MID_MODE_CONFIRM_BLE_ON:
        case MID_MODE_CONFIRM_BLE_OFF:
            if (TimerGetMillis() - context->actionStarted >= MID_CONFIRM_TIMEOUT_MS ||
                MIDActionBlocked(context) != NULL
            ) {
                MIDFinishAction(context, 0);
            }
            break;
        case MID_MODE_REBOOT:
            if (TimerGetMillis() - context->actionStarted >= MID_TIMER_MENU_WRITE_INT) {
                context->mode = MID_MODE_DISPLAY_OFF;
                if (MIDActionBlocked(context) == NULL) {
                    UtilsReset();
                }
            }
            break;
        case MID_MODE_ACTIVE_NEW:
            MIDMenuMain(context);
            break;
        case MID_MODE_SETTINGS_NEW:
            MIDMenuSettings(context);
            break;
        case MID_MODE_DEVICES_NEW:
            MIDMenuDevices(context);
            break;
        case MID_MODE_OBC_NEW:
            MIDDisplayOBC(context);
            break;
        case MID_MODE_OBC:
            MIDRequestTemperature(context);
            break;
    }
}

void MIDTimerDisplay(void *ctx)
{
    MIDContext_t *context = (MIDContext_t *) ctx;
    if (context->mode == MID_MODE_OFF ||
        context->mode == MID_MODE_DISPLAY_OFF ||
        context->mode == MID_MODE_REBOOT ||
        context->ibus->ignitionStatus == IBUS_IGNITION_OFF
    ) {
        return;
    }
    // Display the temp text, if there is any
    if (context->tempDisplay.status > MID_DISPLAY_STATUS_OFF) {
        if (context->tempDisplay.timeout == 0) {
            context->tempDisplay.status = MID_DISPLAY_STATUS_OFF;
        } else if (context->tempDisplay.timeout > 0) {
            context->tempDisplay.timeout--;
        } else if (context->tempDisplay.timeout < -1) {
            context->tempDisplay.status = MID_DISPLAY_STATUS_OFF;
        }
        if (context->tempDisplay.status == MID_DISPLAY_STATUS_NEW) {
            IBusCommandMIDDisplayText(
                context->ibus,
                context->tempDisplay.text
            );
            context->tempDisplay.status = MID_DISPLAY_STATUS_ON;
        }
        if (context->mainDisplay.length <= IBUS_MID_MAX_CHARS) {
            context->mainDisplay.index = 0;
        }
    } else {
        // Display the main text if there isn't a timeout set
        if (context->mainDisplay.timeout > 0) {
            context->mainDisplay.timeout--;
        } else {
            if (context->mainDisplay.length > IBUS_MID_MAX_CHARS) {
                char text[IBUS_MID_MAX_CHARS + 1] = {0};
                uint8_t textLength = IBUS_MID_MAX_CHARS;
                // If we start with a space, it will be ignored by the display
                // Skipping the space allows us to have "smooth" scrolling
                if (context->mainDisplay.text[context->mainDisplay.index] == 0x20 &&
                    context->mainDisplay.index < context->mainDisplay.length
                ) {
                    context->mainDisplay.index++;
                }
                uint8_t idxEnd = context->mainDisplay.index + textLength;
                // Prevent strncpy() from going out of bounds
                if (idxEnd >= context->mainDisplay.length) {
                    textLength = context->mainDisplay.length - context->mainDisplay.index;
                    idxEnd = context->mainDisplay.index + textLength;
                }
                UtilsStrncpy(
                    text,
                    &context->mainDisplay.text[context->mainDisplay.index],
                    textLength + 1
                );
                IBusCommandMIDDisplayText(context->ibus, text);
                // Pause at the beginning of the text
                if (context->mainDisplay.index == 0) {
                    context->mainDisplay.timeout = 5;
                }
                if (idxEnd >= context->mainDisplay.length) {
                    // Pause at the end of the text
                    context->mainDisplay.timeout = 2;
                    context->mainDisplay.index = 0;
                } else {
                    if (
                        ConfigGetSetting(CONFIG_SETTING_METADATA_MODE) ==
                        MENU_SINGLELINE_SETTING_METADATA_MODE_CHUNK
                    ) {
                        context->mainDisplay.timeout = 2;
                        context->mainDisplay.index += IBUS_MID_MAX_CHARS;
                    } else {
                        context->mainDisplay.index++;
                    }
                }
            } else {
                if (context->mainDisplay.index == 0) {
                    IBusCommandMIDDisplayText(
                        context->ibus,
                        context->mainDisplay.text
                    );
                }
                context->mainDisplay.index = 1;
            }
        }
    }
}
