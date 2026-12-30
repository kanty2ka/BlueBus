/* Host-only register stand-ins for the USB command and UART parsing tests. */
#pragma once
#include <stdint.h>
typedef struct { uint16_t uxsta, uxtxreg; } UART;
#define __interrupt__ unused
#define auto_psv unused
#ifdef DEFINE_TEST_REGISTERS
#define REG
#else
#define REG extern
#endif
REG uint16_t T1CON, PR1, PR2, TMR2, RCON, RPOR0;
REG struct TimerBits { uint16_t TON; } T2CONbits;
REG struct IrqBits { uint16_t T2IF; } IFS0bits;
REG struct ResetBits { uint16_t BOR, CM, EXTR, IOPUWR, POR, SWR, TRAPR, WDTO; } RCONbits;
REG struct PortD { uint16_t RD0, RD4; } PORTDbits;
REG struct PortG { uint16_t RG8; } PORTGbits;
REG struct LatchB { uint16_t LATB7; } LATBbits;
REG struct LatchE { uint16_t LATE0, LATE1, LATE2, LATE3, LATE4, LATE5; } LATEbits;
REG struct LatchF { uint16_t LATF0, LATF1, LATF4, LATF5; } LATFbits;
REG struct TrisF { uint16_t TRISF0; } TRISFbits;
#undef REG
