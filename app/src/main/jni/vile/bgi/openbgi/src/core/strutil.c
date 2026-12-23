/*
 * This file is part of OpenBGI (https://openbgi.net).
 * SPDX-License-Identifier: GPL-2.0-only
 *
 * strutil.c - Shift-JIS string helpers, the string primitives of the
 *             "6x" instructions and the script text encoding
 *             (src/include/bgi/strutil.h)
 *
 * The Sjis* functions work on Shift-JIS bytes only.  The Text* functions
 * are the engine's character decoder of 1.653 on, which follows
 * o->enc.textUtf8 ("81 00"): the rest of the engine goes through them so
 * that one switch moves everything between the two encodings.
 */
#include "bgi/strutil.h"
#include "bgi/host.h"
#include "bgi/sjis.h"
#include "bgi/core.h"

// the encoding as the kinsoku table knows it (0 SJIS, 1 UTF-8, 2 CP1251)
static int EncMode(const OpenBGI_t* o)
{
	return o->enc.textUtf8 ? 1 : o->enc.textCp1251 || o->enc.textSakura ? 2 : 0;
}

// 1 for the first byte of a double-byte Shift-JIS character (0x80 .. 0x9F, 0xE0 .. 0xFF)
int SjisIsLead(uint8_t c)
{
	if(c < 0x80)
		return 0;
	if(c < 0xa0)
		return 1;
	return c >= 0xe0;
}

// the character at s as lead << 8 | trail (or the single byte); 1 when it is double byte
int SjisGetChar(uint32_t* out, const char* s)
{
	uint32_t c = (uint8_t)s[0];
	int dbcs = SjisIsLead((uint8_t)c);
	if(dbcs)
		c = (c << 8) + (uint8_t)s[1];
	*out = c;
	return dbcs;
}

// the line-head prohibition set (kinsoku): the characters a line must not start with
static const char kKinsoku[] =
	",.\xa4\xa1:;?!\xde\xdf\xa5"                                       // , . ､ ｡ : ; ? ! ﾞ ﾟ ･ (ASCII and half-width punctuation, sound marks, middle dot)
	"\x81\x41\x81\x42\x81\x43\x81\x44\x81\x46\x81\x47\x81\x48\x81\x49" // 、。，．：；？！ (full-width comma, full stop, comma, period, colon, semicolon, ?, !)
	"\x81\x4a\x81\x4b\x81\x5d"                                         // ゛ ゜ ‐ (voiced and semi-voiced sound marks, hyphen)
	"]})"
	"\x81\x6a\x81\x6c\x81\x6e\x81\x70\x81\x72\x81\x74\x81\x76\x81\x78\x81\x7a" // ）〕］｝〉》」』】 (full-width closing brackets)
	"\x81\x66\x81\x68";                                                        // ’ ” (closing single and double quotation marks)

// 1 when `ch` (a TextGetChar code) is in the kinsoku set
int IsKinsokuChar(OpenBGI_t* o, uint32_t ch)
{
	int i;
	if(o->enc.kinsokuMode != EncMode(o))
	{
		const char* p = kKinsoku;
		o->enc.kinsokuCount = 0;
		while(*p && o->enc.kinsokuCount < (int)BGI_COUNTOF(o->enc.kinsokuCodes))
			o->enc.kinsokuCodes[o->enc.kinsokuCount++] = TextTableChar(o, &p);
		o->enc.kinsokuMode = EncMode(o);
	}
	for(i = 0; i < o->enc.kinsokuCount; i++)
		if(o->enc.kinsokuCodes[i] == ch)
			return 1;
	return 0;
}

// "6D": ASCII upper case to lower case in place; multi-byte characters (either encoding) are skipped whole
void SjisStrLwr(OpenBGI_t* o, char* s)
{
	while(*s)
	{
		int len = TextCharLen(o, s);
		if(len == 1 && *s >= 'A' && *s <= 'Z')
			*s = (char)(*s + 0x20);
		s += len;
	}
}

/*
 * Find `pat` in `s`, comparing characters of the current encoding (one
 * or two bytes in Shift-JIS) one at a time.  Returns the byte offset of
 * the match or -1.
 *
 * The scan is the original's naive one: after a mismatch the pattern index
 * is reset to 0 but the current character is *not* re-examined as a
 * possible start of a new match, so "aab" is not found in "aaab" at offset
 * 1 when the first 'a' already started a partial match.  Scripts rely on the
 * engine's behaviour, so it is reproduced as is.
 */
int StrFindSjis(OpenBGI_t* o, const char* s, const char* pat)
{
	size_t plen = strlen(pat);
	uint32_t* pc = (uint32_t*)BGI_Alloc(plen * 4 + 4);
	int pcount = 0, pi = 0, off = 0, start = -1;
	const char* p;

	for(p = pat; *p;)
	{
		p += TextGetChar(o, &pc[pcount++], p);
	}
	p = s;
	while(*p)
	{
		uint32_t c;
		int len = TextGetChar(o, &c, p);
		if(c == pc[pi])
		{
			if(pi == 0)
				start = off;
			pi++;
			if(pi >= pcount)
				break; // complete match, p stays on its last char
		}
		else
		{
			pi = 0;
		}
		p += len;
		off += len;
	}
	BGI_Free(pc);
	return *p ? start : -1; // the loop ran off the end: no match
}

/* "67": copy src to dst replacing every occurrence of `from` by `to`
 * (found with StrFindSjis, so its quirk applies); returns the number of
 * replacements. */
int StrReplace(OpenBGI_t* o, char* dst, const char* src, const char* from, const char* to)
{
	size_t nf = strlen(from), nt = strlen(to);
	int count = 0;
	int off = StrFindSjis(o, src, from);
	while(off >= 0)
	{
		if(off > 0)
		{
			memcpy(dst, src, (size_t)off);
			dst += off;
			src += off;
		}
		strcpy(dst, to);
		dst += nt;
		src += nf;
		count++;
		off = StrFindSjis(o, src, from);
	}
	strcpy(dst, src);
	return count;
}

/* the C runtime's _splitpath as the original uses it ("80 2B" of 1.69/472
 * on): drive = "x:" when the path has one, dir = everything up to the last
 * separator ('\' or '/'), fname = the base name without its last
 * extension, ext = that extension with the dot.  Shift-JIS lead bytes
 * protect their trail byte.  Any destination may be NULL; each is written
 * at most 255 characters. */
void SplitPath(const char* path, char* drive, char* dir, char* fname, char* ext)
{
	const char* p = path;
	const char* lastSep = NULL;
	const char* lastDot = NULL;
	const char* end;
	size_t n;
	if(p[0] && p[1] == ':')
	{
		if(drive)
		{
			drive[0] = p[0];
			drive[1] = ':';
			drive[2] = 0;
		}
		p += 2;
	}
	else if(drive)
		drive[0] = 0;
	for(end = p; *end; end++)
	{
		if(SjisIsLead((uint8_t)*end) && end[1])
		{
			end++;
			continue;
		}
		if(*end == '\\' || *end == '/')
			lastSep = end + 1;
		else if(*end == '.')
			lastDot = end;
	}
	if(dir)
	{
		n = lastSep ? (size_t)(lastSep - p) : 0;
		if(n > 255)
			n = 255;
		memcpy(dir, p, n);
		dir[n] = 0;
	}
	if(lastSep)
		p = lastSep;
	if(lastDot && lastDot < p) // a dot in the directory part is not an extension
		lastDot = NULL;
	if(fname)
	{
		n = (size_t)((lastDot ? lastDot : end) - p);
		if(n > 255)
			n = 255;
		memcpy(fname, p, n);
		fname[n] = 0;
	}
	if(ext)
	{
		n = lastDot ? (size_t)(end - lastDot) : 0;
		if(n > 255)
			n = 255;
		memcpy(ext, lastDot ? lastDot : end, n);
		ext[n] = 0;
	}
}

// ---- the text encoding -------------------------------------------------------------

/* CP1251's bytes 0x80 .. 0xFF as Unicode code points (0x98 is undefined in
 * the code page and keeps its number).  The Russian translation patches
 * write their scripts in these bytes and hand them to GDI with a charset
 * 204 font, which is this very table. */
static const uint16_t kCp1251[128] = {
	0x0402, 0x0403, 0x201A, 0x0453, 0x201E, 0x2026, 0x2020, 0x2021, 0x20AC, 0x2030, 0x0409, 0x2039, 0x040A, 0x040C, 0x040B, 0x040F,
	0x0452, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2013, 0x2014, 0x0098, 0x2122, 0x0459, 0x203A, 0x045A, 0x045C, 0x045B, 0x045F,
	0x00A0, 0x040E, 0x045E, 0x0408, 0x00A4, 0x0490, 0x00A6, 0x00A7, 0x0401, 0x00A9, 0x0404, 0x00AB, 0x00AC, 0x00AD, 0x00AE, 0x0407,
	0x00B0, 0x00B1, 0x0406, 0x0456, 0x0491, 0x00B5, 0x00B6, 0x00B7, 0x0451, 0x2116, 0x0454, 0x00BB, 0x0458, 0x0405, 0x0455, 0x0457,
	0x0410, 0x0411, 0x0412, 0x0413, 0x0414, 0x0415, 0x0416, 0x0417, 0x0418, 0x0419, 0x041A, 0x041B, 0x041C, 0x041D, 0x041E, 0x041F,
	0x0420, 0x0421, 0x0422, 0x0423, 0x0424, 0x0425, 0x0426, 0x0427, 0x0428, 0x0429, 0x042A, 0x042B, 0x042C, 0x042D, 0x042E, 0x042F,
	0x0430, 0x0431, 0x0432, 0x0433, 0x0434, 0x0435, 0x0436, 0x0437, 0x0438, 0x0439, 0x043A, 0x043B, 0x043C, 0x043D, 0x043E, 0x043F,
	0x0440, 0x0441, 0x0442, 0x0443, 0x0444, 0x0445, 0x0446, 0x0447, 0x0448, 0x0449, 0x044A, 0x044B, 0x044C, 0x044D, 0x044E, 0x044F,
};

// "81 00": select the script text's encoding (the host follows: the texts and the paths it is handed)
void Text_SetEncoding(OpenBGI_t* o, int mode)
{
	o->enc.textCp1251 = mode == TEXT_CP1251;
	o->enc.textSakura = mode == TEXT_SAKURA;
	o->enc.textUtf8 = mode == TEXT_UTF8;
	Host_TextEncoding(o, o->enc.textUtf8);
}

/* The "Sakura no Uta" RU repack's storage codec: a
 * byte-addressed shift-codec.  The storage byte is the CP1251 cell of its
 * letter minus 0x7F, so the letters live on the ASCII run itself - а..щ on
 * 'a'..'z', А..Я on 'A'..'Z', and the six that do not fit (ю ь э я ё ы on
 * $ & { } ` |) on custom cells - with the sentence signs and the odd
 * capitals on high cells ('.'=0xA5 ','=0xD1 '«'=0xDE '»'=0xA8 '“'=0xAF
 * '„'=0xC7 '—'=0xC9 '-'=0xC9 'Я'=0xD3 'Э'=0xD7 and the like).  The repack's
 * yasu.ttf is built to match: the glyph at each of those code points IS the
 * letter's outline (its Cyrillic block is a one-position-shifted decoy that
 * must not be asked - asking U+0440 drew 'п', the phone screenshots'
 * "Я пповто втоял").  The Windows build feeds the raw byte to GDI's
 * TextOutA and the font resolves it; here the byte's own code point does
 * the same through FreeType, so the render path and the game's own string
 * logic (compares, line breaks) share one space. */
static uint32_t SakuraChar(uint8_t b)
{
	switch(b)
	{
		case 0x24: return 0x044E; // ю
		case 0x26: return 0x044C; // ь
		case 0x60: return 0x0451; // ё
		case 0x7B: return 0x044D; // э
		case 0x7C: return 0x044B; // ы
		case 0x7D: return 0x044F; // я
		default:
			/* every other byte of the codec keeps its own cell: the letters
			 * on the ASCII run ('a'..'z' holds а..щ, 'A'..'Z' А..Я), the signs
			 * and the odd capitals on the high cells, the space and the digits
			 * in place - the font's own glyph at that code point is the one
			 * the Windows build drew, so the byte goes to FreeType unchanged.
			 * The 0x80..0x9F run (a SJIS lead range the scripts use only in
			 * asset names) goes to the Private Use Area so it can never
			 * shadow a codec cell in the inverse mapping */
			if(b >= 0x80 && b < 0xA0)
				return 0xE000u + b;
			return b; // the byte's own code point: the font carries its glyph
	}
}

// one UTF-8 sequence, trusting its continuation bytes; the byte count
static int Utf8Decode(uint32_t* out, const char* s)
{
	uint32_t b = (uint8_t)s[0], cp;
	int n = 1;
	if(b < 0x80)
	{
		*out = b;
		return 1;
	}
	cp = 0;
	while(b & (0x80u >> n)) // one continuation byte per leading 1 bit after the first
	{
		cp = (cp << 6) | ((uint8_t)s[n] & 0x3f);
		n++;
	}
	// the payload bits of the lead byte: 7 - n of them
	cp |= (b & (0xffu >> (n + 1))) << (6 * (n - 1));
	*out = cp;
	return n;
}

/* The character at s decoded as `mode` says: TEXT_RAW takes one byte as
 * it is, TEXT_UTF8 one sequence (a surrogate pair written as two
 * sequences is joined), TEXT_CP1251 one byte above ASCII as its Unicode
 * name, TEXT_SJIS one or two bytes.  *out receives the
 * code, *wide (when given) whether it occupies a full-width cell (as
 * TextIsWide); the byte length is returned. */
int TextGetCharMode(uint32_t* out, int* wide, const char* s, uint32_t mode)
{
	uint32_t c;
	int len;
	if(mode == TEXT_RAW)
	{
		*out = (uint8_t)s[0];
		if(wide)
			*wide = 0;
		return 1;
	}
	if(mode == TEXT_CP1251)
	{
		uint8_t b = (uint8_t)s[0];
		*out = b < 0x80 ? b : kCp1251[b - 0x80];
		if(wide)
			*wide = b >= 0x80;
		return 1;
	}
	if(mode == TEXT_SAKURA)
	{
		/* the repack's storage byte as its Unicode character, always a NARROW
		 * cell: the codec's own layout runs the text in the half-width
		 * grid, whatever the byte - the CP1251 mode's wide flag was the wide
		 * gaps after the commas and full stops on the device */
		*out = SakuraChar((uint8_t)s[0]);
		if(wide)
			*wide = 0;
		return 1;
	}
	if(mode == TEXT_UTF8)
	{
		len = Utf8Decode(&c, s);
		if(c - 0xd800u < 0x400u)
		{
			// a surrogate pair written as two sequences (the original's
			// encoder never produces one, but its decoder accepts it)
			uint32_t lo;
			int n = Utf8Decode(&lo, s + len);
			if(lo - 0xdc00u < 0x400u)
			{
				c = (((c - 0xd800u) << 10) | (lo - 0xdc00u)) + 0x10000u;
				len += n;
			}
		}
		*out = c;
		if(wide)
			*wide = c >= 0x80 && !(c >= 0xff61 && c < 0xffa0);
		return len;
	}
	len = SjisGetChar(&c, s) ? 2 : 1;
	*out = c;
	if(wide)
		*wide = len == 2;
	return len;
}

// the character at s in the current encoding: its code and byte length
int TextGetChar(OpenBGI_t* o, uint32_t* out, const char* s)
{
	return TextGetCharMode(out, NULL, s,
		o->enc.textUtf8 ? TEXT_UTF8 : o->enc.textCp1251 ? TEXT_CP1251
		: o->enc.textSakura ? TEXT_SAKURA : TEXT_SJIS);
}

// the byte length of the character at s in the current encoding
int TextCharLen(OpenBGI_t* o, const char* s)
{
	uint32_t c;
	return TextGetChar(o, &c, s);
}

// does a character (code and byte length from TextGetChar) occupy a full-width cell
int TextIsWide(OpenBGI_t* o, uint32_t code, int len)
{
	if(o->enc.textUtf8)
		return code >= 0x80 && !(code >= 0xff61 && code < 0xffa0);
	if(o->enc.textCp1251)
		return code >= 0x80;
	if(o->enc.textSakura)
		return 0; // the repack's codec runs the whole text in the half-width grid
	return len == 2;
}

/* the bytes of `code` in the current encoding, without a terminator: one
 * byte or lead + trail in Shift-JIS, one byte of CP1251 ('?' when the code
 * page has no name for the code), 1 .. 4 bytes of UTF-8; the count */
int TextPutChar(OpenBGI_t* o, char* dst, uint32_t code)
{
	if(o->enc.textSakura)
	{
		/* the storage byte of a code of the repack's codec: the
		 * inverse of SakuraChar, so a byte the engine read comes back as
		 * the byte it was - the history and the saved names keep the
		 * scripts' own storage space (a plain CP1251 byte would fail the
		 * game's own string compares).  The scan runs downward so a codec
		 * cell wins over the plain byte it shadows: '.' (0x2E) would
		 * round-trip to the codec's own 0xA5 full stop, not to the bare
		 * ASCII period the game's scripts never store */
		int i;
		for(i = 0xFF; i >= 0x20; i--)
			if(SakuraChar((uint8_t)i) == code)
			{
				dst[0] = (char)i;
				return 1;
			}
		dst[0] = code < 0x80 ? (char)code : '?';
		return 1;
	}
	if(o->enc.textCp1251)
	{
		int i;
		if(code < 0x80)
		{
			dst[0] = (char)code;
			return 1;
		}
		for(i = 0; i < 128; i++)
			if(kCp1251[i] == code)
			{
				dst[0] = (char)(0x80 + i);
				return 1;
			}
		dst[0] = '?';
		return 1;
	}
	if(!o->enc.textUtf8)
	{
		if(code > 0xff)
		{
			dst[0] = (char)(code >> 8);
			dst[1] = (char)code;
			return 2;
		}
		dst[0] = (char)code;
		return 1;
	}
	if(code < 0x80)
	{
		dst[0] = (char)code;
		return 1;
	}
	if(code < 0x800)
	{
		dst[0] = (char)(0xc0 | (code >> 6));
		dst[1] = (char)(0x80 | (code & 0x3f));
		return 2;
	}
	if(code < 0x10000)
	{
		dst[0] = (char)(0xe0 | (code >> 12));
		dst[1] = (char)(0x80 | ((code >> 6) & 0x3f));
		dst[2] = (char)(0x80 | (code & 0x3f));
		return 3;
	}
	dst[0] = (char)(0xf0 | (code >> 18));
	dst[1] = (char)(0x80 | ((code >> 12) & 0x3f));
	dst[2] = (char)(0x80 | ((code >> 6) & 0x3f));
	dst[3] = (char)(0x80 | (code & 0x3f));
	return 4;
}

/* the next character of a Shift-JIS literal (the punctuation tables of
 * the text code) as a code of the current code space: in UTF-8 and CP1251
 * mode a double-byte character is converted to its code point and a
 * half-width katakana byte to U+FF61 ..; *p advances past the character */
uint32_t TextTableChar(OpenBGI_t* o, const char** p)
{
	uint32_t c;
	int dbcs = SjisGetChar(&c, *p);
	*p += dbcs ? 2 : 1;
	if(o->enc.textUtf8 || o->enc.textCp1251 || o->enc.textSakura)
	{
		if(dbcs)
			c = Sjis_CodePoint((uint16_t)c);
		else if(c >= 0xa1 && c <= 0xdf)
			c = 0xff61 + (c - 0xa1); // half-width katakana
	}
	return c;
}

// 1 when `code` (a TextGetChar code) is one of the characters of the Shift-JIS literal `sjisSet`
int TextCodeInSet(OpenBGI_t* o, uint32_t code, const char* sjisSet)
{
	while(*sjisSet)
		if(TextTableChar(o, &sjisSet) == code)
			return 1;
	return 0;
}

/* Which decoder a string wants, judged from its bytes: TEXT_UTF8 when
 * every byte above 0x7F starts a well-formed UTF-8 sequence (decided as
 * soon as six such sequences have been seen), TEXT_SJIS at the first byte
 * that does not, TEXT_RAW when there is no byte above 0x7F at all.
 * Control bytes count as plain ASCII. */
uint32_t TextSniff(const char* s)
{
	int multi = 0;
	const uint8_t* p = (const uint8_t*)s;
	while(*p)
	{
		uint8_t b = *p;
		if(b < 0x80)
		{
			p++;
			continue;
		}
		if(b < 0xc2)
			return TEXT_SJIS; // a stray continuation byte or an overlong lead
		{
			int n = 1, i;
			while(b & (0x80u >> n))
				n++;
			if(n < 2)
				return TEXT_SJIS;
			for(i = 1; i < n; i++)
				if((p[i] & 0xc0) != 0x80)
					return TEXT_SJIS; // (a NUL inside the sequence ends here too)
			p += n;
			if(++multi >= 6)
				return TEXT_UTF8;
		}
	}
	return multi ? TEXT_UTF8 : TEXT_RAW;
}
