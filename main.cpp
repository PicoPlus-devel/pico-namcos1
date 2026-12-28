/*
 * picoNamcoS1 - Galaga '88, Pac-Mania, Splatterhouse, Dragon Spirit,
 * Shadowland and Dangerous Seed (Namco System 1, 1987-1989) for RP2350 boards
 * with HSTX video output and PSRAM.
 *
 * Boots the pico_shared framework, finds the ROM sets on the SD card, and
 * runs the board (namcos1/) one frame per display frame. The core has no
 * Pico dependencies and is shared with the host harness in hosttest/; this
 * file wires it to the display, audio and controller drivers and to the
 * settings menu.
 *
 * Like the other arcade games of this family there is no ROM browser:
 *   - menu() is never called; only the settings menu is used (SELECT + START, or SELECT alone
 *     outside a game).
 *   - the games are read from /roms/arcade/GALAGA88, PACMANIA, SPLATTER,
 *     DSPIRIT, SHADOWLD and DANGSEED: MAME's zips, merged, or a split clone
 *     zip, as zips or unzipped. With more than one on the card the carousel
 *     at the start picks one.
 *   - the machine's data (3.3 to 3.6 MB) is built in PSRAM at every start; a
 *     board without PSRAM shows a screen saying so.
 *
 * The picture is 288x224, centred in the 320x240 canvas. The vertical games
 * are shown upright on a canvas as tall as the picture (240x320); the Tate
 * settings show the raster for a monitor turned on its side.
 *
 * The board runs at 384 MHz: the four CPUs and the controllers on core0;
 * on core1, between the display's interrupts, the pictures (each drawn while
 * core0 runs the next frame) and the YM2151, the CUS30 and the DACs (a frame
 * behind, from the frame's events).
 *
 * Built from pico-toaplan's main.cpp (from pico-bublbobl's and
 * pico-robocop2's, with pico-contra's tall canvas).
 */

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <strings.h>

#include "pico/stdlib.h"
#include "pico/rand.h"
#include "hardware/vreg.h"
#include "hardware/watchdog.h"

#include "ff.h"
#include "tusb.h"

#include "FrensHelpers.h"
// pico-bootLoader attract mode may start this application (bootloader builds only, see
// pico_shared/attract.h); not on a board without PSRAM, where the loader also leaves it out of
// its menu.
FRENS_ATTRACT_DIRS_PSRAM("/roms/arcade/GALAGA88|/roms/arcade/PACMANIA|/roms/arcade/SPLATTER|/roms/arcade/DSPIRIT|"
                         "/roms/arcade/SHADOWLD|/roms/arcade/DANGSEED");
#include "FrensFonts.h"
#include "carousel.h"
#include "carousel_art.h"
#include "arcade_ui.h"
#include "gamepad.h"
#include "menu.h"
#include "menu_settings.h"
#include "nespad.h"
#include "settings.h"
#include "vumeter.h"
#include "wiipad.h"

#include "ns1.h"
#include "ns1_input.h"

#if !HSTX
#error "picoNamcoS1 needs a board with HSTX video output"
#endif

// 384 MHz at 1.35 V on every board: 8 x 48 MHz, so USB runs from PLL_SYS and
// PLL_USB is the 126 MHz HSTX clock (pico_shared's setClocksAndStartStdio).
// Fixed: the Overclock entry of the settings menu is not offered.
#define NS1_CLOCKFREQ_KHZ 384000
#define NS1_VOLTAGE VREG_VOLTAGE_1_35

// Must be a power of two (util::RingBuffer asserts it). It holds the audio
// cushion (see pushAudio()) plus a whole frame of 735 samples. The I2S ring of
// pico_shared is given the same size in CMakeLists.txt.
#define AUDIOBUFFERSIZE 2048

// The picture is drawn in bands of DRAW_BAND rows (see presentFrame()), in
// the middle of the canvas.
#define DRAW_BAND 16

#if FRENS_LCD
// HDMI reads a row just after it has been drawn; the SPI LCD (FRENS_LCD) reads
// the framebuffer at any moment, a column at a time. A band drawn straight into
// the framebuffer, layer by layer, would show half drawn there (little blocks
// without the layers in front), so on the LCD a band is drawn here and copied
// into the framebuffer in whole rows.
static uint16_t __attribute__((aligned(4))) bandBuf[DRAW_BAND * (NS1_PIC_W > NS1_PIC_H ? NS1_PIC_W : NS1_PIC_H)];
// core1 (drawPicture) runs from RAM, as core0 may be writing flash; GCC would
// make a copy loop a call to memcpy, which is in flash: volatile stops that.
// dst and src 4-byte aligned, n even.
static void __not_in_flash_func(copyRow)(uint16_t *dst, const uint16_t *src, int n)
{
    volatile uint32_t *d = (volatile uint32_t *)dst;
    const uint32_t *s = (const uint32_t *)src;
    for (int i = 0; i < n / 2; i++)
        d[i] = s[i];
}
#endif

#define SAMPLERATE 44100
#define SAMPLES_PER_FRAME (SAMPLERATE / 60) // 735

#define ROMROOT "/roms/arcade"
#define SAVEDIR GAMESAVEDIR "/NAMCOS1" // the game chosen last and the DIP switches
#define LASTSET_FILE SAVEDIR "/LASTSET.TXT"

// The carousel never starts a game by itself (0), except in a build for timing
// on the board (CMake NS1_FORCE_SET, NS1_TOUR): that one after ten seconds
// without input.
#if defined(NS1_FORCE_SET) || NS1_TOUR
#define CHOOSER_TIMEOUT_FRAMES (10 * 60)
#else
#define CHOOSER_TIMEOUT_FRAMES 0
#endif

// 1: print the time spent per part of a frame over the serial console every
// 5 seconds. For measuring a board.
#ifndef NS1_FRAME_STATS
#define NS1_FRAME_STATS 0
#endif

// Output gains in Q8 (256 = unity). The board's mix peaks at about half of
// full scale; the I2S DAC drives the amplifier or headphones directly and gets
// a quarter, as in pico-galagino.
#ifndef DVI_AUDIO_GAIN_Q8
#define DVI_AUDIO_GAIN_Q8 256
#endif
#ifndef EXT_AUDIO_GAIN_Q8
#define EXT_AUDIO_GAIN_Q8 64
#endif

// SRAM the core keeps for good: the RAM the CPUs share (ns1_start's fast
// allocation, NS1_FAST_BYTES). A fixed arena, so that its cost shows at link
// time, and the heap the drivers need is never taken.
#define NS1_ARENA_SIZE NS1_FAST_BYTES

// a frame's sound, stereo, interleaved: core0's (no sound on core1, the
// menus' silence); in PSRAM (or the heap without it), allocated at boot: SRAM
// is short, and a frame's few KB are written once and read once
#define AUDIO_FRAME_BYTES (2 * SAMPLES_PER_FRAME * sizeof(int16_t))
static int16_t *audioBuf;
static bool audioPending = false;              // a frame's sound is made (or being made), not pushed yet

// The sound chips on core1: core1 only feeds the display from DMA interrupts
// and runs a background task in between (pico_shared's
// video_output_set_background_task), so the chips are rendered there, a
// frame at a time: core0 runs the CPUs' frame and posts the sound CPU's
// register writes to the chips, core1 makes the frame's sound, and core0
// pushes it two frames later: the chips take about 2 ms of a frame, and core0
// must never wait for them at the start of a frame, when the display is to be
// fed.
extern "C" void video_output_set_background_task(void (*task)(void));

// What the board is showing.
enum class State
{
    NoSets,  // no SD card, no complete ROM set, or no PSRAM: what is missing
    Chooser, // both sets are there: which one
    Game,    // a set is running
    Failed,  // a set could not be started: the reason, until a button
};
static State state = State::NoSets;

static bool sdOk = false;
static int available[NS1_SET_COUNT]; // per set: the variant that can be played, or -1
static int navailable = 0;
static ns1_files_t probed[NS1_SET_COUNT];
static int running = -1;
static bool showSettings = false;
static uint32_t fps = 0;
static uint64_t lastFrameUs = 0;
static ns1_pads_t pads;

// ---------------------------------------------------------------------------
// Settings menu wiring.
//
// Positional, indexed by MenuSettingsIndex - append only, never reorder.
// 1 = shown, 0 = hidden, -1 = never shown. 0 and -1 differ only for Exit, Save/
// Restore state and Reset, which the in-game menu shows unless they are -1.
// C++ designated initializers may not skip members, so every entry up to the
// last one used is listed.
//
// Two tables: with both sets on the card "Quit game" returns to the set menu;
// with one there is nothing to quit to.
// ---------------------------------------------------------------------------
#define NS1_VISIBILITY(canQuit, runs)                                                     \
    {                                                                                     \
        [MOPT_EXIT_GAME] = (canQuit) ? 1 : -1, /* back to the set menu */                 \
        [MOPT_RESET_GAME] = (runs) ? 1 : -1,                                              \
        [MOPT_REBOOT_TO_LOADER] = BOOTLOADER_BUILD, /* the bootloader's picker */         \
        [MOPT_SAVE_RESTORE_STATE] = -1,             /* no save states */                  \
        [MOPT_SCREENMODE] = 1,                                                            \
        [MOPT_SCANLINES] = 0, /* covered by the screen modes */                           \
        [MOPT_SCANLINE_TYPE] = 1,                                                         \
        [MOPT_FPS_OVERLAY] = 1,                                                           \
        [MOPT_AUDIO_ENABLE] = 1,                                                          \
        [MOPT_FRAMESKIP] = 0,                                                             \
        [MOPT_DISPLAY_MODE] = ENABLEDVI,                                                  \
        [MOPT_EXTERNAL_AUDIO] = EXT_AUDIO_IS_ENABLED,                                     \
        [MOPT_FONT_COLOR] = 1,                                                            \
        [MOPT_FONT_BACK_COLOR] = 1,                                                       \
        [MOPT_FRUITJAM_VUMETER] = ENABLE_VU_METER,                                        \
        [MOPT_VOLUME_CONTROL] = FRENS_VOLUME_CONTROL,                                     \
        [MOPT_DMG_PALETTE] = 0,            /* Game Boy */                                 \
        [MOPT_BORDER_MODE] = 0,            /* Game Boy */                                 \
        [MOPT_RAPID_FIRE_ON_A] = 0,                                                       \
        [MOPT_RAPID_FIRE_ON_B] = 1,        /* NES B: button 1 */                          \
        [MOPT_AUTO_INSERT_FDS_DISK_A] = 0, /* Famicom Disk System */                      \
        [MOPT_AUTO_SWAP_FDS_DISK] = 0,     /* Famicom Disk System */                      \
        [MOPT_FDS_DISK_SWAP] = 0,          /* Famicom Disk System */                      \
        [MOPT_OVERCLOCK] = 0,              /* the clock is fixed (see above) */           \
        [MOPT_FM_AUDIO] = 0,               /* Master System YM2413 */                     \
        [MOPT_ENTER_BOOTSEL_MODE] = 1,                                                    \
        [MOPT_CONTROLLER_TEST] = 1,                                                       \
        [MOPT_RECENT_GAMES] = 0,  /* ROM browser only */                                  \
        [MOPT_USB_DRIVE_MODE] = 0, /* shown regardless: FRENS_FORCE_USB_MSC_IN_SETTINGS */ \
        [MOPT_CASSETTE] = 0,      /* TI-99/4A */                                          \
        [MOPT_DISK] = 0,          /* TI-99/4A */                                          \
        [MOPT_SERIAL_KEYBOARD] = 0, /* TI-99/4A */                                        \
        [MOPT_SPRITE_LIMIT] = 0,  /* NES */                                               \
        [MOPT_MENU_OVERSCAN] = 0, /* shown regardless: listed below the menu colors */    \
        [MOPT_GENESIS_PAD] = 0,   /* Genesis */                                           \
        [MOPT_NES_PALETTE] = 0,   /* NES */                                               \
        [MOPT_BUTTON_LAYOUT] = 1, /* NES or SNES: pads with four face buttons */          \
        [MOPT_TATE_MODE] = 0,     /* the vertical games': set when one runs */            \
        [MOPT_DISABLE_PSRAM] = 0, /* the games need PSRAM */                              \
        [MOPT_DATE_TIME] = 0,     /* ROM browser only */                                  \
        [MOPT_TEAR_FREE] = 0,                                                             \
        [MOPT_REBOOT] = 0,        /* shown regardless */                                  \
        [MOPT_BOX_ART] = !(runs), /* pictures in the list of games */                     \
        [MOPT_MENU_TUNE] = 1,     /* no ROM browser that offers it */                     \
    }

static int8_t visibilityQuit[MOPT_COUNT] = NS1_VISIBILITY(1, 1);
static int8_t visibilityOnly[MOPT_COUNT] = NS1_VISIBILITY(0, 1);
static const int8_t visibilityList[MOPT_COUNT] = NS1_VISIBILITY(0, 0);

// The 8:7 modes stretch NES pixels; the board's are square-ish, so only the
// 1:1 modes are offered.
const uint8_t g_available_screen_modes_ct[] = {
    0, // SCANLINE_8_7
    0, // NOSCANLINE_8_7
    1, // SCANLINE_1_1
    1, // NOSCANLINE_1_1
};

// ---------------------------------------------------------------------------
// Framebuffer access: a contiguous 16-bit RGB555 buffer of 320x240 pixels, the
// 288x224 picture in its middle. For the vertical games with Tate off the
// canvas is 240x320, the upright 224x288 picture in its middle, and the driver
// scales its rows to the 480 lines of the display (hstx_setFrameSize). It is
// the same memory, exactly. As in pico-contra.
// ---------------------------------------------------------------------------
#define TALL_W SCREENHEIGHT
#define TALL_H SCREENWIDTH
static_assert(TALL_W * TALL_H <= SCREENWIDTH * SCREENHEIGHT, "the tall canvas must fit the framebuffer");
static int fbWidth = SCREENWIDTH; // the canvas, and its stride
static int fbHeight = SCREENHEIGHT;

// Switches between the 320x240 canvas and the tall one. Returns true when it
// changed, which leaves the screen black.
static bool setTallCanvas(bool tall)
{
    const int w = tall ? TALL_W : SCREENWIDTH;
    const int h = tall ? TALL_H : SCREENHEIGHT;
    if (w == fbWidth && h == fbHeight)
        return false;
    // read with the other stride, the old picture would show as noise
    memset(hstx_getframebuffer(), 0, SCREENWIDTH * SCREENHEIGHT * sizeof(uint16_t));
    if (!hstx_setFrameSize(w, h))
        panic("hstx_setFrameSize(%d, %d) failed\n", w, h);
    fbWidth = w;
    fbHeight = h;
    return true;
}

// The 320x240 canvas for the settings menu, with the picture of the game on it:
// it stays visible behind the menu. Right after the display has shown a whole
// picture: this takes about as long as it is blanked then, a millisecond.
static void menuCanvas()
{
    if (fbWidth == SCREENWIDTH && fbHeight == SCREENHEIGHT)
        return;
    Frens::waitForVSync();
    if (!hstx_setFrameSize(SCREENWIDTH, SCREENHEIGHT))
        panic("hstx_setFrameSize(%d, %d) failed\n", SCREENWIDTH, SCREENHEIGHT);
    ArcadeUi::toMenuCanvas((uint16_t *)hstx_getframebuffer(), fbWidth, fbHeight);
    fbWidth = SCREENWIDTH;
    fbHeight = SCREENHEIGHT;
}

static inline uint16_t *fbLine(int line)
{
    return hstx_getlineFromFramebuffer(line);
}

// The picture on the canvas (see presentFrame): its place and size.
static int picX = (SCREENWIDTH - NS1_PIC_W) / 2, picY = (SCREENHEIGHT - NS1_PIC_H) / 2;
static int picW = NS1_PIC_W, picH = NS1_PIC_H;

// The running version's rotation (MAME's ROT0/90/180/270)
static int gameRotation()
{
    const int s = ns1_running();
    return s < 0 ? 0 : ns1_sets[s].rot[available[s]];
}

static bool gameVertical()
{
    const int r = gameRotation();
    return r == 90 || r == 270;
}

// The view of the running game (ns1_set_view), as the host harness picks it:
// a horizontal game's raster as it is, or turned half round (ROT180:
// Splatterhouse, Shadowland); a vertical one upright with Tate off (a quarter
// turn: ROT90 clockwise, ROT270 counter-clockwise). With Tate the monitor
// makes the quarter turn: turned clockwise (bottom left, MOPT_TATE_MODE 1) it
// shows a ROT90 game's raster as it is, a ROT270 one's turned half round;
// turned counter-clockwise (bottom right, 2) the other way round (as
// pico-toaplan, whose games are ROT270).
static ns1_view_t currentView()
{
    const int r = gameRotation();
    if (r == 180)
        return NS1_VIEW_TURNED;
    if (r != 90 && r != 270)
        return NS1_VIEW_RASTER;
    switch (settings.flags.tateMode)
    {
    case 1:
        return r == 90 ? NS1_VIEW_RASTER : NS1_VIEW_TURNED;
    case 2:
        return r == 270 ? NS1_VIEW_RASTER : NS1_VIEW_TURNED;
    default:
        return r == 90 ? NS1_VIEW_ROT90 : NS1_VIEW_ROT270;
    }
}

// Before ns1_render_begin(): the view, which the objects are listed for.
static void setView()
{
    ns1_set_view(currentView());
}

static inline uint16_t rgb(uint8_t r, uint8_t g, uint8_t b)
{
    return (uint16_t)(((r >> 3) << 10) | ((g >> 3) << 5) | (b >> 3));
}

// ---------------------------------------------------------------------------
// Text on the framebuffer, for the FPS overlay; the pages and the game list
// are pico_shared's (arcade_ui.h, carousel.h), in the graphical menu's look.
// ---------------------------------------------------------------------------
// col/row in 8x8 cells of the canvas (40x30); col < 0 centres the text.
static void overlayText(int col, int row, const char *s, uint16_t fg, uint16_t bg)
{
    const int cols = SCREENWIDTH / FONT_CHAR_WIDTH;
    const int len = (int)strlen(s);
    if (col < 0)
        col = (len < cols) ? (cols - len) / 2 : 0;
    for (int i = 0; i < len && col + i < cols; i++)
    {
        char c = s[i];
        if (c < FONT_FIRST_ASCII || c >= FONT_FIRST_ASCII + FONT_N_CHARS)
            c = ' ';
        for (int line = 0; line < FONT_CHAR_HEIGHT; line++)
        {
            uint16_t *dst = fbLine(row * FONT_CHAR_HEIGHT + line) + (col + i) * FONT_CHAR_WIDTH;
            // leftmost pixel in the low bit
            char slice = getcharslicefrom8x8font(c, line);
            for (int bit = 0; bit < FONT_CHAR_WIDTH; bit++, slice >>= 1)
                *dst++ = (slice & 1) ? fg : bg;
        }
    }
}

#define PROGRAM "picoNamcoS1"

static void setDir(int set, char *buf, size_t n)
{
    snprintf(buf, n, ROMROOT "/%s", ns1_sets[set].folder);
}

// No SD card, or no complete ROM set: the folders, and what is missing.
static const char NO_SETS_MORE[] = ", with USB drive mode";
static void drawNoSetsScreen()
{
    char buf[48];
    int row = 3;

    setTallCanvas(false); // the pages and the game list are drawn on the 320x240 canvas
    ArcadeUi::page(PROGRAM);
    ArcadeUi::settingsLine(NO_SETS_MORE);
    if (!Frens::isPsramEnabled())
    {
        ArcadeUi::text(1, row++, "This board has no PSRAM.", MenuGfx::WARN);
        row++;
        ArcadeUi::text(1, row++, "The games need a board with", MenuGfx::TEXT);
        ArcadeUi::text(1, row++, "PSRAM, such as the Adafruit Fruit", MenuGfx::TEXT);
        ArcadeUi::text(1, row++, "Jam or the Pimoroni Pico Plus 2.", MenuGfx::TEXT);
    }
    else if (!sdOk)
    {
        ArcadeUi::text(1, row++, "No SD card found.", MenuGfx::WARN);
    }
    else
    {
        ArcadeUi::text(1, row++, "No complete ROM set found.", MenuGfx::WARN);
        row++;
        ArcadeUi::text(1, row++, "Copy MAME's zips, as they are or", MenuGfx::TEXT);
        ArcadeUi::text(1, row++, "unzipped, each to its folder:", MenuGfx::TEXT);
        for (int s = 0; s < NS1_SET_COUNT; s++)
        {
            snprintf(buf, sizeof(buf), "%s.zip -> %s", ns1_sets[s].mameset, ns1_sets[s].folder);
            ArcadeUi::text(3, row++, buf, MenuGfx::FOLDER);
        }
        ArcadeUi::text(1, row++, "in " ROMROOT, MenuGfx::TEXT);
        for (int s = 0; s < NS1_SET_COUNT && row < 24; s++)
        {
            if (!probed[s])
                continue;
            // a set partly there: what it lacks
            const ns1_set_info_t *si = &ns1_sets[s];
            const int v = ns1_variant_nearest((ns1_set_id_t)s, probed[s]);
            const ns1_files_t missing = ns1_variant_files((ns1_set_id_t)s, v) & ~probed[s];
            row++;
            snprintf(buf, sizeof(buf), "%s lacks:", si->folder);
            ArcadeUi::text(1, row++, buf, MenuGfx::TEXT);
            int shown = 0, n = 0;
            for (int i = 0; i < si->nfiles; i++)
            {
                if (!(missing & ((ns1_files_t)1 << i)))
                    continue;
                n++;
                if (shown < 6 && row < 25)
                {
                    snprintf(buf, sizeof(buf), "  %s", si->files[i].name);
                    ArcadeUi::text(1, row++, buf, MenuGfx::FOLDER);
                    shown++;
                }
            }
            if (n > shown && row < 25)
            {
                snprintf(buf, sizeof(buf), "  ...and %d more", n - shown);
                ArcadeUi::text(1, row++, buf, MenuGfx::TEXT);
            }
        }
    }
}

// A set whose files looked complete could not be started.
static void drawFailedScreen(int set, const char *why)
{
    setTallCanvas(false); // the pages and the game list are drawn on the 320x240 canvas
    ArcadeUi::failed(PROGRAM, ns1_sets[set].title, why);
}

// The screen while a set loads from the SD card (a few seconds): its title,
// its version and a bar that the loader fills (ns1_load_progress). As
// pico-cps1.
static void drawLoadingScreen(int set)
{
    setTallCanvas(false); // the pages and the game list are drawn on the 320x240 canvas
    ArcadeUi::loading(ns1_sets[set].title, ns1_sets[set].variant_name[available[set]]);
}

// ---------------------------------------------------------------------------
// The set menu, when more than one set is on the card (from pico-cps1).
// ---------------------------------------------------------------------------

// LASTSET.TXT holds the folder's name of the game last played (by name, so
// that games added later in the table do not change which one it is).
static int readLastSet()
{
#ifdef NS1_FORCE_SET
    // a build for timing on the board (CMake NS1_FORCE_SET): this set, after
    // the list's wait, whatever was played last
    for (int s = 0; s < NS1_SET_COUNT; s++)
        if (strcmp(NS1_FORCE_SET, ns1_sets[s].folder) == 0)
            return s;
#endif
    FIL *fil = (FIL *)Frens::f_malloc(sizeof(FIL));
    int set = 0;
    char name[16] = {};
    UINT br = 0;
    if (fil && f_open(fil, LASTSET_FILE, FA_READ) == FR_OK)
    {
        if (f_read(fil, name, sizeof(name) - 1, &br) == FR_OK)
        {
            name[br] = 0;
            for (int s = 0; s < NS1_SET_COUNT; s++)
                if (strcmp(name, ns1_sets[s].folder) == 0)
                    set = s;
        }
        f_close(fil);
    }
    Frens::f_free(fil);
    return set;
}

static void writeLastSet(int set)
{
    if (!sdOk || readLastSet() == set)
        return;
#if FRENS_ATTRACT_APP
    if (Frens::attractActive())
        return; // attract mode's pick, not the player's
#endif
    f_mkdir(GAMESAVEDIR);
    f_mkdir(SAVEDIR);
    FIL *fil = (FIL *)Frens::f_malloc(sizeof(FIL));
    const char *name = ns1_sets[set].folder;
    UINT bw = 0;
    if (fil && f_open(fil, LASTSET_FILE, FA_WRITE | FA_CREATE_ALWAYS) == FR_OK)
    {
        f_write(fil, name, (UINT)strlen(name), &bw);
        f_close(fil);
    }
    Frens::f_free(fil);
}

// The set menu is pico_shared's game carousel: the title screen of each set
// (carousel_art.c, from tools/carousel_frames.sh and pico_shared/tools/
// mkcarousel.py) with its title and version.
static const uint16_t *const carouselPics[] = {CAROUSEL_ART_TABLE(CAROUSEL_PIC)};
static_assert(sizeof(carouselPics) / sizeof(carouselPics[0]) == NS1_SET_COUNT, "a picture per set");

// The carousel's order: the sets by title, A to Z (ns1_sets is in the order
// the games were chosen). carouselOrder[k]: the set at place k;
// carouselPlace[set]: its place.
static uint8_t carouselOrder[NS1_SET_COUNT], carouselPlace[NS1_SET_COUNT];

static void sortCarousel()
{
    for (int s = 0; s < NS1_SET_COUNT; s++)
        carouselOrder[s] = (uint8_t)s;
    for (int i = 1; i < NS1_SET_COUNT; i++) // insertion sort: six titles
        for (int j = i; j > 0 && strcasecmp(ns1_sets[carouselOrder[j - 1]].title, ns1_sets[carouselOrder[j]].title) > 0;
             j--)
        {
            const uint8_t t = carouselOrder[j];
            carouselOrder[j] = carouselOrder[j - 1];
            carouselOrder[j - 1] = t;
        }
    for (int k = 0; k < NS1_SET_COUNT; k++)
        carouselPlace[carouselOrder[k]] = (uint8_t)k;
}

static bool carouselListed(int k) { return available[carouselOrder[k]] >= 0; }
static const uint16_t *carouselPicture(int k) { return carouselPics[carouselOrder[k]]; }
static const char *carouselTitle(int k) { return ns1_sets[carouselOrder[k]].title; }
static const char *carouselSubtitle(int k) { return ns1_sets[carouselOrder[k]].variant_name[available[carouselOrder[k]]]; }

static const CarouselPort carousel = {"picoNamcoS1", NS1_SET_COUNT, CHOOSER_TIMEOUT_FRAMES, carouselListed,
                                      carouselPicture, carouselTitle, carouselSubtitle, fbLine};

// The pad as the carousel's buttons
static uint32_t carouselButtons(uint32_t p)
{
    uint32_t b = 0;
    if (p & NS1_PAD_UP)
        b |= CAROUSEL_UP;
    if (p & NS1_PAD_DOWN)
        b |= CAROUSEL_DOWN;
    if (p & NS1_PAD_LEFT)
        b |= CAROUSEL_LEFT;
    if (p & NS1_PAD_RIGHT)
        b |= CAROUSEL_RIGHT;
    if (p & (NS1_PAD_A | NS1_PAD_START))
        b |= CAROUSEL_PLAY;
    if (p & ~(uint32_t)(NS1_PAD_UP | NS1_PAD_DOWN | NS1_PAD_LEFT | NS1_PAD_RIGHT | NS1_PAD_A | NS1_PAD_START))
        b |= CAROUSEL_OTHER;
    return b;
}

// ---------------------------------------------------------------------------
// ROM loading through FatFs
// ---------------------------------------------------------------------------
static int ffListDir(void *ctx, const char *dir, ns1_dir_cb cb, void *arg)
{
    (void)ctx;
    DIR *d = (DIR *)Frens::f_malloc(sizeof(DIR));
    FILINFO *fno = (FILINFO *)Frens::f_malloc(sizeof(FILINFO));
    int ok = 0;
    if (d && fno && f_opendir(d, dir) == FR_OK)
    {
        ok = 1;
        while (f_readdir(d, fno) == FR_OK && fno->fname[0])
            cb(arg, fno->fname, (uint32_t)fno->fsize, (fno->fattrib & AM_DIR) ? 1 : 0);
        f_closedir(d);
    }
    Frens::f_free(fno);
    Frens::f_free(d);
    return ok;
}

static void *ffOpen(void *ctx, const char *path)
{
    (void)ctx;
    FIL *fil = (FIL *)Frens::f_malloc(sizeof(FIL));
    if (fil && f_open(fil, path, FA_READ) == FR_OK)
        return fil;
    Frens::f_free(fil);
    return nullptr;
}

static uint32_t ffSize(void *ctx, void *file)
{
    (void)ctx;
    return (uint32_t)f_size((FIL *)file);
}

static int ffReadAt(void *ctx, void *file, uint32_t ofs, void *buf, uint32_t len)
{
    (void)ctx;
    UINT br = 0;
    if (f_lseek((FIL *)file, ofs) != FR_OK || f_read((FIL *)file, buf, len, &br) != FR_OK)
        return -1;
    return (int)br;
}

static void ffClose(void *ctx, void *file)
{
    (void)ctx;
    f_close((FIL *)file);
    Frens::f_free(file);
}

// The loader's scratch buffers go where f_malloc puts them: PSRAM, or the SRAM
// heap on a board without.
static void *ffAlloc(void *ctx, uint32_t size)
{
    (void)ctx;
    return Frens::f_malloc(size);
}

static void ffFree(void *ctx, void *p)
{
    (void)ctx;
    Frens::f_free(p);
}

static const ns1_io_t romIo = {nullptr, ffListDir, ffOpen, ffSize, ffReadAt, ffClose, ffAlloc, ffFree};

// ---------------------------------------------------------------------------
// Memory: the arena (SRAM) and PSRAM
// ---------------------------------------------------------------------------
static uint8_t __attribute__((aligned(4))) arena[NS1_ARENA_SIZE];
static uint32_t arenaUsed = 0;

// What the core keeps in SRAM: from the arena, while it lasts.
static void *fastAlloc(uint32_t size)
{
    size = (size + 3) & ~3u;
    if (arenaUsed + size > sizeof(arena))
        return nullptr;
    void *p = arena + arenaUsed;
    arenaUsed += size;
    return p;
}

static void *psramAlloc(uint32_t size)
{
    return Frens::f_malloc(size);
}

static void psramFree(void *p)
{
    Frens::f_free(p);
}

// ---------------------------------------------------------------------------
// Before initAll(): no restart of picoNamcoS1 is a ROM picked in the browser
// (the SDK's watchdog_enable() mark, which initAll() takes for one).
// ---------------------------------------------------------------------------
static void clearRestartMark()
{
    watchdog_hw->scratch[4] = 0;
}

// ---------------------------------------------------------------------------
// The sets that can be played: complete on the card
// ---------------------------------------------------------------------------
static void probeSets()
{
    char dir[48];
    navailable = 0;
    for (int s = 0; s < NS1_SET_COUNT; s++)
    {
        available[s] = -1;
        probed[s] = 0;
        // Without PSRAM nothing can run: the screen says so (drawNoSetsScreen)
        if (sdOk && Frens::isPsramEnabled())
        {
            setDir(s, dir, sizeof(dir));
            probed[s] = ns1_probe((ns1_set_id_t)s, &romIo, dir);
            available[s] = ns1_variant_found((ns1_set_id_t)s, probed[s]);
        }
        if (available[s] >= 0)
        {
            navailable++;
            printf("%-17s %s (%s)\n", ns1_sets[s].title, ns1_sets[s].variant_set[available[s]],
                   ns1_sets[s].variant_name[available[s]]);
        }
        else
        {
            printf("%-17s not found (%d files of it)\n", ns1_sets[s].title, __builtin_popcountll(probed[s]));
        }
    }
}

// ---------------------------------------------------------------------------
// The DIP switches: rows of the settings menu while a set runs
// (menuSetEmulatorOptions in menu.h), kept in a file per set,
// GAMESAVEDIR/NAMCOS1/<folder>.DIP, with a line per variant, "splatter=04
// 00": the switches (a set bit a switch turned on) and the port's own options
// (NS1_DIP_OPTS), in hex; a line without the options takes the options'
// defaults. Saving a change of a switch restarts the game, which then sees
// the switches from its start; an option applies at once. Switch 1, the
// service mode, is not kept: the Test menu row holds it while it is On.
// ---------------------------------------------------------------------------
static void dipPath(char *buf, size_t n, int set)
{
    snprintf(buf, n, SAVEDIR "/%s.DIP", ns1_sets[set].folder);
}

static const ns1_dip_t *dips = nullptr;
static int ndips = 0;
// the rows the settings menu shows: pico_shared's menu holds at most
// DIP_ROWS (dipOptions[] is that long); a switch beyond
// them would keep the value in the file, or its default (the games' rows all
// fit)
static int menuDips = 0;
static uint8_t dipPorts[NS1_DIP_PORTS];
static bool dipsChanged = false;
static bool dipsReset = false; // a switch of the board changed, not only an option
// The rows a set can have, eight. pico_shared's menu takes up to
// MENU_MAX_EMULATOR_OPTIONS; the array is not that long, which would only
// cost SRAM.
#define DIP_ROWS 8
static_assert(DIP_ROWS <= MENU_MAX_EMULATOR_OPTIONS, "the settings menu shows every row");
static MenuEmulatorOption dipOptions[DIP_ROWS];

// What the file holds per variant of the set; have[v]: it holds variant v.
static void readDipFile(int set, uint8_t ports[][NS1_DIP_PORTS], bool *have)
{
    if (!sdOk)
        return;
    char path[48];
    dipPath(path, sizeof(path), set);
    char text[NS1_MAX_VARIANTS * 28];
    UINT n = 0;
    FIL *fil = (FIL *)Frens::f_malloc(sizeof(FIL));
    if (fil && f_open(fil, path, FA_READ) == FR_OK)
    {
        if (f_read(fil, text, sizeof(text) - 1, &n) != FR_OK)
            n = 0;
        f_close(fil);
    }
    Frens::f_free(fil);
    text[n] = 0;
    for (char *line = strtok(text, "\r\n"); line; line = strtok(nullptr, "\r\n"))
    {
        char *p = strchr(line, '=');
        if (!p)
            continue;
        *p++ = 0;
        for (int v = 0; v < ns1_sets[set].nvariants; v++)
        {
            if (strcmp(line, ns1_sets[set].variant_set[v]))
                continue;
            uint8_t got[NS1_DIP_PORTS];
            int i = 0;
            for (; i < NS1_DIP_PORTS; i++)
            {
                char *end;
                const unsigned long x = strtoul(p, &end, 16);
                if (end == p || x > 0xff)
                    break;
                got[i] = (uint8_t)x;
                p = end;
            }
            if (i >= NS1_DIP_OPTS)
            {
                uint8_t defaults[NS1_DIP_PORTS];
                ns1_dip_defaults((ns1_set_id_t)set, v, defaults);
                for (; i < NS1_DIP_PORTS; i++)
                    got[i] = defaults[i];
                memcpy(ports[v], got, sizeof(got));
                have[v] = true;
            }
        }
    }
}

// The running variant's switches; the lines of the set's other variants stay.
static void saveDips()
{
    if (!sdOk)
        return;
    const ns1_set_info_t *si = &ns1_sets[running];
    uint8_t ports[NS1_MAX_VARIANTS][NS1_DIP_PORTS];
    bool have[NS1_MAX_VARIANTS] = {};
    readDipFile(running, ports, have);
    memcpy(ports[available[running]], dipPorts, sizeof(dipPorts));
    have[available[running]] = true;

    char path[48];
    dipPath(path, sizeof(path), running);
    f_mkdir(GAMESAVEDIR);
    f_mkdir(SAVEDIR);
    FIL *fil = (FIL *)Frens::f_malloc(sizeof(FIL));
    if (fil && f_open(fil, path, FA_WRITE | FA_CREATE_ALWAYS) == FR_OK)
    {
        for (int v = 0; v < si->nvariants; v++)
        {
            if (!have[v])
                continue;
            char line[40];
            const int n = snprintf(line, sizeof(line), "%s=%02x %02x\n", si->variant_set[v], ports[v][NS1_DIP_DSW],
                                   ports[v][NS1_DIP_OPTS]);
            UINT bw;
            f_write(fil, line, n, &bw);
        }
        f_close(fil);
    }
    Frens::f_free(fil);
}

template <int K>
static int dipGet()
{
    return ns1_dip_choice(&dips[K], dipPorts);
}

// Called for every row on SAVE, in order. The file is written at the last row,
// not when the menu returns: saving a change of Disable PSRAM restarts the
// board from within the menu.
template <int K>
static void dipSet(int choice)
{
    const uint8_t was = dipPorts[dips[K].port];
    ns1_dip_select(&dips[K], dipPorts, choice);
    if (dipPorts[dips[K].port] != was)
    {
        dipsChanged = true;
        if (dips[K].port != NS1_DIP_OPTS)
            dipsReset = true;
    }
    if (K == menuDips - 1 && dipsChanged)
        saveDips();
}

// ---------------------------------------------------------------------------
// The EEPROM (the MCU's 2 KB at $C800, ns1_backup): the games' settings,
// which they change in their own test menu, and their high scores.
// GAMESAVEDIR/NAMCOS1/<version>.NV: read when the game starts; written two
// seconds after the game last changed it, and before the settings menu opens
// (which can return to pico-bootLoader). As pico-cps1's backup memory.
//
// The Test menu row is DIP switch 1, the service mode: On, the game shows
// its test menu (its options, the inputs, the sound) for as long as the row
// stays On; Off again, the game restarts. It is not kept: a game always
// starts with it Off.
// ---------------------------------------------------------------------------
static int eepromSaveIn = 0; // frames to the write, or 0
static bool testOn = false;

static void eepromPath(char *buf, size_t n, int set)
{
    snprintf(buf, n, SAVEDIR "/%s.NV", ns1_sets[set].variant_set[available[set]]);
}

static void loadEeprom(int set)
{
    eepromSaveIn = 0;
    uint8_t *nv = ns1_backup(nullptr);
    if (!nv || !sdOk)
        return;
    char path[48];
    eepromPath(path, sizeof(path), set);
    FIL *fil = (FIL *)Frens::f_malloc(sizeof(FIL));
    // the file only when it is whole; else the EEPROM as erased (all 0: the
    // game writes its defaults)
    if (fil && f_open(fil, path, FA_READ) == FR_OK)
    {
        UINT n = 0;
        if (f_size(fil) == NS1_BACKUP_BYTES &&
            (f_read(fil, nv, NS1_BACKUP_BYTES, &n) != FR_OK || n != NS1_BACKUP_BYTES))
            memset(nv, 0, NS1_BACKUP_BYTES); // a read that failed part way
        f_close(fil);
    }
    Frens::f_free(fil);
    int changed;
    ns1_backup(&changed); // what was read is not a change
}

static void saveEeprom()
{
    eepromSaveIn = 0;
    const uint8_t *nv = ns1_backup(nullptr);
    if (!nv || !sdOk || running < 0)
        return;
    char path[48];
    eepromPath(path, sizeof(path), running);
    f_mkdir(GAMESAVEDIR);
    f_mkdir(SAVEDIR);
    FIL *fil = (FIL *)Frens::f_malloc(sizeof(FIL));
    if (fil && f_open(fil, path, FA_WRITE | FA_CREATE_ALWAYS) == FR_OK)
    {
        UINT bw;
        f_write(fil, nv, NS1_BACKUP_BYTES, &bw);
        f_close(fil);
        printf("Saved: %s\n", path);
    }
    Frens::f_free(fil);
}

// Once a frame of a running game.
static void eepromFrame()
{
    int changed;
    ns1_backup(&changed);
    if (changed)
        eepromSaveIn = 120;
    else if (eepromSaveIn && --eepromSaveIn == 0)
        saveEeprom();
}

static const char *const testNames[] = {"Off", "On"};
static int testGet()
{
    return testOn ? 1 : 0;
}
static void testSet(int choice)
{
    testOn = choice == 1;
}

// one per row the menu can hold (pico_shared's MENU_MAX_EMULATOR_OPTIONS,
// 12)
static int (*const dipGets[])(void) = {
    dipGet<0>, dipGet<1>, dipGet<2>, dipGet<3>, dipGet<4>,  dipGet<5>,
    dipGet<6>, dipGet<7>, dipGet<8>, dipGet<9>, dipGet<10>, dipGet<11>,
};
static void (*const dipSets[])(int) = {
    dipSet<0>, dipSet<1>, dipSet<2>, dipSet<3>, dipSet<4>,  dipSet<5>,
    dipSet<6>, dipSet<7>, dipSet<8>, dipSet<9>, dipSet<10>, dipSet<11>,
};
static_assert(sizeof(dipGets) / sizeof(dipGets[0]) >= MENU_MAX_EMULATOR_OPTIONS, "a getter per menu row");
static_assert(sizeof(dipSets) / sizeof(dipSets[0]) >= MENU_MAX_EMULATOR_OPTIONS, "a setter per menu row");

// The rows of the variant just started, and the values kept for it. What the
// file holds that is not a choice of a row is left at its default.
static void startDips(int set, int variant)
{
    dips = ns1_variant_dips((ns1_set_id_t)set, variant, &ndips);
    dipsChanged = dipsReset = false;

    uint8_t defaults[NS1_DIP_PORTS];
    ns1_dip_defaults((ns1_set_id_t)set, variant, defaults);
    memcpy(dipPorts, defaults, sizeof(dipPorts));

    uint8_t saved[NS1_MAX_VARIANTS][NS1_DIP_PORTS];
    bool have[NS1_MAX_VARIANTS] = {};
    readDipFile(set, saved, have);
    menuDips = ndips < DIP_ROWS - 1 ? ndips : DIP_ROWS - 1; // and the Test menu row
    for (int k = 0; k < ndips; k++)
    {
        const int choice = have[variant] ? ns1_dip_choice(&dips[k], saved[variant]) : -1;
        if (choice >= 0)
            ns1_dip_select(&dips[k], dipPorts, choice);
        if (k < menuDips)
            dipOptions[k] = {dips[k].label, dips[k].help, dips[k].count, dips[k].names,
                             ns1_dip_choice(&dips[k], defaults), dipGets[k], dipSets[k]};
    }
    testOn = false;
    dipOptions[menuDips] = {"Test menu", "The game's own settings, while On", 2, testNames, 0, testGet, testSet};
    uint32_t restartRows = 0; // the switches of the board, not the options
    for (int k = 0; k < menuDips; k++)
        if (dips[k].port != NS1_DIP_OPTS)
            restartRows |= 1u << k;
    menuSetEmulatorOptions(dipOptions, menuDips + 1, restartRows);
    ns1_set_dips(dipPorts);
}

// ---------------------------------------------------------------------------
// Starting a set
// ---------------------------------------------------------------------------
static void waitSound();
static void takePicture();

// The data of the set started last, when built in PSRAM: freed before another
// set is loaded (the machine is not running then).
static const uint8_t *psramParts[NS1_P_COUNT];

static void freePsramParts()
{
    for (int p = 0; p < NS1_P_COUNT; p++)
    {
        if (psramParts[p])
            psramFree((void *)psramParts[p]);
        psramParts[p] = nullptr;
    }
}

static void startSet(int set)
{
    const int v = available[set];
    char dir[48];
    setDir(set, dir, sizeof(dir));
    const uint8_t *parts[NS1_P_COUNT];
    uint32_t sizes[NS1_P_COUNT];
    const uint64_t t0 = Frens::time_us();
    waitSound(); // the sound chips are not rendered on core1 while they are set up
    drawLoadingScreen(set); // at once: the load takes some seconds
    freePsramParts();
    ns1_load_progress = ArcadeUi::loadingBar;
    const ns1_files_t got = ns1_load((ns1_set_id_t)set, v, &romIo, dir, psramAlloc, psramFree, parts, sizes);
    ns1_load_progress = nullptr;
    if (got != ns1_variant_files((ns1_set_id_t)set, v))
    {
        drawFailedScreen(set, "Its files could not be read.");
        state = State::Failed;
        return;
    }
    for (int p = 0; p < NS1_P_COUNT; p++)
        psramParts[p] = parts[p];
    arenaUsed = 0;
    if (!ns1_start((ns1_set_id_t)set, v, parts, sizes, fastAlloc, psramAlloc))
    {
        drawFailedScreen(set, "There is not enough memory.");
        state = State::Failed;
        return;
    }
    loadEeprom(set);
    startDips(set, v);
    ns1_sound_reset();
    setView();
    takePicture();
    running = set;
    writeLastSet(set);
    printf("Started %s (%s) in %lu ms; %lu bytes kept in SRAM\n", ns1_sets[set].title, ns1_sets[set].variant_set[v],
           (unsigned long)((Frens::time_us() - t0) / 1000), (unsigned long)ns1_fast_bytes());
    ns1_pads_reset(&pads);
    state = State::Game;
}

static bool fromSplash = false; // the splash screen is still shown

static void enterChooser()
{
    running = -1;
    menuSetEmulatorOptions(nullptr, 0); // the DIP switches are those of a running set
    int sel = readLastSet();
    if (available[sel] < 0)
        for (int s = 0; s < NS1_SET_COUNT; s++)
            if (available[s] >= 0)
                sel = s;
    ns1_pads_reset(&pads);
    setTallCanvas(false); // the pages and the game list are drawn on the 320x240 canvas
    carouselBegin(carousel, carouselPlace[sel]);
    if (fromSplash)
        carouselReveal();
    fromSplash = false;
    state = State::Chooser;
}

// Where the board goes after booting, when a game is quit, or after a
// failure.
static void enterSets()
{
    if (navailable == 0)
    {
        state = State::NoSets;
        drawNoSetsScreen();
    }
    else if (navailable == 1)
    {
        for (int s = 0; s < NS1_SET_COUNT; s++)
            if (available[s] >= 0)
                startSet(s);
    }
    else
    {
#if FRENS_ATTRACT_APP
        // pico-bootLoader attract mode: a random set, which the carousel
        // runs to before it starts
        if (Frens::attractActive())
        {
            int pick = (int)(get_rand_32() % (uint32_t)navailable);
            for (int s = 0; s < NS1_SET_COUNT; s++)
                if (available[s] >= 0 && pick-- == 0)
                {
                    printf("Attract mode: set %d\n", s);
                    enterChooser();
                    carouselAttract(carousel, carouselPlace[s]);
                    return;
                }
        }
#endif
        enterChooser();
    }
}

// ---------------------------------------------------------------------------
// Audio: the frames' stereo samples to whichever sink is active.
//
// I2S, see pico-galagino's main.cpp (from pico-mooncresta): the ring keeps a
// cushion of AUDIO_CUSHION samples in front of each frame's burst, refilled
// with silence when the sink has drained, and a frame pushes one sample less
// or more when the level drifts. A frame's sound is pushed in parts while the
// next picture is drawn. HDMI: the data-island queue is clocked with the
// display and topped up by time (pushHdmiDue()). Runs from SRAM.
// ---------------------------------------------------------------------------
#define AUDIO_CUSHION 512   // ~12 ms
#define AUDIO_TRIM_BAND 192 // drift tolerated before a frame is trimmed

static inline int16_t applyGain(int x, int gainQ8)
{
    int32_t v = (x * gainQ8) >> 8;
    if (v > 32767)
        v = 32767;
    else if (v < -32768)
        v = -32768;
    return (int16_t)v;
}

static inline int ringQueued()
{
#if EXT_AUDIO_IS_ENABLED
    return I2S_AUDIO_RING_SIZE - 1 - EXT_AUDIO_GET_FREE();
#else
    return 0;
#endif
}

static inline void ringPut(int16_t l, int16_t r)
{
#if EXT_AUDIO_IS_ENABLED
    EXT_AUDIO_ENQUEUE_SAMPLE(l, r);
#else
    (void)l;
    (void)r;
#endif
}

#if NS1_FRAME_STATS
static uint64_t audioSq; // the pushed samples' energy, for the loudness in the stats
static uint32_t audioN;
static uint32_t diLevelMin = UINT32_MAX, diLevelMax; // the HDMI audio queue at a push
#endif

// A frame's sound goes out in parts, between the bands of the picture (see
// presentFrame()): `first` and `last` mark a frame's first and last part. The
// I2S ring's drift trim is decided at the first and applied at the last.
static int pushTrim = 0; // -1: one sample less this frame, +1: one more

static void __noinline __not_in_flash_func(pushAudio)(const int16_t *buf, int n, bool first, bool last)
{
    const bool mute = !settings.flags.audioEnabled;
#if NS1_FRAME_STATS
    for (int i = 0; i < 2 * n; i++)
        audioSq += (uint32_t)(buf[i] * buf[i]);
    audioN += (uint32_t)(2 * n);
#endif

    // the cushion and the drift trim, see above
    if (first)
    {
        const int queued = ringQueued();
        pushTrim = 0;
        if (queued < AUDIO_CUSHION / 4)
        {
            for (int i = queued; i < AUDIO_CUSHION; i++)
                ringPut(0, 0);
        }
        else if (queued > AUDIO_CUSHION + AUDIO_TRIM_BAND)
            pushTrim = -1;
        else if (queued < AUDIO_CUSHION - AUDIO_TRIM_BAND)
            pushTrim = 1;
    }
    const int repeat = last && pushTrim > 0;
    if (last && pushTrim < 0)
        n--;

    int16_t l = 0, r = 0;
    for (int i = 0; i < n; i++)
    {
        l = mute ? 0 : buf[2 * i];
        r = mute ? 0 : buf[2 * i + 1];
#if ENABLE_VU_METER
        if (settings.flags.enableVUMeter)
            addSampleToVUMeter((int16_t)((l + r) / 2));
#endif
        ringPut(applyGain(l, EXT_AUDIO_GAIN_Q8), applyGain(r, EXT_AUDIO_GAIN_Q8));
    }
    if (repeat)
        ringPut(applyGain(l, EXT_AUDIO_GAIN_Q8), applyGain(r, EXT_AUDIO_GAIN_Q8));
}

// The sound goes to the I2S ring (pushAudio(), a frame at a time) or to HDMI.
static inline bool extAudio()
{
#if EXT_AUDIO_IS_ENABLED
    return settings.flags.useExtAudio || Frens::isHeadPhoneJackConnected();
#else
    return false;
#endif
}

// HDMI: the data-island queue (256 packets of 4 samples, 23 ms) is drained
// with the display, and has no cushion to speak of. A frame at a time, it
// would run dry when the frames come irregularly (a frame that runs late).
// So it is topped up by time instead, to HDMI_TARGET samples, often (while
// core0 waits for the display, at the frame's start, after the game's
// frame): the longest stretch without a top-up is a frame of the CPUs, up to
// about 12 ms. Each frame's sound is taken as soon as it is made. pico_shared
// drops packets above HSTX_AUDIO_DI_HIGH_WATERMARK (200).
#define HDMI_TARGET 768 // 192 packets, 17.4 ms
// The sound and the display run at the same rate, so what is buffered (the
// queue and the frames made, not pushed yet) only grows when the queue runs
// dry: then it is given HDMI_DRY_CUSHION samples of silence, which stay as a
// margin for the frames' sound being made later or sooner (core1 starts on
// a frame's sound when the CPUs are done with the frame).
#define HDMI_DRY_CUSHION 352 // 8 ms
static const int16_t *hdmiSrc = nullptr; // the frame's sound being pushed, from hdmiPos on
static int hdmiPos = 0;

static void __not_in_flash_func(pushHdmi)(const int16_t *buf, int n)
{
    const bool mute = !settings.flags.audioEnabled;
#if NS1_FRAME_STATS
    for (int i = 0; i < 2 * n; i++)
        audioSq += (uint32_t)(buf[i] * buf[i]);
    audioN += (uint32_t)(2 * n);
#endif
    for (int i = 0; i < n; i++)
    {
        const int16_t l = mute ? 0 : buf[2 * i], r = mute ? 0 : buf[2 * i + 1];
#if ENABLE_VU_METER
        if (settings.flags.enableVUMeter)
            addSampleToVUMeter((int16_t)((l + r) / 2));
#endif
        hstx_push_audio_sample(applyGain(l, DVI_AUDIO_GAIN_Q8), applyGain(r, DVI_AUDIO_GAIN_Q8));
    }
}

static const int16_t *hdmiNextFrame();
static void hdmiFrameDone();

static void __not_in_flash_func(pushHdmiDue)()
{
    if (extAudio())
        return;
#if NS1_FRAME_STATS
    const uint32_t lvl = hstx_di_queue_get_level();
    if (lvl < diLevelMin)
        diLevelMin = lvl;
    if (lvl > diLevelMax)
        diLevelMax = lvl;
#endif
    if (hstx_di_queue_get_level() == 0)
    {
        for (int i = 0; i < HDMI_DRY_CUSHION; i++)
            hstx_push_audio_sample(0, 0);
    }
    for (;;)
    {
        const int level = (int)hstx_di_queue_get_level() * 4;
        if (level >= HDMI_TARGET)
            return;
        if (!hdmiSrc)
        {
            hdmiSrc = hdmiNextFrame();
            hdmiPos = 0;
            if (!hdmiSrc)
                return;
        }
        int n = HDMI_TARGET - level;
        if (n > SAMPLES_PER_FRAME - hdmiPos)
            n = SAMPLES_PER_FRAME - hdmiPos;
        pushHdmi(hdmiSrc + 2 * hdmiPos, n);
        hdmiPos += n;
        if (hdmiPos >= SAMPLES_PER_FRAME)
        {
            hdmiSrc = nullptr;
            hdmiFrameDone();
        }
    }
}

// ---------------------------------------------------------------------------
// The sound chips on core1, see "The sound chips on core1" above.
//
// Frames are handed over through SOUND_SLOTS slots, frame i in slot i mod
// SOUND_SLOTS, with three counters: core0 copies a frame's events into its
// slot and raises `posted`; core1 makes the sound of each frame posted and
// raises `done`; core0 pushes the sound of the frames done and raises
// `pushed`. core0 posts frame k at the end of its own work on it (about 10 ms
// into the frame) and pushes frame k-1 at the start of frame k+2: core1 has
// nearly two frames for each frame, while it also serves the display's
// interrupts, so core0 never has to wait for it. A slot is only written by
// core1 between its post and its sound being done, and by core0 otherwise.
// ---------------------------------------------------------------------------
#define SOUND_SLOTS 3
static bool soundOnCore1 = false;
// the slots' events in PSRAM, as pico-cps1 (SRAM is short; core1 reads a
// frame's few KB once)
static ns1_event_t *core1Events[SOUND_SLOTS];
static int core1Nevents[SOUND_SLOTS];
static int16_t *core1Audio[SOUND_SLOTS]; // as audioBuf, a slot each
static volatile uint32_t soundPosted = 0, soundDone = 0;
static uint32_t soundPushed = 0; // core0's own

#if NS1_FRAME_STATS
static void statsStartCounter();
#endif

// core1's work, the picture (drawPicture, video below) and the sound
static volatile uint32_t drawPosted = 0, drawDone = 0;
static volatile uint32_t soundForced = 0; // sound made late in a frame: two frames behind
static volatile bool core1InSound = false;  // core1 is making a frame's sound
static uint32_t postLateMax = 0, postInSound = 0; // core0: hand-overs, after the frame start, us; while core1 made sound
static void drawPicture();
static volatile uint32_t frameStartUs = 0; // the start of the display frame being drawn (core0's pace)
#define DISPLAY_FRAME_US 16683u
#define SOUND_GUARD_US 5500u   // the sound of a frame takes up to about 5 ms
#define SOUND_EARLIEST_US 1000u // a picture is handed over within this of the frame's start

static void __not_in_flash_func(soundTask)()
{
#if NS1_FRAME_STATS
    static bool counting = false; // the cycle counter is per core
    if (!counting)
    {
        statsStartCounter();
        counting = true;
    }
#endif
    if (drawDone != drawPosted)
    {
        // a picture handed over: drawn at once, at the display frame's start
        __dmb();
        drawPicture();
        __dmb();
        drawDone = drawPosted;
        return;
    }
    const uint32_t done = soundDone;
    if (done == soundPosted)
        return;
    // Not in the last SOUND_GUARD_US of a display frame, nor in its first
    // SOUND_EARLIEST_US: the next picture is handed over at the frame's start
    // and must begin at once (core0 updates frameStartUs only when it sees
    // the new frame: just after the start the phase still looks small). The
    // sound has time (it is pushed two frames after it is posted): after the
    // picture is the place for it, unless it is two frames behind.
    {
        // where in its display frame the display is: frameStartUs was one
        // frame's start, the frames are DISPLAY_FRAME_US apart
        const uint32_t phase = (time_us_32() - frameStartUs) % DISPLAY_FRAME_US;
        if (phase < SOUND_EARLIEST_US || phase > DISPLAY_FRAME_US - SOUND_GUARD_US)
        {
            if (soundPosted - done < 2)
                return;
            soundForced = soundForced + 1;
        }
    }
    __dmb();
    core1InSound = true;
    const int slot = done % SOUND_SLOTS;
#if NS1_NO_SOUND_TEST
    // measuring: no sound chips, to see what they cost core0 through the
    // shared XIP cache
    memset(core1Audio[slot], 0, AUDIO_FRAME_BYTES);
#else
    ns1_sound_frame(core1Events[slot], core1Nevents[slot], core1Audio[slot], SAMPLES_PER_FRAME);
#endif
    __dmb();
    core1InSound = false;
    soundDone = done + 1;
}

// Waits until core1 has made the sound of frames up to `frames`. A core1 that
// does not answer (it should within a frame) makes the sound go back to core0.
static void __not_in_flash_func(waitSoundDone)(uint32_t frames)
{
    const uint64_t t0 = Frens::time_us();
    while ((int32_t)(soundDone - frames) < 0)
    {
        if (Frens::time_us() - t0 > 100000)
        {
            printf("Sound on core1 does not answer: on core0 from now on\n");
            video_output_set_background_task(nullptr);
            soundOnCore1 = false;
            soundDone = soundPosted;
            break;
        }
        tight_loop_contents();
    }
    __dmb();
}

// core1 idle, nothing pending: before the sound chips are reset or set up,
// and around the settings menu. The sound not pushed yet is dropped.
static void waitDraw();
static void waitSound()
{
    hdmiSrc = nullptr;
    if (!soundOnCore1)
        return;
    waitDraw(); // and the picture: core1 idle
    waitSoundDone(soundPosted);
    soundPushed = soundPosted;
}

static void __not_in_flash_func(postSound)(const ns1_event_t *events, int n)
{
    if (soundPosted - soundPushed >= SOUND_SLOTS)
    {
        // the slot is still taken (not pushed yet): drop that frame's sound
        waitSoundDone(soundPushed + 1);
        if (hdmiSrc == core1Audio[soundPushed % SOUND_SLOTS])
            hdmiSrc = nullptr; // HDMI was pushing it
        soundPushed++;
    }
    const int slot = soundPosted % SOUND_SLOTS;
    ns1_event_t *dst = core1Events[slot];
    for (int i = 0; i < n; i++)
        dst[i] = events[i];
    core1Nevents[slot] = n;
    __dmb();
    soundPosted = soundPosted + 1;
}

// The sound to push at the start of a frame: two frames before the one posted
// last, or nothing when there is none yet.
static const int16_t *__not_in_flash_func(core1SoundToPush)()
{
    if (soundPosted - soundPushed < SOUND_SLOTS)
        return nullptr;
    waitSoundDone(soundPushed + 1);
    if (!soundOnCore1)
        return nullptr;
    const int16_t *audio = core1Audio[soundPushed % SOUND_SLOTS];
    soundPushed++;
    return audio;
}

// The sound of the frame just run: made here, or handed to core1.
static void __not_in_flash_func(makeSound)()
{
    const ns1_event_t *events;
    const int n = ns1_take_events(&events);
    if (soundOnCore1)
    {
        postSound(events, n);
        return;
    }
    ns1_sound_frame(events, n, audioBuf, SAMPLES_PER_FRAME);
    audioPending = true;
}

// At the start of a frame: the sound of an earlier frame to the audio sinks.
// HDMI's next frame of sound: the oldest one made and not pushed yet, or
// none. Its slot stays taken (`pushed` is raised by hdmiFrameDone()) while it
// is pushed.
static const int16_t *__not_in_flash_func(hdmiNextFrame)()
{
    if (soundOnCore1)
    {
        if (soundDone == soundPushed)
            return nullptr;
        __dmb();
        return core1Audio[soundPushed % SOUND_SLOTS];
    }
    return audioPending ? audioBuf : nullptr;
}

static void __not_in_flash_func(hdmiFrameDone)()
{
    if (soundOnCore1)
        soundPushed++;
    else
        audioPending = false;
}

// The sound switched from HDMI to I2S (the headphone jack): the frame HDMI
// was pushing is dropped.
static void __not_in_flash_func(hdmiRelease)()
{
    if (hdmiSrc)
    {
        hdmiSrc = nullptr;
        hdmiFrameDone();
    }
}

// I2S: the sound to push in this frame, an earlier frame's, or none yet.
static const int16_t *__not_in_flash_func(frameSoundToPush)()
{
    if (soundOnCore1)
        return core1SoundToPush();
    if (!audioPending)
        return nullptr;
    audioPending = false;
    return audioBuf;
}

// I2S: part `part` of PUSH_PARTS of a frame's sound. In parts between the
// bands, so that the push does not hold up one band (see presentFrame()).
#define PUSH_PARTS 4
static void __not_in_flash_func(pushSoundPart)(const int16_t *audio, int part)
{
    const int a = SAMPLES_PER_FRAME * part / PUSH_PARTS, b = SAMPLES_PER_FRAME * (part + 1) / PUSH_PARTS;
    pushAudio(audio + 2 * a, b - a, part == 0, part == PUSH_PARTS - 1);
}

// The sound, in a frame that does not draw: HDMI topped up, or for I2S a
// frame's sound at once.
static void __not_in_flash_func(pushFrameSound)()
{
    if (!extAudio())
    {
        pushHdmiDue();
        return;
    }
    hdmiRelease();
    const int16_t *audio = frameSoundToPush();
    if (audio)
        for (int part = 0; part < PUSH_PARTS; part++)
            pushSoundPart(audio, part);
}

// ---------------------------------------------------------------------------
// Video: the pictures are drawn on core1 (the four CPUs take most of core0's
// frame). When a frame's emulation ends, ns1_render_begin takes the picture:
// the colours, the sprites and the layers' registers as they are then. At
// the start of the next display frame core0 hands it to core1 (presentFrame),
// which draws it band by band, each band ahead of the display, while core0
// runs the next frame; the tile RAM is read as it is while that runs, as the
// board's own display reads it. A frame that ran late (the display frame it
// was meant for had begun) is not drawn: its bands would race the display.
// core1 makes the sound after the picture (soundTask). The borders above and
// below the picture are painted (by core0, core1 idle) only when they need
// it.
// ---------------------------------------------------------------------------
static bool bordersValid = false;
static bool fpsShown = false;
static bool skipDraw = false;                     // the last frame ran late: this one is not drawn
// drawPosted, drawDone (with soundTask): pictures handed to core1, and drawn
static volatile uint32_t drawTorn = 0;            // bands core1 finished after the display had sent them
static volatile uint32_t drawCore1Us = 0;         // core1's time for the last picture
static volatile uint32_t drawStartMax = 0;        // the latest core1 began a picture after its frame's start, us
static volatile uint32_t drawLate = 0;            // pictures core1 began more than 1 ms after their frame's start
static bool drawShowFps = false;                  // the picture's frame rate digits
static int pictureBuf = 0;                        // the buffer of the picture taken last (ns1_render_begin)
static volatile int drawBuf = 0;                  // the buffer of the picture handed to core1
static uint32_t drawBusy = 0;                     // frames whose picture was dropped: core1 still drawing the last
static uint32_t lastEmuUs = 0;

#if NS1_FRAME_STATS
#include "hardware/structs/m33.h"
#include "hardware/structs/xip_ctrl.h"
#include "hardware/clocks.h"

// ns1_internal.h's profiling: cycles per part of a frame, from the DWT cycle
// counter
#define NS1_NPROF 13
extern "C" uint32_t ns1_prof[NS1_NPROF];

extern "C" uint32_t __not_in_flash_func(ns1_cycles)(void)
{
    return m33_hw->dwt_cyccnt;
}

static void statsStartCounter()
{
    m33_hw->demcr |= M33_DEMCR_TRCENA_BITS;
    m33_hw->dwt_ctrl |= M33_DWT_CTRL_CYCCNTENA_BITS;
}

// A window of 300 game frames. Its frame rates are measured against the
// clock: the game frames run, the pictures drawn and the frames the display
// showed, from the time the window took. The printout itself blocks core0 for
// about 30 ms (stdio on the UART); the pacing is set back on the display
// afterwards, so it does not show as a late frame in the next window.
static struct
{
    uint32_t frames, emu_sum, emu_max, draw_sum, draw_max;
    uint32_t idle_sum, idle_min, late, skipped; // paceFrame(): the wait for the display
    uint32_t behind;                           // of the late frames: in the right display frame, too late to draw
    uint32_t torn;                             // bands finished after the display had passed them
    uint32_t run_max, post_max, begin_max, push_max; // the parts' longest, us
    uint32_t dropped;                          // display frames the game did not run (lagging more than a frame)
    uint64_t t0;                               // the window's start
    uint32_t disp0;                            // the display's frame counter then
    uint32_t underruns0;                       // the HDMI audio underruns then
    uint32_t underruns60;                      // and after the window's first second
    uint32_t xip_emu_acc, xip_emu_miss, xip_draw_acc, xip_draw_miss; // XIP cache accesses and misses (both cores)
    uint32_t cycles_run[4];                    // the CPUs' cycles run (not skipped), summed
    uint32_t torn0;                            // core1's torn bands (drawTorn) at the window's start
} stats = {};

static void paceFrame(bool init);
static inline uint32_t displayFrameCounter();

static void statsWindowStart()
{
    memset(&stats, 0, sizeof(stats));
    stats.idle_min = UINT32_MAX;
    stats.t0 = Frens::time_us();
    stats.disp0 = displayFrameCounter();
    stats.underruns0 = hstx_di_queue_get_underrun_count();
    stats.torn0 = drawTorn;
}

// x frames in us microseconds, as frames a second with two decimals
static void printRate(const char *what, uint32_t x, uint64_t us)
{
    const uint32_t r = us ? (uint32_t)(((uint64_t)x * 100000000ull + us / 2) / us) : 0;
    printf("%s %lu.%02lu", what, (unsigned long)(r / 100), (unsigned long)(r % 100));
}

// The last window's numbers, for the frame rate line on screen (the serial
// console is not always there): emulation, drawing and the sound chips
// (core1) per frame, and the least time left, in tenths of ms.
static char statsLine[40];
// the frame rate shown on screen: the time between its passes in the window
static uint32_t overlayDtMin = UINT32_MAX, overlayDtMax, overlayPasses;

static void statsAdd(uint32_t emu, uint32_t draw)
{
    if (stats.t0 == 0)
        statsWindowStart();
    for (int c = 0; c < 4; c++)
        stats.cycles_run[c] += ns1_stats()->cycles_run[c];
    stats.emu_sum += emu;
    stats.draw_sum += draw;
    if (emu > stats.emu_max)
        stats.emu_max = emu;
    if (draw > stats.draw_max)
        stats.draw_max = draw;
    if (++stats.frames == 60)
        stats.underruns60 = hstx_di_queue_get_underrun_count();
    if (stats.frames == 300)
    {
        const uint64_t us = Frens::time_us() - stats.t0;
        const uint32_t underrunsEnd = hstx_di_queue_get_underrun_count();
        const uint32_t disp = displayFrameCounter() - stats.disp0;
        printRate("frame rate: game", stats.frames, us);
        printRate(", drawn", stats.frames - stats.skipped, us);
        printRate(", display", disp, us);
        printf(" fps; %lu display frames dropped (%lu frames in %lu ms)\n", (unsigned long)stats.dropped,
               (unsigned long)stats.frames, (unsigned long)(us / 1000));
        printf("  overlay: %lu passes, %lu to %lu us apart, shows %lu\n", (unsigned long)overlayPasses,
               (unsigned long)(overlayPasses ? overlayDtMin : 0), (unsigned long)overlayDtMax, (unsigned long)fps);
        overlayDtMin = UINT32_MAX;
        overlayDtMax = 0;
        overlayPasses = 0;
        if (stats.frames)
            printf("  xip a frame: emulate %lu accesses %lu misses, draw %lu accesses %lu misses\n",
                   (unsigned long)(stats.xip_emu_acc / stats.frames),
                   (unsigned long)(stats.xip_emu_miss / stats.frames),
                   (unsigned long)(stats.xip_draw_acc / stats.frames),
                   (unsigned long)(stats.xip_draw_miss / stats.frames));
        printf("frame stats: emulate %lu us (max %lu), draw %lu us (max %lu)\n",
               (unsigned long)(stats.emu_sum / stats.frames), (unsigned long)stats.emu_max,
               (unsigned long)(stats.draw_sum / stats.frames), (unsigned long)stats.draw_max);
        const uint32_t mhz = clock_get_hz(clk_sys) / 1000000;
        printf("  max us: the frame's CPUs %lu, sound hand-off %lu, object list %lu, sound push %lu\n",
               (unsigned long)stats.run_max, (unsigned long)stats.post_max, (unsigned long)stats.begin_max,
               (unsigned long)stats.push_max);
        printf("  idle us: avg %lu min %lu, late frames %lu (%lu of them less than a frame), frames not drawn %lu, "
               "bands torn %lu\n",
               (unsigned long)(stats.idle_sum / stats.frames), (unsigned long)stats.idle_min,
               (unsigned long)stats.late, (unsigned long)stats.behind, (unsigned long)stats.skipped,
               (unsigned long)(drawTorn - stats.torn0));
        printf("  core1: a picture %lu us, began at most %lu us after its frame's start (%lu more than 1 ms); %lu "
               "pictures left out (core1 still drawing); sound made late in a frame %lu times\n",
               (unsigned long)drawCore1Us, (unsigned long)drawStartMax, (unsigned long)drawLate,
               (unsigned long)drawBusy, (unsigned long)soundForced);
        printf("  core0: pictures handed over at most %lu us after the frame's start, %lu of them while core1 made "
               "sound\n",
               (unsigned long)postLateMax, (unsigned long)postInSound);
        postLateMax = 0;
        postInSound = 0;
        drawStartMax = 0;
        drawBusy = 0;
        drawLate = 0;
        soundForced = 0;
        {
            uint32_t us[NS1_NPROF];
            for (int i = 0; i < NS1_NPROF; i++)
                us[i] = ns1_prof[i] / mhz / stats.frames;
            const uint32_t cpus = us[0] + us[1] + us[2] + us[3];
            printf("  parts us: main %lu, sub %lu, sound %lu, MCU %lu; the board %lu (YM timers %lu); sound %lu "
                   "(core1); draw %lu (layers %lu, sprites %lu, colours %lu), list %lu\n",
                   (unsigned long)us[0], (unsigned long)us[1], (unsigned long)us[2], (unsigned long)us[3],
                   (unsigned long)(us[4] > cpus ? us[4] - cpus : 0), (unsigned long)us[11], (unsigned long)us[5],
                   (unsigned long)us[8], (unsigned long)us[7], (unsigned long)us[6], (unsigned long)us[9],
                   (unsigned long)us[10]);
            // on screen: emulation, drawing, layers, sprites, the least idle
            // time and the sound (core1), in tenths of ms
            const uint32_t e = stats.emu_sum / stats.frames / 100, d = stats.draw_sum / stats.frames / 100;
            const uint32_t i = stats.idle_min / 100, so = us[5] / 100, l = us[7] / 100, p = us[6] / 100;
            snprintf(statsLine, sizeof(statsLine), "e%lu.%lu d%lu.%lu l%lu.%lu p%lu.%lu i%lu.%lu s%lu.%lu",
                     (unsigned long)(e / 10), (unsigned long)(e % 10), (unsigned long)(d / 10),
                     (unsigned long)(d % 10), (unsigned long)(l / 10), (unsigned long)(l % 10),
                     (unsigned long)(p / 10), (unsigned long)(p % 10), (unsigned long)(i / 10),
                     (unsigned long)(i % 10), (unsigned long)(so / 10), (unsigned long)(so % 10));
        }
        memset(ns1_prof, 0, sizeof(ns1_prof[0]) * NS1_NPROF);
        const ns1_stats_t *st = ns1_stats();
        printf("  machine: pc %04x %04x %04x %04x, cycles run a frame main %lu sub %lu sound %lu MCU %lu (of %d), "
               "sound events max %lu (dropped %lu), watchdog resets %lu, audio rms %lu\n",
               st->pc[0], st->pc[1], st->pc[2], st->pc[3], (unsigned long)(stats.cycles_run[0] / stats.frames),
               (unsigned long)(stats.cycles_run[1] / stats.frames), (unsigned long)(stats.cycles_run[2] / stats.frames),
               (unsigned long)(stats.cycles_run[3] / stats.frames), NS1_FRAME_CYCLES, (unsigned long)st->max_events,
               (unsigned long)st->events_dropped, (unsigned long)st->watchdog_resets,
               (unsigned long)(audioN ? (uint32_t)__builtin_sqrt((double)audioSq / audioN) : 0));
        // The HDMI audio: packets the display wanted when the queue was empty
        // (heard as a gap), counted over the window (the printout itself
        // holds core0 for about two frames, which the display then misses;
        // see statsWindowStart), and the queue's level at a push
        // (the printout holds core0 for two frames, whose sound the queue
        // then lacks: underruns in the window's first second)
        printf("  hdmi audio: %lu underruns (%lu after the first second), queue at a push min %lu max %lu\n",
               (unsigned long)(underrunsEnd - stats.underruns0), (unsigned long)(underrunsEnd - stats.underruns60),
               (unsigned long)diLevelMin, (unsigned long)diLevelMax);
        diLevelMin = UINT32_MAX;
        diLevelMax = 0;
        audioSq = 0;
        audioN = 0;
        paceFrame(true); // the printout took ~30 ms: not the game's lateness
        statsWindowStart();
    }
}
#endif

static uint32_t lastDrawUs = 0; // core1's time for the last picture, for the stats

// Where the display is. The frame counter advances at the start of the
// vertical sync (480p: line 10 of 525); the picture's row y is sent
// 2 + 33 + 480 * (picY + y) / fbHeight lines later. A frame that had to wait for the
// counter knows that moment exactly (frameStartUs); the frames after it are
// DISPLAY_FRAME_US apart (59.94 Hz, as measured on the Fruit Jam).
#define DISPLAY_LINE_NS ((DISPLAY_FRAME_US * 1000u) / 525u)
static inline uint32_t rowSentUs(int y) // after the frame's start
{
    return ((uint32_t)(2 + 33 + (480 * (picY + y)) / fbHeight) * DISPLAY_LINE_NS) / 1000u;
}
// The latest a picture may start drawing after its display frame began: the
// first band (the slowest ~1 ms) must be done before row 0 is sent.
#define DRAW_START_LIMIT_US 500u

// The columns left and right of the picture, and the rows above and below.
static void paintBorders()
{
    const uint16_t black = rgb(0, 0, 0);
    for (int y = 0; y < fbHeight; y++)
    {
        uint16_t *dst = fbLine(y);
        if (y < picY || y >= picY + picH)
        {
            for (int x = 0; x < fbWidth; x++)
                dst[x] = black;
            continue;
        }
        for (int x = 0; x < picX; x++)
            dst[x] = black;
        for (int x = picX + picW; x < fbWidth; x++)
            dst[x] = black;
    }
}


// The frame rate and the HSTX auto-resyncs since boot, over the top left of
// the picture (which fills the display): "60", and below it "R0" ("R" and a
// digit, "R+" from 10 on; the serial log gives the exact total with each
// resync). Drawn right after the first band, before the display reaches it
// (as pico-rastan).
static void drawFps()
{
    char s[3] = {(char)('0' + (fps / 10) % 10), (char)('0' + fps % 10), 0};
    overlayText(0, 0, s, rgb(255, 255, 255), rgb(0, 0, 0));
#if FRENS_HDMI // the LCD (FRENS_LCD) has no resyncs
    const int n = get_video_output_resync_count();
    char r[3] = {'R', (char)(n < 10 ? '0' + n : '+'), 0};
    overlayText(0, 1, r, rgb(255, 255, 255), rgb(0, 0, 0));
#endif
}

// core1: the picture handed over, band by band, each before the display
// reaches it (it began sending the picture's frame when the picture was
// handed over).
static void __not_in_flash_func(drawPicture)()
{
    const uint32_t t0 = time_us_32();
    if (t0 - frameStartUs > drawStartMax && t0 - frameStartUs < DISPLAY_FRAME_US)
        drawStartMax = t0 - frameStartUs;
    if (t0 - frameStartUs > 1000u && t0 - frameStartUs < DISPLAY_FRAME_US)
        drawLate = drawLate + 1;
    for (int y = 0; y < picH; y += DRAW_BAND)
    {
#if FRENS_LCD
        ns1_render_rows(drawBuf, bandBuf, picW, y, y + DRAW_BAND);
        for (int i = 0; i < DRAW_BAND && y + i < picH; i++)
            copyRow(fbLine(picY + y + i) + picX, bandBuf + i * picW, picW);
#else
        ns1_render_rows(drawBuf, fbLine(picY + y) + picX, fbWidth, y, y + DRAW_BAND);
#endif
        if (time_us_32() - frameStartUs > rowSentUs(y))
            drawTorn = drawTorn + 1;
        if (y == 0 && drawShowFps)
            drawFps();
    }
    drawCore1Us = time_us_32() - t0;
}

// The background task's core1 is not answering (soundOnCore1 false): the
// pictures are drawn on core0, in presentFrame.
static bool picturesOnCore1()
{
    return soundOnCore1;
}

// Waits until core1 has drawn the picture handed over. It began at the
// display frame's start and takes about half a frame: by the end of the
// frame's emulation it is done.
static void __not_in_flash_func(waitDraw)()
{
    const uint64_t t0 = Frens::time_us();
    while (drawDone != drawPosted)
    {
        if (Frens::time_us() - t0 > 100000)
        {
            printf("Drawing on core1 does not answer: sound and pictures on core0 from now on\n");
            video_output_set_background_task(nullptr);
            soundOnCore1 = false;
            soundDone = soundPosted;
            drawDone = drawPosted;
            break;
        }
        tight_loop_contents();
    }
    __dmb();
}

// Takes the frame's picture (ns1_render_begin) into the buffer core1 is not
// drawing; should it still be drawing the one about to be taken into, its
// end is awaited.
static void __not_in_flash_func(takePicture)()
{
    if (drawDone != drawPosted && drawBuf != pictureBuf)
        waitDraw();
    pictureBuf = ns1_render_begin();
}

static void __noinline __not_in_flash_func(presentFrame)()
{
    if (state != State::Game)
    {
        pushFrameSound(); // the silence of the menus
        return;
    }
    const bool showFps = settings.flags.displayFrameRate;
    if (drawDone != drawPosted)
    {
        // core1 is still drawing the last picture (it took longer than a
        // frame): this one is left out rather than keep core0 waiting
        drawBusy++;
        pushFrameSound();
        return;
    }
    __dmb();

    // the canvas for the view the picture was taken for (ns1_render_begin;
    // the Tate setting takes effect from there): tall for the upright one
    picW = ns1_view_w();
    picH = ns1_view_h();
    const bool tall = picH > SCREENHEIGHT;
    if (setTallCanvas(tall))
        bordersValid = false;
    picX = (fbWidth - picW) / 2;
    picY = (fbHeight - picH) / 2;

    if (!bordersValid || (fpsShown && !showFps))
    {
        paintBorders();
        bordersValid = true;
        skipDraw = false;
    }
    fpsShown = showFps;

    if (!skipDraw)
    {
        drawShowFps = showFps;
        drawBuf = pictureBuf;
        if (picturesOnCore1())
        {
            __dmb();
            drawPosted = drawPosted + 1; // core1 draws it now (soundTask)
            const uint32_t late = time_us_32() - frameStartUs;
            if (late > postLateMax)
                postLateMax = late;
            if (core1InSound)
                postInSound++;
        }
        else
            drawPicture();
    }
#if NS1_FRAME_STATS
    else
        stats.skipped++;
#endif
    pushFrameSound(); // an earlier frame's sound, while core1 draws
    lastDrawUs = drawCore1Us;
}

// ---------------------------------------------------------------------------
// Input
// ---------------------------------------------------------------------------

// One GPIO port's pad in io::GamePadState button bits; see pico-outrun's
// nespadGameBits() for why the pad type is read as "SNES or not".
static uint32_t nespadGameBits(uint16_t n, uint8_t type)
{
    typedef io::GamePadState::Button B;
    uint32_t b = 0;
    if (n & (1u << 2)) b |= B::SELECT;
    if (n & (1u << 3)) b |= B::START;
    if (n & (1u << 4)) b |= B::UP;
    if (n & (1u << 5)) b |= B::DOWN;
    if (n & (1u << 6)) b |= B::LEFT;
    if (n & (1u << 7)) b |= B::RIGHT;
    if (type != NESPAD_TYPE_SNES)
    {
        if (n & (1u << 0)) b |= B::A;
        if (n & (1u << 1)) b |= B::B;
    }
    else
    {
        if (n & (1u << 0)) b |= B::B;
        if (n & (1u << 1)) b |= B::Y;
        if (n & (1u << 8)) b |= B::A;
        if (n & (1u << 9)) b |= B::X;
    }
    return b;
}

// io::GamePadState buttons to ns1_input.h's pad bits.
static uint32_t padBits(uint32_t b)
{
    typedef io::GamePadState::Button B;
    uint32_t p = 0;
    if (b & B::A) p |= NS1_PAD_A;
    if (b & B::B) p |= NS1_PAD_B;
    if (b & B::X) p |= NS1_PAD_X;
    if (b & B::Y) p |= NS1_PAD_Y;
    if (b & B::SELECT) p |= NS1_PAD_SELECT;
    if (b & B::START) p |= NS1_PAD_START;
    if (b & B::UP) p |= NS1_PAD_UP;
    if (b & B::DOWN) p |= NS1_PAD_DOWN;
    if (b & B::LEFT) p |= NS1_PAD_LEFT;
    if (b & B::RIGHT) p |= NS1_PAD_RIGHT;
    return p;
}

// The two players' controllers: *p1 and *p2 the pads' own buttons (coin,
// start, the menu), *g1 and *g2 by role, which the game plays (ns1_pads_roles():
// the Button Layout setting applies to the pads with four face buttons).
// Player 1: the first USB pad, the first GPIO pad and the Wii pad; player 2:
// the second USB pad and the second GPIO pad.
static void readPads(uint16_t wii, uint32_t *p1, uint32_t *p2, uint32_t *g1, uint32_t *g2)
{
    typedef io::GamePadState::Button B;
    const int snesLayout = settings.flags.snesButtonLayout;
    uint32_t a = 0, b = 0, ga = 0, gb = 0;
    // One pad: its buttons, and the same by role.
    auto add = [snesLayout](uint32_t &p, uint32_t &g, uint32_t buttons, bool fourFaceButtons) {
        const uint32_t bits = padBits(buttons);
        p |= bits;
        g |= ns1_pads_roles(bits, snesLayout && fourFaceButtons);
    };
    auto &gp = io::getCurrentGamePadState(0);
    if (gp.connected)
        add(a, ga, gp.buttons, gp.snesFaceButtons);
    auto &gp2 = io::getCurrentGamePadState(1);
    if (gp2.connected)
        add(b, gb, gp2.buttons, gp2.snesFaceButtons);
#if NES_PIN_CLK != -1
    add(a, ga, nespadGameBits(nespad_states_ext[0], nespad_padtype[0]), nespad_padtype[0] == NESPAD_TYPE_SNES);
#endif
#if NES_PIN_CLK_1 != -1
    add(b, gb, nespadGameBits(nespad_states_ext[1], nespad_padtype[1]), nespad_padtype[1] == NESPAD_TYPE_SNES);
#endif
    uint32_t w = 0;
    if (wii & (1u << 0)) w |= B::A;
    if (wii & (1u << 1)) w |= B::B;
    if (wii & (1u << 2)) w |= B::SELECT;
    if (wii & (1u << 3)) w |= B::START;
    if (wii & (1u << 4)) w |= B::UP;
    if (wii & (1u << 5)) w |= B::DOWN;
    if (wii & (1u << 6)) w |= B::LEFT;
    if (wii & (1u << 7)) w |= B::RIGHT;
    if (wii & (1u << 8)) w |= B::X;
    if (wii & (1u << 9)) w |= B::Y;
    add(a, ga, w, true); // the Wii Classic controller has four, as pico-infonesPlus takes it
    *p1 = a;
    *p2 = b;
    *g1 = ga;
    *g2 = gb;
}

// ---------------------------------------------------------------------------
// Wii Classic controller (I2C): started here before the game and retried
// about once a second while no pad answers. From pico-mooncresta.
// ---------------------------------------------------------------------------
#if WII_PIN_SDA >= 0 and WII_PIN_SCL >= 0
static void wiipadPoll()
{
    static int frames = 0;
    if (wiipad_is_connected() || ++frames < 60)
        return;
    frames = 0;
    wiipad_begin();
}
#endif

// ---------------------------------------------------------------------------
// Frame pacing: one game frame per displayed frame, from the display's frame
// counter (see pico-galagino's main.cpp). A frame that overruns a displayed
// frame is caught up by starting the next one at once, so no sound is lost,
// and the next picture is not drawn, which gives the time back; one more than
// a frame behind, the missed frames are dropped.
// ---------------------------------------------------------------------------
static inline uint32_t displayFrameCounter()
{
    return hstx_getframecounter();
}

#define PACE_PUSH_GUARD_US 600u // no HDMI top-up this close to a frame's start

static void paceFrame(bool init)
{
    static uint32_t target = 0;
    static uint32_t syncCount = 0, syncUs = 0; // the last display frame start seen as it happened
    static bool synced = false;
    if (init)
    {
        target = displayFrameCounter();
        skipDraw = false;
        synced = false;
        return;
    }
    target++;
    const int32_t lag = (int32_t)(displayFrameCounter() - target);
#if NS1_FRAME_STATS
    const uint64_t w0 = Frens::time_us();
#endif
    skipDraw = false;
    if (lag < 0)
    {
        // HDMI is topped up while this waits (so that the top-up after the
        // first band, which has the least time to spare, is small), but not
        // close to the display frame's start, where the drawing begins
        const uint32_t due = syncUs + (target - syncCount) * DISPLAY_FRAME_US;
        while ((int32_t)(displayFrameCounter() - target) < 0)
        {
            if (synced && (int32_t)(due - time_us_32()) > (int32_t)PACE_PUSH_GUARD_US)
                pushHdmiDue();
            __compiler_memory_barrier(); // the counter is advanced by core1
        }
        frameStartUs = syncUs = time_us_32();
        syncCount = target;
        synced = true;
    }
    else if (lag > 0)
    {
        target = displayFrameCounter();
        skipDraw = true;
        synced = false;
#if NS1_FRAME_STATS
        stats.late++;
        stats.dropped += (uint32_t)lag; // display frames without a game frame of their own
#endif
    }
    else
    {
        // The display frame this one was meant for has begun. Drawn now,
        // the picture would be overwritten while the display sends it (torn
        // lines), unless it began only just now.
        frameStartUs = syncUs + (target - syncCount) * DISPLAY_FRAME_US;
        if (!synced || time_us_32() - frameStartUs > DRAW_START_LIMIT_US)
        {
            skipDraw = true;
#if NS1_FRAME_STATS
            stats.late++;
            stats.behind++;
#endif
        }
    }
#if NS1_FRAME_STATS
    const uint32_t idle = (uint32_t)(Frens::time_us() - w0);
    stats.idle_sum += idle;
    if (idle < stats.idle_min)
        stats.idle_min = idle;
#endif
}

// ---------------------------------------------------------------------------
// Once per frame
// ---------------------------------------------------------------------------
static void processPerFrame()
{
    paceFrame(false);

    // The frame rate: the game's frames counted over a second. The time
    // between two frame starts would not do: the frame after one that ran
    // late starts at once, to catch up.
    if (settings.flags.displayFrameRate)
    {
        static uint64_t fpsStart = 0;
        static uint32_t fpsFrames = 0;
        uint64_t now = Frens::time_us();
        uint64_t dt = now - lastFrameUs;
        lastFrameUs = now;
        if (fpsStart == 0 || now - fpsStart > 3000000)
        {
            fpsStart = now; /* first pass, or back from a menu */
            fpsFrames = 0;
        }
        else if (++fpsFrames, now - fpsStart >= 1000000)
        {
            fps = (uint32_t)(((uint64_t)fpsFrames * 1000000 + (now - fpsStart) / 2) / (now - fpsStart));
            fpsStart = now;
            fpsFrames = 0;
        }
#if NS1_FRAME_STATS
        if (dt < overlayDtMin)
            overlayDtMin = (uint32_t)dt;
        if (dt > overlayDtMax)
            overlayDtMax = (uint32_t)dt;
        overlayPasses++;
#endif
    }

#if NS1_FRAME_STATS
    xip_ctrl_hw->ctr_acc = 0; // saturating counters: cleared before each part
    xip_ctrl_hw->ctr_hit = 0;
#endif
    presentFrame(); // and, after its second band, the sound of an earlier frame
    if (state == State::Chooser)
        carouselRender(carousel); // ahead of the scan-out
#if NS1_FRAME_STATS
    {
        const uint32_t a = xip_ctrl_hw->ctr_acc, h = xip_ctrl_hw->ctr_hit;
        stats.xip_draw_acc += a;
        stats.xip_draw_miss += a - h;
    }
#endif

    Frens::pollHeadPhoneJack();

#if ENABLE_VU_METER
    // Fruit Jam Button 2 toggles the VU meter, as in the sibling emulators.
    if (isVUMeterToggleButtonPressed())
    {
        settings.flags.enableVUMeter = !settings.flags.enableVUMeter;
        FrensSettings::savesettings();
        turnOffAllLeds();
    }
#endif

    nespad_read_start();
    Frens::blinkLed((displayFrameCounter() >> 5) & 1);
    nespad_read_finish();

    tuh_task();
    uint16_t wii = 0;
#if WII_PIN_SDA >= 0 and WII_PIN_SCL >= 0
    wiipadPoll();
    wii = wiipad_read(); // boards without the Wii port do not link wiipad at all
#endif

    uint32_t p1 = 0, p2 = 0, g1 = 0, g2 = 0;
    readPads(wii, &p1, &p2, &g1, &g2);
    int settingsCombo = 0, fpsToggle = 0;
    const uint32_t in = ns1_pads_map(&pads, p1, p2, g1, g2, settings.flags.rapidFireOnB, &settingsCombo, &fpsToggle);
    if (fpsToggle)
        settings.flags.displayFrameRate = !settings.flags.displayFrameRate;
    // Outside a game SELECT pressed and let go alone, a coin in a game, opens
    // the settings menu too: as in the other emulators' lists
    if (settingsCombo || (state != State::Game && (in & (NS1_IN_COIN1 | NS1_IN_COIN2))))
        showSettings = true;

    if (showSettings)
    {
        showSettings = false;
        // the menu can return to pico-bootLoader: an EEPROM's change not yet
        // written
        if (eepromSaveIn)
            saveEeprom();
        waitSound(); // core1 idle: Reset Game resets the sound chips from here
        audioPending = false;
        g_settings_visibility = state != State::Game ? visibilityList
                                : navailable > 1     ? visibilityQuit
                                                     : visibilityOnly;
        // the Tate setting is the vertical games'
        visibilityQuit[MOPT_TATE_MODE] = visibilityOnly[MOPT_TATE_MODE] =
            (state == State::Game && gameVertical()) ? 1 : 0;
        menuCanvas(); // the settings menu draws on the 320x240 canvas
        int rval = showSettingsMenu(true);

        // menu.cpp saves only down the SAVE path; `settings` only ever holds
        // committed values, so writing again can never persist a cancelled edit.
        FrensSettings::savesettings();
        scaleMode8_7_ = Frens::applyScreenMode(settings.screenMode);
        Frens::setVolume(settings.volumeLevel);

        // Without a set there is nothing to return to. Reboot, so a set just
        // copied onto the card in USB drive mode is picked up.
        if (state == State::NoSets)
        {
            printf("Rebooting to look for the ROM sets again...\n");
            watchdog_reboot(0, 0, 0);
            while (true)
                tight_loop_contents();
        }
        if (state == State::Game)
        {
            const bool newDips = dipsChanged, resetDips = dipsReset;
            dipsChanged = dipsReset = false;
            if (newDips)
                ns1_set_dips(dipPorts);
            if (rval == 3 && navailable > 1) // Quit game: back to the set menu
                enterChooser();
            else
            {
                if (rval == 5 || resetDips) // Reset Game, or the DIP switches changed
                {
                    ns1_reset();
                    ns1_sound_reset();
                }
                // the objects listed again, for the view the Tate setting
                // may have changed
                setView();
                takePicture();
            }
        }
        else if (state == State::Chooser)
        {
            carouselRedraw();
        }
        else if (state == State::Failed)
        {
            enterSets();
        }
        ns1_pads_reset(&pads);
        bordersValid = false; // the menu drew over the whole screen
        paceFrame(true);
        lastFrameUs = Frens::time_us();
        return;
    }

    switch (state)
    {
    case State::Game:
    {
        const uint64_t t0 = Frens::time_us();
#if NS1_FRAME_STATS
        xip_ctrl_hw->ctr_acc = 0;
        xip_ctrl_hw->ctr_hit = 0;
#endif
        ns1_run_frame(testOn ? in | NS1_IN_TEST : in);
        eepromFrame();
#if NS1_FRAME_STATS
        {
            const uint32_t a = xip_ctrl_hw->ctr_acc, h = xip_ctrl_hw->ctr_hit;
            stats.xip_emu_acc += a;
            stats.xip_emu_miss += a - h;
        }
#endif
#if NS1_FRAME_STATS
        const uint32_t ta = time_us_32();
#endif
        makeSound();
        pushHdmiDue(); // before the wait for the display (see HDMI_TARGET)
#if NS1_FRAME_STATS
        const uint32_t tb = time_us_32();
#endif
        setView();
        takePicture(); // the next picture: its colours, sprites and layers, from this frame
        lastEmuUs = (uint32_t)(Frens::time_us() - t0);
#if NS1_FRAME_STATS
        {
            const uint32_t tc = time_us_32(), run = ta - (uint32_t)t0, post = tb - ta, begin = tc - tb;
            if (run > stats.run_max)
                stats.run_max = run;
            if (post > stats.post_max)
                stats.post_max = post;
            if (begin > stats.begin_max)
                stats.begin_max = begin;
        }
        statsAdd((uint32_t)(Frens::time_us() - t0), lastDrawUs);
#if NS1_TOUR
        // the timing tour (CMake NS1_TOUR): the next set found after N
        // seconds, in the order of ns1_sets
        static uint32_t tourFrames = 0;
        if (++tourFrames >= NS1_TOUR * 60u && navailable > 1)
        {
            tourFrames = 0;
            int next = running;
            do
                next = (next + 1) % NS1_SET_COUNT;
            while (available[next] < 0);
            printf("tour: %s\n", ns1_sets[next].folder);
            startSet(next);
            bordersValid = false;
            paceFrame(true);
            statsWindowStart();
        }
#endif
#else
        (void)t0;
#endif
        break;
    }
    case State::Chooser:
    {
        // silence: pushed as audioBuf, core1 making nothing
        memset(audioBuf, 0, AUDIO_FRAME_BYTES);
        if (!soundOnCore1)
            audioPending = true;
        const int place = carouselFrame(carousel, carouselButtons(p1));
        const int set = place >= 0 ? carouselOrder[place] : -1;
        if (set >= 0)
        {
            startSet(set);
            bordersValid = false;
            paceFrame(true);
        }
        break;
    }
    case State::Failed:
#if FRENS_ATTRACT_APP
        // Attract mode: the reason on screen for a few seconds, then the
        // loader's next application
        {
            static int attractFailedFrames = 0;
            if (Frens::attractActive() && ++attractFailedFrames >= 5 * 60)
                Frens::attractNext();
        }
#endif
        if (p1 & NS1_PAD_START)
        {
            enterSets();
            bordersValid = false;
        }
        else
            ArcadeUi::settingsLine();
        break;
    case State::NoSets:
#if FRENS_ATTRACT_APP
        if (Frens::attractActive())
            Frens::attractNext(); // nothing to show
#endif
        ArcadeUi::settingsLine(NO_SETS_MORE);
        break;
    }

}

int main()
{
    // The clock is fixed (see NS1_CLOCKFREQ_KHZ): with the two limits equal
    // there is nothing to choose; initAll() reconciles the setting with
    // FlashParams.
    Frens::setOverclockLimits(NS1_CLOCKFREQ_KHZ, NS1_CLOCKFREQ_KHZ, NS1_VOLTAGE, NS1_VOLTAGE);
    Frens::setClocksAndStartStdio(NS1_CLOCKFREQ_KHZ, NS1_VOLTAGE);

    printf("==========================================================================================\n");
    printf("picoNamcoS1 %s\n", SWVERSION);
    printf("Build date: %s %s\n", __DATE__, __TIME__);
    printf("HW_CONFIG=%d  HSTX=%d  CPU freq: %lu kHz\n", HW_CONFIG, HSTX, (unsigned long)(clock_get_hz(clk_sys) / 1000));
    printf("==========================================================================================\n");

#if NS1_FRAME_STATS
    statsStartCounter();
#endif
    FrensSettings::initSettings(FrensSettings::ARCADE);
    ns1_init(NS1_FMT_RGB555, SAMPLERATE);

    // No ROM is ever selected through the browser; the sets are read below.
    char dummyRom[FF_MAX_LFN];
    dummyRom[0] = 0;
    clearRestartMark();
    sdOk = Frens::initAll(dummyRom, NS1_CLOCKFREQ_KHZ, 0, 0, AUDIOBUFFERSIZE, false, true);

    if (sdOk)
    {
        // loadsettings() inside initAll resets every setting when
        // settings.currentDir does not exist. There is no ROM browser to
        // create it, so make it (FR_EXIST later on is fine) and load again.
        f_mkdir("/roms");
        f_mkdir(ROMROOT);
        for (int s = 0; s < NS1_SET_COUNT; s++)
        {
            char dir[48];
            setDir(s, dir, sizeof(dir));
            f_mkdir(dir);
        }
        FrensSettings::loadsettings();
    }
    // All arcade games share /settings_ARC.dat and with it currentDir. Keep it
    // at /roms/arcade, which every arcade game creates.
    strcpy(settings.currentDir, ROMROOT);
    g_settings_visibility = visibilityList;
    g_available_screen_modes = g_available_screen_modes_ct;
    if (!g_available_screen_modes[static_cast<int>(settings.screenMode)])
        settings.screenMode = ScreenMode::NOSCANLINE_1_1;
    scaleMode8_7_ = Frens::applyScreenMode(settings.screenMode);
    // The saved volume, on the DAC or the PWM output (initAll() sets it as well).
    Frens::setVolume(settings.volumeLevel);

#if WII_PIN_SDA >= 0 and WII_PIN_SCL >= 0
    // after initAll(), so after the DAC: see wiipadPoll()
    if (!wiipad_is_connected())
        wiipad_begin();
#endif

    video_output_set_background_task(soundTask);
    soundOnCore1 = true;
    printf("Sound board on core1\n");

    printf("PSRAM: %s\n", Frens::isPsramEnabled() ? "yes" : "no: the game cannot run");
    // the frames' sound buffers (f_malloc: PSRAM, or the heap without it)
    audioBuf = (int16_t *)Frens::f_malloc(AUDIO_FRAME_BYTES);
    if (!audioBuf)
        panic("no memory for the sound buffer");
    memset(audioBuf, 0, AUDIO_FRAME_BYTES);
    for (int i = 0; i < SOUND_SLOTS && Frens::isPsramEnabled(); i++)
    {
        core1Events[i] = (ns1_event_t *)psramAlloc(NS1_MAX_EVENTS * sizeof(ns1_event_t));
        core1Audio[i] = (int16_t *)psramAlloc(AUDIO_FRAME_BYTES);
        if (!core1Events[i] || !core1Audio[i])
            soundOnCore1 = false; // no PSRAM to spare: no game will start either
    }
    sortCarousel();
    fromSplash = ArcadeUi::splash();
    probeSets();
    enterSets();

    paceFrame(true);
    lastFrameUs = Frens::time_us();
    while (true)
        processPerFrame();
}
