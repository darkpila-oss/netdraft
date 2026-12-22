// SPDX-License-Identifier: GPL-3.0-or-later
// NetDraft: ucnv_open / ucnv_getNextUChar / ucnv_close for the code pages libvisio
// asks for ("windows-1252", "windows-932", ..., "UTF-16LE"), one character at a time.
#pragma once
#include "unicode/utypes.h"

#include <cstdlib>
#include <cstdio>
#include <cstring>
#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN // keeps propidl.h's PIDSI_* macros out of libvisio
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <iconv.h>
#endif

struct UConverter {
    int codePage = 0;          // 1252, 932, ...; 1200 = UTF-16LE
#ifndef _WIN32
    iconv_t cd = (iconv_t)-1;
#endif
};

inline UConverter *ucnv_open(const char *name, UErrorCode *status)
{
    int cp = 0;
    if (std::strncmp(name, "windows-", 8) == 0)
        cp = std::atoi(name + 8);
    else if (std::strcmp(name, "UTF-16LE") == 0)
        cp = 1200;
    if (cp <= 0) {
        *status = U_ILLEGAL_ARGUMENT_ERROR;
        return nullptr;
    }
    UConverter *c = new UConverter;
    c->codePage = cp;
#ifndef _WIN32
    if (cp != 1200) {
        char from[16];
        std::snprintf(from, sizeof from, "CP%d", cp);
        c->cd = iconv_open("UTF-32LE", from);
        if (c->cd == (iconv_t)-1) {
            delete c;
            *status = U_FILE_ACCESS_ERROR;
            return nullptr;
        }
    }
#endif
    return c;
}

inline void ucnv_close(UConverter *c)
{
    if (!c)
        return;
#ifndef _WIN32
    if (c->cd != (iconv_t)-1)
        iconv_close(c->cd);
#endif
    delete c;
}

// Bytes of the next character: two for a lead byte of a double-byte code page.
inline int ucnvCharLength(int cp, unsigned char b)
{
    switch (cp) {
    case 932: return ((b >= 0x81 && b <= 0x9f) || (b >= 0xe0 && b <= 0xfc)) ? 2 : 1;
    case 936: case 949: case 950: return (b >= 0x81 && b <= 0xfe) ? 2 : 1;
    default: return 1;
    }
}

inline UChar32 ucnv_getNextUChar(UConverter *c, const char **source, const char *limit, UErrorCode *status)
{
    const unsigned char *s = reinterpret_cast<const unsigned char *>(*source);
    const long left = long(limit - *source);
    if (left <= 0) {
        *status = U_INDEX_OUTOFBOUNDS_ERROR;
        return 0xffff;
    }
    *status = U_ZERO_ERROR;
    if (c->codePage == 1200) {   // UTF-16LE, with surrogate pairs
        if (left < 2) {
            *source = reinterpret_cast<const char *>(limit);
            *status = U_TRUNCATED_CHAR_FOUND;
            return 0xffff;
        }
        UChar32 u = s[0] | (s[1] << 8);
        *source += 2;
        if (u >= 0xd800 && u <= 0xdbff && left >= 4) {
            const UChar32 lo = s[2] | (s[3] << 8);
            if (lo >= 0xdc00 && lo <= 0xdfff) {
                *source += 2;
                return 0x10000 + ((u - 0xd800) << 10) + (lo - 0xdc00);
            }
        }
        return u;
    }
    int n = ucnvCharLength(c->codePage, s[0]);
    if (n > left)
        n = int(left);
    if (s[0] < 0x80) {           // ASCII is the same in every code page used here
        *source += 1;
        return s[0];
    }
    *source += n;
#ifdef _WIN32
    wchar_t w[2] = {0, 0};
    const int got = MultiByteToWideChar(UINT(c->codePage), MB_ERR_INVALID_CHARS, reinterpret_cast<const char *>(s), n, w, 2);
    if (got <= 0) {
        *status = U_INVALID_CHAR_FOUND;
        return 0xfffd;
    }
    if (got == 2 && w[0] >= 0xd800 && w[0] <= 0xdbff)
        return 0x10000 + ((UChar32(w[0]) - 0xd800) << 10) + (UChar32(w[1]) - 0xdc00);
    return UChar32(w[0]);
#else
    char in[2] = {char(s[0]), n > 1 ? char(s[1]) : '\0'};
    char *inp = in;
    size_t inLeft = size_t(n);
    unsigned char out[8];
    char *outp = reinterpret_cast<char *>(out);
    size_t outLeft = sizeof out;
    iconv(c->cd, nullptr, nullptr, nullptr, nullptr);
    if (iconv(c->cd, &inp, &inLeft, &outp, &outLeft) == (size_t)-1 || outLeft > sizeof out - 4) {
        *status = U_INVALID_CHAR_FOUND;
        return 0xfffd;
    }
    return UChar32(out[0] | (out[1] << 8) | (out[2] << 16) | (uint32_t(out[3]) << 24));
#endif
}
