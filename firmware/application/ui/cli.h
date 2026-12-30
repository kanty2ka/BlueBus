/*
 * File: cli.h
 * Author: Ted Salmon <tass2001@gmail.com>
 * Description:
 *     Implement a CLI to pass commands to the device
 */
#ifndef CLI_H
#define CLI_H
#include "../lib/bt/bt_common.h"
#include "../lib/ibus.h"
#include "../lib/pcm51xx.h"
#include "../lib/uart.h"

// Banner timeout is in seconds
#define CLI_BANNER_TIMEOUT 300
#define CLI_MSG_END_CHAR 0x0D
#define CLI_MSG_DELIMETER 0x20
#define CLI_MSG_DELETE_CHAR 0x7F
#define CLI_PROMPT "# "
#define CLI_PROMPT_LENGTH 2
#define CLI_PROMPT_TIMEOUT 250
#define CLI_REPLY_SENT 2
#define CLI_ERROR_REPORTED CLI_REPLY_SENT
/**
 * CLI_t
 *     Description:
 *         This object defines our CLI object
 *     Fields:
 *         UART_t *uart - A pointer to the UART module object
 *         BT_t *bt - A pointer to the Blueooth module object
 *         IBus_t *bt - A pointer to the IBus object
 *         uint16_t lastChar - The last character
 *         uint32_t lastLogTimestamp - Last time a log line was written
 *         uint8_t promptVisible - Whether the prompt is on the current line
 */
typedef struct CLI_t {
    UART_t *uart;
    BT_t *bt;
    IBus_t *ibus;
    uint8_t terminalReadyTaskId;
    uint16_t lastChar;
    uint32_t lastRxTimestamp;
    uint32_t lastLogTimestamp;
    uint8_t terminalReady;
    uint8_t autoMenu;
    uint8_t promptVisible;
    uint8_t syncPending;
    uint32_t syncStarted;
} CLI_t;
void CLIInit(UART_t *, BT_t *, IBus_t *);
void CLIDiagnosticsInit(BT_t *);
void CLIDiagnosticsProcess(BT_t *);
void CLIMBAInit(BT_t *);
void CLIMBAProcess(BT_t *);
uint8_t CLIMBACommand(BT_t *, const char *);
const char *CLIMBAState(void);
const char *CLISyncBlocked(void);
void CLIMenuOpen(CLI_t *);
void CLIMenuClose(CLI_t *);
uint8_t CLIMenuActive(void);
uint8_t CLIMenuCapture(const char *);
const char *CLIMenuProcess(CLI_t *);
uint8_t CLIBLEQueryPending(void);
uint8_t CLIQueryBM83Version(BT_t *, const char *);
// Share the UART query queue without writing MID responses to PuTTY.
const char *CLIMIDVersion(BT_t *, uint8_t, uint8_t);
uint8_t CLIQueryBM83Status(BT_t *, uint8_t);
uint8_t CLIVoiceTest(const CLI_t *, const char *, const char *);
void CLIShowAudio(const CLI_t *, uint8_t);
const char *CLILastCodecRate(void);
void CLIShowKey(const IBus_t *);
void CLIEventWriteBefore(void *, unsigned char *);
void CLIEventWriteComplete(void *, unsigned char *);
void CLIWrite(const char *, ...);
void CLICommandBTBC127(char **, uint8_t *, uint8_t);
void CLICommandBTBM83(char **, uint8_t *, uint8_t);
void CLIEventBTBTMAddress(void *, uint8_t *);
void CLIEventPBAPContactReceived(void *, uint8_t *);
void CLIProcess();
void CLITimerTerminalReady(void *);
#endif /* CLI_H */
