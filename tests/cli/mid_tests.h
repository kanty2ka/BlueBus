/* Uses the UART, EEPROM and timer fixtures in test.c. Replay complete MID and
 * IKE packets through IBusProcess, then inspect the queued response frames. */
#include "ui/mid.h"
#include "lib/timer.h"
extern volatile Event_t EVENT_CALLBACKS[];
extern uint8_t EVENT_CALLBACKS_COUNT;
extern volatile TimerScheduledTask_t TimerRegisteredTasks[];
extern uint8_t TimerRegisteredTasksCount;
static MIDContext_t *mid;
static unsigned midFrames, clusterWrites, clusterClears;
static char cluster[21];

static void drainMID(void)
{
    while (ibus.txBufferReadIdx != ibus.txBufferWriteIdx) {
        uint8_t *p = ibus.txBuffer[ibus.txBufferReadIdx];
        unsigned len = p[1]+2;
        uint8_t crc = 0;
        assert(len >= 5 && len < IBUS_MAX_MSG_LENGTH);
        for (unsigned j = 0; j < len; j++) crc ^= p[j];
        assert(!crc);
        if (p[0] == IBUS_DEVICE_TEL && p[2] == IBUS_DEVICE_MID) {
            midFrames++;
            if (p[3] == 0x21 && p[4] == 0x40) {
                assert(len == 27 && (p[6] == 0x40 || p[6] == 0x44 || p[6] == 8));
                assert(p[11] == 5 && p[16] == 5 && p[21] == 5);
                if (p[6] == 0x40 && mid->page == MID_HOME)
                    assert(!memcmp(p+12, "Info", 4) && !memcmp(p+17, "Menu", 4));
            } else if (p[3] == 0x21) {
                assert(len == 12 && p[4] == 0xC3 && p[6] >= 0x80 && p[6] <= 0x8B);
            } else if (p[3] == 0x23) assert(len <= 31);
        }
        if (p[0] == IBUS_DEVICE_TEL && p[2] == IBUS_DEVICE_IKE && p[3] == 0x23) {
            assert(len >= 7 && len <= 27);
            memcpy(cluster, p+6, len-7);
            cluster[len-7] = 0;
            if (*cluster) clusterWrites++;
            else clusterClears++;
        }
        ibus.txBufferReadIdx = (ibus.txBufferReadIdx+1) % IBUS_TX_BUFFER_SIZE;
        ibus.txBufferReadbackIdx = ibus.txBufferReadIdx;
    }
}

static void midTick(unsigned ms)
{
    TimerCurrentMillis += ms;
    for (unsigned i = 0; i < TimerRegisteredTasksCount; i++) {
        volatile TimerScheduledTask_t *t = &TimerRegisteredTasks[i];
        if (t->context == mid && t->task) t->task(mid);
    }
    drainMID();
}

static void openMID(void)
{
    bus(0xC0,6,0xFF,0x20,0,0x8E,0);
    midTick(250);
    assert(mid->drawn);
}

static void tap(uint8_t key)
{
    bus(0xC0,6,0xC8,0x31,0x40,0,key);
    bus(0xC0,6,0xC8,0x31,0x40,0,key+0x40);
    drainMID();
}

static void bcKey(void)
{
    bus(0x80,4,0xFF,0x57,2);
    drainMID();
}

static void initMID(void)
{
    MIDInit(&bt, &ibus);
    mid = NULL;
    for (unsigned i=0; i<EVENT_CALLBACKS_COUNT; i++)
        if (EVENT_CALLBACKS[i].type == IBUS_EVENT_IKE_BC_KEY) mid = EVENT_CALLBACKS[i].context;
    assert(mid);
}

static void midTests(void)
{
    bt.type = BT_BTM_TYPE_BM83;
    bt.bleState = BM83_BLE_OFF;
    bt.vrStatus = bt.scoStatus = bt.callStatus = 0;
    bt.activeDevice.deviceIndex = 0;
    bt.activeDevice.a2dpId = 1;
    bt.playbackStatus = BT_AVRCP_STATUS_PLAYING;
    strcpy(bt.title, "Test");
    strcpy(bt.artist, "Artist");
    ConfigSetUIMode(CONFIG_UI_MID);
    ConfigSetSetting(CONFIG_SETTING_DSP_INPUT_SRC, CONFIG_SETTING_DSP_INPUT_SPDIF);
    ConfigSetSetting(CONFIG_SETTING_LANGUAGE, 0x85);
    ConfigSetSetting(CONFIG_SETTING_METADATA_MODE, 1);
    ConfigSetSetting(CONFIG_VEHICLE_TYPE_ADDRESS, 0xF0);
    ConfigSetSetting(CONFIG_SETTING_VISUAL_PDC, CONFIG_SETTING_PDC_BOTH);
    ibus.vehicleMoving = ibus.gearPosition = ibus.parkingActive = ibus.checkControl = 0;
    ibus.ignitionStatus = IBUS_IGNITION_KL15;
    ibus.coolantTemperature = ibus.oilTemperature = IBUS_TEMP_UNSET;
    ibus.batteryVoltage = ibus.speedKnown = 0;
    ibus.cdChangerFunction = IBUS_CDC_FUNC_PLAYING;
    ibus.moduleStatus.RAD = ibus.moduleStatus.DSP = 1;
    initMID();
    unsigned ee = eepromWrites;
    openMID();
    assert(mid->page == MID_HOME && midFrames == 4 && !strcmp(mid->shown.top, "Test - Artist"));
    assert(!strcmp(mid->shown.key[2], "KW --") && !strcmp(mid->shown.key[3], "Oel --"));
    midTick(250);
    assert(midFrames == 4 && eepromWrites == ee);
    bus(0x80,6,0xBF,0x19,12,92,0);
    bus(0x80,5,0xBF,0x18,0,0);
    ibus.oilTemperature = 103;
    ibus.batteryVoltage = 144;
    ibus.voltageLastUpdate = TimerCurrentMillis;
    midTick(250);
    assert(!strcmp(mid->shown.key[2], "KW 92C") && !strcmp(mid->shown.key[4], "14,4 V"));
    tap(1);
    assert(!strcmp(mid->shown.top, "KW 92C Oel 103C 14,4V") && !strcmp(mid->shown.key[3], "0 km/h"));
    unsigned before = syncs;
    tap(8);
    assert(mid->page == MID_CONFIRM);
    bus(0xC0,6,0xC8,0x31,0xC3,0,0x42); // no fresh press
    bus(0xC0,6,0x68,0x31,0xC3,0,2);
    bus(0xC0,6,0x68,0x31,0xC3,0,0x42);
    openMID();
    assert(syncs == before && mid->page == MID_CONFIRM);
    bus(0x80,5,0xBF,0x18,1,1);
    tap(2);
    assert(mid->page == MID_RESULT && syncs == before);
    bus(0x80,5,0xBF,0x18,0,1);
    tap(0); tap(8); midTick(10000); tap(2);
    assert(mid->page == MID_RESULT && syncs == before);
    tap(0); tap(8); tap(3);
    assert(mid->page == MID_RESULT && syncs == before+1);
    tap(2); assert(mid->page == MID_STATUS);
    tap(6); assert(strstr(mid->shown.top,"TEL-Mute"));
    tap(0); tap(1); assert(mid->page == MID_HOME);
    tap(4); assert(!strcmp(mid->shown.key[2],"-- km/h") && eepromWrites == ee+1);
    tap(2); tap(6); tap(2); tap(6);
    assert(!mid->de && !strcmp(mid->shown.key[0], "Back"));
    tap(4); assert(mid->de && ConfigGetSetting(CONFIG_SETTING_LANGUAGE) == 0x85);
    tap(0); tap(6); tap(2);
    assert(mid->target && mid->overlaySeconds == 5);
    tap(4); tap(0);
    assert(!mid->overlaySeconds && !ConfigGetSetting(CONFIG_MID_IKE_METERS));
    tap(6); tap(2); tap(6); tap(10);
    assert(ConfigGetSetting(CONFIG_MID_IKE_METERS) && mid->page == MID_DISPLAY);
    tap(8); tap(3); tap(4); assert(mid->bcSeconds == 15);
    tap(0); tap(9); assert(mid->page == MID_COMFORT);
    tap(4); tap(3); tap(8); assert(strstr(mid->shown.top, "vorne"));
    tap(0); assert(!ConfigGetSetting(CONFIG_SETTING_COMFORT_PARKING_LAMPS));
    tap(8); tap(3); tap(5); tap(10); tap(2); tap(4);
    assert(ConfigGetComfortLock()==1 && ConfigGetComfortUnlock()==2);
    tap(0); tap(4); tap(2); tap(3);
    assert(strstr(mid->shown.top,"A2DP"));
    tap(0); tap(10); tap(2); assert(bt.bleState == BM83_BLE_STARTING);
    tap(0); tap(10); tap(2); assert(bt.bleState == BM83_BLE_OFF);
    tap(0); tap(0); tap(10); tap(2);
    assert(!strcmp(mid->shown.top,"BlueBus 1.4.43 E39 CLI5"));
    tap(6); assert(last[3] == 8 && last[4] == 3);
    command("BT VERSION"); expect("busy");
    reply(0x18,3,1,3,0,8); midTick(250);
    assert(!strcmp(mid->shown.top,"BM83 FW 01.03.0008"));
    tap(8); reply(0x18,4,1,4,0,6); midTick(250);
    assert(!strcmp(mid->shown.top,"BM83 DSP 01.04.0006"));
    tap(10); reply(0x18,0,2,6); midTick(250);
    assert(!strcmp(mid->shown.top,"BM83 UART 02.06"));
    tap(10); TimerCurrentMillis+=1250; CLIDiagnosticsProcess(&bt); midTick(250);
    assert(!strcmp(mid->shown.top,"BM83 UART --"));
    tap(0); tap(8); ee=eepromWrites;
    for (int i=0; i<8; i++) {tap(8); tap(8); tap(3);}
    assert(!mid->selected && eepromWrites == ee);
    tap(0); tap(10); tap(2); tap(2);
    assert(mid->page==MID_CONFIRM && !strcmp(mid->shown.key[4],"Reset"));
    midTick(10001); tap(8); assert(eepromWrites==ee);
    tap(0); tap(6); tap(2);
    assert(mid->mode==MID_MODE_REBOOT);
    ibus.vehicleMoving=1;
    midTick(250); // a reset at this point would abort the test process
    assert(mid->mode==MID_MODE_DISPLAY_OFF);
    ibus.vehicleMoving=0;
    MIDDestroy(); initMID(); openMID();
    assert(mid->bcSeconds==15 && mid->de && mid->meters[0]==ConfigGetSetting(CONFIG_MID_METERS));
    bus(0xC0,6,0xFF,0x20,0,0x8F,0);
    ibus.cdChangerFunction = IBUS_CDC_FUNC_NOT_PLAYING;
    midTick(250);
    before=clusterWrites;
    bcKey(); midTick(351); bcKey();
    assert(clusterWrites==before);
    midTick(270); bcKey();
    assert(clusterWrites==before+1 && strstr(cluster,"KW92C") && strlen(cluster)<=20);
    bcKey(); assert(!*cluster);
    TimerCurrentMillis=UINT32_MAX-100;
    bcKey(); midTick(250); bcKey(); assert(*cluster);
    midTick(15000); assert(!*cluster);
    bt.scoStatus=BT_CALL_SCO_OPEN; bcKey(); bcKey(); assert(!*cluster);
    bt.scoStatus=0;
    ibus.gearPosition=IBUS_IKE_GEAR_REVERSE; bcKey(); bcKey(); assert(!*cluster);
    ibus.gearPosition=0;
    bus(0xD0,4,0x80,0x1A,0x35);
    bcKey(); bcKey(); assert(!*cluster);
    bus(0xD0,4,0x80,0x1A,0x30);
    bcKey(); midTick(250); bcKey(); assert(*cluster);
    ibus.parkingActive=1; ibus.pdc.clusterShown=1;
    unsigned clears=clusterClears;
    midTick(250); assert(!mid->overlaySeconds && clears==clusterClears);
    openMID();
    EventTriggerCallback(IBUS_EVENT_PDC_TEXT,(uint8_t *)"F:-- R:68 42 39 61cm");
    midTick(250); assert(!strcmp(mid->shown.top,"F:-- R:68 42 39 61cm"));
    ibus.parkingActive=0; ibus.pdc.clusterShown=0;
    EventTriggerCallback(IBUS_EVENT_PDC_TEXT,NULL);
    midTick(250); assert(!strcmp(mid->shown.top,"Test - Artist"));
    tap(2); tap(10); tap(10); tap(2);
    bus(0x80,4,0xBF,0x11,0); tap(8); midTick(250);
    assert(mid->mode==MID_MODE_OFF && !mid->overlaySeconds && !ibus.speedKnown && !ibus.batteryVoltage);
    assert(eepromWrites==ee);
    // A PDC status frame alone has no ranges. A change in two sensors
    // can cancel out in the I-Bus XOR checksum, but still needs a redraw.
    bus(0x60,4,0xff,7,1);
    assert(!ibus.pdc.valid);
    bus(0x60,4,0x3f,0xa0,1);
    assert(!ibus.pdc.valid);
    bus(0x60,13,0x3f,0xa0,0,68,61,42,39,255,255,255,255,1);
    assert(ibus.pdc.valid && ibus.pdc.isUpdated && ibus.pdc.rearLeft==68);
    bus(0x60,13,0x3f,0xa0,0,68,61,42,39,255,255,255,255,1);
    assert(!ibus.pdc.isUpdated);
    bus(0x60,13,0x3f,0xa0,0,69,60,42,39,255,255,255,255,1);
    assert(ibus.pdc.isUpdated && ibus.pdc.rearLeft==69);
    bus(0x60,13,0x3f,0xa0,0,69,60,42,39,255,255,255,255,0);
    assert(!ibus.pdc.valid);

    bus(0x80,4,0xbf,0x11,3); openMID();
    tap(2); tap(2);
    ibus.moduleStatus.DSP=0;
    tap(6); assert(mid->page==MID_RESULT && strstr(mid->shown.top,"DSP"));
    ibus.moduleStatus.DSP=1;
    tap(0); tap(6); tap(3);
    assert(mid->page==MID_EDIT && mid->value==2 && !mid->shown.key[4][0]);
    tap(0); assert(ConfigGetSetting(CONFIG_SETTING_DSP_INPUT_SRC)==1);
    tap(6); tap(3); tap(4); tap(6);
    assert(!strcmp(mid->shown.key[4],"DAC"));
    tap(8); tap(0); assert(mid->page==MID_EDIT && mid->value==2);
    tap(2); tap(4); assert(ConfigGetSetting(CONFIG_SETTING_DSP_INPUT_SRC)==1);
    tap(0); tap(6); tap(8);
    tap(3); tap(3); tap(4);
    assert(!mid->bcSeconds);
    bcKey(); midTick(250); bcKey(); assert(!mid->overlaySeconds);
    tap(0); tap(4); tap(8); tap(6);
    for (int i=0; i<20; i++) tap(3);
    assert(mid->value==15 && strstr(mid->shown.top,"46 dB"));
    bt.scoStatus=BT_CALL_SCO_OPEN;
    ee=eepromWrites;
    tap(4); assert(mid->page==MID_RESULT && ee==eepromWrites);
    bt.scoStatus=0;
    tap(0); tap(0); tap(0); tap(0);
    assert(mid->page==MID_MENU);

    // All writes in this test go to an in-memory EEPROM and mock UART.
    tap(10); tap(10); tap(2);
    assert(eepromWrites==ee);
    tap(9);
    assert(mid->page==MID_RESULT && last[3]==BM83_CMD_MMI_ACTION &&
        last[5]==BM83_CMD_MMI_ACTION_RESTORE && eepromWrites>ee);
    assert(ConfigGetSetting(CONFIG_SETTING_DSP_INPUT_SRC)==1 && ConfigGetUIMode()==CONFIG_UI_MID);
    tap(0); tap(0); tap(0); tap(11);
    assert(mid->mode==MID_MODE_DISPLAY_OFF);
    MIDDestroy();
    puts("E39 MID soft keys, settings, versions, confirmations and BC overlay passed");
}
