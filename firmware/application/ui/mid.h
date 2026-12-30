/*
 * File: mid.h
 * Author: Ted Salmon <tass2001@gmail.com>
 * Description:
 *     Implement the MID UI Mode handler
 */
#ifndef MID_H
#define MID_H
#include "../lib/ibus.h"
#include "../lib/utils.h"
#include "../lib/bt/bt_common.h"
#include "menu/menu_singleline.h"

#define MID_TIMER_MENU_WRITE_INT 250
#define MID_TEMP_REQUEST_MS 15000UL
#define MID_BC_DOUBLE_MS 350UL
#define MID_NO_KEY 0xff

enum { MID_MODE_OFF, MID_MODE_DISPLAY_OFF, MID_MODE_ACTIVE, MID_MODE_REBOOT };
enum { MID_MODE_CHANGE_OFF, MID_MODE_CHANGE_PRESS, MID_MODE_CHANGE_RELEASE };
enum {
    MID_HOME, MID_INFO, MID_MENU, MID_AUDIO, MID_STATUS, MID_BT, MID_PROFILES,
    MID_DEVICES, MID_PHONE, MID_DISPLAY, MID_LANGUAGE, MID_METERS, MID_COMFORT,
    MID_SYSTEM, MID_VERSION, MID_BUS, MID_FAULTS, MID_EDIT, MID_CONFIRM, MID_RESULT
};

typedef struct {
    char top[IBUS_MID_MAX_CHARS + 1];
    char key[6][9]; // one label per rocker, four characters on each side
} MIDFrame;

typedef struct MIDContext_t {
    BT_t *bt;
    IBus_t *ibus;
    MenuSingleLineContext_t menu;
    uint8_t mode, modeChangeStatus, pressed, drawn;
    uint8_t page, history[7], depth, selected, hint, action, setting, value;
    uint8_t de, language, hideTitle, preview, target, meters[2], draft[2];
    uint8_t bcSeconds, bcArmed, overlaySeconds, overlayMeters, overlayPreview;
    uint32_t actionStarted, lastTempRequest, scrollStarted, bcAt, overlayAt;
    char pdcText[21], overlayText[21], result[25];
    MIDFrame shown;
} MIDContext_t;

void MIDInit(BT_t *, IBus_t *);
void MIDDestroy(void);
void MIDMenuInit(MIDContext_t *);
void MIDMenuHome(MIDContext_t *);
void MIDMenuKey(MIDContext_t *, uint8_t, uint8_t);
void MIDMenuFrame(MIDContext_t *, MIDFrame *);
void MIDMenuTick(MIDContext_t *);
void MIDBCPress(void *, uint8_t *);
void MIDOverlayEnd(MIDContext_t *);
#endif /* MID_H */
