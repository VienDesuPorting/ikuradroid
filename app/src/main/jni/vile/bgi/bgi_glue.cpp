/* OpenBGI dispatch glue: the content probe and the runtime handover.
 *
 * The probe never trusts the file name: a folder counts as
 * BGI/Ethornell when it carries a data set the embedded runtime can
 * actually boot, in any of the three layouts the vendored core reads
 * (openbgi/src/fs/: arc.c, arcread.c - the archive manager chain over
 * PackFile / BURIKO ARC20 volumes, nested data.xp containers included;
 * voldir.c - the plain folder):
 *
 *   packed    - a data.xp container whose header is a real archive
 *               (the retail layout);
 *   loose     - *.arc volumes with real BGI archive headers next to
 *               each other (the unpacked layout of localizations;
 *               Sakura no Uta RU ships like this);
 *   extracted - a system/ directory holding ipl._bp (a fully
 *               unpacked data set, the folder the engine boots when
 *               no archive answers the name).
 *
 * Every archive header is content-checked by hand here - the
 * "PackFile    " magic of BGI v1.69+ or the "BURIKO ARC20" magic of
 * BGI v1.614, a plausible entry table, a non-empty first entry name
 * (the two formats the vendored readers take, src/fs/arcread.c and
 * src/include/bgi/arcread.h). A folder that fails every check leaves
 * the ViLE probe chain like any unknown folder, while the Java-side
 * signatures in GameLibrary keep the tile visible - the engine
 * decides.
 *
 * BGIDroidRun hands the folder to the embedded runtime through
 * OBGIHost_Run (bgi/openbgi_host.c): the API host of the vendored
 * core - clocks, files, fonts, the SDL window/audio/input, the frame
 * loop of openbgi/include/openbgi.h. The ONScripter handover in
 * vile.cpp is the pattern.
 *
 * The log channel: the engine log (openbgi.log) moves next to the
 * shared launcher log (Cfg::System::Logfile, the --logfile argument
 * pointing into the app-private external files dir) - game folders
 * are read-only on Android, a log next to the game silently
 * disappears. Without --logfile (desktop checks) the host falls back
 * to the legacy game-folder log.
 */
#include "bgi_glue.h"
#include "../common/log.h"
#include "../common/cfg.h"

#include <stdio.h>
#include <string.h>
#include <dirent.h>

#include <jni.h>

/* Embedded host entry (bgi/openbgi_host.c, C): the engine lifecycle
 * stays on the C side of the seam, next to the vendored core. The
 * second argument is the log channel path (NULL/empty = legacy
 * openbgi.log next to the game); the third receives every engine
 * message box (caption + text, ASCII) so it can be logged into the
 * shared launcher log - the engine's own boxes would otherwise only
 * be drawn into the picture with whatever font the game installed
 * (the RU repack's shift-codec font renders them as garbage). */
extern "C" int OBGIHost_Run(const char *game_dir, const char *log_path,
                            void (*on_message)(const char *caption,
                                               const char *text));

/* The same host's UI hooks (bgi/openbgi_host.c): IsActive says the BGI
 * runtime owns the screen (the M3 sheet shapes itself on it), Command
 * queues the one-shot menu asks (title / quit / escape) for the engine's
 * frame loop, QuickMenu taps the game's own quick-menu button (save /
 * load / log - the quick-menu tap way: the Sakuranouta script binds no PC hotkey,
 * its button row is the one input it listens to), SetAudioPaused
 * carries the app's background state over so a swiped-away game does
 * not keep playing its music. */
extern "C" int OBGIHost_IsActive(void);
extern "C" int OBGIHost_Command(int cmd);
extern "C" int OBGIHost_QuickMenu(int which);
extern "C" void OBGIHost_SetAudioPaused(int paused);

/* ---- the Java hooks of the host (SDLActivity's M3 sheet) ------
 *
 * The same pattern as ons_glue.cpp's nativeIsOnscripterActive: the BGI
 * runtime parks its state in the host's globals, and the menu only
 * reads.  Title and Quit go through the host's command queue - the
 * engine's thread is the only one that may touch it, the same reason
 * ViLE's saves travel as SDL_USEREVENTs (ikurajni.cpp). */
#define BGI_HOST_CMD_TITLE  0
#define BGI_HOST_CMD_QUIT   1
#define BGI_HOST_CMD_ESCAPE 2

extern "C" JNIEXPORT jboolean JNICALL
Java_org_libsdl_app_SDLActivity_nativeIsBgiActive(JNIEnv *, jclass)
{
    return OBGIHost_IsActive() ? JNI_TRUE : JNI_FALSE;
}

extern "C" JNIEXPORT jboolean JNICALL
Java_org_libsdl_app_SDLActivity_nativeBgiCommand(JNIEnv *, jclass,
                                                 jint cmd)
{
    /* the host's own command ids: 0 title, 1 quit, 2 escape (the
     * overlay-cancel) - passed straight through, -1 = fallback */
    return OBGIHost_Command((int)cmd) == 0 ? JNI_TRUE : JNI_FALSE;
}

extern "C" JNIEXPORT jboolean JNICALL
Java_org_libsdl_app_SDLActivity_nativeBgiQuickMenu(JNIEnv *, jclass,
                                                  jint which)
{
    /* 0 log, 1 save, 2 load (the host's kQuickMenu constants) */
    return OBGIHost_QuickMenu((int)which) == 0 ? JNI_TRUE : JNI_FALSE;
}

extern "C" JNIEXPORT void JNICALL
Java_org_libsdl_app_SDLActivity_nativeBgiSetAudioPaused(JNIEnv *, jclass,
                                                        jint paused)
{
    OBGIHost_SetAudioPaused(paused != 0);
}

/* ---- the library's tile-name probe (GameLibrary.java) ------
 *
 * The same pattern as nscr/ons_title.cpp's probeNscrTitleNative: the
 * game's own files name the tile, so the VNDB cover search has a real
 * title to query instead of the folder's name.  The host runs the
 * engine's own detection on the folder (OBGIHost_ProbeTitle below) -
 * the boot program and sysprg.arc weighed against the built-in games
 * table, the matched entry's launcher name ("Sakura no Uta (RU
 * repack)" of the RU repack).  The probe never runs while a game is
 * up, and reads the folder only. */

extern "C" int OBGIHost_ProbeTitle(const char *dir, char *out, size_t n);

/* One trailing parenthesized/bracketed qualifier off the probed name:
 * "(RU repack)", "(trial)", "[ENG]" - publisher/translator debris the
 * VNDB search would miss on (the same trim the NScripter probe makes
 * of its captions). A real subtitle never rides in a trailing group -
 * it comes after a comma or a colon - so one clean cut of a short
 * group is enough; anything else is kept as it is. */
static void bgi_trim_qualifier(char *s)
{
    size_t n = strlen(s);
    while (n > 0 && (s[n - 1] == ' ' || s[n - 1] == '\t'))
        s[--n] = 0;
    if (n < 3)
        return;
    char close = s[n - 1];
    if (close != ')' && close != ']')
        return;
    size_t i = n - 2;
    while (i > 0 && s[i] != (close == ')' ? '(' : '['))
        i--;
    if (s[i] != (close == ')' ? '(' : '['))
        return;
    size_t inside = n - 2 - i; /* the chars between the pair */
    if (inside < 1 || inside > 24)
        return;
    for (size_t k = i + 1; k < n - 1; k++) {
        char c = s[k];
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
              (c >= '0' && c <= '9') || c == ' ' || c == '&' ||
              c == '\'' || c == '-' || c == '.' || (signed char)c < 0))
            return; /* not words - a bracketed subtitle stays */
    }
    if (i == 0)
        return; /* the group is the whole string: keep it */
    while (i > 0 && (s[i - 1] == ' ' || s[i - 1] == '\t'))
        i--;
    if (i == 0)
        return; /* nothing but the group and spaces: keep it */
    s[i] = 0;
}

/* The next code point of the UTF-8 at s (at most n bytes): its value
 * and how many bytes it took, -1 for an invalid sequence.  The probe
 * output is table names and UTF-8 conversions of the engine's, but the
 * JNI bridge validates anyway: NewStringUTF aborts the whole runtime
 * on any non-UTF-8 byte sequence, not just the call (the same safety
 * net ons_title.cpp keeps). */
static int bgi_utf8_cp(const char *s, size_t n, size_t *adv)
{
    const unsigned char *p = (const unsigned char *)s;
    if (n < 1)
        return -1;
    if (p[0] < 0x80) {
        *adv = 1;
        return p[0];
    }
    if (n < 2)
        return -1;
    if (p[0] >= 0xc2 && p[0] <= 0xdf && (p[1] & 0xc0) == 0x80) {
        *adv = 2;
        return ((p[0] & 0x1f) << 6) | (p[1] & 0x3f);
    }
    if (n < 3)
        return -1;
    if (p[0] >= 0xe0 && p[0] <= 0xef && (p[1] & 0xc0) == 0x80 &&
        (p[2] & 0xc0) == 0x80) {
        *adv = 3;
        return ((p[0] & 0x0f) << 12) | ((p[1] & 0x3f) << 6) | (p[2] & 0x3f);
    }
    return -1; /* the 4-byte range never reaches the table's names */
}

extern "C" JNIEXPORT jstring JNICALL
Java_su_viende_ikuradroid_GameLibrary_probeBgiTitleNative(JNIEnv *env,
                                                          jclass,
                                                          jstring jdir)
{
    char out[256];
    out[0] = 0;
    if (jdir) {
        const char *dir = env->GetStringUTFChars(jdir, NULL);
        if (dir) {
            OBGIHost_ProbeTitle(dir, out, sizeof out);
            env->ReleaseStringUTFChars(jdir, dir);
        }
    }
    bgi_trim_qualifier(out);

    /* Final safety net: every byte of the result valid UTF-8 before it
     * reaches NewStringUTF, or the library scan dies with the runtime
     * (see bgi_utf8_cp). */
    {
        size_t n = strlen(out), i = 0, w = 0;
        while (i < n) {
            size_t adv = 0;
            int cp = bgi_utf8_cp(out + i, n - i, &adv);
            bool ok = cp >= 0x20 && cp != 0x7f &&
                      !(cp >= 0xd800 && cp <= 0xdfff);
            if (!ok) {
                out[w++] = '?';
                i++;
                continue;
            }
            if (i != w)
                memmove(out + w, out + i, adv);
            w += adv;
            i += adv;
        }
        out[w] = 0;
    }
    return env->NewStringUTF(out);
}

static bool bgi_readable(const char *dir, const char *name)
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

/* Archive header constants shared with the vendored readers: the
 * magics and entry layouts of the core's own archive readers
 * (src/fs/arcread.c: PACKFILE_MAGIC; src/include/bgi/arcread.h: the
 * ARC20 index). Both headers are 16 bytes - a 12-byte magic followed
 * by a uint32 LE entry count - and both readers bound the count
 * (VFS-era caps of 8192 kept here as the plausible range). Checked by
 * hand so the probe never reaches into the engine objects: pulling
 * openbgi-core into the .so before anything runs would defeat its
 * archive link (vile/Android.mk). */
#define BGI_PACKFILE_MAGIC  "PackFile    "  /* 12 bytes: 8 + 4 spaces */
#define BGI_ARC20_MAGIC     "BURIKO ARC20"  /* 12 bytes */
#define BGI_HEADER_SIZE     16
#define BGI_MAX_ENTRIES     8192

static uint32_t bgi_read_u32le(const unsigned char *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

/* Validates one open BGI archive file - a packed data.xp container or
 * a loose .arc volume, the header layout is the same: a 12-byte magic
 * ("PackFile    " of BGI v1.69+ or "BURIKO ARC20" of BGI v1.614)
 * followed by a uint32 LE entry count. Returns the layout name for
 * the accept log, NULL with a verbose breadcrumb for every reject
 * reason (a random or truncated blob fails right here). */
static const char *bgi_check_archive(FILE *fp, const char *what)
{
    unsigned char header[BGI_HEADER_SIZE];
    if (fseek(fp, 0, SEEK_SET) != 0 ||
            fread(header, 1, sizeof(header), fp) != sizeof(header)) {
        LogVerbose("Probing for BGI: %s is shorter than an archive"
                   " header", what);
        return NULL;
    }

    const char *layout = NULL;
    size_t entry_size = 0;
    if (memcmp(header, BGI_PACKFILE_MAGIC, 12) == 0) {
        layout = "PackFile";
        entry_size = 32;
    }
    else if (memcmp(header, BGI_ARC20_MAGIC, 12) == 0) {
        layout = "BURIKO ARC20";
        entry_size = 128;
    }
    else {
        LogVerbose("Probing for BGI: %s: magic is neither PackFile"
                   " nor BURIKO ARC20", what);
        return NULL;
    }

    uint32_t count = bgi_read_u32le(header + 12);
    if (count < 1 || count > BGI_MAX_ENTRIES) {
        LogVerbose("Probing for BGI: %s (%s): implausible entry"
                   " count %u", what, layout, count);
        return NULL;
    }

    /* The file must be long enough for the header plus every entry. */
    if (fseek(fp, 0, SEEK_END) != 0)
        return NULL;
    long fsize = ftell(fp);
    if (fsize < (long)(BGI_HEADER_SIZE + count * entry_size)) {
        LogVerbose("Probing for BGI: %s (%s): truncated: %ld bytes"
                   " cannot hold %u entries", what, layout, fsize, count);
        return NULL;
    }

    /* The first entry must carry a name. */
    unsigned char first[16];
    if (fseek(fp, BGI_HEADER_SIZE, SEEK_SET) == 0 &&
            fread(first, 1, sizeof(first), fp) == sizeof(first) &&
            first[0] != 0) {
        return layout;
    }
    LogVerbose("Probing for BGI: %s (%s): no readable first entry"
               " name", what, layout);
    return NULL;
}

/* Case-insensitive ".arc" suffix (ASCII) - the volume names arrive
 * from Windows installs with arbitrary case ("DATA01000.ARC"). */
static bool bgi_has_arc_suffix(const char *name)
{
    size_t len = strlen(name);
    if (len < 4)
        return false;
    const char *t = name + len - 4;
    return t[0] == '.' &&
           (t[1] == 'a' || t[1] == 'A') &&
           (t[2] == 'r' || t[2] == 'R') &&
           (t[3] == 'c' || t[3] == 'C');
}

bool BGIDroidProbe(const char *dir)
{
    char path[1024];

    /* Packed retail layout: data.xp must carry a real archive header.
     * A data.xp failing the check does not end the probe - a
     * mod-unpacked folder may keep a dead container around next to
     * live volumes, exactly the layout the archive manager chain
     * serves by its loose-first order. */
    if (bgi_readable(dir, "data.xp")) {
        if (dir && dir[0])
            snprintf(path, sizeof(path), "%s/data.xp", dir);
        else
            snprintf(path, sizeof(path), "data.xp");
        FILE *fp = fopen(path, "rb");
        if (fp) {
            const char *layout = bgi_check_archive(fp, "data.xp");
            fclose(fp);
            if (layout != NULL) {
                LogVerbose("Probing for BGI: packed data.xp accepted"
                           " (%s layout)", layout);
                return true;
            }
        }
    }
    else {
        LogVerbose("Probing for BGI: no data.xp in %s", dir ? dir : ".");
    }

    /* Loose-volume layout: .arc volumes next to each other, no
     * container - the unpacked/modded layout of localizations
     * (Sakura no Uta RU ships like this). Any *.arc with a real BGI
     * archive header accepts the folder (the boot volume system.arc
     * among them). Non-BGI .arc files - the Will family's
     * rio.arc/chip.arc - fail the magic check and the folder falls
     * through to the ViLE probe chain as before. */
    const char *scan = (dir && dir[0]) ? dir : ".";
    DIR *d = opendir(scan);
    if (d != NULL) {
        struct dirent *ent;
        while ((ent = readdir(d)) != NULL) {
            if (!bgi_has_arc_suffix(ent->d_name))
                continue;
            if (dir && dir[0])
                snprintf(path, sizeof(path), "%s/%s", dir, ent->d_name);
            else
                snprintf(path, sizeof(path), "%s", ent->d_name);
            FILE *fp = fopen(path, "rb");
            if (fp == NULL)
                continue;
            const char *layout = bgi_check_archive(fp, ent->d_name);
            fclose(fp);
            if (layout != NULL) {
                LogVerbose("Probing for BGI: loose volume %s accepted"
                           " (%s layout)", ent->d_name, layout);
                closedir(d);
                return true;
            }
        }
        closedir(d);
    }

    /* Extracted layout: no archives at all, the data set unpacked into
     * directories. The engine resolves the boot archive's name as a
     * folder, so system/ipl._bp is the one marker that identifies a
     * runnable extraction. */
    if (bgi_readable(dir, "system/ipl._bp")) {
        LogVerbose("Probing for BGI: extracted system/ipl._bp accepted");
        return true;
    }

    LogVerbose("Probing for BGI: no BGI data set in %s (no data.xp,"
               " no BGI .arc volume, no system/ipl._bp)", dir ? dir : ".");
    return false;
}

/* The engine raised a message box (its own - errors, install notices;
 * the game's scripted boxes carry "(script)" captions): forward it into
 * the shared launcher log, one ASCII line - the engine's texts are
 * already ASCII, and the in-picture copy drawn with the game's font is
 * unreadable on the RU repack.  Nothing but the line breaks is
 * touched; the file copy (BGIError.txt) the engine keeps on its own. */
static void BGIDroidOnMessage(const char *caption, const char *text)
{
    char line[1024];
    const char *src = text ? text : "";
    size_t o = 0;
    for (size_t i = 0; src[i] && o + 1 < sizeof line; i++) {
        char c = src[i];
        if (c == '\r')
            continue; /* the CR of the CRLF pairs */
        if (c == '\n') { /* the multi-line context collapses to one line */
            if (o && line[o - 1] != ' ')
                line[o++] = ' ';
            continue;
        }
        line[o++] = c;
    }
    line[o] = '\0';
    LogError("BGI: message box: [%s] %s",
             caption ? caption : "message", line);
}

int BGIDroidRun(const char *dir)
{
    /* The log channel: park the engine log next to the shared launcher
     * log. Cfg::System::Logfile arrives as --logfile and points into
     * the app-private external files dir (SDLActivity getArguments);
     * its directory is the writable zone the settings screen collects
     * logs from. Empty on desktop checks - the host then keeps the
     * legacy openbgi.log next to the game. */
    char logpath[1024];
    logpath[0] = '\0';
    const char *shared = Cfg::System::Logfile.length()
                         ? Cfg::System::Logfile.c_str() : NULL;
    if (shared && shared[0]) {
        const char *slash = strrchr(shared, '/');
        if (slash && slash != shared)
            snprintf(logpath, sizeof(logpath), "%.*s/openbgi.log",
                     (int)(slash - shared), shared);
    }

    LogMessage("BGI: OpenBGI runtime takes over: %s", dir ? dir : "(cwd)");
    int retval = OBGIHost_Run(dir, logpath[0] ? logpath : NULL,
                              BGIDroidOnMessage);
    if (retval)
        LogError("BGI: OpenBGI runtime finished with code %d: %s",
                 retval, dir ? dir : "(null)");
    else
        LogMessage("BGI: OpenBGI runtime finished cleanly");
    return retval;
}
