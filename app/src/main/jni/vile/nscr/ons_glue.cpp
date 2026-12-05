/* ONScripter-Droid dispatch glue: ViLE entry point -> ONScripter runtime.
 *
 * Replaces onscripter_main.cpp's SDL_main (which cannot be linked into
 * libikuradroid.so next to ViLE's own SDL_main) with a plain function
 * interface. The startup sequence mirrors the ANDROID branch of
 * SDL_main: enableButtonShortCut -> openScript -> init -> executeLabel.
 *
 * Also hosts the launcher-side integrations: the stderr mirror into
 * the shared ikuradroid_log.txt, the selected-font channel
 * ikura_font.ttf and the blocking MPEG-1 player the fork's
 * playAVI/playMPEG hand their movie files to.
 */
#include "ons_glue.h"
#include "ONScripter.h"
#include "Encoding.h"
#include "../common/log.h"
#include "../media/vplmpeg.h"
#include "../res/rwops.h"

#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <errno.h>
#include <pthread.h>

#include <jni.h>

/* Upstream ONScripter reports its runtime problems (undefined effects,
 * missing files, "mpegplay disabled", font failures) through fprintf(stderr)
 * plus a bare exit(). On Android stderr goes nowhere, so those deaths were
 * silent: logcat only showed the SDL_Quit teardown. Pipe the engine's
 * stderr into logcat under ONS_STDERR so every one of those ~50 message
 * sites becomes visible the moment it fires. */
/* On the desktop build __android_log_print() is a stub that prints to
 * stderr - which after the dup2() below IS the pipe. The reader would
 * then echo every line back into its own pipe and catch it again, an
 * infinite feedback loop that fills the pipe and blocks the engine on
 * its first ~64 KB of stderr (observed: vile-pc hung with a thread
 * stuck in pipe_write before any window appeared). Keep a dup of the
 * REAL stderr around and let the reader print there on desktop. */
static int ons_real_stderr_fd = -1;

static void ons_log_line(const char *line)
{
#ifdef ANDROID
    /* LogError mirrors the line into logcat (tag ikuradroid) and
     * appends it to the shared ikuradroid_log.txt (the fork's
     * stderr used to be logcat-only, so its problems never reached
     * the file the launcher collects from the user). */
    LogError("ONS_STDERR: %s", line);
#else
    if (ons_real_stderr_fd >= 0)
        dprintf(ons_real_stderr_fd, "W/ONS_STDERR: %s\n", line);
    else
        printf("W/ONS_STDERR: %s\n", line);
#endif
}

static void *ons_stderr_reader(void *arg)
{
    int fd = (int)(intptr_t)arg;
    char buf[1024];
    size_t len = 0;
    for (;;) {
        ssize_t n = read(fd, buf + len, sizeof(buf) - 1 - len);
        if (n <= 0) break;
        len += n;
        buf[len] = '\0';
        size_t start = 0;
        for (size_t i = 0; i < len; i++) {
            if (buf[i] == '\n') {
                buf[i] = '\0';
                if (i > start)
                    ons_log_line(buf + start);
                start = i + 1;
            }
        }
        if (start < len) {
            memmove(buf, buf + start, len - start);
            len -= start;
        }
        else {
            len = 0;
        }
        if (len == sizeof(buf) - 1) {
            buf[len] = '\0';
            ons_log_line(buf);
            len = 0;
        }
    }
    if (len > 0)
        ons_log_line(buf);
    return NULL;
}

static void ons_redirect_stderr()
{
    int fds[2];
    if (pipe(fds) != 0) return;
    ons_real_stderr_fd = dup(2); /* desktop reader prints here, not into the pipe */
    if (dup2(fds[1], 2) < 0) {
        close(fds[0]);
        close(fds[1]);
        return;
    }
    close(fds[1]);
    pthread_t tid;
    if (pthread_create(&tid, NULL, ons_stderr_reader, (void *)(intptr_t)fds[0]) == 0)
        pthread_detach(tid);
    else
        close(fds[0]);
    LogMessage("ONS: engine stderr mirror armed"
               " (ONS_STDERR lines go to the shared log)");
}

/* Java save/load bridge: the M3 menu needs to know that the ONScripter
 * runtime owns the screen. ViLE engines report through the parked engine
 * pointer (javabridge.h), but ONScripter never creates one, so the glue
 * keeps its own flag around the executeLabel() run. */
bool g_ons_runtime_active = false;

/* The running ONScripter session. The video hook fires from inside
 * executeLabel() and needs the engine's renderer, its archive reader
 * and its screen metrics; playAVI only passes the file name. */
static ONScripter *g_ons_instance = 0;

static bool ons_readable(const char *dir, const char *name)
{
    char path[1024];
    if (dir && dir[0])
        snprintf(path, sizeof(path), "%s/%s", dir, name);
    else
        snprintf(path, sizeof(path), "%s", name);
    FILE *fp = fopen(path, "rb");
    if (fp) {
        fclose(fp);
        return true;
    }
    return false;
}

bool ONScripterProbe(const char *dir)
{
    return ons_readable(dir, "nscript.dat") ||
           ons_readable(dir, "nscr_sec.dat") ||
           ons_readable(dir, "nscript.___") ||
           ons_readable(dir, "0.txt") ||
           ons_readable(dir, "00.txt");
}

static bool ons_contains(const unsigned char *hay, size_t len, const char *needle)
{
    size_t m = strlen(needle);
    if (m == 0 || len < m) return false;
    for (size_t i = 0; i + m <= len; i++)
        if (!memcmp(hay + i, needle, m)) return true;
    return false;
}

/* Sniff the script encoding: Russian fan translations mark the define
 * block with "language english" and carry CP1251 text; vanilla Japanese
 * scripts stay CP932. nscript.dat/pscript.dat are stored XOR 0x84
 * (readScript encrypt_mode 1), plain-text scripts are 0.txt/00.txt.
 * The marker normally sits near the head of the define block, but
 * translations vary, so scan a generous window. When no marker turns
 * up, fall back to the heuristic inherited from the ONScripterRU lineage:
 * Russian translations ship a default.ttf next to the script, vanilla Japanese
 * games do not. Every decision is logged - the logcat line "encoding
 * probe" is the first thing to check when text renders as mojibake. */
static int ons_detect_encoding(const char *dir)
{
    static const char *const names[] = {
        "nscript.dat", "pscript.dat", "0.txt", "00.txt"
    };
    static const int name_mode[] = { 1, 1, 0, 0 };  /* XOR 0x84? */
    static unsigned char buf[262144];
    for (unsigned i = 0; i < sizeof(names)/sizeof(names[0]); i++) {
        char path[1024];
        if (dir && dir[0])
            snprintf(path, sizeof(path), "%s/%s", dir, names[i]);
        else
            snprintf(path, sizeof(path), "%s", names[i]);
        FILE *fp = fopen(path, "rb");
        if (!fp) continue;
        size_t len = fread(buf, 1, sizeof(buf), fp);
        fclose(fp);
        if (name_mode[i]) {
            for (size_t j = 0; j < len; j++) buf[j] ^= 0x84;
        }
        int code;
        const char *how;
        if (ons_contains(buf, len, "language english")) {
            code = Encoding::CODE_CP1251;
            how = "marker 'language english'";
        }
        else if (ons_readable(dir, "default.ttf")) {
            code = Encoding::CODE_CP1251;
            how = "default.ttf heuristic";
        }
        else {
            code = Encoding::CODE_CP932;
            how = "fallback";
        }
        LogMessage("ONS: encoding probe via %s (%zu bytes): %s <- %s",
            names[i], len,
            code == Encoding::CODE_CP1251 ? "cp1251" : "cp932", how);
        return code;
    }
    LogError("ONS: encoding probe: no script file found, defaulting to cp932");
    return Encoding::CODE_CP932;
}

int ONScripterRun(const char *dir)
{
    /* The engine's stderr carries every fatal diagnostic it has; make sure
     * it lands in logcat before anything can print or exit. */
    static bool stderr_redirected = false;
    if (!stderr_redirected) {
        ons_redirect_stderr();
        stderr_redirected = true;
    }

    /* ViLE turns SDL2's touch-to-mouse synthesis off process-wide
     * (SDL_HINT_TOUCH_MOUSE_EVENTS "0" in vile.cpp): ViLE feeds its own
     * widgets from FINGER events directly and the extra mouse stream
     * double-processed its input. ONScripter only reads mouse events on
     * Android - its SDL_FINGER* branch is iOS-only - so with the
     * synthesis disabled no tap ever reaches mousePressEvent and the
     * game is unclickable. Turn the synthesis back on while this
     * runtime owns the event loop; mousePressEvent rescales the
     * synthesized window coordinates into game space via
     * deviceToGameX/Y. Restored on the way out so a follow-up ViLE run
     * in the same process keeps its assumption. */
    SDL_SetHint(SDL_HINT_TOUCH_MOUSE_EVENTS, "1");

    /* Fresh instance per run: main() can be re-entered in the same
     * process after a game quits, and ONScripter keeps engine-wide
     * state in its members. */
    ONScripter *ons = new ONScripter();
    g_ons_instance = ons;

    ons->enableButtonShortCut();
    if (dir && dir[0]) {
        ons->setArchivePath(dir);
        ons->setSaveDir(dir);
        /* Launcher font channel: the face selected in the
         * launcher settings is installed as ikura_font.ttf and wins
         * over the game's own default.ttf - that name belongs to the
         * game there (Russian translations ship one, and its presence
         * feeds the CP1251 heuristic in the encoding probe), so the
         * launcher keeps a reserved file next to it. */
        if (ons_readable(dir, "ikura_font.ttf")) {
            char fontpath[1200];
            snprintf(fontpath, sizeof(fontpath), "%s/ikura_font.ttf", dir);
            ons->setFontFile(fontpath);
            LogMessage("ONS: launcher font %s", fontpath);
        }
    }
    int enc_code = ons_detect_encoding(dir);
    ons->setEncoding(enc_code);
    LogMessage("ONS: setEncoding -> %d (%s)", enc_code,
        enc_code == Encoding::CODE_CP1251 ? "cp1251" :
        enc_code == Encoding::CODE_UTF8 ? "utf-8" : "cp932");

    if (ons->openScript()) {
        LogError("ONS: openScript failed");
        return -1;
    }
    if (ons->init()) {
        LogError("ONS: init failed");
        return -2;
    }
    g_ons_runtime_active = true;
    ons->executeLabel();
    g_ons_runtime_active = false;
    g_ons_instance = 0;
    SDL_SetHint(SDL_HINT_TOUCH_MOUSE_EVENTS, "0");
    LogMessage("ONS: executeLabel returned");
    return 0;
}

/* Android video hook: ONScripter_sound.cpp's playMPEG()/playAVI() call
 * this under ANDROID. The original definition sits in
 * onscripter_main.cpp, which is not linked into libikuradroid.so
 * (SDL_main clash), so the launcher provides it here. NScripter movies
 * are plain MPEG-1 System Streams (*.mpeg, usually loose next to the
 * script - unlike Will's .dat windows; playMPEG/playAVI have already
 * verified the file through the engine reader), so they go through
 * the same blocking pl_mpeg pipeline the Will engine uses - onto the
 * ONScripter runtime's own renderer, which owns the screen while it
 * runs, letterboxed into the same device rect the game surface
 * presents to. Blocks until the movie ends, the user skips it or the
 * app goes to the background, exactly like playAVI on a PC build. */
extern "C" void playVideoAndroid(const char* filename)
{
    if (!g_ons_instance || !filename || !filename[0]) {
        LogError("ONS: video hook fired without a runtime");
        return;
    }
    SDL_Renderer *renderer = g_ons_instance->getRenderer();
    unsigned long length = 0;
    unsigned char *data = g_ons_instance->readFile(filename, &length);
    if (!renderer || !data) {
        LogError("ONS: video '%s' not found through the engine reader",
                 filename);
        return;
    }
    RWops video;
    if (video.OpenRAM((char*)data, (int)length, false)) {
        SDL_Rect dest = g_ons_instance->getGameRect();
        LogMessage("ONS: playing video '%s' (%lu bytes)", filename, length);
        VideoPLMPEG_PlayTo(renderer, &video, &dest,
                        g_ons_instance->getDeviceWidth(),
                        g_ons_instance->getDeviceHeight());
    }
    else {
        LogError("ONS: video '%s': buffer rejected", filename);
    }
    delete[] data;
}

/* True while an ONScripter game is on screen. SDLActivity's M3 menu
 * consults it before the ViLE prefix path: for these titles Save/Load
 * cannot open the native slot dialog, because ONScripter owns its own
 * save/load screens and its state machine must drive them. */
extern "C" JNIEXPORT jboolean JNICALL
Java_org_libsdl_app_SDLActivity_nativeIsOnscripterActive(JNIEnv *, jclass)
{
    return g_ons_runtime_active ? JNI_TRUE : JNI_FALSE;
}
