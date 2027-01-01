// Shows what the emulator passes to a DS game: buttons, touch, microphone, lid, clock, save, 3D.
#include <nds.h>
#include <stdio.h>
#include <time.h>
#include <string.h>

static u16 mic[2048];
static volatile int mic_peak, mic_calls;
static void on_mic(void *p, int n) {
    s16 *s = p; int peak = 0;
    DC_InvalidateRange(p, n);
    for (int i = 0; i < n / 2; i++) { int v = s[i] < 0 ? -s[i] : s[i]; if (v > peak) peak = v; }
    mic_peak = peak; mic_calls++;
}

// Talks to the save chip the way games do: the last byte releases the chip.
static u8 spi(u8 v, bool last) { REG_AUXSPICNT = 0xA000 | (last ? 0 : 0x40); REG_AUXSPIDATA = v; while (REG_AUXSPICNT & 0x80); return REG_AUXSPIDATA; }
static void flash(u8 cmd, u32 addr, u8 *data, int n, bool write) {
    if (write) spi(6, true);
    spi(cmd, false); spi(addr >> 16, false); spi(addr >> 8, false); spi(addr, false);
    for (int i = 0; i < n; i++) { u8 r = spi(write ? data[i] : 0, i == n - 1); if (!write) data[i] = r; }
}

int main(void) {
    PrintConsole top, bottom;
    videoSetMode(MODE_0_3D);
    videoSetModeSub(MODE_0_2D);
    vramSetPrimaryBanks(VRAM_A_MAIN_BG, VRAM_B_LCD, VRAM_C_SUB_BG, VRAM_D_LCD);
    consoleInit(&top, 1, BgType_Text4bpp, BgSize_T_256x256, 31, 0, true, true);
    consoleInit(&bottom, 0, BgType_Text4bpp, BgSize_T_256x256, 31, 0, false, true);
    REG_BG0CNT = (REG_BG0CNT & ~3) | 1; REG_BG1CNT &= ~3;
    glInit(); glEnable(GL_ANTIALIAS); glClearColor(4, 6, 16, 31); glClearPolyID(63); glClearDepth(0x7FFF);
    glViewport(0, 0, 255, 191);
    glMatrixMode(GL_PROJECTION); glLoadIdentity(); gluPerspective(70, 256.0 / 192.0, 0.1, 40);

    // Save: a counter of starts, in the flash of the card.
    sysSetCardOwner(BUS_OWNER_ARM9);
    // The code of a game with 512 KiB of flash. Without a chip ID, libnds takes it for another type.
    int type = !memcmp(__NDSHeader->gameCode, "ADAE", 4) ? 3 : cardEepromGetType();
    u32 size = type == 3 ? 512 * 1024 : cardEepromGetSize();
    u32 save[4] = {0};
    flash(3, 0x100, (u8 *)save, sizeof(save), false);
    u32 count = save[0] == 0x5A454D55 ? save[1] : 0;

    soundEnable();
    int channel = soundPlayPSG(DutyCycle_50, 440, 100, 64);
    soundMicRecord(mic, sizeof(mic), MicFormat_12Bit, 8000, on_mic);

    int frame = 0, lid = 0, angle = 0; bool written = false; u32 seen = 0;
    while (1) {
        swiWaitForVBlank();
        scanKeys();
        u32 keys = keysHeld(); touchPosition t; touchRead(&t);
        if (keys & KEY_LID) lid++;
        if ((keysDown() & KEY_A) && !written) {
            save[0] = 0x5A454D55; save[1] = count + 1;
            u8 page[256] = {0}; memcpy(page, save, sizeof(save));
            flash(0x0A, 0x100, page, 256, true);
            flash(3, 0x100, (u8 *)save, sizeof(save), false); seen = save[1];
            written = true;
        }
        if (keysDown() & KEY_B) soundKill(channel);
        time_t now = time(NULL); struct tm *tm = localtime(&now);
        consoleSelect(&top);
        consoleClear();
        printf("Z EMU DS TEST\n\nframe %d\nclock %04d-%02d-%02d %02d:%02d\nuser %d chars lang %d\nsave type %d size %lu\nstarts saved %lu%s %lu\n",
               ++frame, tm->tm_year + 1900, tm->tm_mon + 1, tm->tm_mday, tm->tm_hour, tm->tm_min,
               PersonalData->nameLen, PersonalData->language, type, size, count, written ? " read back" : "", seen);
        consoleSelect(&bottom);
        consoleClear();
        printf("keys %s%s%s%s%s%s%s%s%s%s%s%s\n\ntouch %s %d %d\n\nmic peak %d calls %d\nlid %d\n",
               keys & KEY_A ? "A " : "", keys & KEY_B ? "B " : "", keys & KEY_X ? "X " : "", keys & KEY_Y ? "Y " : "",
               keys & KEY_L ? "L " : "", keys & KEY_R ? "R " : "", keys & KEY_START ? "START " : "", keys & KEY_SELECT ? "SELECT " : "",
               keys & KEY_UP ? "UP " : "", keys & KEY_DOWN ? "DOWN " : "", keys & KEY_LEFT ? "LEFT " : "", keys & KEY_RIGHT ? "RIGHT " : "",
               keys & KEY_TOUCH ? "yes" : "no", keys & KEY_TOUCH ? t.px : 0, keys & KEY_TOUCH ? t.py : 0, mic_peak, mic_calls, lid);
        for (int y = 14; y < 23; y++) for (int x = 1; x < 31; x += 6) printf("\x1b[%d;%dH%c", y, x, 'a' + (x + y) % 26);
        angle += 256;
        glMatrixMode(GL_MODELVIEW); glLoadIdentity(); gluLookAt(0, 0, 3.2, 0, 0, 0, 0, 1, 0);
        glRotateYi(angle); glRotateXi(angle / 2);
        glPolyFmt(POLY_ALPHA(31) | POLY_CULL_NONE);
        glBegin(GL_QUADS);
        for (int f = 0; f < 6; f++) {
            glColor3b(f & 1 ? 255 : 60, f & 2 ? 255 : 60, f & 4 ? 255 : 60);
            for (int v = 0; v < 4; v++) {
                float a = v == 1 || v == 2 ? 1 : -1, b = v > 1 ? 1 : -1, c = f & 1 ? 1 : -1;
                if (f / 2 == 0) glVertex3f(c, a, b); else if (f / 2 == 1) glVertex3f(a, c, b); else glVertex3f(a, b, c);
            }
        }
        glEnd();
        glFlush(0);
    }
}
