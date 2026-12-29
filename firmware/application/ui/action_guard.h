#ifndef UI_ACTION_GUARD_H
#define UI_ACTION_GUARD_H

#include "../lib/bt/bt_common.h"
#include "../lib/ibus.h"
#include <stddef.h>

#define UI_CONFIRM_TIMEOUT_MS 10000UL

// Check both when prompting and immediately before the confirmed action.
static inline const char *UIDeviceActionBlocked(const BT_t *bt, const IBus_t *ibus)
{
    if (bt->callStatus != BT_CALL_INACTIVE || bt->scoStatus == BT_CALL_SCO_OPEN ||
        bt->vrStatus == BT_VOICE_RECOG_ON) {
        return "Phone busy";
    }
    if (ibus->vehicleMoving) {
        return "Stop car first";
    }
    if (ibus->ignitionStatus == IBUS_IGNITION_KL50) {
        return "Not ready";
    }
    return NULL;
}

static inline const char *UIActionBlocked(const BT_t *bt, const IBus_t *ibus)
{
    const char *blocked = UIDeviceActionBlocked(bt, ibus);
    if (blocked != NULL) return blocked;
    return ibus->ignitionStatus == IBUS_IGNITION_OFF ? "Not ready" : NULL;
}

#endif
