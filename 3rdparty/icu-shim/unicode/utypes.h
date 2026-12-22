// SPDX-License-Identifier: GPL-3.0-or-later
// NetDraft: the few ICU declarations libvisio uses, without ICU itself.
// Text in old Visio files is converted with the system (iconv, or Windows' own
// code page functions). See ucnv.h.
#pragma once
#include <cstdint>

typedef int32_t UChar32;
typedef char16_t UChar;   // also named by libxml2 headers built with ICU
typedef enum UErrorCode { U_ZERO_ERROR = 0, U_ILLEGAL_ARGUMENT_ERROR = 1, U_INVALID_CHAR_FOUND = 10,
                          U_TRUNCATED_CHAR_FOUND = 11, U_INDEX_OUTOFBOUNDS_ERROR = 8,
                          U_FILE_ACCESS_ERROR = 4 } UErrorCode;
#define U_SUCCESS(x) ((x) <= U_ZERO_ERROR)
#define U_FAILURE(x) ((x) > U_ZERO_ERROR)
#define U_IS_UNICODE_NONCHAR(c) \
    ((c) >= 0xfdd0 && ((uint32_t)(c) <= 0xfdef || ((c) & 0xfffe) == 0xfffe) && (uint32_t)(c) <= 0x10ffff)
#define U_IS_UNICODE_CHAR(c) \
    ((uint32_t)(c) < 0xd800 || (0xdfff < (c) && (c) <= 0x10ffff && !U_IS_UNICODE_NONCHAR(c)))
#include "unicode/utf8.h"   // ICU's utypes.h brings the UTF-8 macros too
