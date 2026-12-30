/*
 * E39 MID soft keys and temporary High IKE readout.
 * Menus only have six rockers. Home, arrows and MODE use half-keys.
 * The other labels span both halves. Never send simulated button presses
 * to the cluster or simulated parking distances to either display.
 */
#include "mid.h"
#include "action_guard.h"
#include "cli.h"
#include "../lib/bt.h"
#include "../lib/bt/bt_bm83.h"
#include "../lib/bt/bt_bc127.h"
#include "../lib/config.h"
#include "../lib/event.h"
#include "../lib/timer.h"
#include <stdio.h>
#include <string.h>

#define T(deText, enText) (c->de ? (deText) : (enText))
#define TOP(...) snprintf(f->top, sizeof(f->top), __VA_ARGS__)
#define KEY(i, ...) snprintf(f->key[i], sizeof(f->key[0]), __VA_ARGS__)
#define DEFAULT_METERS (0x40 | (2 << 2) | (3 << 4))
#define SET(name) MENU_SINGLELINE_SETTING_IDX_##name
enum { COOLANT, SPEED, OIL, VOLTAGE };
enum { BC_TIME = SET(PAIRINGS) + 1 };
enum { NONE, SYNC, BOOT, PAIR, UNLINK, STOP_PAIR, BLE_ON, BLE_OFF, CLEAR, RESTORE_BT, CONNECT };
static const uint8_t durations[] = {0, 5, 10, 15, 30};

static void text(char *to, const char *from)
{
    snprintf(to, 9, "%.8s", from);
}

static void row(MIDFrame *f, const char *a, const char *b, const char *d,
                const char *e, const char *g)
{
    text(f->key[1], a);
    text(f->key[2], b);
    text(f->key[3], d);
    text(f->key[4], e);
    text(f->key[5], g);
}

static void saveByte(uint8_t address, uint8_t value)
{
    if (ConfigGetSetting(address) != value) ConfigSetSetting(address, value);
}

static uint8_t bcChoice(void)
{
    uint8_t v = ConfigGetSetting(CONFIG_MID_BC_DURATION);
    return v >= 1 && v <= 5 ? v - 1 : 2;
}

static uint8_t carGerman(void)
{
    return (ConfigGetSetting(CONFIG_SETTING_LANGUAGE) & 15) == CONFIG_SETTING_LANGUAGE_GERMAN;
}

static uint8_t meterAt(uint8_t meters, uint8_t slot)
{
    return (meters >> (slot * 2)) & 3;
}

static void cycleMeter(uint8_t *meters, uint8_t slot)
{
    uint8_t shift = slot * 2;
    uint8_t next = (meterAt(*meters, slot) + 1) & 3;
    *meters = (*meters & ~(3 << shift)) | (next << shift);
}

static void reading(MIDContext_t *c, char *out, uint8_t which, uint8_t compact)
{
    IBus_t *b = c->ibus;
    uint32_t now = TimerGetMillis();
    char value[12] = "--";
    if (which == SPEED) {
        uint8_t miles = ConfigGetDistUnit() == 1;
        if (b->speedKnown && now - b->speedLastUpdate < 5000UL) {
            uint16_t speed = miles ? UtilsConvertKmToMi(b->speedKmh) : b->speedKmh;
            snprintf(value, sizeof(value), "%u", speed);
        }
        snprintf(out, 9, "%.3s%s", value, miles ? (compact ? "mph" : " mph") :
            (compact ? "kmh" : " km/h"));
    } else if (which == VOLTAGE) {
        uint8_t v = b->batteryVoltage;
        if (v && now - b->voltageLastUpdate < 45000UL)
            snprintf(value, sizeof(value), "%u%c%u", v/10, T(',', '.'), v%10);
        snprintf(out, 9, "%.4s%sV", value, compact ? "" : " ");
    } else {
        int16_t temp = which == COOLANT ? b->coolantTemperature : b->oilTemperature;
        uint8_t fahr = ConfigGetTempUnit() == CONFIG_SETTING_TEMP_FAHRENHEIT;
        if (temp != IBUS_TEMP_UNSET) {
            if (fahr) temp = UtilsConvertCelsiusToFahrenheit(temp);
            snprintf(value, sizeof(value), "%d%c", temp, fahr ? 'F' : 'C');
        }
        const char *name = which == COOLANT ? T("KW", "ECT") : T("Oel", "Oil");
        snprintf(out, 9, "%s%s%.5s", name, compact || strlen(name)+strlen(value)>=8 ? "" : " ", value);
    }
}

static void meterRow(MIDContext_t *c, MIDFrame *f, uint8_t meters)
{
    for (uint8_t i = 0; i < 3; i++) reading(c, f->key[i+2], meterAt(meters, i), 0);
}

static uint8_t ready(const IBus_t *b)
{
    return b->ignitionStatus == IBUS_IGNITION_KLR || b->ignitionStatus == IBUS_IGNITION_KL15;
}

static uint8_t clusterFree(MIDContext_t *c)
{
    IBus_t *b = c->ibus;
    return ready(b) && !b->parkingActive && !b->checkControl &&
        b->gearPosition != IBUS_IKE_GEAR_REVERSE &&
        c->bt->callStatus == BT_CALL_INACTIVE && c->bt->scoStatus != BT_CALL_SCO_OPEN &&
        c->bt->vrStatus != BT_VOICE_RECOG_ON && ConfigGetIKEType() == IBUS_IKE_TYPE_HIGH;
}

void MIDOverlayEnd(MIDContext_t *c)
{
    c->bcArmed = 0;
    if (c->overlaySeconds && c->overlayText[0]) {
        // The PDC handler may already have taken over this same TEL line.
        if (!c->ibus->pdc.clusterShown)
            IBusCommandTELIKEDisplayClear(c->ibus);
    }
    c->overlaySeconds = c->overlayPreview = 0;
    c->overlayText[0] = 0;
}

static void overlayUpdate(MIDContext_t *c)
{
    char line[27], v[3][9];
    for (uint8_t i = 0; i < 3; i++) reading(c, v[i], meterAt(c->overlayMeters, i), 1);
    // Keep full labels wherever possible. For long combinations, e.g.
    // three 3-digit temperatures, retain the unit and shorten the label.
    if (strlen(v[0]) + strlen(v[1]) + strlen(v[2]) > 18) {
        for (uint8_t i = 0; i < 3; i++) {
            if (strlen(v[i]) > 6) {
                uint8_t label = meterAt(c->overlayMeters, i) == COOLANT && c->de ? 2 : 3;
                memmove(v[i]+1, v[i]+label, strlen(v[i]+label)+1);
            }
        }
    }
    snprintf(line, sizeof(line), "%.8s %.8s %.8s", v[0], v[1], v[2]);
    line[20] = 0;
    if (strcmp(line, c->overlayText)) {
        IBusCommandTELIKEDisplayWrite(c->ibus, line);
        strcpy(c->overlayText, line);
    }
}

static void overlayStart(MIDContext_t *c, uint8_t seconds, uint8_t meters, uint8_t preview)
{
    c->bcArmed = 0;
    if (!seconds || !clusterFree(c)) return;
    c->overlayAt = TimerGetMillis();
    c->overlaySeconds = seconds;
    c->overlayPreview = preview;
    c->overlayMeters = meters;
    overlayUpdate(c);
}

void MIDBCPress(void *ctx, uint8_t *data)
{
    (void)data;
    MIDContext_t *c = ctx;
    uint32_t now = TimerGetMillis();
    if (c->overlaySeconds || !c->bcSeconds || !clusterFree(c)) {
        MIDOverlayEnd(c);
    } else if (c->bcArmed && now - c->bcAt <= MID_BC_DOUBLE_MS) {
        overlayStart(c, c->bcSeconds, c->meters[1], 0);
    } else {
        c->bcAt = now;
        c->bcArmed = 1;
    }
}

static void changePage(MIDContext_t *c, uint8_t page)
{
    if (c->overlayPreview) MIDOverlayEnd(c);
    c->pressed = MID_NO_KEY;
    c->selected = c->preview = c->hint = 0;
    c->page = page;
    c->scrollStarted = TimerGetMillis();
}

void MIDMenuHome(MIDContext_t *c)
{
    c->depth = 0;
    changePage(c, MID_HOME);
}

void MIDMenuInit(MIDContext_t *c)
{
    MIDMenuHome(c);
    for (uint8_t i = 0; i < 2; i++) {
        uint8_t v = ConfigGetSetting(i ? CONFIG_MID_IKE_METERS : CONFIG_MID_METERS);
        c->meters[i] = (v & 0xC0) == 0x40 ? v : DEFAULT_METERS;
    }
    c->bcSeconds = durations[bcChoice()];
    c->language = ConfigGetSetting(CONFIG_MID_LANGUAGE);
    if (c->language > 2) c->language = 0;
    c->de = c->language ? c->language == 1 : carGerman();
}

static void enter(MIDContext_t *c, uint8_t page)
{
    if (c->depth >= sizeof(c->history)) return;
    c->history[c->depth++] = c->page;
    changePage(c, page);
}

static void back(MIDContext_t *c)
{
    uint8_t dac = c->page == MID_EDIT && c->setting == SET(AUDIO_DAC_GAIN);
    changePage(c, c->depth ? c->history[--c->depth] : MID_HOME);
    if (dac) { // DAC is nested under the saved analog input
        c->setting = SET(AUDIO_DSP);
        c->value = ConfigGetSetting(CONFIG_SETTING_DSP_INPUT_SRC);
        if (c->value > CONFIG_SETTING_DSP_INPUT_ANALOG) c->value = 0;
    }
}

static void result(MIDContext_t *c, const char *message, uint8_t action)
{
    snprintf(c->result, sizeof(c->result), "%.24s", message);
    c->action = action;
    if (c->page == MID_CONFIRM) changePage(c, MID_RESULT);
    else enter(c, MID_RESULT);
}

static const char *blocked(MIDContext_t *c)
{
    if (ready(c->ibus) && !UIActionBlocked(c->bt, c->ibus)) return NULL;
    if (c->ibus->vehicleMoving) return T("Nur im Stand", "Stop car first");
    if (!ready(c->ibus)) return T("Zuendung pruefen", "Not ready");
    return T("Telefon aktiv", "Phone busy");
}

static void ask(MIDContext_t *c, uint8_t action)
{
    const char *reason = blocked(c);
    if (reason) {
        result(c, reason, NONE);
        return;
    }
    if (c->page != MID_CONFIRM) enter(c, MID_CONFIRM);
    c->action = action;
    c->actionStarted = TimerGetMillis();
    c->pressed = MID_NO_KEY;
    c->drawn = 0;
}

static void saveSetting(MIDContext_t *c, uint8_t index, uint8_t value)
{
    c->menu.settingIdx = index;
    c->menu.settingValue = value;
    c->menu.settingMode = MENU_SINGLELINE_SETTING_MODE_SCROLL_VALUES;
    MenuSingleLineSettingsEditSave(&c->menu);
}

static void confirm(MIDContext_t *c)
{
    const char *reason = blocked(c);
    if (reason || TimerGetMillis() - c->actionStarted >= UI_CONFIRM_TIMEOUT_MS) {
        result(c, reason ? reason : T("Zeit abgelaufen", "Timed out"), NONE);
        return;
    }
    switch (c->action) {
        case SYNC:
            EventTriggerCallback(UI_EVENT_AUDIO_SYNC, NULL);
            result(c, T("Sync angefordert", "Sync requested"), SYNC);
            break;
        case BOOT:
            MIDOverlayEnd(c);
            c->mode = MID_MODE_REBOOT;
            c->actionStarted = TimerGetMillis();
            IBusCommandMIDSetMode(c->ibus, IBUS_DEVICE_TEL, 0);
            break;
        case PAIR:
        case UNLINK:
        case STOP_PAIR: {
            uint8_t start = c->action != STOP_PAIR;
            if (start && c->bt->activeDevice.deviceId) {
                if (c->action != UNLINK) {
                    ask(c, UNLINK);
                    break;
                }
                EventTriggerCallback(UI_EVENT_CLOSE_CONNECTION, NULL);
            }
            BTCommandSetDiscoverable(c->bt, start);
            result(c, start ? T("Koppeln angefordert", "Pairing requested") :
                T("Koppeln stoppen", "Stop pairing requested"), c->action);
            break;
        }
        case BLE_ON:
        case BLE_OFF:
            BM83SetBLEEnabled(c->bt, c->action == BLE_ON);
            result(c, c->action == BLE_ON ? T("BLE angefordert", "BLE requested") :
                T("BLE aus angefordert", "BLE off requested"), c->action);
            break;
        case CLEAR:
            ask(c, RESTORE_BT);
            break;
        case RESTORE_BT:
            saveSetting(c, SET(PAIRINGS), CONFIG_SETTING_ON);
            result(c, T("BT-Reset angefordert", "BT reset requested"), RESTORE_BT);
            break;
    }
}

void MIDMenuTick(MIDContext_t *c)
{
    uint32_t now = TimerGetMillis();
    if (c->bcArmed && now - c->bcAt > MID_BC_DOUBLE_MS) c->bcArmed = 0;
    if (c->overlaySeconds) {
        if (!clusterFree(c) || now - c->overlayAt >= 1000UL * c->overlaySeconds)
            MIDOverlayEnd(c);
        else overlayUpdate(c);
    }
    if (c->page == MID_CONFIRM) {
        const char *reason = blocked(c);
        if (reason || now - c->actionStarted >= UI_CONFIRM_TIMEOUT_MS)
            result(c, reason ? reason : T("Zeit abgelaufen", "Timed out"), NONE);
    }
    IBus_t *b = c->ibus;
    uint8_t visible = c->mode == MID_MODE_ACTIVE &&
        (c->page == MID_HOME || c->page == MID_INFO || c->page == MID_METERS);
    if ((visible || c->overlaySeconds) && ready(b) && now - c->lastTempRequest >= MID_TEMP_REQUEST_MS &&
        (b->coolantTemperature == IBUS_TEMP_UNSET || now - b->coolantLastUpdate >= MID_TEMP_REQUEST_MS)) {
        c->lastTempRequest = now;
        IBusCommandIKEGetTemperature(b);
    }
}

static uint8_t countDevices(const BT_t *bt)
{
    return bt->pairedDevicesCount > BT_MAX_PAIRINGS ? BT_MAX_PAIRINGS : bt->pairedDevicesCount;
}

static uint8_t isActive(const BT_t *bt, uint8_t index)
{
    return index < countDevices(bt) && bt->activeDevice.status == BT_DEVICE_STATUS_CONNECTED &&
        bt->activeDevice.deviceIndex == index;
}

static void devices(MIDContext_t *c)
{
    enter(c, MID_DEVICES);
    if (isActive(c->bt, c->bt->activeDevice.deviceIndex)) c->selected = c->bt->activeDevice.deviceIndex;
}

static void pair(MIDContext_t *c)
{
    ask(c, c->bt->discoverable ? STOP_PAIR : c->bt->activeDevice.deviceId ? UNLINK : PAIR);
}

static uint8_t maximum(MIDContext_t *c)
{
    switch (c->setting) {
        case SET(METADATA_MODE):
        case SET(AUDIO_DSP):
        case SET(PARK_LIGHTS):
        case SET(COMFORT_LOCKS):
        case SET(COMFORT_UNLOCK): return 2;
        case SET(TEL_TCU_MODE):
        case SET(HOME_LIGHTS):
        case SET(VISUAL_PDC): return 3;
        case SET(AUDIO_DAC_GAIN): return 96;
        case SET(TEL_MIC_GAIN): return c->bt->type == BT_BTM_TYPE_BM83 ? 15 : 21;
        case SET(TEL_VOL_OFFSET): return CONFIG_SETTING_TEL_VOL_OFFSET_MAX;
        case SET(BLINKERS): return 8;
        case BC_TIME: return 4;
        default: return 1;
    }
}

static void edit(MIDContext_t *c, uint8_t index)
{
    if (index == SET(AUDIO_DSP) && !c->ibus->moduleStatus.DSP) {
        result(c, T("DSP nicht erkannt", "DSP not detected"), NONE);
        return;
    }
    enter(c, MID_EDIT);
    c->setting = index;
    c->value = index == BC_TIME ? bcChoice() : MenuSingleLineSettingRead(index);
    if (c->value > maximum(c)) c->value = 0;
    if (index == SET(BLINKERS) && !c->value) c->value = 1;
    if (index == SET(AUDIO_DAC_GAIN) && c->value < 24) c->value = 48;
}

static uint8_t wrap(uint8_t v, uint8_t size, uint8_t forward)
{
    return (v + (forward ? 1 : size-1)) % size;
}

static void adjust(MIDContext_t *c, uint8_t forward)
{
    uint8_t s = c->setting, v = c->value, max = maximum(c);
    c->hint = c->preview = 0;
    if (c->overlayPreview) MIDOverlayEnd(c);
    if (s == SET(AUDIO_DAC_GAIN)) {
        // The DAC's attenuation code is inverse to volume.
        if (forward) c->value = v > 25 ? v - 2 : 24;
        else c->value = v < 95 ? v + 2 : 96;
    } else if (s == SET(TEL_MIC_GAIN) || s == SET(TEL_VOL_OFFSET)) {
        if (forward && v < max) c->value++;
        if (!forward && v) c->value--;
    } else if (s == SET(BLINKERS)) {
        c->value = wrap(v-1, max, forward) + 1;
    } else {
        // Home lights are stored as Follow=1, Welcome=2, Both=3.
        if (s == SET(HOME_LIGHTS)) {
            static const uint8_t order[] = {0, 2, 1, 3};
            c->value = order[wrap(order[v], 4, forward)];
        } else c->value = wrap(v, max+1, forward);
    }
}

static uint8_t canGain(MIDContext_t *c)
{
    return c->setting == SET(AUDIO_DSP) && c->value == CONFIG_SETTING_DSP_INPUT_ANALOG &&
        ConfigGetSetting(CONFIG_SETTING_DSP_INPUT_SRC) == CONFIG_SETTING_DSP_INPUT_ANALOG;
}

static void applyEdit(MIDContext_t *c)
{
    uint8_t s = c->setting, v = c->value;
    if (s == SET(AUDIO_DSP) && !c->ibus->moduleStatus.DSP) {
        result(c, T("DSP nicht erkannt", "DSP not detected"), NONE);
        return;
    }
    if (s == SET(AUDIO_DAC_GAIN) && ConfigGetSetting(CONFIG_SETTING_DSP_INPUT_SRC) != CONFIG_SETTING_DSP_INPUT_ANALOG) {
        result(c, T("Nur bei Analog", "Analog only"), NONE);
        return;
    }
    if (s >= SET(TEL_HFP) && s <= SET(TEL_TCU_MODE)) {
        const char *reason = blocked(c);
        if (reason) {
            result(c, reason, NONE);
            return;
        }
    }
    if (s == SET(VISUAL_PDC) && c->ibus->parkingActive) {
        result(c, T("PDC aktiv", "PDC active"), NONE);
        return;
    }
    if (s == BC_TIME) {
        MIDOverlayEnd(c);
        saveByte(CONFIG_MID_BC_DURATION, v+1);
        c->bcSeconds = durations[v];
    } else if (MenuSingleLineSettingRead(s) != v) {
        saveSetting(c, s, v);
    }
    back(c);
    if (c->page == MID_COMFORT) c->hint = 1;
}

static void editKey(MIDContext_t *c, uint8_t key)
{
    uint8_t r = key/2;
    if (r == 1) adjust(c, key & 1);
    else if (r == 2) applyEdit(c);
    else if (r == 4 && canGain(c)) edit(c, SET(AUDIO_DAC_GAIN));
    else if (r == 4 && c->setting >= SET(BLINKERS) && c->setting <= SET(COMFORT_UNLOCK)) c->hint ^= 1;
    else if (r == 4 && c->setting == BC_TIME) {
        if (c->overlaySeconds) MIDOverlayEnd(c);
        else if (c->value && clusterFree(c)) overlayStart(c, durations[c->value], c->meters[1], 1);
    } else if (r == 4 && c->setting == SET(METADATA_MODE)) {
        c->preview ^= 1;
        c->scrollStarted = TimerGetMillis();
    } else if (r >= 4 && c->setting == SET(VISUAL_PDC) && c->value) {
        c->preview = c->preview == r ? 0 : r;
    }
}

static void mode(MIDContext_t *c)
{
    IBusCommandMIDSetMode(c->ibus, IBUS_DEVICE_TEL, 0);
    c->modeChangeStatus = MID_MODE_CHANGE_PRESS;
    c->mode = MID_MODE_DISPLAY_OFF;
    MIDMenuHome(c);
}

static void homeKey(MIDContext_t *c, uint8_t key)
{
    if (key == 0) BTCommandPlaybackToggle(c->bt);
    else if (key == 1) changePage(c, c->page == MID_HOME ? MID_INFO : MID_HOME);
    else if (key == 2) enter(c, MID_MENU);
    else if (key == 3) devices(c);
    else if (key == 11) mode(c);
    else if (c->page == MID_INFO) {
        if (key < 6) pair(c);
        else if (key < 8) MIDMenuHome(c);
        else if (key < 10) ask(c, SYNC);
    } else if (key == 10) {
        c->hideTitle ^= 1;
        c->scrollStarted = TimerGetMillis();
    } else {
        cycleMeter(&c->meters[0], key/2-2);
        saveByte(CONFIG_MID_METERS, c->meters[0]);
    }
}

static void metersKey(MIDContext_t *c, uint8_t r)
{
    if (r == 5) {
        saveByte(CONFIG_MID_METERS, c->draft[0]);
        saveByte(CONFIG_MID_IKE_METERS, c->draft[1]);
        memcpy(c->meters, c->draft, 2);
        back(c);
        return;
    }
    if (r == 1) c->target ^= 1;
    else cycleMeter(&c->draft[c->target], r-2);
    if (c->target) overlayStart(c, 5, c->draft[1], 1);
    else MIDOverlayEnd(c);
}

static void deviceKey(MIDContext_t *c, uint8_t key)
{
    uint8_t n = countDevices(c->bt);
    if (key/2 == 1 && n) c->selected = wrap(c->selected, n, key & 1);
    else if (key/2 == 2 && c->selected < n) {
        const char *reason = blocked(c);
        if (reason) result(c, reason, NONE);
        else if (isActive(c->bt, c->selected)) result(c, T("Verbunden", "Connected"), CONNECT);
        else {
            c->menu.btDeviceIndex = c->selected;
            MenuSingleLineDevicesConnect(&c->menu);
            result(c, T("Verbinde...", "Connecting..."), CONNECT);
        }
    } else if (key/2 == 3) pair(c);
    else if (key/2 == 4) enter(c, MID_PROFILES);
}

void MIDMenuKey(MIDContext_t *c, uint8_t key, uint8_t matched)
{
    if (key >= 12) return;
    uint8_t r = key/2;
    if (c->page == MID_HOME || c->page == MID_INFO) {
        homeKey(c, key);
        return;
    }
    if (r == 0) {
        back(c);
        return;
    }
    if (key == 11 && (c->page == MID_FAULTS || c->page == MID_RESULT ||
        c->page == MID_DEVICES || (c->page == MID_EDIT && c->setting != SET(VISUAL_PDC)))) {
        mode(c);
        return;
    }
    switch (c->page) {
        case MID_MENU: {
            static const uint8_t pages[] = {MID_AUDIO, MID_BT, MID_DISPLAY, MID_COMFORT, MID_SYSTEM};
            enter(c, pages[r-1]);
            break;
        }
        case MID_AUDIO:
            if (r == 1) enter(c, MID_STATUS);
            if (r == 2) ask(c, SYNC);
            if (r == 3) edit(c, SET(AUDIO_DSP));
            if (r == 4) edit(c, SET(AUTOPLAY));
            if (r == 5) edit(c, SET(LOWER_VOL_REV));
            break;
        case MID_STATUS:
            if (r == 5) ask(c, SYNC);
            else c->selected = c->selected == r ? 0 : r;
            break;
        case MID_PROFILES:
        case MID_BUS:
            c->selected = c->selected == r ? 0 : r;
            break;
        case MID_BT:
            if (r == 1) enter(c, MID_PROFILES);
            if (r == 2) devices(c);
            if (r == 3) pair(c);
            if (r == 4) enter(c, MID_PHONE);
            if (r == 5 && c->bt->type == BT_BTM_TYPE_BM83)
                ask(c, c->bt->bleState == BM83_BLE_OFF ? BLE_ON : BLE_OFF);
            break;
        case MID_DEVICES: deviceKey(c, key); break;
        case MID_PHONE:
            if (r == 1) enter(c, MID_PROFILES);
            else edit(c, SET(TEL_HFP) + r - 2);
            break;
        case MID_DISPLAY:
            if (r == 1) enter(c, MID_LANGUAGE);
            if (r == 2) edit(c, SET(METADATA_MODE));
            if (r == 3) {
                memcpy(c->draft, c->meters, 2);
                c->target = 0;
                enter(c, MID_METERS);
            }
            if (r == 4) edit(c, BC_TIME);
            if (r == 5) edit(c, SET(VISUAL_PDC));
            break;
        case MID_LANGUAGE:
            if (r <= 3) {
                c->language = r - 1;
                saveByte(CONFIG_MID_LANGUAGE, c->language);
                c->de = c->language ? c->language == 1 : carGerman();
            } else if (r == 5) MIDMenuHome(c);
            break;
        case MID_METERS: metersKey(c, r); break;
        case MID_COMFORT: edit(c, SET(BLINKERS) + r - 1); break;
        case MID_SYSTEM:
            if (r == 1) enter(c, MID_VERSION);
            if (r == 2) enter(c, MID_BUS);
            if (r == 3) ask(c, BOOT);
            if (r == 4) enter(c, MID_FAULTS);
            if (r == 5) ask(c, CLEAR);
            break;
        case MID_VERSION:
            if (r >= 3 && !CLIMIDVersion(c->bt, r == 5 ? 0 : r, 1)) {
                result(c, c->bt->type == BT_BTM_TYPE_BM83 ? T("Abfrage laeuft", "Query busy") :
                    T("Kein BM83", "No BM83"), NONE);
            } else c->selected = r;
            break;
        case MID_FAULTS:
            if (r == 1) c->selected = wrap(c->selected, 8, key & 1);
            if (r == 3) c->selected = 0;
            c->hint = r == 4 && !c->hint;
            break;
        case MID_EDIT: editKey(c, key); break;
        case MID_CONFIRM:
            if (matched && r == (c->action == RESTORE_BT ? 4 : 1)) confirm(c);
            break;
        case MID_RESULT:
            if (r == 1 && c->action != NONE) {
                uint8_t target = c->action == SYNC ? MID_STATUS : MID_PROFILES;
                back(c);
                if (c->page != target) enter(c, target);
            }
            break;
    }
}

static const char *onOff(MIDContext_t *c, uint8_t on)
{
    return on ? T("An", "On") : T("Aus", "Off");
}

static const char *dspName(MIDContext_t *c, uint8_t value)
{
    return value == CONFIG_SETTING_DSP_INPUT_SPDIF ? "Digital" :
        value == CONFIG_SETTING_DSP_INPUT_ANALOG ? "Analog" : T("Standard", "Default");
}

static void scroll(MIDContext_t *c, MIDFrame *f, uint8_t style, const char *title)
{
    uint16_t len = strlen(title), offset = 0;
    uint32_t elapsed = TimerGetMillis() - c->scrollStarted;
    if (!style || !len) {
        TOP("Bluetooth");
        return;
    }
    if (len > 24) {
        if (style == MENU_SINGLELINE_SETTING_METADATA_MODE_CHUNK) {
            offset = 24 * ((elapsed / 2500UL) % ((len+23)/24));
        } else if (style != MENU_SINGLELINE_SETTING_METADATA_MODE_STATIC) {
            uint16_t step = (elapsed / 500UL) % (len - 24 + 6);
            offset = step < 3 ? 0 : step-3;
            if (offset > len-24) offset = len-24;
        }
    }
    TOP("%.24s", title + offset);
}

static const char *pairLabel(MIDContext_t *c)
{
    return c->bt->discoverable ? T("Stopp", "Stop") : T("Koppeln", "Pair");
}

static void homeFrame(MIDContext_t *c, MIDFrame *f)
{
    BT_t *b = c->bt;
    uint8_t playing = b->playbackStatus == BT_AVRCP_STATUS_PLAYING;
    KEY(0, "%s%s", playing ? "||  " : ">   ", c->page == MID_INFO ? "Song" : "Info");
    text(f->key[1], "Menu BT ");
    if (c->page == MID_INFO) {
        char kw[9], oil[9], volt[9];
        reading(c, kw, COOLANT, 0);
        reading(c, oil, OIL, 0);
        reading(c, volt, VOLTAGE, 1);
        TOP("%.8s %.8s %.5s", kw, oil, volt);
        text(f->key[2], pairLabel(c));
        reading(c, f->key[3], SPEED, 0);
        text(f->key[4], "Sync");
        text(f->key[5], "    MODE");
    } else {
        meterRow(c, f, c->meters[0]);
        text(f->key[5], "MetaMODE");
        if (!b->activeDevice.a2dpId || c->hideTitle) TOP("Bluetooth");
        else if (!playing) TOP("%s", T("Pause", "Paused"));
        else {
            char title[BT_METADATA_FIELD_SIZE*3+9];
            snprintf(title, sizeof(title), "%.127s%s%.127s%s%.127s", b->title,
                b->title[0] && b->artist[0] ? " - " : "", b->artist,
                b->album[0] && (b->title[0] || b->artist[0]) ? " / " : "", b->album);
            scroll(c, f, ConfigGetSetting(CONFIG_SETTING_METADATA_MODE), title);
        }
    }
}

static const char *comfortHelp(MIDContext_t *c)
{
    uint8_t v = c->value;
    switch (c->setting) {
        case SET(BLINKERS): return v == 1 ? T("Nur normaler Blinker", "Standard signals only") :
            T("Blinker antippen", "Tap once to signal");
        case SET(PARK_LIGHTS): return v == 0 ? T("Nur BMW-Lichtschalter", "BMW light switch only") :
            v == 1 ? T("Nur Standlicht vorne", "Front side lights only") :
            T("Vorne + Schlusslicht", "Front + tail lights");
        case SET(HOME_LIGHTS): return v == 0 ? T("Kein Begleitlicht", "Home lights off") :
            v == 1 ? T("Zuendung aus + Tuer auf", "Ignition off + door open") :
            v == 2 ? T("Aufschliessen per Funk", "Unlock by remote") :
            T("Funk auf + Aussteigen", "Unlock + exit car");
        case SET(COMFORT_LOCKS): return v == 0 ? T("Kein Auto-Verriegeln", "No automatic locking") :
            v == 1 ? T("Ab 10 km/h abschliessen", "Lock from 10 km/h") :
            T("Ab 20 km/h abschliessen", "Lock from 20 km/h");
        default: return v == 0 ? T("Kein Auto-Entriegeln", "No automatic unlock") :
            v == 1 ? T("Pos. 1 / Radiostellung", "Pos. 1 / Accessory") :
            T("Pos. 0 / Zuendung aus", "Pos. 0 / Ignition off");
    }
}

static void settingText(MIDContext_t *c, MIDFrame *f)
{
    uint8_t v = c->value;
    const char *name = "", *value = onOff(c, v);
    char number[12];
    switch (c->setting) {
        case SET(AUTOPLAY): name = T("Autoplay bei BT", "Play on connect"); break;
        case SET(AUDIO_DSP): name = T("DSP-Eingang", "DSP input"); value = dspName(c, v); break;
        case SET(LOWER_VOL_REV): name = T("R/PDC Radio leiser", "R/PDC lower volume"); break;
        case SET(AUDIO_DAC_GAIN):
            name = T("Analogpegel", "Analog gain");
            snprintf(number, sizeof(number), "%d dB", (48 - (int)v)/2);
            value = number;
            break;
        case SET(TEL_HFP): name = T("Freisprechen", "Hands-free"); break;
        case SET(TEL_MIC_GAIN): {
            name = T("Mikrofon", "Mic gain");
            int8_t gain = c->bt->type == BT_BTM_TYPE_BM83 ? BTBM83MicGainTable[v] : BTBC127MicGainTable[v];
            snprintf(number, sizeof(number), "%d dB", gain);
            value = number;
            break;
        }
        case SET(TEL_VOL_OFFSET):
            name = T("Anrufpegel", "Call vol. offset");
            snprintf(number, sizeof(number), "+%u", v);
            value = number;
            break;
        case SET(TEL_TCU_MODE):
            name = T("Anrufmodus", "Call mode");
            value = !v ? T("Standard", "Default") : v == 1 ? "TCU" : v == 2 ? T("Ohne Mute", "No mute") : "Analog";
            break;
        case SET(METADATA_MODE):
            name = T("Lauftext", "Title scroll");
            if (v) value = v == 1 ? T("Laufend", "Smooth") : "Block";
            break;
        case BC_TIME:
            name = T("BC-Doppeldruck", "BC double press");
            if (v) {
                snprintf(number, sizeof(number), "%u s", durations[v]);
                value = number;
            }
            break;
        case SET(VISUAL_PDC):
            name = T("PDC-Anzeige", "PDC display");
            if (v) value = v == 1 ? "High IKE" : v == 2 ? "MID" : T("Beide", "Both");
            break;
        case SET(BLINKERS):
            name = T("Komfortblinken", "Tap to signal");
            snprintf(number, sizeof(number), "%ux", v);
            value = v == 1 ? onOff(c, 0) : number;
            break;
        case SET(PARK_LIGHTS):
            name = T("Standlicht", "Park lights");
            if (v) value = v == 1 ? T("Vorn", "Front") : T("Vorn+hinten", "Front+rear");
            break;
        case SET(HOME_LIGHTS):
            name = T("Begleitlicht", "Home lights");
            if (v) value = v == 1 ? T("Heimweg", "Follow me") :
                v == 2 ? T("Willkommen", "Welcome") : T("Beides", "Both");
            break;
        case SET(COMFORT_LOCKS):
            name = T("Verriegeln", "Auto lock");
            if (v) value = v == 1 ? T("ab 10 km/h", "at 10 km/h") : T("ab 20 km/h", "at 20 km/h");
            break;
        case SET(COMFORT_UNLOCK):
            name = T("Entriegeln", "Auto unlock");
            if (v) value = v == 1 ? "Pos. 1" : "Pos. 0";
            break;
    }
    if (c->page == MID_COMFORT) name = T("Gesichert", "Saved");
    char line[36];
    snprintf(line, sizeof(line), "%s  %s", name, value);
    TOP("%.24s", line);
}

static void parkingSide(MIDContext_t *c, MIDFrame *f)
{
    IBUSPDCStatus_t *p = &c->ibus->pdc;
    uint8_t front = c->preview == 4;
    uint8_t values[] = {front ? p->frontLeft : p->rearLeft,
        front ? p->frontCenterLeft : p->rearCenterLeft,
        front ? p->frontCenterRight : p->rearCenterRight,
        front ? p->frontRight : p->rearRight};
    uint8_t inches = ConfigGetDistUnit();
    char str[4][3];
    for (uint8_t i = 0; i < 4; i++) {
        uint8_t v = values[i];
        if (inches && v != 255) v = UtilsConvertCmToIn(v);
        if (!c->ibus->parkingActive || !p->valid || v > 99)
            strcpy(str[i], "--");
        else snprintf(str[i], sizeof(str[i]), "%02u", v);
    }
    TOP("%s %s %s %s %s %s", front ? T("Vorn", "Front") : T("Hinten", "Rear"),
        str[0], str[1], str[2], str[3], inches ? "in" : "cm");
}

static void editFrame(MIDContext_t *c, MIDFrame *f)
{
    const char *stop = T("Ende", "Stop");
    row(f, "<   >   ", T("Sichern", "Save"), "", "", "    MODE");
    settingText(c, f);
    if (c->setting >= SET(BLINKERS) && c->setting <= SET(COMFORT_UNLOCK)) {
        text(f->key[4], c->hint ? T("Wert", "Value") : "Info");
        if (c->hint) TOP("%s", comfortHelp(c));
    } else if (c->setting == BC_TIME) {
        if (c->value && clusterFree(c)) text(f->key[4], c->overlaySeconds ? stop : "Test");
    } else if (c->setting == SET(METADATA_MODE)) {
        text(f->key[4], c->preview ? stop : "Test");
        if (c->preview) scroll(c, f, c->value, "Nordlicht - Nachtfahrt / Lichter der Stadt");
    } else if (c->setting == SET(VISUAL_PDC)) {
        text(f->key[5], "");
        if (c->value) {
            text(f->key[4], c->preview == 4 ? stop : T("Vorne", "Front"));
            text(f->key[5], c->preview == 5 ? stop : T("Hinten", "Rear"));
            if (c->preview) parkingSide(c, f);
        }
    } else if (canGain(c)) text(f->key[4], "DAC");
}

static const char *bleLabel(MIDContext_t *c, uint8_t details)
{
    if (c->bt->type != BT_BTM_TYPE_BM83) return "--";
    switch (c->bt->bleState) {
        case BM83_BLE_OFF: return T("BLE Aus", "BLE Off");
        case BM83_BLE_STARTING: return "BLE ...";
        case BM83_BLE_ADVERTISING: return details ? T("BLE sichtbar", "BLE advertising") : T("BLE An", "BLE On");
        case BM83_BLE_CONNECTED: return details ? T("BLE verbunden", "BLE connected") : "BLE Link";
        case BM83_BLE_READY: return details ? T("BLE Daten aktiv", "BLE data ready") : T("Daten +", "Data +");
        case BM83_BLE_MBA_FAULT: return "MBA !";
        default: return "MBA";
    }
}

static void profilesFrame(MIDContext_t *c, MIDFrame *f)
{
    BT_t *b = c->bt;
    uint8_t music = !!b->activeDevice.a2dpId, keys = !!b->activeDevice.avrcpId;
    uint8_t hfp = !!b->activeDevice.hfpId, sco = b->scoStatus == BT_CALL_SCO_OPEN;
    KEY(1, "%s %c", T("Musik", "Music"), music ? '+' : '-');
    KEY(2, "%s %c", T("Tasten", "Keys"), keys ? '+' : '-');
    KEY(3, "HFP %c", hfp ? '+' : '-');
    KEY(4, "SCO %c", sco ? '+' : '-');
    text(f->key[5], bleLabel(c, 0));
    switch (c->selected) {
        case 1: TOP("A2DP %s", music ? T("Musik verbunden", "music connected") : T("nicht verbunden", "disconnected")); break;
        case 2: TOP("AVRCP %s", keys ? T("Steuerung aktiv", "controls ready") : T("nicht verbunden", "disconnected")); break;
        case 3: TOP("HFP %s", hfp ? T("Freisprechen aktiv", "hands-free active") : T("nicht verbunden", "disconnected")); break;
        case 4: TOP("SCO %s", sco ? T("Sprachkanal offen", "voice channel open") : T("Sprachkanal zu", "voice channel closed")); break;
        case 5: TOP("%s", bleLabel(c, 1)); break;
        default: {
            uint8_t id = b->activeDevice.deviceIndex;
            const char *status = isActive(b, id) ? b->pairedDevices[id].deviceName :
                b->discoverable ? T("Koppeln", "Pairing") : T("Getrennt", "Disconnected");
            TOP("Status  %.16s", status);
        }
    }
}

static void busFrame(MIDContext_t *c, MIDFrame *f)
{
    IBus_t *b = c->ibus;
    uint8_t radio = b->moduleStatus.RAD, dsp = b->moduleStatus.DSP;
    const char *yes = T("Ja", "Yes"), *no = T("Nein", "No");
    KEY(1, "RAD %s", radio ? yes : no);
    KEY(2, "DSP %s", dsp ? yes : no);
    if (c->page == MID_STATUS) {
        uint8_t bm = c->bt->type == BT_BTM_TYPE_BM83;
        uint8_t mute = bm ? TEL_MUTE_V2 : TEL_MUTE_V1;
        KEY(3, "Mute %s", onOff(c, mute));
        KEY(4, "S/PDIF %c", bm ? (SPDIF_RST ? '+' : '-') : '?');
        text(f->key[5], "Sync");
        if (c->selected == 3) TOP("BlueBus TEL-Mute %s", onOff(c, mute));
        else if (c->selected == 4) TOP("S/PDIF TX %s", !bm ? "--" : SPDIF_RST ? T("aktiv", "enabled") : "Reset");
        else TOP("Audio / DSP %s", dspName(c, ConfigGetSetting(CONFIG_SETTING_DSP_INPUT_SRC)));
    } else {
        const char *cdc = b->cdChangerFunction == IBUS_CDC_FUNC_NOT_PLAYING ? "Stop" :
            b->cdChangerFunction == IBUS_CDC_FUNC_PAUSE ? "Pause" :
            b->cdChangerFunction == IBUS_CDC_FUNC_PLAYING ? "Play" : "--";
        uint8_t ign = b->ignitionStatus;
        KEY(3, "CDC %s", b->cdChangerFunction == IBUS_CDC_FUNC_PAUSE ? "||" : cdc);
        text(f->key[4], ign == IBUS_IGNITION_OFF ? "Pos. 0" : ign == IBUS_IGNITION_KLR ? "Pos. 1" :
            ign == IBUS_IGNITION_KL15 ? "Pos. 2" : ign == IBUS_IGNITION_KL50 ? "Start" : "--");
        reading(c, f->key[5], VOLTAGE, 0);
        if (c->selected == 3) TOP("%s / %s", T("CD-Wechsler", "CD changer"), cdc);
        else if (c->selected == 4) TOP("%s / %s", T("Zuendung", "Ignition"), f->key[4]);
        else if (c->selected == 5) TOP("%s  %s", T("Bordspannung", "System voltage"), f->key[5]);
        else TOP("I-Bus / %s", T("Fahrzeugstatus", "Vehicle status"));
    }
    if (c->selected == 1 || c->selected == 2) {
        uint8_t seen = c->selected == 1 ? radio : dsp;
        TOP("%s %s", c->selected == 1 ? "Radio" : "DSP", seen ?
            T("am Bus erkannt", "seen on I-Bus") : T("nicht erkannt", "not detected"));
    }
}

static void faultsFrame(MIDContext_t *c, MIDFrame *f)
{
    static const char *const labels[][2] = {
        {"Resetgrund", "Reset cause"}, {"Letzter Fehler", "Last trap"},
        {"Taktfehler", "Clock faults"}, {"Adressfehler", "Address faults"},
        {"Stackfehler", "Stack faults"}, {"Rechenfehler", "Math faults"},
        {"NVM-Fehler", "NVM faults"}, {"Sonstige Fehler", "General faults"}
    };
    static const char *const help[][2] = {
        {"Unerwarteter Neustart", "Unexpected restart"}, {"PIC24 / Fehlercode", "PIC24 / Trap code"},
        {"PIC24 / Oszillator", "PIC24 / Oscillator"}, {"PIC24 / Adresszugriff", "PIC24 / Memory access"},
        {"PIC24 / Stapelspeicher", "PIC24 / Stack"}, {"PIC24 / Rechenoperation", "PIC24 / Math operation"},
        {"PIC24 / Datenspeicher", "PIC24 / Nonvolatile mem."}, {"PIC24 / Weitere Fehler", "PIC24 / Other faults"}
    };
    static const char *const reasons[][2] = {
        {"Kein Eintrag", "None logged"}, {"Trap", "Trap"}, {"Opcode", "Opcode"},
        {"Konfig.", "Config"}, {"MCLR", "MCLR"}, {"Watchdog", "Watchdog"}, {"Unterspannung", "Brown-out"}
    };
    uint8_t i = c->selected, lang = !c->de;
    row(f, "<   >   ", "", T("Grund", "Cause"), c->hint ? T("Wert", "Value") : "Info", "    MODE");
    KEY(2, "%u/8", i+1);
    if (c->hint) TOP("%s", help[i][lang]);
    else if (!i) {
        uint8_t reason = ConfigGetSetting(CONFIG_POR_REASON);
        TOP("%s %s", labels[i][lang], reason <= CONFIG_POR_REASON_BROWNOUT ? reasons[reason][lang] : "--");
    } else if (i == 1) {
        uint8_t trap = ConfigGetTrapLast();
        if (trap) TOP("%s 0x%02X", labels[i][lang], trap);
        else TOP("%s --", labels[i][lang]);
    } else TOP("%s %u", labels[i][lang], ConfigGetTrapCount(CONFIG_TRAP_OSC + i-2));
}

static void versionFrame(MIDContext_t *c, MIDFrame *f)
{
    row(f, "BlueBus", T("Platine", "Hardware"), "BM83", "BT-DSP", "UART");
    if (c->selected < 2) {
        char version[9];
        ConfigGetFirmwareVersionString(version);
        TOP("BlueBus %.7s %s", version, BM83_BLE_BUILD);
    } else if (c->selected == 2) {
        TOP("%s %u / MID %u", T("Platine Rev.", "Board rev."), (BOARD_VERSION_STATUS & 1) + 1, ConfigGetUIMode());
    } else {
        TOP("BM83 %s %s", c->selected == 3 ? "FW" : c->selected == 4 ? "DSP" : "UART",
            CLIMIDVersion(c->bt, 0, 0));
    }
}

static void confirmFrame(MIDContext_t *c, MIDFrame *f)
{
    const char *message = "";
    switch (c->action) {
        case SYNC: message = T("Radio + DSP abgleichen?", "Sync radio + DSP?"); break;
        case BOOT: message = T("BlueBus neu starten?", "Restart BlueBus?"); break;
        case PAIR: message = T("Neues Geraet koppeln?", "Pair new device?"); break;
        case UNLINK: message = T("Trennen und koppeln?", "Disconnect and pair?"); break;
        case STOP_PAIR: message = T("Koppeln beenden?", "Stop pairing?"); break;
        case CLEAR: message = T("Kopplungen loeschen?", "Clear paired devices?"); break;
        case RESTORE_BT: message = c->bt->type == BT_BTM_TYPE_BM83 ?
            T("BM83 + Mikro resetten?", "Reset BM83 + mic?") : T("BC127 entkoppeln?", "Unpair BC127?"); break;
        case BLE_ON: message = T("BLE bis Zuendung aus?", "BLE until ignition off?"); break;
        case BLE_OFF: message = T("BLE ausschalten?", "Disable BLE?"); break;
    }
    TOP("%s", message);
    text(f->key[0], T("Nein", "No"));
    if (c->action == RESTORE_BT) text(f->key[4], "Reset");
    else text(f->key[1], c->action == CLEAR ? T("Weiter", "Next") : T("Ja", "Yes"));
    uint32_t elapsed = TimerGetMillis() - c->actionStarted;
    KEY(5, "%u s", elapsed >= UI_CONFIRM_TIMEOUT_MS ? 0 : (unsigned)((UI_CONFIRM_TIMEOUT_MS-elapsed+999)/1000));
}

void MIDMenuFrame(MIDContext_t *c, MIDFrame *f)
{
    if (!c->language) c->de = carGerman();
    text(f->key[0], T("Zurueck", "Back"));
    switch (c->page) {
        case MID_HOME:
        case MID_INFO: homeFrame(c, f); break;
        case MID_MENU:
            TOP("BlueBus");
            row(f, "Audio", T("BT + Tel", "BT+Phone"), T("Anzeige", "Display"), T("Komfort", "Comfort"), "System");
            break;
        case MID_AUDIO:
            TOP("Audio / DSP %s", dspName(c, ConfigGetSetting(CONFIG_SETTING_DSP_INPUT_SRC)));
            row(f, "Status", "Sync", "DSP", "Autoplay", "R + PDC");
            break;
        case MID_STATUS:
        case MID_BUS: busFrame(c, f); break;
        case MID_BT:
            TOP("%s", c->bt->discoverable ? T("Kopplung aktiv", "Pairing active") :
                T("Bluetooth + Telefon", "Bluetooth + Phone"));
            row(f, "Status", T("Geraete", "Devices"), pairLabel(c), T("Telefon", "Phone"), bleLabel(c, 0));
            break;
        case MID_PROFILES: profilesFrame(c, f); break;
        case MID_DEVICES: {
            uint8_t n = countDevices(c->bt);
            if (c->selected >= n) c->selected = 0;
            if (n) TOP("%.22s%s", c->bt->pairedDevices[c->selected].deviceName,
                isActive(c->bt, c->selected) ? " *" : "");
            else TOP("%s", T("Keine Geraete", "No devices"));
            row(f, n ? "<   >   " : "", n ? T("Waehlen", "Connect") : "", pairLabel(c), "Status", "    MODE");
            break;
        }
        case MID_PHONE:
            TOP("%s", T("Telefon", "Phone"));
            row(f, "Status", T("Freispr.", "HFP"), T("Mikro", "Mic"), T("Lautst.", "Volume"), T("Modus", "Mode"));
            break;
        case MID_DISPLAY:
            TOP("%s", T("Anzeige / MID + High IKE", "Display / MID + High IKE"));
            row(f, T("Sprache", "Language"), T("Lauftext", "Scroll"), T("Werte", "Readings"), T("BC-Taste", "BC key"), "PDC");
            break;
        case MID_LANGUAGE:
            TOP("%s  %s", T("Sprache", "Language"), c->language == 1 ? "Deutsch" :
                c->language == 2 ? "English" : carGerman() ? "Auto DE" : "Auto EN");
            row(f, carGerman() ? "Auto DE" : "Auto EN", "Deutsch", "English", "", T("Start", "Home"));
            strcat(f->key[1+c->language], "*");
            break;
        case MID_METERS:
            TOP("%s / %s", c->target ? "High IKE" : "MID", T("Messwerte", "Readings"));
            text(f->key[1], c->target ? "MID >" : "IKE >");
            meterRow(c, f, c->draft[c->target]);
            text(f->key[5], T("Sichern", "Save"));
            break;
        case MID_COMFORT:
            if (c->hint && TimerGetMillis() - c->scrollStarted < 2000UL) settingText(c, f);
            else TOP("%s", T("Komfort / Licht + Tueren", "Comfort / Lights + doors"));
            row(f, T("Blinker", "Signals"), T("Standl.", "Parklamp"), T("Licht", "Lights"),
                T("Auto-Zu", "Lock"), T("Auto-Auf", "Unlock"));
            break;
        case MID_SYSTEM:
            TOP("System / BlueBus");
            row(f, "Version", "I-Bus", T("Neustart", "Restart"), T("Fehler", "Errors"), T("BT-Reset", "BT Reset"));
            break;
        case MID_VERSION: versionFrame(c, f); break;
        case MID_FAULTS: faultsFrame(c, f); break;
        case MID_EDIT: editFrame(c, f); break;
        case MID_CONFIRM: confirmFrame(c, f); break;
        case MID_RESULT:
            TOP("%s", c->result);
            if (c->action != NONE) text(f->key[1], "Status");
            text(f->key[5], "    MODE");
            break;
    }
    if (c->ibus->parkingActive && c->pdcText[0] && (c->page == MID_HOME ||
        c->page == MID_INFO || c->page == MID_DISPLAY)) TOP("%s", c->pdcText);
}
