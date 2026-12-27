/* openbgi_host.c - embedded host for the vendored OpenBGI engine core
 * (public upstream Cytlan/openbgi, API of openbgi/include/openbgi.h).
 *
 * The core is a library and knows no SDL, no window, no Android: the
 * host owns the loop.  It provides the engine its services
 * (OpenBGI_Host_t: the clocks, the game folder as the engine's file
 * system, a font file), starts the game, and then asks for one frame at
 * a time - between two frames it answers what the engine asked, hands
 * the player's input over, shows the frame's picture and waits as long
 * as the frame said, while its sound device drains the engine's ring
 * (OpenBGI_AudioRead).  The upstream's examples/minihost.c is the
 * reference pattern; this is the same shape with SDL2 in place of the
 * PPM writer and a real folder in place of the zip.
 *
 * Presentation: the frame's picture (f.pixels, 16bpp RGB 5-5-5 or 32bpp
 * BGRx) uploads to a streaming texture of an SDL renderer whose logical
 * size is the picture's - aspect-fit letterboxing comes with the logical
 * size, the model the previous private-fork integration used and the
 * ONScripter handover uses.  Input: key events as Windows virtual-key
 * codes, the mouse stream of desktop runs, and the touch stream mapped
 * from the window into picture pixels (the device's finger events are
 * the canonical input path - ViLE's main() disables SDL's touch-to-mouse
 * synthesis before the dispatcher runs, so both streams are fed here).
 *
 * The engine log channel: the glue (bgi_glue.cpp) derives it from the
 * launcher's --logfile directory; without one (desktop checks) the log
 * lands next to the game as openbgi.log.  Game-relative writes (saves,
 * settings) go to the game folder through the files layer below; the
 * engine's user data folder (userDataDir) is the app-private zone when
 * the glue named one.
 */

#include "openbgi.h"

/* The engine's own detection, for the library's title probe
 * (OBGIHost_ProbeTitle below): the internal headers of the core the
 * module compiles as one library with this host (Android.mk's include
 * roots) - the built-in games table and the program-weighing entry
 * points. */
#include "bgi/detect.h"
#include "bgi/version.h"

#include <SDL.h>

#include <dirent.h>
#include <errno.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <time.h>
#include <unistd.h>

static int ToFingerPixels(SDL_Renderer* presenter, float nx, float ny, float* x, float* y);

// ---- the host's worker queue ---------------------------------------------------------------------
//
// The Java in-game menu (SDLActivity's M3 sheet) reaches the engine the
// same way the ONScripter runtime does (ons_glue.cpp's
// g_ons_runtime_active): a flag that says the BGI runtime owns the
// screen, and one-shot commands the frame loop picks up between two
// frames - the engine's own thread is the only one that may touch it, so
// a command from the UI thread is parked in this queue and executed at
// the top of the next frame, like any SDL event of the stand's driver.
//
// The tap commands duplicate the game's own quick-menu buttons:
// the Sakuranouta script draws its button row itself and listens only
// to taps on it - no PC hotkey is bound (the F5/F6 synthesis
// reached the engine as a plain event-3 key, which the script ignores),
// so Save/Load/Log of the M3 sheet tap the same buttons the on-screen
// quick menu does.  The centers are picture pixels of the 1280x720
// frame (measured off the stand frames and the phone screenshots;
// the row sits at y≈545, the buttons step 62 px).
// The constants live here - every game draws its own row, but the
// launcher only carries Sakuranouta today, and a wrong tap is just a
// click on the textbox (harmless text advance).

enum
{
        HOST_CMD_TITLE,  // back to the game's own title menu (F4, WM_CLOSE)
        HOST_CMD_QUIT,   // end the run (the M3 sheet's Quit row)
        HOST_CMD_ESCAPE, // close the game's own overlay (backlog, boxes)
        HOST_CMD_TAP,    // a tap at a quick-menu button (x/y in the slot)
        HOST_CMD__COUNT
};

static const int kQuickMenu[][2] =            // picture pixels, 1280x720
{
        {740, 545},   // Лог (the backlog)
        {802, 545},   // Сохран. (the save screen)
        {860, 545}    // Загр. (the load screen)
};
#define QUICK_LOG    0
#define QUICK_SAVE   1
#define QUICK_LOAD   2

static volatile int gHostAlive;               // 1 while OBGIHost_Run's loop spins
static volatile int gHostStop;                // 1 once the run must end at the frame edge (the host's own kill)
static volatile int gHostCmds[8];              // queued command ids (0 = empty)
static volatile int gHostCmdX[8];              // the TAP's picture x
static volatile int gHostCmdY[8];              // the TAP's picture y
static volatile int gHostAudioPaused;          // 1 while the app is in the background

/* The paced drag of HOST_CMD_ESCAPE: the stand showed the Sakuranouta
 * script does not recognize a press-move-release burst that all lands
 * inside one frame - and not only the pacing: the player's swipe reaches
 * the game through the touch mapper (touch.c), whose POINT-mode gesture
 * ends as wheel notches ("a swipe down: away from the player (the
 * backlog)"), the very thing the script's backlog answers to.  The
 * synthesized Pointer/Button stream of the first attempt bypassed the
 * mapper entirely.  The gesture therefore runs as a touch contact
 * through OpenBGI_Touch - DOWN, a few MOVEs, UP - one phase per frame,
 * the way the SDL pump would deliver the player's finger; the mapper
 * turns the vertical flick into the wheel the script closes on. */
enum
{
        GEST_NULL,      // no gesture in flight
        GEST_MOVE1,     // touch MOVE to (640,420) - the drag's first step
        GEST_MOVE2,     // touch MOVE to (640,460)
        GEST_MOVE3,     // touch MOVE to (640,500) - past the swipe length
        GEST_RELEASE    // touch UP: the flick completes, the wheel comes out
};
static int gGesture = GEST_NULL;              // the current slice, GEST_NULL when idle

int OBGIHost_IsActive(void)
{
        return gHostAlive;
}

/* The TAP variant of the queue (the tap's picture-pixel x/y ride in the
 * slot) - declared first, OBGIHost_Command is its plain wrapper. */
int OBGIHost_CommandAt(int cmd, int x, int y);

/* Queue one command for the frame loop.  TITLE and QUIT coalesce - every
 * tap lands in the same close.  Returns 0 when queued, -1 when the queue
 * is full or the engine is not running (the Java side then falls back to
 * its own key synthesis, as old .so builds always did). */
int OBGIHost_Command(int cmd)
{
        return OBGIHost_CommandAt(cmd, 0, 0);
}

int OBGIHost_CommandAt(int cmd, int x, int y)
{
        int i;
        if(!gHostAlive || cmd < 0 || cmd >= HOST_CMD__COUNT)
                return -1;
        for(i = 0; i < (int)(sizeof gHostCmds / sizeof gHostCmds[0]); i++)
        {
                if(gHostCmds[i] == 0)
                {
                        gHostCmds[i] = cmd + 1; // 0 is the empty mark
                        gHostCmdX[i] = x;
                        gHostCmdY[i] = y;
                        return 0;
                }
                if(cmd == HOST_CMD_TITLE && gHostCmds[i] == HOST_CMD_TITLE + 1)
                        return 0; // already asked
                if(cmd == HOST_CMD_QUIT && gHostCmds[i] == HOST_CMD_QUIT + 1)
                        return 0;
        }
        return -1;
}

/* Queue a quick-menu tap (the picture constants above): the M3 sheet's
 * Save/Load/Log rows, driven exactly as the player's own tap on the
 * game's button row. */
int OBGIHost_QuickMenu(int which)
{
        if(which < 0 || (size_t)which >= sizeof kQuickMenu / sizeof kQuickMenu[0])
                return -1;
        return OBGIHost_CommandAt(HOST_CMD_TAP, kQuickMenu[which][0], kQuickMenu[which][1]);
}

/* The app went to the background or came back: pause or resume the
 * sound device, so a swiped-away app does not keep playing its music
 * (SDL's own pause only fires when the event pump blocks on the pause
 * semaphore - the non-blocking pump the engine loop uses never blocks,
 * and ANDROIDAUDIO_PauseDevices therefore never runs for it).  Safe to
 * call from any thread; a device that is already closed is ignored. */
static void HostSetAudioPaused(SDL_AudioDeviceID audio, int paused)
{
        if(audio)
                SDL_PauseAudioDevice(audio, paused);
}

void OBGIHost_SetAudioPaused(int paused)
{
        gHostAudioPaused = paused; // a device that comes up later starts silent
}

static void StepGesture(OpenBGI_t* o);
static void DrainCommands(OpenBGI_t* o, SDL_AudioDeviceID audio)
{
        int i;
        for(i = 0; i < (int)(sizeof gHostCmds / sizeof gHostCmds[0]); i++)
        {
                int cmd = gHostCmds[i];
                if(cmd == 0)
                        continue;
                gHostCmds[i] = 0;
                switch(cmd - 1)
                {
                case HOST_CMD_TITLE:
                        // Alt+F4 of the original - the WM_SYSKEYDOWN the
                        // window procedure routes to Wnd_SysKey, which turns
                        // it into the PostMessage(WM_CLOSE) ("80 69") that
                        // Wnd_CloseRequest hands the script as event 2 to
                        // decide: on Sakuranouta that is the return to its
                        // own title menu.  A plain F4 (flags 0) is only an
                        // event-3 key the script never reads - the
                        // F5/F6 lesson applies here the same.
                        OpenBGI_Key(o, 0x73, 1, OPENBGI_KEY_SYSTEM);
                        OpenBGI_Key(o, 0x73, 0, OPENBGI_KEY_SYSTEM);
                        break;
                case HOST_CMD_QUIT:
                        // The phone report: WM_CLOSE never ends a BGI
                        // run cleanly here - the script answers it with
                        // its own exit box ("Вы действительно хотите
                        // выйти?") and the engine then sits in that box
                        // forever (a remote answer cannot reach it), so
                        // the app's Quit row, onDestroy's nativeSendQuit
                        // and a dismissal from the recents list all hang
                        // in onDestroy's join().  The host's own kill
                        // instead: the flag ends the loop at the next
                        // frame edge, and the shutdown is the same clean
                        // OpenBGI_Stop path every ended run takes (the
                        // engine's own teardown, not the script's).
                        gHostStop = 1;
                        break;
                case HOST_CMD_ESCAPE:
                        // The M3 sheet's «Закрыть» row - the swipe's
                        // equal, the overlay-cancel of the game's own
                        // screens (the backlog, the save/load sheets).
                        // VK_ESCAPE first: the engine's own boxes answer
                        // it as their cancel button (Ui_Key's escButton),
                        // the script queues and ignores it.  Then
                        // the swipe itself - as a TOUCH contact through
                        // the engine's own touch mapper: the stand
                        // showed the script's backlog closes on the wheel
                        // notches the mapper makes of a vertical flick,
                        // not on a synthesized Pointer/Button burst.  The
                        // contact goes DOWN here and the state machine
                        // walks MOVE..UP over the next frames - the
                        // mapper needs a flick that takes time to see.
                        OpenBGI_Key(o, 0x1B, 1, 0);
                        OpenBGI_Key(o, 0x1B, 0, 0);
                        OpenBGI_Touch(o, 0, OPENBGI_TOUCH_DOWN, 640, 240);
                        gGesture = GEST_MOVE1;
                        break;
                case HOST_CMD_TAP:
                {
                        // one tap on the game's own quick-menu button: the
                        // same move-press-release the player's finger makes
                        // (the move first, the way a real click carries the
                        // pointer to the button before the press)
                        int x = gHostCmdX[i], y = gHostCmdY[i];
                        OpenBGI_Pointer(o, x, y);
                        OpenBGI_Button(o, OPENBGI_BUTTON_LEFT, 1, x, y, 0);
                        OpenBGI_Button(o, OPENBGI_BUTTON_LEFT, 0, x, y, 0);
                        break;
                }
                default:
                        break;
                }
        }
        /* One slice of the in-flight drag per pass (the player's swipe
         * arrives a frame's worth of movement at a time): the moves and
         * the release leave on the frames after the ESCAPE pass, so the
         * script sees a drag that takes time - the only shape it answers. */
        StepGesture(o);
        HostSetAudioPaused(audio, gHostAudioPaused);
}

/* The swipe half of HOST_CMD_ESCAPE, paced one touch phase per frame (see
 * the gGesture comment above): a step lands between two engine frames,
 * the cadence a real touch event has, so the mapper sees a flick that
 * takes time - its Up() turns the vertical way into the wheel notches
 * the script's backlog closes on. */
static void StepGesture(OpenBGI_t* o)
{
        if(gGesture == GEST_NULL)
                return;
        switch(gGesture)
        {
        case GEST_MOVE1:
                OpenBGI_Touch(o, 0, OPENBGI_TOUCH_MOVE, 640, 300);
                break;
        case GEST_MOVE2:
                OpenBGI_Touch(o, 0, OPENBGI_TOUCH_MOVE, 640, 380);
                break;
        case GEST_MOVE3:
                OpenBGI_Touch(o, 0, OPENBGI_TOUCH_MOVE, 640, 460);
                break;
        case GEST_RELEASE:
                OpenBGI_Touch(o, 0, OPENBGI_TOUCH_UP, 640, 460);
                break;
        default:
                break;
        }
        if(gGesture < GEST_RELEASE)
                gGesture++;
        else
                gGesture = GEST_NULL;
}

// ---- the log ------------------------------------------------------------------------------------

static FILE* gLog;

static void Log(const char* fmt, ...)
{
        va_list ap;
        if(!gLog)
                return;
        fprintf(gLog, "[%10u] ", SDL_GetTicks());
        va_start(ap, fmt);
        vfprintf(gLog, fmt, ap);
        va_end(ap);
        fputc('\n', gLog);
        fflush(gLog);
}

// ---- the clocks ---------------------------------------------------------------------------------

static uint32_t TicksMs(void* user)
{
        (void)user;
        return SDL_GetTicks();
}

static int PerfNs(void* user, int64_t* out)
{
        struct timespec ts;
        (void)user;
        if(clock_gettime(CLOCK_MONOTONIC, &ts) != 0)
                return 0;
        *out = (int64_t)ts.tv_sec * 1000000000 + ts.tv_nsec;
        return 1;
}

static void LocalTime(void* user, OpenBGI_DateTime_t* out)
{
        time_t t = time(NULL);
        struct tm tm;
        (void)user;
        memset(out, 0, sizeof *out);
        if(!localtime_r(&t, &tm))
                return;
        out->year = (uint16_t)(tm.tm_year + 1900);
        out->month = (uint16_t)(tm.tm_mon + 1);
        out->dayOfWeek = (uint16_t)tm.tm_wday;
        out->day = (uint16_t)tm.tm_mday;
        out->hour = (uint16_t)tm.tm_hour;
        out->minute = (uint16_t)tm.tm_min;
        out->second = (uint16_t)tm.tm_sec;
}

// ---- the files ----------------------------------------------------------------------------------

/* The game directory is "C:\" to the game and gGameDir to the engine -
 * a native path with a trailing '/'.  The engine hands the host the
 * game's paths Windows-style ('\' between the parts, absolute ones with
 * a drive, relative ones against the current directory); every such
 * path becomes a key - the parts joined with '\', ASCII letters in
 * lower case, no ".." left - and the key maps to a file of the folder.
 * Paths of another drive are not the game's; the host has none. */

#define PATH_MAX_ 1024

static char gGameDir[PATH_MAX_];  // native, a trailing '/'
static char gUserData[PATH_MAX_]; // native, a trailing '/'; "" for none
static char gCwd[PATH_MAX_];      // the engine's current directory, a key ("" the game directory)
static char gFontPath[PATH_MAX_]; // the game folder's default.ttf, "" for none

/* The message-box notice: what the glue turns into the launcher's shared
 * log line (the device's ikuradroid_log; the engine's own boxes are
 * ASCII, but the game font that now stands in for every face would draw
 * them as garbage).  NULL: no receiver, the boxes only go to the
 * engine's log file as before. */
typedef void (*OBGIHost_MessageFn)(const char* caption, const char* text);
static OBGIHost_MessageFn gOnMessage;

static void NotifyMessage(const char* caption, const char* text)
{
        if(gOnMessage)
                gOnMessage(caption, text);
}

/* Frame dumps for visual verification of a headless run: with
 * IKURADROID_BGI_SHOT=<dir> set, every frame the engine presented is
 * saved as a 24-bit BMP into the folder (at most once per
 * IKURADROID_BGI_SHOT_MS milliseconds, 1000 by default - a dump per
 * frame would flood the disk (an early round saw exactly that). */
static char gShotDir[PATH_MAX_]; // "" for off
static Uint32 gShotEveryMs = 1000;
static Uint32 gShotLast = 0xFFFFFFFFu;
static int gShotNo = 0;
static int gShotPending = 0; // a changed frame the interval was too tight for: the next one dumps it

static void ShotFrame(const OpenBGI_Frame_t* f)
{
        char path[PATH_MAX_];
        FILE* fp;
        unsigned char hdr[54];
        long dataBytes;
        int x, y;
        unsigned char* row;
        unsigned char* px;

        if(!gShotDir[0] || !f->pixels || f->width <= 0 || f->height <= 0)
                return;
        dataBytes = (long)f->width * 3 * f->height;
        snprintf(path, sizeof path, "%s/frame%04d.bmp", gShotDir, gShotNo++);
        fp = fopen(path, "wb");
        if(!fp)
                return;
        memset(hdr, 0, sizeof hdr);
        hdr[0] = 'B'; hdr[1] = 'M';
        hdr[2] = (unsigned char)(54 + dataBytes);
        hdr[3] = (unsigned char)((54 + dataBytes) >> 8);
        hdr[4] = (unsigned char)((54 + dataBytes) >> 16);
        hdr[5] = (unsigned char)((54 + dataBytes) >> 24);
        hdr[10] = 54;                    // the pixel array's offset
        hdr[14] = 40;                    // the BITMAPINFOHEADER's size
        hdr[18] = (unsigned char)f->width; hdr[19] = (unsigned char)(f->width >> 8);
        hdr[22] = (unsigned char)f->height; hdr[23] = (unsigned char)(f->height >> 8);
        hdr[26] = 1;                     // the planes
        hdr[28] = 24;                    // the bits per pixel
        fwrite(hdr, 1, sizeof hdr, fp);
        row = (unsigned char*)malloc((size_t)f->width * 3);
        if(!row)
        {
                fclose(fp);
                return;
        }
        for(y = f->height - 1; y >= 0; y--)
        {
                px = (unsigned char*)f->pixels + (size_t)y * f->pitch;
                for(x = 0; x < f->width; x++)
                {
                        if(f->bpp == 16)
                        { // PM_RGB16 is 5:5:5 the host maps as RGB555
                                unsigned v = px[2 * x] | (px[2 * x + 1] << 8);
                                row[3 * x + 2] = (unsigned char)(((v >> 10) & 31) * 255 / 31);
                                row[3 * x + 1] = (unsigned char)(((v >> 5) & 31) * 255 / 31);
                                row[3 * x + 0] = (unsigned char)((v & 31) * 255 / 31);
                        }
                        else
                        { // PM_RGB32's memory is B,G,R,X
                                row[3 * x + 2] = px[4 * x + 2];
                                row[3 * x + 1] = px[4 * x + 1];
                                row[3 * x + 0] = px[4 * x + 0];
                        }
                }
                fwrite(row, 1, (size_t)f->width * 3, fp);
        }
        free(row);
        fclose(fp);
}

/* The key of a game's path: 1 and `key` for one in the game directory
 * (absolute on "C:\", or relative to the current directory), 0 for
 * another drive's.  (The upstream minihost's Key, verbatim in shape.) */
static int Key(const char* path, char* key, size_t n)
{
        size_t len = 0;
        key[0] = 0;
        if(path[0] && path[1] == ':')
        {
                if((path[0] | 32) != 'c')
                        return 0;
                path += 2;
        }
        else if(path[0] != '\\' && path[0] != '/')
                len = (size_t)snprintf(key, n, "%s", gCwd);
        while(*path)
        {
                size_t part = strcspn(path, "\\/"), i;
                if(part == 2 && path[0] == '.' && path[1] == '.')
                { // the directory above
                        while(len && key[--len] != '\\')
                                ;
                        key[len] = 0;
                }
                else if(part && !(part == 1 && path[0] == '.'))
                {
                        if(len + part + 2 > n)
                                return 0;
                        if(len)
                                key[len++] = '\\';
                        for(i = 0; i < part; i++)
                                key[len++] = (char)(path[i] >= 'A' && path[i] <= 'Z' ? path[i] + 32 : path[i]);
                        key[len] = 0;
                }
                path += part;
                if(*path)
                        path++;
        }
        return 1;
}

// the native path of a key: the game directory, the key's '\' as '/'
static void NativeOf(const char* key, char* out, size_t n)
{
        size_t len = strlen(gGameDir), i;
        if(len >= n)
        {
                if(n)
                        out[0] = 0;
                return;
        }
        memcpy(out, gGameDir, len + 1);
        for(i = 0; key[i] && len + 1 < n; i++)
                out[len++] = key[i] == '\\' ? '/' : key[i];
        out[len] = 0;
}

typedef struct Stream
{
        FILE* fp;
} Stream_t;

static void* Open(void* user, const char* path, int mode)
{
        char key[PATH_MAX_], native[PATH_MAX_];
        Stream_t* s;
        (void)user;
        if(!Key(path, key, sizeof key))
                return NULL;
        NativeOf(key, native, sizeof native);
        s = (Stream_t*)calloc(1, sizeof *s);
        if(!s)
                return NULL;
        if(mode == OPENBGI_OPEN_READ)
                s->fp = fopen(native, "rb");
        else if(mode == OPENBGI_OPEN_CREATE)
        {
                s->fp = fopen(native, "wb");
                if(!s->fp)
                        Log("files: cannot create %s (%s)", native, strerror(errno));
        }
        else // OPENBGI_OPEN_WRITE: keep an existing file, else make one
        {
                s->fp = fopen(native, "r+b");
                if(!s->fp)
                        s->fp = fopen(native, "w+b");
        }
        if(!s->fp)
        {
                free(s);
                return NULL;
        }
        return s;
}

static void Close(void* user, void* stream)
{
        Stream_t* s = (Stream_t*)stream;
        (void)user;
        if(s)
        {
                if(s->fp)
                        fclose(s->fp);
                free(s);
        }
}

static uint32_t Read(void* user, void* stream, void* buf, uint32_t n)
{
        Stream_t* s = (Stream_t*)stream;
        (void)user;
        return s->fp ? (uint32_t)fread(buf, 1, n, s->fp) : 0;
}

static uint32_t Write(void* user, void* stream, const void* buf, uint32_t n)
{
        Stream_t* s = (Stream_t*)stream;
        (void)user;
        if(!s->fp)
                return 0;
        return (uint32_t)fwrite(buf, 1, n, s->fp);
}

static int Seek(void* user, void* stream, uint64_t pos)
{
        Stream_t* s = (Stream_t*)stream;
        (void)user;
        if(!s->fp)
                return 0;
        return pos <= 0x7fffffff && fseek(s->fp, (long)pos, SEEK_SET) == 0;
}

static uint64_t Length(void* user, void* stream)
{
        Stream_t* s = (Stream_t*)stream;
        long at, end;
        (void)user;
        if(!s->fp)
                return 0;
        at = ftell(s->fp);
        if(at < 0 || fseek(s->fp, 0, SEEK_END) != 0)
                return 0;
        end = ftell(s->fp);
        fseek(s->fp, at, SEEK_SET);
        return end < 0 ? 0 : (uint64_t)end;
}

// a FILETIME: 100 ns steps since 1601-01-01, from a unix mtime
static void FileTimeOf(int64_t ms, uint32_t* lo, uint32_t* hi)
{
        uint64_t t = (uint64_t)(ms + 11644473600000LL) * 10000;
        *lo = (uint32_t)(t & 0xffffffffu);
        *hi = (uint32_t)(t >> 32);
}

static int GetTime(void* user, void* stream, uint32_t* lo, uint32_t* hi)
{
        Stream_t* s = (Stream_t*)stream;
        struct stat st;
        (void)user;
        if(!s->fp || fstat(fileno(s->fp), &st) != 0)
                return 0;
        FileTimeOf((int64_t)st.st_mtime * 1000, lo, hi);
        return 1;
}

static uint32_t Attrs(void* user, const char* path)
{
        char key[PATH_MAX_], native[PATH_MAX_];
        struct stat st;
        (void)user;
        if(!Key(path, key, sizeof key))
                return OPENBGI_INVALID_ATTRS;
        if(!key[0])
                return OPENBGI_ATTR_DIRECTORY; // the game directory
        NativeOf(key, native, sizeof native);
        if(stat(native, &st) != 0)
                return OPENBGI_INVALID_ATTRS;
        return S_ISDIR(st.st_mode) ? OPENBGI_ATTR_DIRECTORY : OPENBGI_ATTR_ARCHIVE;
}

static int Remove(void* user, const char* path)
{
        char key[PATH_MAX_], native[PATH_MAX_];
        (void)user;
        if(!Key(path, key, sizeof key) || !key[0])
                return 0;
        NativeOf(key, native, sizeof native);
        return unlink(native) == 0;
}

static int Move(void* user, const char* from, const char* to)
{
        char a[PATH_MAX_], b[PATH_MAX_], na[PATH_MAX_], nb[PATH_MAX_];
        (void)user;
        if(!Key(from, a, sizeof a) || !Key(to, b, sizeof b))
                return 0;
        NativeOf(a, na, sizeof na);
        NativeOf(b, nb, sizeof nb);
        return rename(na, nb) == 0;
}

static int MakeDir(void* user, const char* path)
{
        char key[PATH_MAX_], native[PATH_MAX_];
        (void)user;
        if(!Key(path, key, sizeof key) || !key[0])
                return 0;
        NativeOf(key, native, sizeof native);
        if(mkdir(native, 0770) == 0)
                return 1;
        return 0; // CreateDirectory: 0 when it exists already
}

static int RemoveDir(void* user, const char* path)
{
        char key[PATH_MAX_], native[PATH_MAX_];
        (void)user;
        if(!Key(path, key, sizeof key) || !key[0])
                return 0;
        NativeOf(key, native, sizeof native);
        return rmdir(native) == 0;
}

// ---- FindFirstFile ------------------------------------------------------------------------------

static void FindClose(void* user, void* find); // used by FindFirst on an empty match list

/* The engine lists save folders and data folders by wildcard.  The
 * pattern is a game path whose last part may hold '*' and '?'; matching
 * is case-insensitive on ASCII, as the game's paths are. */

typedef struct Find
{
        char dirkey[PATH_MAX_]; // the directory the pattern lists, a key
        char** names;           // the matches, in the directory's order
        uint32_t count, at;
} Find_t;

static int Match(const char* pat, const char* name)
{
        // iterative '*'-'?' matcher, ASCII case-insensitive
        const char* p = pat, * n = name, * star = NULL, * sn = n;
        while(*n)
        {
                if(*p == '?' || (*p | 32) == (*n | 32))
                {
                        p++;
                        n++;
                }
                else if(*p == '*')
                {
                        star = p++;
                        sn = n;
                }
                else if(star)
                {
                        p = star + 1;
                        n = ++sn;
                }
                else
                        return 0;
        }
        while(*p == '*')
                p++;
        return *p == 0;
}

// the attributes of one entry of a directory key, for the find calls
static uint32_t AttrsOfEntry(const char* dirkey, const char* name)
{
        char key[PATH_MAX_], native[PATH_MAX_];
        struct stat st;
        if(snprintf(key, sizeof key, "%s%s%s", dirkey, dirkey[0] ? "\\" : "", name) >= (int)sizeof key)
                return OPENBGI_ATTR_ARCHIVE;
        NativeOf(key, native, sizeof native);
        if(stat(native, &st) != 0)
                return OPENBGI_ATTR_ARCHIVE;
        return S_ISDIR(st.st_mode) ? OPENBGI_ATTR_DIRECTORY : OPENBGI_ATTR_ARCHIVE;
}

static void* FindFirst(void* user, const char* pattern, OpenBGI_FindData_t* out)
{
        char key[PATH_MAX_], native[PATH_MAX_];
        char dirkey[PATH_MAX_], leaf[260];
        const char* slash;
        Find_t* f;
        DIR* d;
        struct dirent* ent;
        (void)user;
        if(!Key(pattern, key, sizeof key))
                return NULL;
        // the directory part and the leaf pattern
        slash = strrchr(key, '\\');
        if(slash)
        {
                size_t n = (size_t)(slash - key);
                if(n >= sizeof dirkey)
                        return NULL;
                memcpy(dirkey, key, n);
                dirkey[n] = 0;
                snprintf(leaf, sizeof leaf, "%s", slash + 1);
        }
        else
        {
                dirkey[0] = 0;
                snprintf(leaf, sizeof leaf, "%s", key);
        }
        if(!strchr(leaf, '*') && !strchr(leaf, '?'))
        { // a plain name: the file itself, as FindFirstFile does
                uint32_t attrs = Attrs(user, pattern);
                if(attrs == OPENBGI_INVALID_ATTRS)
                        return NULL;
                memset(out, 0, sizeof *out);
                out->attrs = attrs;
                snprintf(out->name, sizeof out->name, "%s", leaf);
                f = (Find_t*)calloc(1, sizeof *f); // an empty list: at its end at once
                return f;
        }
        // list the directory and keep the matches
        NativeOf(dirkey, native, sizeof native);
        d = opendir(native);
        if(!d)
                return NULL;
        f = (Find_t*)calloc(1, sizeof *f);
        if(!f)
        {
                closedir(d);
                return NULL;
        }
        while((ent = readdir(d)) != NULL)
        {
                char** grown;
                if(!strcmp(ent->d_name, ".") || !strcmp(ent->d_name, ".."))
                        continue;
                if(!Match(leaf, ent->d_name))
                        continue;
                grown = (char**)realloc(f->names, (f->count + 1) * sizeof *f->names);
                if(!grown)
                        break;
                f->names = grown;
                f->names[f->count] = strdup(ent->d_name);
                if(f->names[f->count])
                        f->count++;
        }
        closedir(d);
        if(f->count == 0)
        {
                FindClose(NULL, f);
                return NULL;
        }
        snprintf(f->dirkey, sizeof f->dirkey, "%s", dirkey);
        memset(out, 0, sizeof *out);
        out->attrs = AttrsOfEntry(dirkey, f->names[0]);
        snprintf(out->name, sizeof out->name, "%s", f->names[0]);
        f->at = 1;
        return f;
}

static int FindNext(void* user, void* find, OpenBGI_FindData_t* out)
{
        Find_t* f = (Find_t*)find;
        (void)user;
        if(!f || f->at >= f->count)
                return 0;
        memset(out, 0, sizeof *out);
        out->attrs = AttrsOfEntry(f->dirkey, f->names[f->at]);
        snprintf(out->name, sizeof out->name, "%s", f->names[f->at]);
        f->at++;
        return 1;
}

static void FindClose(void* user, void* find)
{
        Find_t* f = (Find_t*)find;
        uint32_t i;
        (void)user;
        if(!f)
                return;
        for(i = 0; i < f->count; i++)
                free(f->names[i]);
        free(f->names);
        free(f);
}

static int SetCurrentDir(void* user, const char* dir)
{
        char key[PATH_MAX_];
        (void)user;
        if(!Key(dir, key, sizeof key))
                return 0;
        snprintf(gCwd, sizeof gCwd, "%s", key); // Attrs() has checked the folder
        return 1;
}

static void ExeDir(void* user, char* buf, size_t n)
{
        (void)user;
        /* A game path, as openbgi.h asks of a host without drives ("the
         * POSIX hosts: C:\"), not the native game directory: the engine's
         * base directory must carry a drive letter (DriveReady refuses
         * the rest), or no loose file is ever read and the boot dies on
         * "[ system.arc : ipl._bp ] does not exist" with the file sitting
         * in the game folder - the fix. */
        snprintf(buf, n, "C:\\");
}

static uint32_t DriveType(void* user, const char* root)
{
        (void)user;
        return (root[0] | 32) == 'c' ? OPENBGI_DRIVE_FIXED : OPENBGI_DRIVE_NO_ROOT;
}

static uint32_t LogicalDrives(void* user, char* buf, uint32_t n)
{
        (void)user;
        if(n < 4) // "C:" NUL and the extra NUL
                return 0;
        buf[0] = 'C';
        buf[1] = ':';
        buf[2] = 0;
        buf[3] = 0;
        return 3;
}

static int VolumeReady(void* user, const char* root)
{
        (void)user;
        return (root[0] | 32) == 'c';
}

static int MediaPresent(void* user, char drive)
{
        (void)user;
        (void)drive;
        return 0;
}

// ---- native paths -------------------------------------------------------------------------------

/* A failed open is the engine asking for something the folder does not
 * have - a missing data volume of a partial install, a loose file.  Each
 * distinct path is named once: the scripts' retry loops would flood the
 * log otherwise (a partial install asks ~500 times a second). */
static void LogMissing(const char* path)
{
        static char seen[16][PATH_MAX_];
        static int seenCount = 0;
        int i;
        for(i = 0; i < seenCount; i++)
                if(!strcmp(seen[i], path))
                        return;
        if(seenCount < 16)
                snprintf(seen[seenCount++], PATH_MAX_, "%s", path);
        Log("file missing: %s", path);
}

static void* NativeOpen(void* user, const char* path, int mode)
{
        Stream_t* s;
        (void)user;
        s = (Stream_t*)calloc(1, sizeof *s);
        if(!s)
                return NULL;
        s->fp = fopen(path, mode == OPENBGI_OPEN_READ ? "rb" : "wb");
        if(!s->fp)
        {
                free(s);
                LogMissing(path);
                return NULL;
        }
        return s;
}

static int NativeStat(void* user, const char* path, OpenBGI_NativeStat_t* out)
{
        struct stat st;
        (void)user;
        if(stat(path, &st) != 0)
                return OPENBGI_NATIVE_NONE;
        if(out)
        {
                out->size = (uint64_t)st.st_size;
                out->mtime = (int64_t)st.st_mtime * 1000;
        }
        return S_ISDIR(st.st_mode) ? OPENBGI_NATIVE_DIR : OPENBGI_NATIVE_FILE;
}

static int NativeMkdir(void* user, const char* path)
{
        (void)user;
        return mkdir(path, 0770) == 0 || errno == EEXIST; // 1 when it exists afterwards
}

static int NativeRemove(void* user, const char* path)
{
        (void)user;
        return unlink(path) == 0;
}

static int NativeList(void* user, const char* dir, void (*fn)(void* ctx, const char* name, int isDir), void* ctx)
{
        DIR* d = opendir(dir);
        struct dirent* ent;
        struct stat st;
        char path[PATH_MAX_];
        size_t len;
        int count = 0;
        (void)user;
        if(!d)
                return -1;
        len = strlen(dir);
        while((ent = readdir(d)) != NULL)
        {
                int isDir;
                if(!strcmp(ent->d_name, ".") || !strcmp(ent->d_name, ".."))
                        continue;
                snprintf(path, sizeof path, "%s%s%s", dir, len && dir[len - 1] == '/' ? "" : "/", ent->d_name);
                isDir = stat(path, &st) == 0 && S_ISDIR(st.st_mode);
                fn(ctx, ent->d_name, isDir);
                count++;
        }
        closedir(d);
        return count;
}

static void NativeAbsolute(void* user, const char* path, char* out, size_t n)
{
        (void)user;
        if(path[0] == '/')
                snprintf(out, n, "%s", path);
        else
                snprintf(out, n, "%s%s", gGameDir, path); // relative natives are the game's
}

static void ToUtf8(void* user, const char* native, char* out, size_t n)
{
        (void)user;
        snprintf(out, n, "%s", native); // native paths are UTF-8 bytes here
}

static void FromUtf8(void* user, const char* utf8, char* out, size_t n)
{
        (void)user;
        snprintf(out, n, "%s", utf8);
}

static void GameDir_(void* user, char* buf, size_t n)
{
        (void)user;
        snprintf(buf, n, "%s", gGameDir);
}

static int SetGameDir(void* user, const char* dir)
{
        struct stat st;
        size_t len;
        (void)user;
        if(!dir || !dir[0] || stat(dir, &st) != 0 || !S_ISDIR(st.st_mode))
                return 0;
        len = strlen(dir);
        if(len + 2 > sizeof gGameDir)
                return 0;
        snprintf(gGameDir, sizeof gGameDir, "%s%s", dir, len && dir[len - 1] == '/' ? "" : "/");
        gCwd[0] = 0;
        return 1;
}

static void UserDataDir(void* user, char* buf, size_t n)
{
        (void)user;
        snprintf(buf, n, "%s", gUserData); // "" for none
}

static void BinaryDir(void* user, char* buf, size_t n)
{
        (void)user;
        snprintf(buf, n, "%s", gGameDir); // the original's exe sits next to its data
}

static const OpenBGI_Files_t kFiles =
{
        sizeof(OpenBGI_Files_t),
        Open, Close, Read, Write, Seek, Length, GetTime, NULL /*setTime*/,
        Attrs, NULL /*setAttrs*/, Remove, Move, NULL /*copy*/, MakeDir, RemoveDir,
        FindFirst, FindNext, FindClose, SetCurrentDir, ExeDir, DriveType,
        LogicalDrives, VolumeReady, MediaPresent, NULL /*specialFolder*/,
        NULL /*windowsDir*/,
        '/' /*nativeSep*/, 0 /*nativeSjis*/,
        NativeOpen, NativeStat, NativeMkdir, NativeRemove, NativeList,
        NativeAbsolute, ToUtf8, FromUtf8,
        GameDir_, SetGameDir, UserDataDir, BinaryDir, NULL /*nativeWritable*/,
};

// ---- the fonts ----------------------------------------------------------------------------------

/* One font file serves every family the game asks for: the launcher's
 * font channel installs default.ttf into every game folder (LXGW WenKai
 * and Noto Sans SC cover kana, kanji and Cyrillic; DejaVu covers the
 * Latin sets).  Without the file the engine's rasteriser has nothing to
 * draw GDI-font text with - the log says so once. */

static int FontFind(void* user, const char* family, int serif, int bold, int italic, OpenBGI_FontFile_t* out)
{
        (void)user;
        (void)family;
        (void)serif;
        (void)bold;
        (void)italic;
        if(!gFontPath[0])
                return 0;
        memset(out, 0, sizeof *out);
        snprintf(out->path, sizeof out->path, "%s", gFontPath);
        return OPENBGI_FONT_FOUND;
}

static int FontFindChar(void* user, uint32_t cp, int serif, int bold, OpenBGI_FontFile_t* out)
{
        (void)cp;
        return FontFind(user, "", serif, bold, 0, out);
}

static const OpenBGI_FontFiles_t kFonts =
{
        sizeof(OpenBGI_FontFiles_t),
        FontFind, FontFindChar, NULL /*family*/,
};

// ---- the requests -------------------------------------------------------------------------------

/* The engine asks while it waits (and after it ended): message boxes of
 * the game, file pickers, the profile dialog.  The engine draws all of
 * them into the picture itself (caps 0 - the host has no dialogs of its
 * own), so what remains here are the boxes that block the start-up and
 * the shutdown: they are logged and answered with their default button,
 * everything else is cancelled - minihost's policy, proven against the
 * core's own tests. */
static void AnswerRequests(OpenBGI_t* o)
{
        OpenBGI_Request_t q;
        q.size = sizeof q;
        while(OpenBGI_NextRequest(o, &q))
        {
                int answer = 0;
                if(q.kind == OPENBGI_ASK_MESSAGE)
                {
                        uint32_t buttons = q.u.message.flags & 0xf;
                        int second = (q.u.message.flags & OPENBGI_MB_DEFBUTTON2) != 0;
                        Log("message box: [%s] %s",
                                q.u.message.caption ? q.u.message.caption : "",
                                q.u.message.text ? q.u.message.text : "");
                        NotifyMessage(q.u.message.caption, q.u.message.text);
                        if(buttons == OPENBGI_MB_YESNO)
                                answer = second ? OPENBGI_IDNO : OPENBGI_IDYES;
                        else if(buttons == OPENBGI_MB_RETRYCANCEL || (buttons == OPENBGI_MB_OKCANCEL && second))
                                answer = OPENBGI_IDCANCEL;
                        else
                                answer = OPENBGI_IDOK;
                }
                else
                        Log("request %d cancelled", (int)q.kind);
                OpenBGI_Answer(o, q.id, answer);
        }
}

// ---- the audio ----------------------------------------------------------------------------------

/* The engine mixes on its own thread into a ring; the sound device
 * drains it.  One SDL audio device: 44.1 kHz stereo 16-bit, as the
 * engine's output is (OPENBGI_AUDIO_RATE, 16-bit stereo frames), its
 * callback reading OpenBGI_AudioRead on the audio thread.  The lead of
 * 60 ms is the upstream program's choice; long waits between frames
 * call OpenBGI_RunAudio so the mixer and its fades keep their time
 * (docs/dev/sound.md of the upstream). */

static OpenBGI_t* gEngine; // the one engine of this process, for the audio callback

static void AudioCallback(void* userdata, Uint8* stream, int len)
{
        (void)userdata;
        if(gEngine)
                OpenBGI_AudioRead(gEngine, (int16_t*)stream, len / 4);
        else
                memset(stream, 0, (size_t)len);
}

// ---- the input ----------------------------------------------------------------------------------

/* Keys are Windows virtual-key codes; the map covers what the games
 * bind.  The device's back button reaches the loop as SDL_AC_BACK and
 * counts as Escape (the menu-cancel of the original). */
static int VkOf(SDL_Keycode key)
{
        switch(key)
        {
        case SDLK_RETURN: case SDLK_KP_ENTER: return 0x0D; // VK_RETURN
        case SDLK_ESCAPE: return 0x1B;
        case SDLK_SPACE: return 0x20;
        case SDLK_TAB: return 0x09;
        case SDLK_BACKSPACE: return 0x08;
        case SDLK_LEFT: return 0x25;
        case SDLK_UP: return 0x26;
        case SDLK_RIGHT: return 0x27;
        case SDLK_DOWN: return 0x28;
        case SDLK_INSERT: return 0x2D;
        case SDLK_DELETE: return 0x2E;
        case SDLK_HOME: return 0x24;
        case SDLK_END: return 0x23;
        case SDLK_PAGEUP: return 0x21;
        case SDLK_PAGEDOWN: return 0x22;
        case SDLK_LSHIFT: case SDLK_RSHIFT: return 0x10;
        case SDLK_LCTRL: case SDLK_RCTRL: return 0x11;
        case SDLK_LALT: case SDLK_RALT: return 0x12;
        case SDLK_AC_BACK: return 0x1B; // the device's back button: menu cancel
        default: break;
        }
        if(key >= SDLK_F1 && key <= SDLK_F12)
                return 0x70 + (int)(key - SDLK_F1);
        if(key >= SDLK_a && key <= SDLK_z)
                return 'A' + (int)(key - SDLK_a);
        if(key >= SDLK_0 && key <= SDLK_9)
                return '0' + (int)(key - SDLK_0);
        return 0;
}

// ---- the host -----------------------------------------------------------------------------------

/* The library's title probe (the Java GameLibrary calls it through the
 * glue's JNI): the engine's own detection without starting the game -
 * the boot program and sysprg.arc of `dir` weighed against the built-in
 * games table (detect.h), the matched entry's launcher name (the entry
 * name, else its product; a product the table does not know, which the
 * boot program still carries, is the tile's name too - better than the
 * folder's).  A probe of its own engine instance on the caller's thread:
 * never while a run is up (gHostAlive), the globals are that run's then.
 * The reading goes through the host's native-path callbacks only - the
 * files layer's gGameDir state stays the last run's, untouched.  Returns
 * 0 with the name in `out` ("" when nothing matched), -1 bad arguments,
 * -2 a run is active, -3 no engine (out of memory). */
int OBGIHost_ProbeTitle(const char* dir, char* out, size_t outn)
{
        OpenBGI_Host_t host;
        OpenBGI_t* o;
        DetectSet_t s;
        DetectResult_t r;
        EngineGame_t g;
        int found = 0;
        if(out && outn)
                out[0] = 0;
        if(!dir || !dir[0] || !out || outn < 8)
                return -1;
        if(gHostAlive)
                return -2;
        memset(&host, 0, sizeof host);
        host.size = sizeof host;
        host.api = OPENBGI_API_VERSION;
        host.ticksMs = TicksMs;
        host.perfNs = PerfNs;
        host.localTime = LocalTime;
        host.files = &kFiles; /* the native-path readers the detection
                               * walks (Host_NativeList, Host_ReadNativeFile,
                               * ArcRead_OpenNative); gGameDir is not read */
        o = OpenBGI_New(&host);
        if(!o)
                return -3;
        Engine_ResetGames(o); /* the built-in table, Sakuranouta included */
        DetectSet_Init(&s);
        DetectSet_LoadDirectory(o, &s, dir);
        if(s.count > 0 && Detect_Game(o, &s, NULL, NULL, &r) != DETECT_NONE)
        {
                const char* name = NULL;
                if(r.entry >= 0 && Engine_GameAt(o, r.entry, &g))
                        name = g.name ? g.name : g.product; /* what the launcher shows */
                else
                        name = r.product; /* a product the table does not know */
                if(name && name[0])
                {
                        snprintf(out, outn, "%s", name);
                        found = 1;
                }
        }
        DetectSet_Free(&s);
        OpenBGI_Delete(o);
        return found ? 0 : 1;
}

int OBGIHost_Run(const char* game_dir, const char* log_path, OBGIHost_MessageFn on_message)
{
        OpenBGI_Host_t host;
        OpenBGI_Frame_t f;
        OpenBGI_t* o;
        SDL_Window* window = NULL;
        SDL_Renderer* presenter = NULL;
        SDL_Texture* picture = NULL;
        int pictureW = 0, pictureH = 0, pictureBpp = 0;
        SDL_AudioDeviceID audio = 0;
        char oldcwd[PATH_MAX_], cmd[PATH_MAX_ * 2];
        int rc, code = 0, savedErr = -1;

        if(!game_dir || !game_dir[0])
                return -1;

        gOnMessage = on_message;

        /* The engine's native paths are absolute ones of this file system;
         * the previous working directory is restored on the way out so a
         * desktop check leaves the tree as it found it. */
        if(!getcwd(oldcwd, sizeof oldcwd))
                oldcwd[0] = '\0';
        {
                size_t len = strlen(game_dir);
                if(len + 2 > sizeof gGameDir)
                        return -1;
                snprintf(gGameDir, sizeof gGameDir, "%s%s", game_dir,
                         len && game_dir[len - 1] == '/' ? "" : "/");
        }
        gCwd[0] = 0;

        /* The log channel: the glue points it at the app-private folder
         * (game folders are read-only on Android); without one (desktop
         * checks) it stays openbgi.log next to the game, and a read-only
         * folder only loses the file half. */
        gLog = fopen(log_path && log_path[0] ? log_path : "openbgi.log", "w");
        if(gLog)
                setvbuf(gLog, NULL, _IONBF, 0); // stderr shares the file from below: no interleaving
        Log("OpenBGI embedded host starting (game dir: %s)", gGameDir);
        /* The engine says what it decided on stderr - the profile picked,
         * the product named, a folder it cannot write to.  On the device
         * that channel is lost, so the log takes it over for the run and
         * the process gets its stderr back on the way out. */
        if(gLog)
        {
                fflush(stderr);
                savedErr = dup(2);
                dup2(fileno(gLog), 2);
        }
        if(OpenBGI_ApiVersion() >> 16 != OPENBGI_API_MAJOR)
        {
                Log("the library speaks interface version %u, this host %u",
                        (unsigned)(OpenBGI_ApiVersion() >> 16), (unsigned)OPENBGI_API_MAJOR);
                if(gLog)
                        fclose(gLog);
                gLog = NULL;
                return -2;
        }

        /* The engine's user data folder: the app-private zone the log
         * channel lives in (its directory), else none - saves are files of
         * the game folder and go there through the files layer. */
        gUserData[0] = 0;
        if(log_path && log_path[0])
        {
                const char* slash = strrchr(log_path, '/');
                if(slash && slash != log_path)
                {
                        size_t n = (size_t)(slash - log_path);
                        snprintf(gUserData, sizeof gUserData, "%.*s/", (int)n, log_path);
                        mkdir(gUserData, 0770); // made when missing, as the interface asks
                }
        }

        /* The font of the game folder (the launcher's font channel installs
         * default.ttf); without it GDI-font text has nothing to draw with. */
        {
                char path[PATH_MAX_];
                snprintf(path, sizeof path, "%sdefault.ttf", gGameDir);
                if(access(path, R_OK) == 0)
                        snprintf(gFontPath, sizeof gFontPath, "%s", path);
                else
                        Log("no default.ttf in the game folder - the engine's fonts have nothing to draw with");
        }

        /* The frame dumps of a visual-verification run (the headless pc
         * stand; on the device the env stays unset - off). */
        {
                const char* s = getenv("IKURADROID_BGI_SHOT");
                if(s && s[0])
                {
                        snprintf(gShotDir, sizeof gShotDir, "%s", s);
                        mkdir(gShotDir, 0770); // made when missing
                        s = getenv("IKURADROID_BGI_SHOT_MS");
                        if(s && s[0])
                        {
                                long ms = strtol(s, NULL, 10);
                                if(ms > 0)
                                        gShotEveryMs = (Uint32)ms;
                        }
                        Log("frame dumps: %s (every %u ms)", gShotDir, gShotEveryMs);
                }
        }

        /* The host table: the clocks, the files, the font; everything else
         * NULL - the engine draws its dialogs, its pointer and its text
         * entry into the picture, plays through the audio ring and skips
         * movies (the pl_mpeg decoder of the project is a later step). */
        memset(&host, 0, sizeof host);
        host.size = sizeof host;
        host.api = OPENBGI_API_VERSION;
        host.ticksMs = TicksMs;
        host.perfNs = PerfNs;
        host.localTime = LocalTime;
        host.files = &kFiles;
        host.fontFiles = gFontPath[0] ? &kFonts : NULL;
        host.caps = 0;

        o = OpenBGI_New(&host);
        if(!o)
        {
                Log("no engine (out of memory)");
                if(gLog)
                        fclose(gLog);
                gLog = NULL;
                return -3;
        }

        /* The window and the renderer: on Android SDLActivity owns the
         * surface, SDL_CreateWindow binds to it (the ONScripter handover
         * brings its window up the same way); without a display (headless
         * checks) the run goes on - audio and input still work, nothing is
         * visible.  The logical size of the renderer is set to the frame's
         * picture, so the presentation scales aspect-fit letterboxed. */
        if(SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO) < 0)
                Log("SDL init failed (%s) - running headless", SDL_GetError());
        window = SDL_CreateWindow("OpenBGI", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
                                  800, 600, SDL_WINDOW_SHOWN);
        if(!window)
                Log("no SDL window (%s) - running headless", SDL_GetError());
        else
        {
                SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "linear");
                presenter = SDL_CreateRenderer(window, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_TARGETTEXTURE);
                if(!presenter)
                        presenter = SDL_CreateRenderer(window, -1, SDL_RENDERER_SOFTWARE);
                if(!presenter)
                        Log("no SDL renderer (%s) - nothing will be visible", SDL_GetError());
        }

        /* Start the game: the command line is the folder, quoted the way
         * the original's WinMain parses it.  The start-up goes on over the
         * first frames (the game's boot), so the audio device comes up
         * after the start: the engine's ring must have a reader from its
         * first mix. */
        snprintf(cmd, sizeof cmd, "\"%s\"", gGameDir);
        rc = OpenBGI_Start(o, cmd);
        if(rc == OPENBGI_RUNNING)
        {
                SDL_AudioSpec want, have;
                memset(&want, 0, sizeof want);
                want.freq = OPENBGI_AUDIO_RATE;
                want.format = AUDIO_S16SYS;
                want.channels = 2;
                want.samples = 1024; // ~23 ms a callback
                want.callback = AudioCallback;
                gEngine = o;
                audio = SDL_OpenAudioDevice(NULL, 0, &want, &have, 0);
                if(audio)
                {
                        OpenBGI_SetAudioLead(o, 60);
                        SDL_PauseAudioDevice(audio, gHostAudioPaused ? 1 : 0);
                        Log("audio device up (%d Hz, %d channels)", have.freq, have.channels);
                }
                else
                        Log("no audio device (%s) - the game runs silent", SDL_GetError());
        }

        f.size = sizeof f;
        gHostAlive = 1;
        gHostStop = 0;
        while(rc == OPENBGI_RUNNING)
        {
                int wait;

                AnswerRequests(o);
                DrainCommands(o, audio);
                rc = OpenBGI_RunFrame(o, &f);
                if(rc != OPENBGI_RUNNING)
                        break;
                if(gHostStop)
                { // the host's own kill: end at the frame edge, the same
                  // clean OpenBGI_Stop every ended run takes
                        Log("host stop: the run ends at the frame edge");
                        break;
                }

                /* The picture: a new size or pixel mode recreates the texture;
                 * anything changed uploads it whole (the frame's dirty
                 * rectangles are a later refinement). */
                if(f.pixels && presenter && f.width > 0 && f.height > 0)
                {
                                if(!picture || f.width != pictureW || f.height != pictureH || f.bpp != pictureBpp)
                                {
                                        /* PM_RGB32's memory is B,G,R,X - the format whose
                                         * memory is that is XRGB8888 (SDL's "8888" names
                                         * spell the pixel's VALUE, not its bytes: BGRX8888
                                         * would read the frame's B as the ignored X and the
                                         * X as blue - a yellow-green cast on everything). */
                                        Uint32 format = f.bpp == 16 ? SDL_PIXELFORMAT_RGB555 : SDL_PIXELFORMAT_XRGB8888;
                                if(picture)
                                        SDL_DestroyTexture(picture);
                                picture = SDL_CreateTexture(presenter, format, SDL_TEXTUREACCESS_STREAMING,
                                                            f.width, f.height);
                                pictureW = f.width;
                                pictureH = f.height;
                                pictureBpp = f.bpp;
                                SDL_RenderSetLogicalSize(presenter, f.width, f.height);
                                Log("picture %dx%d, %d bpp", f.width, f.height, f.bpp);
                        }
                        if(picture && (f.presented || f.changes != 0))
                        {
                                SDL_UpdateTexture(picture, NULL, f.pixels, f.pitch);
                                SDL_RenderClear(presenter);
                                SDL_RenderCopy(presenter, picture, NULL, NULL);
                                SDL_RenderPresent(presenter);
                        }
                }
                else if(presenter && f.expose == OPENBGI_EXPOSE_BLACK)
                {
                        SDL_RenderClear(presenter);
                        SDL_RenderPresent(presenter);
                }

                /* A dump of a presented frame (throttled to the interval; a
                 * changed frame the interval was too tight for is dumped at
                 * the first eligible moment - a box that opens and then sits
                 * still would otherwise never be captured). */
                if(gShotDir[0] && f.pixels && (f.presented || f.changes != 0))
                        gShotPending = 1;
                if(gShotDir[0] && gShotPending)
                {
                        Uint32 now = SDL_GetTicks();
                        if((Uint32)(now - gShotLast) >= gShotEveryMs)
                        {
                                gShotLast = now;
                                gShotPending = 0;
                                Log("frame dump #%d (presented=%d changes=%u)",
                                    gShotNo, f.presented, (unsigned)f.changes);
                                ShotFrame(&f);
                        }
                }

                /* The input: keys, the mouse stream, the touch stream mapped
                 * from the window into picture pixels (finger events are
                 * normalized against the window; the logical size letterboxes
                 * the picture inside it). */
                {
                        SDL_Event e;
                        while(SDL_PollEvent(&e))
                        {
                                switch(e.type)
                                {
                                case SDL_QUIT:
                                        // The host's own kill (HOST_CMD_QUIT's
                                        // flag): the same frame-edge exit, never
                                        // the script's exit box a WM_CLOSE sits
                                        // in - onDestroy's join() would hang on
                                        // it, the same way the Quit row did.
                                        gHostStop = 1;
                                        break;
                                case SDL_KEYDOWN:
                                {
                                        int vk = VkOf(e.key.keysym.sym);
                                        if(vk)
                                                OpenBGI_Key(o, vk, 1, 0);
                                        break;
                                }
                                case SDL_KEYUP:
                                {
                                        int vk = VkOf(e.key.keysym.sym);
                                        if(vk)
                                                OpenBGI_Key(o, vk, 0, 0);
                                        break;
                                }
                                case SDL_TEXTINPUT:
                                        OpenBGI_Text(o, e.text.text);
                                        break;
                                case SDL_MOUSEMOTION:
                                        OpenBGI_Pointer(o, e.motion.x, e.motion.y);
                                        break;
                                case SDL_MOUSEBUTTONDOWN:
                                        OpenBGI_Button(o, OPENBGI_BUTTON_LEFT, 1, e.button.x, e.button.y, 0);
                                        break;
                                case SDL_MOUSEBUTTONUP:
                                        OpenBGI_Button(o, OPENBGI_BUTTON_LEFT, 0, e.button.x, e.button.y, 0);
                                        break;
                                case SDL_FINGERDOWN:
                                case SDL_FINGERMOTION:
                                case SDL_FINGERUP:
                                {
                                        /* The Java gesture tracker's cancel marker: a
                                         * FINGERUP with no pressure is its synthetic
                                         * zero-pressure UP (cancelEngineTouch of
                                         * SDLActivity) - the finger's stream was a
                                         * vertical swipe the tracker itself claimed
                                         * (the menu/cancel gestures), never the
                                         * game's.  The mapper has its own phase for
                                         * it (OPENBGI_TOUCH_CANCEL: drop the contact,
                                         * commit no tap), and the ONScripter pump of
                                         * this app reads the same marker
                                         * (ONScripter_event.cpp).  A live UP never
                                         * carries it: SDLActivity forces a real
                                         * pressure up to 1 on the tracker-replayed
                                         * taps, and the SDLSurface path passes the
                                         * device's own pressure. */
                                        int cancel = e.type == SDL_FINGERUP
                                                     && e.tfinger.pressure <= 0.f;
                                        float fx, fy;
                                        int phase = cancel ? OPENBGI_TOUCH_CANCEL :
                                                    e.type == SDL_FINGERDOWN ? OPENBGI_TOUCH_DOWN :
                                                    e.type == SDL_FINGERMOTION ? OPENBGI_TOUCH_MOVE : OPENBGI_TOUCH_UP;
                                        if(ToFingerPixels(presenter, e.tfinger.x, e.tfinger.y, &fx, &fy))
                                        {
                                                OpenBGI_Touch(o, (int)e.tfinger.fingerId, phase, (int)fx, (int)fy);
                                                if(e.tfinger.fingerId == 0)
                                                { // the primary finger is the pointer too
                                                        if(cancel)
                                                        {
                                                                /* nothing raw: a cancelled stream
                                                                 * must not click anywhere.  The phone
                                                                 * report that led here: the M3 menu
                                                                 * swipe advanced the textbox "as
                                                                 * with a plain tap" - the press of
                                                                 * the live DOWN (below) woke the
                                                                 * script's wait, and the leak's
                                                                 * release completed it; a cancelled
                                                                 * gesture now commits nothing. */
                                                        }
                                                        else if(phase == OPENBGI_TOUCH_DOWN)
                                                        {
                                                                /* hover only: the press waits for
                                                                 * the lift.  The engine's waits
                                                                 * wake on WM_LBUTTONDOWN
                                                                 * (window.c, Wnd_MouseButton), so
                                                                 * a press the moment the finger
                                                                 * lands is a text advance every
                                                                 * vertical swipe would make on its
                                                                 * way to the menu - the stand
                                                                 * reproduced exactly that on the
                                                                 * live textbox.  The pointer alone
                                                                 * lights the hover states, and the
                                                                 * tap completes below, at the lift. */
                                                                OpenBGI_Pointer(o, (int)fx, (int)fy);
                                                        }
                                                        else if(phase == OPENBGI_TOUCH_UP)
                                                        {
                                                                /* the tap commits at the lift: the
                                                                 * PC's press and release at the
                                                                 * finger, the same move-press-release
                                                                 * the quick menu's HOST_CMD_TAP
                                                                 * makes (the rows, proven on
                                                                 * this game's own buttons).  A tap
                                                                 * over the map still clicks once:
                                                                 * the mapper's paced tap lands while
                                                                 * the page the press woke is still
                                                                 * printing, the way the two streams
                                                                 * already overlap on a live tap. */
                                                                OpenBGI_Pointer(o, (int)fx, (int)fy);
                                                                OpenBGI_Button(o, OPENBGI_BUTTON_LEFT, 1, (int)fx, (int)fy, 0);
                                                                OpenBGI_Button(o, OPENBGI_BUTTON_LEFT, 0, (int)fx, (int)fy, 0);
                                                        }
                                                        else
                                                                OpenBGI_Pointer(o, (int)fx, (int)fy);
                                                }
                                        }
                                        break;
                                }
                                case SDL_WINDOWEVENT:
                                        if(e.window.event == SDL_WINDOWEVENT_EXPOSED && picture && presenter)
                                        {
                                                SDL_RenderClear(presenter);
                                                SDL_RenderCopy(presenter, picture, NULL, NULL);
                                                SDL_RenderPresent(presenter);
                                        }
                                        break;
                                default:
                                        break;
                                }
                        }
                }

                OpenBGI_PumpEvents(o);

                /* The wait: what the frame asked, in slices of 50 ms with the
                 * mixer run between them (a box that holds the engine, a long
                 * "80 52" sleep - the fades keep their time that way).  A
                 * pause that arrived meanwhile is applied on the slices' edge
                 * (DrainCommands runs it at the next frame at the latest).
                 * A paced drag steps here too: a screen the script holds
                 * idle (the open backlog) asks for a long idle, and the
                 * gesture's slices must not wait for a frame the held
                 * screen never produces - the player's real swipe does not
                 * pause with the screen either. */
                wait = f.idleMs > 0 ? f.idleMs : 1;
                while(wait > 0)
                {
                        int slice = wait > 50 ? 50 : wait;
                        SDL_Delay(slice);
                        wait -= slice;
                        if(wait > 0)
                                OpenBGI_RunAudio(o);
                        HostSetAudioPaused(audio, gHostAudioPaused);
                        StepGesture(o);
                        if(gHostStop)
                                break; // the host's kill cuts a long idle short
                }
                if(gHostStop)
                        break;
        }

        AnswerRequests(o); // what an ended run still asks
        code = OpenBGI_Stop(o);
        AnswerRequests(o); // and what the shutdown does
        Log("engine stopped, exit code %d", code);

        gEngine = NULL;
        gHostAlive = 0;
        { // a command that raced in after the loop ended is dropped
                int i;
                for(i = 0; i < (int)(sizeof gHostCmds / sizeof gHostCmds[0]); i++)
                        gHostCmds[i] = 0;
        }
        gHostStop = 0;
        gGesture = GEST_NULL; // a drag the run's end cut short is gone with it
        gHostAudioPaused = 0;
        if(audio)
                SDL_CloseAudioDevice(audio);
        OpenBGI_Delete(o);
        if(picture)
                SDL_DestroyTexture(picture);
        if(presenter)
                SDL_DestroyRenderer(presenter);
        if(window)
                SDL_DestroyWindow(window);
        if(savedErr >= 0)
        {
                fflush(stderr);
                dup2(savedErr, 2);
                close(savedErr);
        }
        if(gLog)
                fclose(gLog);
        gLog = NULL;
        if(oldcwd[0])
                chdir(oldcwd);
        return code;
}

// a finger position normalized against the window, in picture pixels
static int ToFingerPixels(SDL_Renderer* presenter, float nx, float ny, float* x, float* y)
{
        int wx, wy;
        if(!presenter)
                return 0;
        SDL_GetRendererOutputSize(presenter, &wx, &wy);
        SDL_RenderWindowToLogical(presenter, nx * (float)wx, ny * (float)wy, x, y);
        return 1;
}
