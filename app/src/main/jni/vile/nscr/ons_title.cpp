/* ONScripter-Droid library title probe (see ons_title.h).
 *
 * Extracts the game title of an NScripter directory without running the
 * engine: the "caption" command of the define block is the string the
 * engine would show in the window title, so it doubles as the library
 * tile name and as the VNDB cover search term. "versionstr" is the
 * fallback ("Title ver1.0","Author" - the version tail is cut). The
 * script file to read is chosen in ScriptHandler::readScript priority
 * (0.txt, 00.txt, nscr_sec.dat, nscript.dat) and decrypted the same way
 * readScriptSub does: plain text, the rolling 5-byte XOR of
 * nscr_sec.dat, or the XOR 0x84 of nscript.dat. nscript.___ (mode 3)
 * needs the key table of the original EXE and cannot be probed.
 *
 * The CP932 vs CP1251 reading of the caption bytes is decided per
 * string by a character-quality score: Cyrillic in the CP1251 reading
 * beats the kanji/halfwidth-kana garbage the same bytes produce in
 * CP932, and vice versa for Japanese originals. Localization notes are
 * trimmed before the result leaves the module - a trailing
 * ", Russian Patch" or "(rus)", a "by <team>" credit, a "v4.0" patch
 * version or an "ep5-ep8" episode tag all make VNDB searches miss,
 * while a real subtitle after a comma ("Sharin no Kuni, Himawari no
 * Shoujo") is kept, because only junk tokens are cut. When that
 * trimming had to touch the caption and the same define block carries
 * a versionstr, the versionstr's own (equally trimmed) title is the
 * original's pre-patch name and wins over the translators' caption.
 * "versionstr" also remains the fallback when no caption exists.
 *
 * versionstr values run through the same decoder: they carry raw
 * CP932/CP1251 bytes, and NewStringUTF aborts the whole process when
 * handed any non-UTF-8 byte sequence (Higurashi's Shift-JIS versionstr
 * killed the library scan with "illegal start byte 0x82"). The JNI
 * bridge additionally validates every byte of the final string, so a
 * probe can never take the app down regardless of what a script
 * contains.
 */
#include "ons_title.h"
#include "Encoding.h"

#include <stdio.h>
#include <string.h>
#include <vector>

#include <android/log.h>

extern unsigned short convSJIS2UTF16(unsigned short in);
extern void initSJIS2UTF16();

/* Script files in ScriptHandler::readScript priority; the mode is the
 * readScriptSub decryption: 0 plain, 1 XOR 0x84, 2 rolling 5-byte XOR. */
static const char *const SCRIPT_FILES[] = {
    "0.txt", "00.txt", "nscr_sec.dat", "nscript.dat"
};
static const int SCRIPT_MODES[] = { 0, 0, 2, 1 };

/* The define block head carries the caption in practice; half a
 * megabyte covers even the most talkative ones with a wide margin. */
#define ONS_TITLE_BUF_CAP (512 * 1024)
#define ONS_TITLE_MAX_UNITS 128

/* ------------------------------------------------------------------
 * Decoding: raw caption bytes -> UTF-16 -> UTF-8
 * ------------------------------------------------------------------ */

/* True for characters a real title is made of: ASCII, Latin, Cyrillic,
 * kana, kanji and their fullwidth forms. Everything else (typographic
 * punctuation, halfwidth kana in a wrong reading, replacement chars)
 * counts against a reading in the score. */
static bool ons_title_char_good(unsigned short u)
{
    if (u >= 0x20 && u <= 0x7e) return true;          /* ASCII */
    if (u >= 0x00a0 && u <= 0x017f) return true;      /* Latin-1/-ext */
    if (u >= 0x0400 && u <= 0x04ff) return true;      /* Cyrillic */
    if (u == 0x3000 || u == 0x3001 || u == 0x3002) return true;
    if (u >= 0x3040 && u <= 0x30ff) return true;      /* kana */
    if (u >= 0x4e00 && u <= 0x9fff) return true;      /* CJK */
    if (u >= 0xff01 && u <= 0xff5e) return true;      /* fullwidth ASCII */
    return false;
}

/* Decodes caption bytes into UTF-16 units with one encoding; returns
 * the number of undecodable positions. CP932 pairs are validated by
 * hand before the table lookup: the upstream table spans
 * 0x8140-0xfcfc, and garbage pairs (Russian bytes read as CP932) can
 * index outside it. Unassigned pairs read 0 and count as invalid. */
static int ons_decode_units(const unsigned char *raw, size_t len, int code,
                            std::vector<unsigned short> *units)
{
    static Encoding enc;
    units->clear();
    int invalid = 0;
    size_t i = 0;
    while (i < len) {
        if (code == Encoding::CODE_CP932) {
            unsigned char ch = raw[i];
            if ((ch & 0xe0) == 0xe0 || (ch & 0xe0) == 0x80) {
                if (i + 1 >= len) {
                    invalid++;
                    break;
                }
                unsigned char trail = raw[i + 1];
                unsigned short index =
                    (unsigned short)(((unsigned short)ch << 8) | trail);
                bool trail_ok = (trail >= 0x40 && trail <= 0x7e) ||
                                (trail >= 0x80 && trail <= 0xfc);
                unsigned short u = 0;
                if (index >= 0x8140 && index <= 0xfcfc && trail_ok)
                    u = convSJIS2UTF16(index);
                if (u == 0) {
                    invalid++;
                    units->push_back(0xfffd);
                }
                else {
                    units->push_back(u);
                }
                i += 2;
            }
            else if ((ch & 0xe0) == 0xa0 || (ch & 0xe0) == 0xc0) {
                /* halfwidth katakana, mapped like Encoding::getUTF16 */
                units->push_back((unsigned short)(ch - 0xa0 + 0xff60));
                i++;
            }
            else {
                units->push_back(ch);
                i++;
            }
        }
        else {
            /* CODE_CP1251: full single-byte table, never invalid */
            units->push_back(enc.getUTF16((const char *)&raw[i],
                                          Encoding::CODE_CP1251));
            i++;
        }
    }
    return invalid;
}

/* Quality of one reading: good title characters minus junk. */
static int ons_score_units(const std::vector<unsigned short> &units)
{
    int score = 0;
    for (size_t i = 0; i < units.size(); i++) {
        unsigned short u = units[i];
        if (u >= 0xd800 && u <= 0xdfff) continue;   /* lone surrogate */
        if (ons_title_char_good(u)) score++;
        else score--;
    }
    return score;
}

/* Serializes UTF-16 units as UTF-8; lone surrogates are dropped. */
static void ons_utf16_to_utf8(const std::vector<unsigned short> &units,
                              char *out, size_t outlen)
{
    size_t o = 0;
    for (size_t i = 0; i < units.size() && o + 4 < outlen; i++) {
        unsigned int u = units[i];
        if (u >= 0xd800 && u <= 0xdfff) continue;
        if (u < 0x80) {
            out[o++] = (char)u;
        }
        else if (u < 0x800) {
            out[o++] = (char)(0xc0 | (u >> 6));
            out[o++] = (char)(0x80 | (u & 0x3f));
        }
        else {
            out[o++] = (char)(0xe0 | (u >> 12));
            out[o++] = (char)(0x80 | ((u >> 6) & 0x3f));
            out[o++] = (char)(0x80 | (u & 0x3f));
        }
    }
    out[o] = 0;
}

/* Keeps printable ASCII only; every other byte becomes '?'. Last-resort
 * fallback for values neither CP932 nor CP1251 reading can score. */
static void ons_ascii_sanitize(const char *in, char *out, size_t outlen)
{
    size_t o = 0;
    for (size_t i = 0; in[i] && o + 1 < outlen; i++) {
        unsigned char c = (unsigned char)in[i];
        out[o++] = (c >= 0x20 && c < 0x7f) ? (char)c : '?';
    }
    out[o] = 0;
}

/* ------------------------------------------------------------------
 * Suffix trimming (works on the UTF-8 result)
 * ------------------------------------------------------------------ */

/* Replaces U+3000 ideographic spaces with ASCII spaces. Japanese
 * scripts separate the version tail with one ("title\u3000Ver0.40")
 * and the tail cut below only knows the ASCII kind. */
static void ons_normalize_ideographic_space(char *s)
{
    char *r = s, *w = s;
    while (*r) {
        if ((unsigned char)r[0] == 0xe3 && (unsigned char)r[1] == 0x80 &&
            (unsigned char)r[2] == 0x80) {
            *w++ = ' ';
            r += 3;
        }
        else {
            *w++ = *r++;
        }
    }
    *w = 0;
}

/* Trims edge whitespace and stray CRs. */
static void ons_trim(char *s)
{
    size_t n = strlen(s);
    size_t a = 0;
    while (a < n && (s[a] == ' ' || s[a] == '\t' ||
                     s[a] == '\r' || s[a] == '\n')) a++;
    size_t b = n;
    while (b > a && (s[b - 1] == ' ' || s[b - 1] == '\t' ||
                     s[b - 1] == '\r' || s[b - 1] == '\n')) b--;
    if (a > 0) memmove(s, s + a, b - a);
    s[b - a] = 0;
}

/* Codepoint of a UTF-8 sequence; -1 on malformed input. */
static int ons_utf8_cp(const char *s, size_t len, size_t *advance)
{
    unsigned char c0 = (unsigned char)s[0];
    if (c0 < 0x80) {
        *advance = 1;
        return c0;
    }
    if ((c0 & 0xe0) == 0xc0 && len >= 2) {
        *advance = 2;
        return ((c0 & 0x1f) << 6) | (s[1] & 0x3f);
    }
    if ((c0 & 0xf0) == 0xe0 && len >= 3) {
        *advance = 3;
        return ((c0 & 0x0f) << 12) | ((s[1] & 0x3f) << 6) | (s[2] & 0x3f);
    }
    if ((c0 & 0xf8) == 0xf0 && len >= 4) {
        *advance = 4;
        return ((c0 & 0x07) << 18) | ((s[1] & 0x3f) << 6) |
               ((s[2] & 0x3f) << 6) | (s[3] & 0x3f);
    }
    *advance = 1;
    return -1;
}

/* ASCII+Cyrillic case fold: A-Z -> a-z, А-Я -> а-я, Ё -> ё. */
static int ons_cp_fold(int cp)
{
    if (cp >= 'A' && cp <= 'Z') return cp + 0x20;
    if (cp >= 0x0410 && cp <= 0x042f) return cp + 0x20;
    if (cp == 0x0401) return 0x0451;
    return cp;
}

/* True when the word (punctuation-stripped, case-folded) is a known
 * localization marker in English or Russian. */
static bool ons_word_is_marker(const char *w, size_t len)
{
    while (len > 0 && (w[len - 1] == '.' || w[len - 1] == ',' ||
                       w[len - 1] == ';' || w[len - 1] == ':' ||
                       w[len - 1] == '!' || w[len - 1] == '?' ||
                       w[len - 1] == ')' || w[len - 1] == '"')) len--;
    if (len == 0 || len > 24) return false;

    static const char *const ASCII_MARKERS[] = {
        "russian", "english", "rus", "eng", "patch", "ver", "version",
        "ru", "translation", "translated", NULL
    };
    /* Russian markers, case-folded on comparison */
    static const char *const RU_MARKERS[] = {
        "перевод", "версия", "рус", "русский", "русская", "русское",
        "пер", NULL
    };

    bool ascii_only = true;
    for (size_t i = 0; i < len; i++) {
        if ((unsigned char)w[i] >= 0x80) {
            ascii_only = false;
            break;
        }
    }
    if (ascii_only) {
        char buf[25];
        for (size_t i = 0; i < len; i++) {
            char c = w[i];
            if (c >= 'A' && c <= 'Z') c += 'a' - 'A';
            buf[i] = c;
        }
        buf[len] = 0;
        for (int i = 0; ASCII_MARKERS[i]; i++) {
            if (!strcmp(buf, ASCII_MARKERS[i])) return true;
        }
        return false;
    }

    /* Cyrillic path: fold the word into codepoints */
    std::vector<int> word;
    size_t i = 0;
    while (i < len) {
        size_t adv = 0;
        int cp = ons_utf8_cp(w + i, len - i, &adv);
        if (cp < 0) return false;
        word.push_back(ons_cp_fold(cp));
        i += adv;
    }
    for (int m = 0; RU_MARKERS[m]; m++) {
        std::vector<int> marker;
        const char *r = RU_MARKERS[m];
        while (*r) {
            size_t adv = 0;
            int cp = ons_utf8_cp(r, strlen(r), &adv);
            if (cp < 0) break;
            marker.push_back(ons_cp_fold(cp));
            r += adv;
        }
        if (marker.size() == word.size() && marker == word) return true;
    }
    return false;
}

/* True for version tokens: "v4.0", "V4.19.13", "ver1.001" - v or ver
 * directly followed by digits and dots, nothing else. */
static bool ons_token_is_version(const char *w, size_t len)
{
    size_t i = 0;
    if (i >= len || (w[i] | 0x20) != 'v') return false;
    i++;
    if (i + 1 < len && (w[i] | 0x20) == 'e' && (w[i + 1] | 0x20) == 'r') i += 2;
    if (i >= len || w[i] < '0' || w[i] > '9') return false;
    for (; i < len; i++) {
        if ((w[i] < '0' || w[i] > '9') && w[i] != '.') return false;
    }
    return true;
}

/* True for episode tokens: "ep4", "EP4", "ep5-ep8", "ep1-4" - the
 * first segment carries the ep prefix, later range endpoints may drop
 * it. Bare digits alone are NOT episode tokens: "5" stays a word. */
static bool ons_token_is_episode(const char *w, size_t len)
{
    size_t i = 0;
    while (i < len) {
        if (i == 0) {
            if (len < 3 || (w[0] | 0x20) != 'e' || (w[1] | 0x20) != 'p')
                return false;
            i = 2;
        }
        else if (i + 2 <= len && (w[i] | 0x20) == 'e' &&
                 (w[i + 1] | 0x20) == 'p') {
            i += 2;
        }
        if (i >= len || w[i] < '0' || w[i] > '9') return false;
        while (i < len && w[i] >= '0' && w[i] <= '9') i++;
        if (i < len) {
            if (w[i] != '-') return false;
            i++;
        }
    }
    return true;
}

/* Edge punctuation stripped from a token before a junk check. */
static size_t ons_token_strip_punct(const char *w, size_t len,
                                    size_t *start)
{
    *start = 0;
    while (len > 0 && (w[0] == '(' || w[0] == '[' || w[0] == '"' ||
                       w[0] == '\'')) {
        w++;
        len--;
        (*start)++;
    }
    while (len > 0 && (w[len - 1] == '.' || w[len - 1] == ',' ||
                       w[len - 1] == ';' || w[len - 1] == ':' ||
                       w[len - 1] == '!' || w[len - 1] == '?' ||
                       w[len - 1] == ')' || w[len - 1] == ']' ||
                       w[len - 1] == '"' || w[len - 1] == '\'')) {
        len--;
    }
    return len;
}

/* One whitespace-separated token as localization junk: a marker word,
 * a version or an episode token, punctuation edges ignored. */
static bool ons_token_is_junk(const char *w, size_t len)
{
    size_t start;
    len = ons_token_strip_punct(w, len, &start);
    w += start;
    if (len == 0) return false;
    return ons_word_is_marker(w, len) ||
           ons_token_is_version(w, len) ||
           ons_token_is_episode(w, len);
}

/* True when every space-separated word of tail is a junk token. */
static bool ons_tail_all_junk(const char *tail)
{
    const char *p = tail;
    bool any = false;
    while (*p) {
        while (*p == ' ' || *p == '\t') p++;
        if (!*p) break;
        const char *w = p;
        while (*p && *p != ' ' && *p != '\t') p++;
        if (!ons_token_is_junk(w, (size_t)(p - w))) return false;
        any = true;
    }
    return any;
}

/* True when any token of the string is junk - used to reject a
 * versionstr candidate that is as patched as the caption it would
 * replace. */
static bool ons_contains_junk_token(const char *s)
{
    const char *p = s;
    while (*p) {
        while (*p == ' ' || *p == '\t') p++;
        if (!*p) break;
        const char *w = p;
        while (*p && *p != ' ' && *p != '\t') p++;
        if (ons_token_is_junk(w, (size_t)(p - w))) return true;
    }
    return false;
}

/* Cuts a trailing " by <team>" credit clause: everything from the
 * last space-bounded "by" onwards. Original window-title captions
 * never credit anyone; fan patches do ("... by Golden Abyss"). */
static void ons_cut_by_clause(char *s)
{
    for (;;) {
        size_t n = strlen(s);
        if (n < 5) return;
        size_t hit = 0;
        for (size_t i = n - 4; i > 0; i--) {
            if (s[i] == ' ' && (s[i + 1] | 0x20) == 'b' &&
                (s[i + 2] | 0x20) == 'y' &&
                (s[i + 3] == ' ' || s[i + 3] == '\t')) {
                hit = i;
                break;
            }
        }
        if (!hit) return;
        s[hit] = 0;
        ons_trim(s);
    }
}

/* Cuts a trailing "(ep5-ep8)"- or "[Patch v2]"-style bracketed group
 * whose contents are all junk tokens; "(rus)" is the classic case. */
static void ons_cut_bracket_group(char *s)
{
    for (;;) {
        size_t n = strlen(s);
        if (n < 3 || (s[n - 1] != ')' && s[n - 1] != ']')) return;
        char open = (s[n - 1] == ')') ? '(' : '[';
        char *lp = strrchr(s, open);
        if (!lp || lp == s) return;
        if (!ons_tail_all_junk(lp + 1)) return;
        *lp = 0;
        ons_trim(s);
    }
}

/* Cuts a trailing run of junk tokens with no comma or bracket to
 * anchor it: "Title Russian", "Title EP4", "Title Patch v2" - the
 * debris a translator leaves inside the window title itself. A lone
 * marker word only goes when it is long enough to be unambiguous
 * ("Russian" yes, "ru"/"rus"/"per" no): a real title can end in
 * almost any short romanization, but not in "russian". Version and
 * episode tokens are unambiguous at any length. */
static void ons_cut_trailing_junk_run(char *s)
{
    for (;;) {
        size_t n = strlen(s);
        size_t pos = n, run_start = n, run_tokens = 0;
        while (pos > 0) {
            size_t e = pos;
            while (e > 0 && s[e - 1] != ' ' && s[e - 1] != '\t') e--;
            if (e == pos) return;                    /* lone spaces */
            if (!ons_token_is_junk(s + e, pos - e)) break;
            run_start = e;
            run_tokens++;
            pos = e;
            while (pos > 0 && (s[pos - 1] == ' ' || s[pos - 1] == '\t')) pos--;
        }
        if (run_tokens == 0) return;
        if (run_tokens == 1) {
            size_t start;
            size_t len = ons_token_strip_punct(s + run_start, n - run_start,
                                               &start);
            if (!(ons_token_is_version(s + run_start + start, len) ||
                  ons_token_is_episode(s + run_start + start, len) ||
                  (ons_word_is_marker(s + run_start + start, len) &&
                   len >= 4)))
                return;
        }
        s[run_start] = 0;
        ons_trim(s);
    }
}

/* The localization-note pipeline: by-clauses, bracket groups, comma
 * tails, version tails and bare trailing junk runs, in a loop until
 * nothing changes - one cut often exposes the next ("... v4.0
 * (ep5-ep8) by Golden Abyss" -> "... v4.0" -> "..."). */
static void ons_cut_version_tail(char *s);
static void ons_cut_localization(char *s)
{
    bool cut = true;
    while (cut && s[0]) {
        cut = false;

        /* Stranded separators: an inner cut can leave a comma behind
         * ("Chiru, ver1.001" -> "Chiru,"), and a space-dash pair after
         * a by-clause cut ("Title - by Team" -> "Title -"). */
        size_t n = strlen(s);
        size_t e = n;
        while (e > 0 && (s[e - 1] == ',' || s[e - 1] == ';' ||
                        s[e - 1] == ':')) e--;
        if (e >= 2 && s[e - 1] == '-' &&
            (s[e - 2] == ' ' || s[e - 2] == '\t')) e -= 2;
        if (e != n) {
            s[e] = 0;
            ons_trim(s);
            cut = true;
            continue;
        }

        char *last_comma = strrchr(s, ',');
        if (last_comma && ons_tail_all_junk(last_comma + 1)) {
            *last_comma = 0;
            ons_trim(s);
            cut = true;
            continue;
        }

        size_t before = strlen(s);
        ons_cut_by_clause(s);
        ons_cut_bracket_group(s);
        ons_cut_version_tail(s);
        ons_cut_trailing_junk_run(s);
        cut = strlen(s) != before;
    }
}

/* Cuts a " ver1.004"-style tail off a versionstr value - also the
 * "v4.0" patch flavor: a space, then v or ver directly followed by a
 * digit and nothing but digits and dots until the end. */
static void ons_cut_version_tail(char *s)
{
    size_t n = strlen(s);
    for (size_t i = 3; i < n; i++) {
        if (s[i - 1] != ' ' && s[i - 1] != '\t') continue;
        if ((s[i] | 0x20) != 'v') continue;
        size_t j = i + 1;
        if (j + 1 < n && (s[j] | 0x20) == 'e' && (s[j + 1] | 0x20) == 'r')
            j += 2;
        if (s[j] < '0' || s[j] > '9') continue;
        size_t k = j;
        while (k < n && ((s[k] >= '0' && s[k] <= '9') || s[k] == '.')) k++;
        if (k == n) {
            s[i - 1] = 0;
            ons_trim(s);
        }
        break;
    }
}

/* ------------------------------------------------------------------
 * Caption scan
 * ------------------------------------------------------------------ */

/* Value of the first quoted string of a command line; NULL when the
 * line does not carry a non-empty one. */
static const unsigned char *ons_quoted_value(const unsigned char *line,
                                             size_t len, size_t *vlen)
{
    size_t i = 0;
    while (i < len && line[i] != '"') i++;
    if (i >= len) return NULL;
    i++;
    size_t start = i;
    while (i < len && line[i] != '"') i++;
    if (i >= len || i == start) return NULL;
    *vlen = i - start;
    return line + start;
}

/* CP932/CP1251 reading of one caption value; false when neither
 * reading looks like real text. */
static bool ons_decode_caption(const unsigned char *raw, size_t len,
                               char *out, size_t outlen)
{
    static bool table_ready = false;
    if (!table_ready) {
        initSJIS2UTF16();
        table_ready = true;
    }
    if (len == 0 || len > ONS_TITLE_MAX_UNITS * 3) return false;

    std::vector<unsigned short> jp;
    std::vector<unsigned short> ru;
    int jp_invalid = ons_decode_units(raw, len, Encoding::CODE_CP932, &jp);
    ons_decode_units(raw, len, Encoding::CODE_CP1251, &ru);
    int jp_score = ons_score_units(jp) - 2 * jp_invalid;
    int ru_score = ons_score_units(ru);
    const std::vector<unsigned short> &best =
        jp_score > ru_score ? jp : ru;
    if (best.size() < 2 || best.size() > ONS_TITLE_MAX_UNITS) return false;

    int good = 0;
    for (size_t i = 0; i < best.size(); i++) {
        if (ons_title_char_good(best[i])) good++;
    }
    if (good < 2) return false;

    ons_utf16_to_utf8(best, out, outlen);
    return true;
}

bool ONScripterProbeTitle(const char *dir, char *out, size_t outlen)
{
    out[0] = 0;
    if (!dir || !out || outlen < 32) return false;

    for (unsigned fi = 0;
         fi < sizeof(SCRIPT_FILES) / sizeof(SCRIPT_FILES[0]); fi++) {
        char path[1024];
        if (dir[0])
            snprintf(path, sizeof(path), "%s/%s", dir, SCRIPT_FILES[fi]);
        else
            snprintf(path, sizeof(path), "%s", SCRIPT_FILES[fi]);

        FILE *fp = fopen(path, "rb");
        if (!fp) continue;
        std::vector<unsigned char> buf(ONS_TITLE_BUF_CAP);
        size_t len = fread(buf.data(), 1, buf.size(), fp);
        fclose(fp);
        if (len < 8) continue;

        int mode = SCRIPT_MODES[fi];
        if (mode == 1) {
            for (size_t i = 0; i < len; i++) buf[i] ^= 0x84;
        }
        else if (mode == 2) {
            static const unsigned char magic[5] =
                {0x79, 0x57, 0x0d, 0x80, 0x04};
            for (size_t i = 0; i < len; i++) buf[i] ^= magic[i % 5];
        }

        bool define_ended = false;
        bool have_define_caption = false;
        bool have_any_caption = false;
        bool have_versionstr = false;
        char define_caption[256];
        char any_caption[256];
        char versionstr[256];

        const unsigned char *line = buf.data();
        size_t remaining = len;
        while (remaining > 0) {
            const unsigned char *nl =
                (const unsigned char *)memchr(line, '\n', remaining);
            size_t llen = nl ? (size_t)(nl - line) : remaining;
            const unsigned char *l = line;
            while (llen > 0 && (l[0] == ' ' || l[0] == '\t')) {
                l++;
                llen--;
            }
            if (llen > 0 && l[llen - 1] == '\r') llen--;

            if (llen == 4 && !memcmp(l, "game", 4)) {
                define_ended = true;
                if (have_define_caption) break;
            }
            else if (llen > 7 && !memcmp(l, "caption", 7) &&
                     (l[7] == ' ' || l[7] == '\t' || l[7] == '"')) {
                /* Higurashi writes caption"title" without a space; the
                 * original engine accepts that, so must the probe. */
                size_t vlen;
                const unsigned char *v =
                    ons_quoted_value(l + 7, llen - 7, &vlen);
                if (v) {
                    if (!have_any_caption &&
                        ons_decode_caption(v, vlen, any_caption,
                                           sizeof(any_caption))) {
                        have_any_caption = true;
                    }
                    if (!define_ended && !have_define_caption &&
                        ons_decode_caption(v, vlen, define_caption,
                                           sizeof(define_caption))) {
                        have_define_caption = true;
                    }
                    /* A define caption alone no longer stops the scan:
                     * the versionstr of the same define block may hold
                     * the original's own title (see the selection below).
                     * Only a post-define caption still ends it. */
                    if (define_ended && have_any_caption) break;
                }
            }
            else if (!have_versionstr && llen > 10 &&
                     !memcmp(l, "versionstr", 10) &&
                     (l[10] == ' ' || l[10] == '\t' || l[10] == '"')) {
                size_t vlen;
                const unsigned char *v =
                    ons_quoted_value(l + 10, llen - 10, &vlen);
                if (v && vlen > 0 && vlen < sizeof(versionstr)) {
                    memcpy(versionstr, v, vlen);
                    versionstr[vlen] = 0;
                    have_versionstr = true;
                }
            }

            if (!nl) break;
            remaining -= llen + (size_t)(l - line) + 1;
            line = nl + 1;
        }

        /* The caption is the tile name unless the translators trashed it.
         * When the trimming had to touch the caption AND the same define
         * block carries a versionstr, that versionstr is the original's
         * own title+version line, so its equally trimmed value is the
         * pre-patch name and wins - unless it still carries junk
         * itself. Umineko's Russian releases are the case in point:
         * caption "Umineko Chiru Russian v4.0 (ep5-ep8) by Golden
         * Abyss" over versionstr "Umineko no Naku Koro ni Chiru,
         * ver1.001". */
        const char *via = NULL;
        char caption[256];
        char raw_caption[256];
        const char *caption_via = NULL;
        if (have_define_caption) {
            snprintf(caption, sizeof(caption), "%s", define_caption);
            caption_via = "define caption";
        }
        else if (have_any_caption) {
            snprintf(caption, sizeof(caption), "%s", any_caption);
            caption_via = "caption";
        }
        if (caption_via) {
            snprintf(raw_caption, sizeof(raw_caption), "%s", caption);
            ons_trim(raw_caption);
            ons_cut_localization(caption);
        }

        char verstr[256];
        bool have_verstr = false;
        if (have_versionstr) {
            /* versionstr is stored raw - decode it the same way caption
             * values are decoded. Passing the raw bytes on is fatal:
             * NewStringUTF aborts the process on non-UTF-8 input. */
            if (ons_decode_caption((const unsigned char *)versionstr,
                                   strlen(versionstr), verstr,
                                   sizeof(verstr))) {
                ons_normalize_ideographic_space(verstr);
            }
            else {
                ons_ascii_sanitize(versionstr, verstr, sizeof(verstr));
            }
            ons_cut_version_tail(verstr);
            ons_cut_localization(verstr);
            ons_trim(verstr);
            have_verstr = verstr[0] != 0;
        }

        if (caption_via) {
            bool caption_patched = strcmp(caption, raw_caption) != 0;
            if (caption_patched && have_verstr && strlen(verstr) >= 2 &&
                !ons_contains_junk_token(verstr)) {
                snprintf(out, outlen, "%s", verstr);
                via = "versionstr over patched caption";
            }
            else {
                snprintf(out, outlen, "%s", caption);
                via = caption_via;
            }
        }
        else if (have_verstr) {
            snprintf(out, outlen, "%s", verstr);
            via = "versionstr";
        }

        if (via) {
            ons_trim(out);
            if (strlen(out) >= 2 && strlen(out) <= outlen - 1) {
                __android_log_print(ANDROID_LOG_INFO, "ONS",
                                    "title probe (%s): \"%s\"", via, out);
                return true;
            }
            out[0] = 0;
        }
    }
    return false;
}

/* ------------------------------------------------------------------
 * JNI bridge for GameLibrary.java
 * ------------------------------------------------------------------ */

#ifdef __ANDROID__
#include <jni.h>

extern "C" JNIEXPORT jstring JNICALL
Java_su_viende_ikuradroid_GameLibrary_probeNscrTitleNative(JNIEnv *env,
                                                           jclass,
                                                           jstring jdir)
{
    char out[256];
    out[0] = 0;
    if (!jdir) return env->NewStringUTF("");

    const char *dir = env->GetStringUTFChars(jdir, NULL);
    if (!dir) return env->NewStringUTF("");

    ONScripterProbeTitle(dir, out, sizeof(out));
    env->ReleaseStringUTFChars(jdir, dir);

    /* Final safety net: make every byte valid Modified UTF-8 before it
     * reaches NewStringUTF. A bad sequence aborts the whole runtime
     * (JNI DETECTED ERROR -> SIGABRT), not just this call, so the
     * library scan must never trust probe output blindly. */
    {
        size_t n = strlen(out), i = 0, w = 0;
        while (i < n) {
            size_t adv = 0;
            int cp = ons_utf8_cp(out + i, n - i, &adv);
            unsigned char c0 = (unsigned char)out[i];
            bool ok = cp >= 0x20 && cp != 0x7f &&
                      !(cp >= 0xd800 && cp <= 0xdfff) && adv <= 3;
            if (ok && adv == 2 && c0 < 0xc2) ok = false; /* overlong */
            if (!ok) {
                out[w++] = '?';
                i++;
                continue;
            }
            if (i != w) memmove(out + w, out + i, adv);
            w += adv;
            i += adv;
        }
        out[w] = 0;
    }

    return env->NewStringUTF(out);
}
#endif
