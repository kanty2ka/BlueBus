/* USB console diagnostics. No requests originate on BLE. */
#include "cli.h"
#include "action_guard.h"
#include <stdio.h>
#include <string.h>
#include "../lib/bt/bt_bm83.h"
#include "../lib/config.h"
#include "../lib/event.h"
#include "../lib/timer.h"
#include "../lib/utils.h"

#define QUERY_TIMEOUT_MS 1200

// Microchip Audio UART Command Set 5.2.8, 5.2.44, 7.19 and 7.49.
// Length counts only event parameters, including the type for event 0x18.
typedef struct {
    const char *name;
    uint8_t command;
    uint8_t argument;
    uint8_t event;
    uint8_t length;
} BM83Query_t;

static const BM83Query_t versions[] = {
    {"FW",      BM83_CMD_READ_BTM_VERSION,     0x01, BM83_EVT_READ_BTM_VERSION_REPLY, 3},
    {"DETAIL",  BM83_CMD_READ_BTM_VERSION,     0x03, BM83_EVT_READ_BTM_VERSION_REPLY, 5},
    {"DSP",     BM83_CMD_READ_BTM_VERSION,     0x04, BM83_EVT_READ_BTM_VERSION_REPLY, 5},
    {"UART",    BM83_CMD_READ_BTM_VERSION,     0x00, BM83_EVT_READ_BTM_VERSION_REPLY, 3},
    {"IC",      BM83_CMD_READ_IC_VERSION_INFO, 0x00, BM83_EVT_REPORT_IC_VERSION_INFO, 21},
    {"PROJECT", BM83_CMD_READ_BTM_VERSION,     0x05, BM83_EVT_READ_BTM_VERSION_REPLY, 4}
};
#define VERSION_COUNT (sizeof(versions) / sizeof(versions[0]))

static const BM83Query_t classic = {
    "Classic", BM83_CMD_READ_LINK_STATUS, 0, BM83_EVT_READ_LINK_STATUS_REPLY, 7
};
static const BM83Query_t ble = {
    "BLE", BM83_CMD_LE_SIGNALING_CMD, 0, BM83_EVT_LE_SIGNALING_EVENT, 3
};

// The BM83 ACK contains only the opcode. Keep at most one query outstanding.
static const BM83Query_t *pending;
static uint8_t remaining;
static uint32_t sentAt;
static uint8_t codecSeen, codecRate, codecMode;
static uint8_t midQuery;
static char midVersion[11];

// Microchip Audio UART v2.06, 5.1.17 and 5.1.45. Only these three fixed
// requests are allowed. Never accept arbitrary utility arguments from USB.
typedef struct {
    const char *group;
    const char *action;
    uint8_t opcode, type, value;
    const char *description;
} PromptTest_t;

static const PromptTest_t promptTests[] = {
    {"VOICE", "TEST",   BM83_CMD_VOICE_PROMPT_IND,     0x01, 0x07, "Connected"},
    {"VOICE", "DIRECT", BM83_CMD_BTM_UTILITY_FUNCTION, 0x02, 0x85, "VP_CONNECTED"},
    {"TONE",  "TEST",   BM83_CMD_BTM_UTILITY_FUNCTION, 0x02, 0x03, "1 kHz, 100 ms"}
};

// Keep observing codec changes after the ACK, independently of other queries.
#define VOICE_WINDOW_MS 3000
static const PromptTest_t *voice;
static enum { ACK_MISSING, ACK_ACCEPTED, ACK_REJECTED } voiceAck;
static uint8_t voiceStatus, voiceCodec;
static uint32_t voiceSentAt;

// BTProcess runs before CLIProcess. Exclude late replies even when the main
// loop has not yet printed the end of the observation window.
static uint8_t ObservingVoice(void)
{
    return voice && (uint32_t)(TimerGetMillis() - voiceSentAt) < VOICE_WINDOW_MS;
}

uint8_t CLIVoiceTest(const CLI_t *cli, const char *group, const char *action)
{
    const PromptTest_t *request = NULL;
    uint8_t i;
    for (i = 0; i < sizeof(promptTests) / sizeof(promptTests[0]); i++) {
        if (!UtilsStricmp(group, promptTests[i].group) &&
            !UtilsStricmp(action, promptTests[i].action)) {
            request = &promptTests[i];
            break;
        }
    }
    if (!request) return 0;
    const char *blocked = UIDeviceActionBlocked(cli->bt, cli->ibus);
    if (blocked || voice) {
        CLIWrite("BM83 %s: %s\r\n", request->group, blocked ? blocked : "test pending");
        return CLI_ERROR_REPORTED;
    }
    voice = request;
    voiceAck = ACK_MISSING;
    voiceStatus = voiceCodec = 0;
    voiceSentAt = TimerGetMillis();
    if (voice->opcode == BM83_CMD_BTM_UTILITY_FUNCTION) {
        BM83CommandBTMUtilityFunction(cli->bt, voice->type, voice->value);
    } else {
        uint8_t cmd[] = {voice->opcode, voice->type, voice->value};
        BM83SendCommand(cli->bt, cmd, sizeof(cmd));
    }
    CLIWrite("BM83 %s: sent %02X %02X %02X (%s)\r\n", voice->group, voice->opcode,
        voice->type, voice->value, voice->description);
    return CLI_REPLY_SENT;
}

static void SendQuery(BT_t *bt)
{
    uint8_t cmd[] = {pending->command, pending->argument};
    sentAt = TimerGetMillis();
    if (pending == &classic) {
        BM83CommandReadLinkStatus(bt);
    } else {
        BM83SendCommand(bt, cmd, sizeof(cmd));
    }
}

static uint8_t StartQuery(BT_t *bt, const BM83Query_t *query, uint8_t count)
{
    if (pending != NULL) {
        CLIWrite("BM83 busy: waiting for %s\r\n", pending->name);
        return CLI_ERROR_REPORTED;
    }
    pending = query;
    remaining = count;
    SendQuery(bt);
    return 1;
}

uint8_t CLIQueryBM83Version(BT_t *bt, const char *field)
{
    if (field == NULL || UtilsStricmp(field, "ALL") == 0) {
        return StartQuery(bt, versions, VERSION_COUNT);
    }
    uint8_t i;
    for (i = 0; i < VERSION_COUNT; i++) {
        if (UtilsStricmp(field, versions[i].name) == 0) {
            return StartQuery(bt, &versions[i], 1);
        }
    }
    CLIWrite("Usage: BT VERSION [ALL/FW/DETAIL/DSP/UART/IC/PROJECT]\r\n");
    return CLI_ERROR_REPORTED;
}

uint8_t CLIQueryBM83Status(BT_t *bt, uint8_t le)
{
    return StartQuery(bt, le ? &ble : &classic, 1);
}

uint8_t CLIBLEQueryPending(void)
{
    return pending == &ble;
}

// A 0/3/4 request is UART/firmware detail/DSP. Return NULL if busy.
const char *CLIMIDVersion(BT_t *bt, uint8_t argument, uint8_t start)
{
    if (start) {
        if (bt->type != BT_BTM_TYPE_BM83 || pending ||
            (argument != 0 && argument != 3 && argument != 4)) return NULL;
        uint8_t index = argument == 0 ? 3 : argument - 2;
        midQuery = 1;
        strcpy(midVersion, "...");
        StartQuery(bt, &versions[index], 1);
    }
    return midVersion;
}

static void FinishQuery(BT_t *bt)
{
    EventTriggerCallback(UI_EVENT_CLI_WRITE_COMPLETE, NULL);
    if (--remaining) {
        pending++;
        SendQuery(bt);
    } else {
        pending = NULL;
    }
}

// Use the main loop, not a blocking wait, so a missing reply cannot stall
// I-Bus traffic or prevent handling the next Bluetooth event.
void CLIDiagnosticsProcess(BT_t *bt)
{
    if (voice && !ObservingVoice()) {
        EventTriggerCallback(UI_EVENT_CLI_WRITE_BEFORE, NULL);
        if (voiceAck == ACK_MISSING) {
            CLIWrite("BM83 %s: ACK 0x%02X timeout\r\n", voice->group, voice->opcode);
        } else if (voiceAck == ACK_ACCEPTED && !voiceStatus &&
                   voice->opcode == BM83_CMD_VOICE_PROMPT_IND) {
            CLIWrite("BM83 VOICE: no 0x2A (optional)\r\n");
        }
        CLIWrite("BM83 %s: done%s\r\n", voice->group, voiceCodec ? "" : " (no 0x2D)");
        EventTriggerCallback(UI_EVENT_CLI_WRITE_COMPLETE, NULL);
        voice = NULL;
    }
    if (pending != NULL && (uint32_t)(TimerGetMillis() - sentAt) >= QUERY_TIMEOUT_MS) {
        if (midQuery) {
            strcpy(midVersion, "--");
            midQuery = 0;
            pending = NULL;
            return;
        }
        EventTriggerCallback(UI_EVENT_CLI_WRITE_BEFORE, NULL);
        CLIWrite("BM83 %s: timeout\r\n", pending->name);
        FinishQuery(bt);
    }
}

// A 14-byte body can contain a NUL-padded product ID or arbitrary binary data.
// UART 2.06 also returns a 22-byte variant of 0x38. Preserve the extra byte
// without assuming the offsets of the documented 21-byte layout.
static void ShowIC(const uint8_t *d, uint16_t length)
{
    const char *hex = "0123456789ABCDEF";
    char body[29];
    uint8_t i = 0;
    while (i < 14 && d[i] >= 0x20 && d[i] <= 0x7E) {
        body[i] = d[i];
        i++;
    }
    body[i] = '\0';
    uint8_t end = i;
    while (end < 14 && d[end] == 0) {
        end++;
    }
    if (!i || end != 14) {
        for (i = 0; i < 14; i++) {
            body[2 * i] = hex[d[i] >> 4];
            body[2 * i + 1] = hex[d[i] & 15];
        }
        body[28] = '\0';
    }
    if (length == 22) {
        CLIWrite("BM83 IC: %s raw=%02X %02X %02X %02X %02X %02X %02X %02X\r\n",
            body, d[14], d[15], d[16], d[17], d[18], d[19], d[20], d[21]);
    } else {
        CLIWrite("BM83 IC: %s ROM=%02X.%02X segment=%02X table=%02X.%02X DSP=%02X.%02X\r\n",
            body, d[14], d[15], d[16], d[17], d[18], d[19], d[20]);
    }
}

static void ShowReply(const uint8_t *d, uint16_t length)
{
    if (pending == &ble) {
        static const char *const states[] = {"Standby", "Advertising", "Scanning", "Connected"};
        CLIWrite("BM83 BLE: %s (%02X), Transparent UART=%s ANCS=%s (services=%02X)\r\n",
            d[1] < 4 ? states[d[1]] : "Unknown", d[1],
            (d[2] & 1) ? "active" : "inactive", (d[2] & 2) ? "active" : "inactive", d[2]);
    } else if (pending == &classic) {
        static const char *const states[] = {
            "Off", "Pairing", "Standby", "HFP", "A2DP", "SPP", "Multiple profiles"
        };
        uint8_t profiles = d[1] | d[2];
        CLIWrite("BM83 Classic: %s (%02X), A2DP=%u AVRCP=%u HFP=%u streaming=%u/%u\r\n",
            d[0] < 7 ? states[d[0]] : "Unknown", d[0], (profiles & 3) != 0,
            (profiles & 4) != 0, (profiles & 8) != 0, d[5], d[6]);
    } else if (pending->event == BM83_EVT_REPORT_IC_VERSION_INFO) {
        ShowIC(d, length);
    } else if (pending->argument == 0x05) {
        if (length == 4) {
            d++; // Tagged form starts with the requested type.
        }
        // Never forward arbitrary control characters to the terminal.
        if (d[0] >= 32 && d[0] <= 126 && d[1] >= 32 && d[1] <= 126 &&
            d[2] >= 32 && d[2] <= 126) {
            CLIWrite("BM83 PROJECT: %c%c%c\r\n", d[0], d[1], d[2]);
        } else {
            CLIWrite("BM83 PROJECT: %02X %02X %02X\r\n", d[0], d[1], d[2]);
        }
    } else if (pending->length == 5) {
        CLIWrite("BM83 %s: %02X.%02X.%02X%02X\r\n", pending->name, d[1], d[2], d[3], d[4]);
    } else {
        CLIWrite("BM83 %s: %02X.%02X\r\n", pending->name, d[1], d[2]);
    }
}

static void QueryReply(void *ctx, uint8_t *frame)
{
    static const char *const errors[] = {
        "OK", "disallowed", "unknown command", "invalid parameter", "busy", "memory full"
    };
    uint8_t observing = ObservingVoice();
    if (pending == NULL && !observing) {
        return;
    }
    // BM83Process has checked the UART header, full frame length and checksum.
    uint16_t length = (((uint16_t)frame[1] << 8) | frame[2]) - 1;
    uint8_t event = frame[BM83_OFFSET_EVENT_CODE];
    const uint8_t *d = frame + BM83_OFFSET_EVENT_DATA;
    if (observing && event == BM83_EVT_COMMAND_ACK && length == 2 && d[0] == voice->opcode) {
        // 0x13 also controls connectability. An ACK identifies only the opcode.
        EventTriggerCallback(UI_EVENT_CLI_WRITE_BEFORE, NULL);
        CLIWrite("BM83 %s: ACK 0x%02X = 0x%02X (%s)%s\r\n", voice->group, d[0], d[1],
            d[1] < 6 ? errors[d[1]] : "unknown status",
            voiceAck != ACK_MISSING ? " [multiple ACKs]" :
            d[0] == BM83_CMD_BTM_UTILITY_FUNCTION ? " [opcode only]" : "");
        EventTriggerCallback(UI_EVENT_CLI_WRITE_COMPLETE, NULL);
        voiceAck = d[1] ? ACK_REJECTED : ACK_ACCEPTED;
        return;
    }
    if (observing && event == BM83_EVT_REPORT_VOICE_PROMPT_STATUS) {
        EventTriggerCallback(UI_EVENT_CLI_WRITE_BEFORE, NULL);
        if (length == 2) {
            CLIWrite("BM83 %s: status 0x2A = 0x%02X (%s), reserved=0x%02X\r\n",
                voice->group, d[0], d[0] == 1 ? "Ready" : "reserved", d[1]);
            voiceStatus = 1;
        } else {
            CLIWrite("BM83 %s: 0x2A unexpected length %u\r\n", voice->group, length);
        }
        EventTriggerCallback(UI_EVENT_CLI_WRITE_COMPLETE, NULL);
        return;
    }
    if (pending == NULL) return;
    if (midQuery) {
        if (event == BM83_EVT_COMMAND_ACK) {
            if (length != 2 || d[0] != pending->command || !d[1]) return;
            strcpy(midVersion, "--");
        } else {
            if (event != pending->event || length != pending->length ||
                d[0] != pending->argument) return;
            if (length == 5) {
                snprintf(midVersion, sizeof(midVersion), "%02X.%02X.%02X%02X",
                    d[1], d[2], d[3], d[4]);
            } else {
                snprintf(midVersion, sizeof(midVersion), "%02X.%02X", d[1], d[2]);
            }
        }
        pending = NULL;
        midQuery = 0;
        return;
    }
    if (event == BM83_EVT_COMMAND_ACK) {
        if (length != 2 || d[0] != pending->command || d[1] == 0) {
            return; // A successful ACK is not the requested data.
        }
        EventTriggerCallback(UI_EVENT_CLI_WRITE_BEFORE, NULL);
        CLIWrite("BM83 %s: rejected (ACK %02X, %s)\r\n", pending->name, d[1],
            d[1] < 6 ? errors[d[1]] : "unknown status");
    } else {
        if (event != pending->event) {
            return;
        }
        // Ignore unrelated LE events and delayed replies for another version.
        uint8_t unavailable = event == BM83_EVT_READ_BTM_VERSION_REPLY &&
            length == 3 && d[0] == 0xFF && d[1] == 0xFF && d[2] == 0xFF;
        // MSPK2 1.3 returns just the three project letters, without type 05.
        // Do not mistake unrelated, late three-byte FW/UART replies for a project.
        uint8_t bareProject = event == BM83_EVT_READ_BTM_VERSION_REPLY &&
            pending->argument == 0x05 && length == 3 &&
            d[0] >= 'A' && d[0] <= 'Z' && d[1] >= 'A' && d[1] <= 'Z' &&
            d[2] >= 'A' && d[2] <= 'Z';
        uint8_t longIC = event == BM83_EVT_REPORT_IC_VERSION_INFO && length == 22;
        if (length && !unavailable && !bareProject &&
            (event == BM83_EVT_READ_BTM_VERSION_REPLY || pending == &ble) &&
            d[0] != pending->argument
        ) {
            return;
        }
        EventTriggerCallback(UI_EVENT_CLI_WRITE_BEFORE, NULL);
        if (unavailable) {
            CLIWrite("BM83 %s: unavailable (FF FF FF)\r\n", pending->name);
        } else if (length != pending->length && !bareProject && !longIC) {
            CLIWrite("BM83 %s: unexpected length %u (expected %u)\r\n",
                pending->name, length, pending->length);
        } else {
            ShowReply(d, length);
        }
    }
    FinishQuery(ctx);
}

static void RecordCodec(void *ctx, uint8_t *data)
{
    codecRate = data[0];
    codecMode = data[1];
    codecSeen = 1;
    if (ObservingVoice()) {
        voiceCodec = 1;
        EventTriggerCallback(UI_EVENT_CLI_WRITE_BEFORE, NULL);
        CLIWrite("BM83 %s: 0x2D %s kHz (rate=%02X mode=%02X) S/PDIF=%s\r\n",
            voice->group, CLILastCodecRate(), codecRate, codecMode, SPDIF_RST ? "enabled" : "reset");
        EventTriggerCallback(UI_EVENT_CLI_WRITE_COMPLETE, NULL);
    }
}

void CLIDiagnosticsInit(BT_t *bt)
{
    voice = NULL;
    pending = NULL;
    midQuery = 0;
    codecSeen = 0;
    if (bt->type == BT_BTM_TYPE_BM83) {
        CLIMBAInit(bt);
        EventRegisterCallback(BT_EVENT_BM83_REPLY, &QueryReply, bt);
        EventRegisterCallback(BT_EVENT_DSP_STATUS, &RecordCodec, bt);
    }
}

const char *CLILastCodecRate(void)
{
    static const char *const rates[] = {"8", "?", "16", "?", "32", "48", "44.1", "88", "96"};
    return codecSeen ? (codecRate < 9 ? rates[codecRate] : "?") : NULL;
}

void CLIShowAudio(const CLI_t *cli, uint8_t details)
{
    const IBus_t *ibus = cli->ibus;
    uint8_t input = ConfigGetSetting(CONFIG_SETTING_DSP_INPUT_SRC);
    CLIWrite("DSP input (configured): %s\r\n", input == CONFIG_SETTING_DSP_INPUT_SPDIF ?
        "Digital" : input == CONFIG_SETTING_DSP_INPUT_ANALOG ? "Analog" : "Default");
    if (!details) {
        return;
    }
    uint8_t cdc = ibus->cdChangerFunction;
    CLIWrite("Ignition=%02X CDC=%s (%02X) radio seen=%u DSP seen=%u\r\n",
        ibus->ignitionStatus, cdc == IBUS_CDC_FUNC_PLAYING ? "playing" :
        cdc == IBUS_CDC_FUNC_PAUSE ? "paused" :
        cdc == IBUS_CDC_FUNC_NOT_PLAYING ? "stopped" : "other",
        cdc, ibus->moduleStatus.RAD, ibus->moduleStatus.DSP);
    CLIWrite("Call=%s (%u) SCO=%s\r\n",
        cli->bt->callStatus == BT_CALL_INACTIVE ? "idle" : "busy", cli->bt->callStatus,
        cli->bt->scoStatus == BT_CALL_SCO_OPEN ? "open" : "closed");
    // Output latches show what the PIC requested, not actual audio or bus voltages.
    if (cli->bt->type == BT_BTM_TYPE_BM83) {
        CLIWrite("Outputs: TEL_ON=%u TEL_MUTE=%u TEL_AMP=%u S/PDIF=%s\r\n",
            TEL_ON_V2, TEL_MUTE_V2, PAM_SHDN, SPDIF_RST ? "enabled" : "reset");
        if (codecSeen) {
            CLIWrite("BM83 last codec: %s kHz (rate=%02X mode=%02X)\r\n",
                CLILastCodecRate(), codecRate, codecMode);
        } else {
            CLIWrite("BM83 last codec: no report\r\n");
        }
    } else {
        CLIWrite("Outputs: TEL_ON=%u TEL_MUTE=%u TEL_AMP=%u\r\n",
            TEL_ON_V1, TEL_MUTE_V1, PAM_SHDN);
    }
}

void CLIShowKey(const IBus_t *ibus)
{
    // Never equate a radio remote slot with an EWS key or a person's identity.
    if (ibus->lastUnlock) {
        CLIWrite("GM last unlock: slot=%u raw=%02X at %lu ms\r\n",
            (ibus->lastUnlock >> 1) & 3, ibus->lastUnlock, (unsigned long)ibus->lastUnlockTime);
    } else {
        CLIWrite("GM last unlock: not seen\r\n");
    }
    if (!ibus->ewsSeen) {
        CLIWrite("EWS last report: not seen\r\n");
    } else {
        CLIWrite("EWS last report: status=%02X raw=%02X at %lu ms",
            ibus->lastEWSStatus, ibus->lastEWSKey, (unsigned long)ibus->lastEWSTime);
        if (ibus->lastEWSStatus == 0 || ibus->lastEWSKey == 0xFF) {
            CLIWrite(" (no key)\r\n");
        } else if (ibus->lastEWSStatus == 1 || ibus->lastEWSStatus == 4) {
            CLIWrite(" (slot=%u)\r\n", ibus->lastEWSKey);
        } else {
            CLIWrite(" (unknown)\r\n");
        }
    }
}
