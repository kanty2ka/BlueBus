/* Single-key 80x24 USB console. All commands are local, fixed strings
 * dispatched by the ordinary CLI. No wireless or bus input selects a key. */
#include "cli.h"
#include "action_guard.h"
#include "../lib/bt/bt_bm83.h"
#include "../lib/config.h"
#include "../lib/log.h"
#include "../lib/timer.h"
#include <string.h>

#define RESET  "\033[0m"
#define GREEN  "\033[92m"
#define RED    "\033[91m"
#define YELLOW "\033[93m"
#define CYAN   "\033[96m"
#define END    RESET "\033[K\r\n"
#define COLS 76
#define LINES 10
#define CHUNK 32 // At 115200 baud transmit at most about 3 ms per main loop.

typedef enum {
    CLOSED, HOME, SYSTEM, BLUETOOTH, BLE, AUDIO, CAR, SETTINGS, LOGS, SERVICE,
    LIVE_AUDIO, LIVE_LOGS
} Page;
typedef enum { READ, ASK, SYNC, TOGGLE, STREAM, MONITOR } Action;
typedef struct {
    const char *label;
    const char *command;
    Action action;
    const char *disable;
    uint8_t setting;
} Item;

#define CMD(label, cmd) {label, cmd, READ, NULL, 0}
#define CONFIRM(label, cmd) {label, cmd, ASK, NULL, 0}
#define SWITCH(label, cmd, setting) {label, cmd " ON", TOGGLE, cmd " OFF", setting}
static const char *const titles[] = {
    "Hauptmenue", "Systeminformationen", "Bluetooth", "Bluetooth LE / Microchip",
    "Audio und DSP", "Fahrzeug und Schluessel", "Einstellungen",
    "Diagnose und Live-Logs", "Neustart und Wartung", "Audio live"
};
static const Item systemItems[] = {
    CMD("Version und Hardware", "VERSION"), CMD("Displaytyp", "GET UI"),
    CMD("Fehler und Resetgrund", "GET ERR"), CMD("DSP-Eingang", "GET DSP")
};
static const Item bluetooth[] = {
    CMD("Verbindungsstatus", "BT STATUS"), CMD("Modulversionen", "BT VERSION"),
    CMD("BT-Adresse", "BT MACID"), CONFIRM("Koppeln", "BT PAIR"),
    CONFIRM("Letztes Geraet verbinden", "BT CONN"),
    CONFIRM("Wiedergabe starten", "BT PLAY"), CMD("Pause", "BT PAUSE")
};
static const Item bc127[] = {
    CMD("Modulversion", "BT VERSION"), CMD("Freisprechen", "BT HFP"),
    CONFIRM("Koppeln", "BT PAIR")
};
static const Item ble[] = {
    CMD("MBA verbinden", "BT BLE MBA CONNECT"), CMD("MBA nur Suche", "BT BLE MBA ON"),
    CMD("MBA Status", "BT BLE MBA STAT"), CMD("MBA beenden", "BT BLE MBA OFF"),
    CMD("BLE starten (nRF)", "BT BLE CONN"), CMD("BLE Status", "BT BLE STAT"),
    CMD("BLE ausschalten", "BT BLE OFF")
};
static const Item audio[] = {
    {"Audio-Status live", NULL, MONITOR, NULL, 0},
    {"Audio Sync", "AUDIO SYNC", SYNC, NULL, 0},
    CONFIRM("DSP Digital", "SET DSP INPUT DIGITAL"),
    CONFIRM("DSP Analog", "SET DSP INPUT ANALOG"),
    CONFIRM("DSP Standard", "SET DSP INPUT DEFAULT"),
    CMD("S/PDIF-Status", "GET I2S"), CMD("DAC Diagnose", "GET DAC")
};
static const Item car[] = {
    CMD("Schluesselstatus", "GET KEY"), CMD("Audio und Zuendung", "GET AUDIO"),
    CMD("Fahrzeugkennung", "GET VIN")
};
static const Item settings[] = {
    SWITCH("Auto Power Off", "SET PWROFF", CONFIG_SETTING_AUTO_POWEROFF),
    SWITCH("Self Play", "SET SELFPLAY", CONFIG_SETTING_SELF_PLAY),
    CMD("Displaytyp", "GET UI"), CMD("DSP-Eingang", "GET DSP")
};
static const Item logs[] = {
    {"Live-Logs anzeigen", NULL, STREAM, NULL, 0},
    SWITCH("Bluetooth", "SET LOG BT", LOG_SOURCE_BT),
    SWITCH("I-Bus", "SET LOG IBUS", LOG_SOURCE_IBUS),
    SWITCH("System", "SET LOG SYS", LOG_SOURCE_SYSTEM),
    SWITCH("Anzeige", "SET LOG UI", LOG_SOURCE_UI)
};
static const Item service[] = {
    CONFIRM("BlueBus neu starten", "REBOOT"), CMD("Fehler und Resetgrund", "GET ERR")
};

static Page page;
static const Item *pending;
static const char *target;
static uint32_t askedAt, lastDraw, escapeAt;
static uint8_t dirty, drawing, changed, canConfirm, escape;
static char frame[2048], lines[LINES][COLS + 1];
static uint16_t length, sent;
static uint8_t lineCount, column;

static const Item *Items(const CLI_t *cli, uint8_t *count)
{
    uint8_t bm83 = cli->bt->type == BT_BTM_TYPE_BM83;
#define LIST(a) do { *count = sizeof(a) / sizeof((a)[0]); return a; } while (0)
    switch (page) {
        case SYSTEM: LIST(systemItems);
        case BLUETOOTH:
            if (bm83) LIST(bluetooth);
            LIST(bc127);
        case BLE:
            if (bm83) LIST(ble);
            break;
        case AUDIO: LIST(audio);
        case CAR: LIST(car);
        case SETTINGS: LIST(settings);
        case LOGS: LIST(logs);
        case SERVICE: LIST(service);
        default: break;
    }
#undef LIST
    *count = 0;
    return NULL;
}

static uint8_t Enabled(const Item *item)
{
    if (page == LOGS) {
        return (ConfigGetByte(CONFIG_SETTING_LOG_ADDRESS) >> item->setting) & 1;
    }
    return ConfigGetSetting(item->setting) == CONFIG_SETTING_ON;
}

// Capture asynchronous replies in a bounded window. Keep terminal control
// sequences out of text originating on the Bluetooth module or vehicle bus.
static void Remember(const char *text)
{
    while (*text) {
        uint8_t ch = *text++;
        if (ch == '\r') continue;
        if (ch == '\n') {
            column = 0;
            continue;
        }
        if (!column || column == COLS) {
            if (lineCount == LINES) {
                memmove(lines[0], lines[1], (LINES - 1) * sizeof(lines[0]));
            } else {
                lineCount++;
            }
            column = 0;
        }
        lines[lineCount - 1][column++] = ch >= ' ' && ch <= '~' ? ch : '?';
        lines[lineCount - 1][column] = 0;
    }
    dirty = 1;
}

uint8_t CLIMenuActive(void)
{
    return page != CLOSED;
}

uint8_t CLIMenuCapture(const char *text)
{
    if (page == CLOSED || page == LIVE_LOGS) return 0;
    if (!drawing) {
        Remember(text);
        return 1;
    }
    size_t n = strlen(text);
    if (n > sizeof(frame) - 1 - length) n = sizeof(frame) - 1 - length;
    if (memcmp(frame + length, text, n)) {
        memcpy(frame + length, text, n);
        changed = 1;
    }
    length += n;
    return 1;
}

static const char *BLEStatus(const BT_t *bt)
{
    switch (bt->bleState) {
        case BM83_BLE_STARTING: return "Start";
        case BM83_BLE_ADVERTISING: return "sichtbar";
        case BM83_BLE_CONNECTED: return "verbunden";
        case BM83_BLE_READY: return "UART aktiv";
        case BM83_BLE_MBA: return CLIMBAState();
        case BM83_BLE_MBA_STOP: return "MBA stoppt";
        case BM83_BLE_MBA_FAULT: return "MBA OFF erneut!";
        default: return "aus";
    }
}

static void Header(const CLI_t *cli)
{
    static const char *const display[] = {"?", "CD53", "Navi", "MID", "MID/Navi", "MIR", "IRIS"};
    static const char *const link[] = {"aus", "getrennt", "verbunden", "sucht"};
    char version[9];
    const BT_t *bt = cli->bt;
    uint8_t ui = ConfigGetUIMode();
    uint8_t input = ConfigGetSetting(CONFIG_SETTING_DSP_INPUT_SRC);
    uint8_t bm83 = bt->type == BT_BTM_TYPE_BM83;
    ConfigGetFirmwareVersionString(version);
    CLIWrite(RESET "\033[H" CYAN "  BlueBus   %s   " BM83_BLE_BUILD RESET "     /   %s" END,
        version, titles[page - HOME]);
    CLIWrite("  %s  |  %s  |  DSP %s  |  BT %s%s" RESET,
        bm83 ? "BM83" : "BC127", ui < sizeof(display)/sizeof(display[0]) ? display[ui] : "?",
        input == CONFIG_SETTING_DSP_INPUT_SPDIF ? "Digital" :
        input == CONFIG_SETTING_DSP_INPUT_ANALOG ? "Analog" : "Standard",
        bt->status == BT_STATUS_CONNECTED ? GREEN : YELLOW, link[bt->status]);
    if (bm83) {
        CLIWrite("  |  BLE %s%s", bt->bleState == BM83_BLE_MBA_FAULT ? RED :
            bt->bleState == BM83_BLE_READY || bt->bleState == BM83_BLE_CONNECTED ? GREEN : CYAN,
            BLEStatus(bt));
    }
    CLIWrite(END "\033[J" CYAN "  ------------------------------------------------------------------------" END);
}

static void AudioLive(const CLI_t *cli)
{
    const BT_t *bt = cli->bt;
    const IBus_t *bus = cli->ibus;
    uint8_t bm83 = bt->type == BT_BTM_TYPE_BM83;
    uint8_t muted = bm83 ? TEL_MUTE_V2 : TEL_MUTE_V1;
    uint8_t cdc = bus->cdChangerFunction;
    const char *rate = CLILastCodecRate();
    CLIWrite("  %sTEL_MUTE=%u" RESET "    TEL_ON=%u    TEL_AMP=%u" END,
        muted ? RED : GREEN, muted, bm83 ? TEL_ON_V2 : TEL_ON_V1, PAM_SHDN);
    CLIWrite("  Telefon      %s%s" RESET " (%u)    SCO %s    Sprachsteuerung %s" END,
        bt->callStatus == BT_CALL_INACTIVE ? GREEN : YELLOW,
        bt->callStatus == BT_CALL_INACTIVE ? "frei" : "belegt", bt->callStatus,
        bt->scoStatus == BT_CALL_SCO_OPEN ? "offen" : "zu", bt->vrStatus ? "an" : "aus");
    CLIWrite("  I-Bus        Zuendung %02X    Radio erkannt %u    DSP erkannt %u" END,
        bus->ignitionStatus, bus->moduleStatus.RAD, bus->moduleStatus.DSP);
    CLIWrite("  CD-Wechsler  %s (%02X)" END, cdc == IBUS_CDC_FUNC_PLAYING ? "spielt" :
        cdc == IBUS_CDC_FUNC_PAUSE ? "Pause" :
        cdc == IBUS_CDC_FUNC_NOT_PLAYING ? "gestoppt" : "unbekannt", cdc);
    if (bm83) {
        CLIWrite("  S/PDIF       %s    Letzte BM83-Rate %s%s" END,
            SPDIF_RST ? GREEN "aktiv" RESET : YELLOW "Reset" RESET, rate ? rate : "--",
            rate ? " kHz" : "");
    }
    CLIWrite(END "  [2] Audio Sync     |     PIC-Ausgaenge, Aktualisierung 1 s" END);
}

static void Draw(CLI_t *cli)
{
    uint16_t oldLength = length;
    drawing = 1;
    length = 0;
    // Leave an unchanged screen alone, even for the live status page.
    changed = 0;
    Header(cli);
    if (page == LIVE_AUDIO) {
        AudioLive(cli);
    } else {
        uint8_t count, i;
        const Item *items = Items(cli, &count);
        if (page == HOME) count = SERVICE - HOME;
        for (i = 0; i < count; i++) {
            const char *label = page == HOME ? titles[i + 1] : items[i].label;
            CLIWrite("  " CYAN "[%u]" RESET " %-26s", (unsigned)(i + 1), label);
            if (page != HOME && items[i].action == TOGGLE) {
                CLIWrite("%s", Enabled(&items[i]) ? GREEN "an " RESET : "aus");
            } else {
                CLIWrite("   ");
            }
            if (i % 2 || i + 1 == count) CLIWrite(END);
        }
        if (!count) CLIWrite(YELLOW "  BLE ist nur mit BM83 verfuegbar." END);
        if (page == BLE && count) CLIWrite("  Vor dem Moduswechsel ausschalten und auf OFF warten." END);
        if (page == LOGS) CLIWrite("  Nur die eingeschalteten Quellen erscheinen in den Live-Logs." END);
        if (page == CAR) {
            CLIWrite("  Zuendung %02X   |   Radio erkannt %u   |   DSP erkannt %u" END,
                cli->ibus->ignitionStatus, cli->ibus->moduleStatus.RAD, cli->ibus->moduleStatus.DSP);
        }
    }
    CLIWrite(END CYAN "  [0] Zurueck     [R] Aktualisieren     [Q] Kommandozeile" END);
    if (pending) {
        CLIWrite(YELLOW "  %s ausfuehren?    [J] Ja   [N] Nein   (10 s)" END, target);
        if (pending->action == SYNC) CLIWrite(YELLOW "  Lautstaerke zuerst reduzieren!" END);
    } else {
        CLIWrite("  Auswahl ohne Enter" END);
    }
    uint8_t i;
    for (i = 0; i < lineCount; i++) {
        const char *s = lines[i];
        const char *color = strstr(s, "unconfirmed") || strstr(s, "timeout") ||
            strstr(s, "ERROR") || strstr(s, "rejected") || strstr(s, "TEL_MUTE=1") ? RED :
            strstr(s, "Connected (03)") || strstr(s, "MBA: OFF") ? GREEN : RESET;
        CLIWrite("%s%s" END, color, s);
    }
    drawing = dirty = 0;
    frame[length] = 0;
    sent = changed || oldLength != length ? 0 : length;
    lastDraw = TimerGetMillis();
}

static void Cancel(CLI_t *cli)
{
    pending = NULL;
    target = NULL;
    canConfirm = cli->syncPending = 0;
    dirty = 1;
}

static void Select(CLI_t *cli, Page next)
{
    Cancel(cli);
    page = next;
    lineCount = column = escape = 0;
    length = sent = 0;
    cli->promptVisible = cli->autoMenu = 0;
    if (next == LIVE_LOGS) {
        LogSetMenuSink(NULL);
        CLIWrite(RESET "\033[2J\033[H" CYAN "  BlueBus   /   Live-Logs   [0] Zurueck   [Q] CLI" END);
    } else {
        LogSetMenuSink(&Remember);
    }
}

void CLIMenuOpen(CLI_t *cli)
{
    Select(cli, HOME);
}

void CLIMenuClose(CLI_t *cli)
{
    Cancel(cli);
    page = CLOSED;
    LogSetMenuSink(NULL);
}

// Sync must obey the exact same interlock as the text command. Other
// confirmed actions can also be used off the car at the workbench.
static const char *Blocked(CLI_t *cli, const Item *item)
{
    if (item->action == SYNC) return CLISyncBlocked();
    return UIDeviceActionBlocked(cli->bt, cli->ibus);
}

static const char *Choose(CLI_t *cli, uint8_t index)
{
    if (page == LIVE_AUDIO && index == 1) Select(cli, AUDIO);
    if (page == HOME) {
        if (index < SERVICE - HOME) Select(cli, HOME + index + 1);
        return NULL;
    }
    uint8_t count;
    const Item *items = Items(cli, &count);
    if (index >= count) return NULL;
    const Item *item = &items[index];
    lineCount = column = 0;
    dirty = 1;
    if (item->action == MONITOR) {
        Select(cli, LIVE_AUDIO);
        return NULL;
    }
    if (item->action == STREAM) {
        Select(cli, LIVE_LOGS);
        return NULL;
    }
    const char *command = item->command;
    // The WM8804 register read applies only to first generation hardware.
    if (page == AUDIO && index == 5 && cli->bt->type == BT_BTM_TYPE_BM83) {
        command = "GET AUDIO";
    }
    if (item->action == READ) {
        CLIWrite("> %s\r\n", command);
        return command;
    }
    const char *reason = Blocked(cli, item);
    if (reason) {
        CLIWrite("Gesperrt - %s\r\n", reason);
        return NULL;
    }
    pending = item;
    target = item->action == TOGGLE && Enabled(item) ? item->disable : command;
    askedAt = TimerGetMillis();
    canConfirm = 0;
    return item->action == SYNC ? command : NULL;
}

static const char *Confirm(CLI_t *cli, uint8_t key)
{
    const char *command = target;
    uint8_t sync = pending->action == SYNC;
    if (key != 'J' || !canConfirm || Blocked(cli, pending) ||
        (sync && !cli->syncPending) || TimerGetMillis() - askedAt >= UI_CONFIRM_TIMEOUT_MS) {
        Cancel(cli);
        Remember("Abgebrochen\r\n");
        return NULL;
    }
    // Consume this question once. The existing AUDIO SYNC OK parser still
    // needs its own USB confirmation flag and checks it one last time.
    pending = NULL;
    target = NULL;
    canConfirm = 0;
    if (sync) {
        page = LIVE_AUDIO;
        lineCount = column = 0;
        dirty = 1;
        return "AUDIO SYNC OK";
    }
    CLIWrite("> %s\r\n", command);
    return command;
}

static const char *Input(CLI_t *cli)
{
    volatile CharQueue_t *q = &cli->uart->rxQueue;
    uint8_t key = CharQueueGetOffset(q, 0);
    if (key >= 'a' && key <= 'z') key -= 'a' - 'A';
    // Leave the entire line in the queue, notably "bootloader\r" from the
    // USB firmware tool. Q explicitly exits for the reserved R shortcut.
    if (!escape && key && strchr("ABGHMSTV?", key)) {
        CLIMenuClose(cli);
        cli->lastChar = q->readCursor;
        CLIWrite(RESET "\r\n" CLI_PROMPT);
        cli->promptVisible = 1;
        return NULL;
    }
    CharQueueNext(q);
    cli->lastChar = q->readCursor;
    if (escape) {
        // Ignore complete PuTTY cursor/function key sequences, including digits.
        if (escape == 1) escape = (key == '[' || key == 'O') ? 2 : 0;
        else if (key >= 0x40 && key <= 0x7E) escape = 0;
        return NULL;
    }
    if (key == 0x1B) {
        escape = 1;
        escapeAt = TimerGetMillis();
        if (pending) Cancel(cli);
    } else if (key == 'Q') {
        CLIMenuClose(cli);
        CLIWrite(RESET "\r\nKommandozeile   [MENU + Enter] Hauptmenue\r\n" CLI_PROMPT);
        cli->promptVisible = 1;
    } else if (key == '\r' || key == '\n') {
        return NULL;
    } else if (pending) {
        return Confirm(cli, key);
    } else if (key == '0') {
        Select(cli, page == LIVE_AUDIO ? AUDIO : page == LIVE_LOGS ? LOGS : HOME);
    } else if (key == 'R' && page != LIVE_LOGS) {
        sent = length = 0;
        dirty = 1;
    } else if (key >= '1' && key <= '9' && page != LIVE_LOGS) {
        return Choose(cli, key - '1');
    }
    return NULL;
}

const char *CLIMenuProcess(CLI_t *cli)
{
    uint32_t now = TimerGetMillis();
    if (escape && now - escapeAt >= 100) escape = 0;
    if (pending && (now - askedAt >= UI_CONFIRM_TIMEOUT_MS || Blocked(cli, pending) ||
        (pending->action == SYNC && !cli->syncPending))) {
        Cancel(cli);
        Remember("Bestaetigung abgelaufen oder gesperrt\r\n");
    }
    if (CharQueueGetSize(&cli->uart->rxQueue)) return Input(cli);
    if (page == LIVE_LOGS) return NULL;

    // UARTSendString polls the TX FIFO. Bound the work per loop so a redraw
    // does not hold up the Bluetooth, I-Bus and scheduler processing.
    if (sent == length && (dirty || now - lastDraw >= 1000)) Draw(cli);
    if (sent < length) {
        uint16_t end = length - sent > CHUNK ? sent + CHUNK : length;
        char saved = frame[end];
        frame[end] = 0;
        UARTSendString(cli->uart, frame + sent);
        frame[end] = saved;
        sent = end;
    }
    if (pending && sent == length && !dirty && !CharQueueGetSize(&cli->uart->rxQueue)) {
        canConfirm = 1;
    }
    return NULL;
}
