//-------------------------------------------------------------------------------------------------
// File:         q9keymap.h
//
// Description:  Loadable keyboard layout. A layout maps HID keyboard usages to characters in
//               three layers (plain, Shift, AltGr). setkey sends it to the primary console
//               with Q$SetStt code Q9A_SS_KEYMAP; keyboard drivers translate with it.
// Owner:        cla / afoe
// Version:      0.20
//
// This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
//
// Edition History
//---------+-----+--------------------------------------------------------------------------+------
// Date    | Ver.| Description                                                              | By
//---------+-----+--------------------------------------------------------------------------+------
// 26-12-29| 0.10| Initial version                                                          | cla
// 26-12-30| 0.20| Latin-1 letters and the euro sign, sent as UTF-8                         | cla
//---------+-----+--------------------------------------------------------------------------+------
#ifndef Q9_KEYMAP_H
#define Q9_KEYMAP_H
#include <stdint.h>
#include <stddef.h>

#define Q9_KEYMAP_VERSION   1U          // format version in q9_keymap.version
#define Q9_KEYMAP_KEYS      104U        // HID keyboard usages 0..103 have table entries
#define Q9_KEYMAP_NAME      8U          // layout name, NUL padded, e.g. "de"
#define Q9_KEYMAP_ALTGR     0x01U       // flag: right Alt selects the AltGr layer

// HID boot keyboard modifier bits (first byte of the report)
#define Q9_HID_LEFT_CTRL    0x01U
#define Q9_HID_LEFT_SHIFT   0x02U
#define Q9_HID_LEFT_ALT     0x04U
#define Q9_HID_RIGHT_CTRL   0x10U
#define Q9_HID_RIGHT_SHIFT  0x20U
#define Q9_HID_RIGHT_ALT    0x40U

// HID usages of the keys a layout may assign
#define Q9_HID_A            4U          // first letter key
#define Q9_HID_0            39U         // last key of the digit row
#define Q9_HID_MINUS        45U         // first punctuation key after Space
#define Q9_HID_SLASH        56U         // last punctuation key before Caps Lock
#define Q9_HID_ISO_BACKSLASH 100U       // extra key next to the left Shift on ISO keyboards

// Character values: below 0x80 ASCII, from 0xA0 Latin-1 (ISO 8859-1). Keyboard drivers send every
// character as UTF-8. The euro sign has no Latin-1 code and takes the one of Windows-1252.
#define Q9_KEYMAP_LATIN     0xA0U       // first Latin-1 character
#define Q9_KEYMAP_EURO      0x80U       // U+20AC

//-------------------------------------------------------------------------------------------------
// Layout record. The file in /dd/SYS/KEYMAPS and the Q$SetStt buffer use the same bytes, so
// all members are bytes and the layout has no byte order. A zero entry means "no character".
//-------------------------------------------------------------------------------------------------
struct q9_keymap {
    uint8_t magic[4];                   // "Q9KM"
    uint8_t version;                    // Q9_KEYMAP_VERSION
    uint8_t flags;                      // Q9_KEYMAP_ALTGR
    uint8_t pad0[2];
    char name[Q9_KEYMAP_NAME];          // lower-case name, NUL padded
    uint8_t plain[Q9_KEYMAP_KEYS];      // character without modifiers
    uint8_t shift[Q9_KEYMAP_KEYS];      // character with Shift
    uint8_t altgr[Q9_KEYMAP_KEYS];      // character with AltGr
    uint8_t caps[Q9_KEYMAP_KEYS / 8];   // bit set: Caps Lock acts like Shift for this usage
};
_Static_assert(offsetof(struct q9_keymap, version) == 4, "keymap version");
_Static_assert(offsetof(struct q9_keymap, name) == 8, "keymap name");
_Static_assert(offsetof(struct q9_keymap, plain) == 16, "keymap plain layer");
_Static_assert(offsetof(struct q9_keymap, shift) == 120, "keymap shift layer");
_Static_assert(offsetof(struct q9_keymap, altgr) == 224, "keymap altgr layer");
_Static_assert(offsetof(struct q9_keymap, caps) == 328, "keymap caps bits");
_Static_assert(sizeof(struct q9_keymap) == 341, "keymap size");

//-------------------------------------------------------------------------------------------------
// Function:     q9_keymap_assignable
// Description:  Tell whether a layout decides the character of a key. All other keys (Enter,
//               Escape, cursor and function keys, keypad) keep the built-in translation.
// Parameter:    unsigned usage                   HID keyboard usage
// Return:       int                              1 for letter, digit and punctuation keys
//-------------------------------------------------------------------------------------------------
static inline int q9_keymap_assignable(unsigned usage)
{
    return (usage >= Q9_HID_A && usage <= Q9_HID_0) ||
           (usage >= Q9_HID_MINUS && usage <= Q9_HID_SLASH) || usage == Q9_HID_ISO_BACKSLASH;
}

//-------------------------------------------------------------------------------------------------
// Function:     q9_keymap_valid
// Description:  Check a layout record before a driver adopts it.
// Parameter:    const struct q9_keymap *map      record
//               size_t size                      bytes supplied by the caller
// Return:       int                              1 if the record can be used
//-------------------------------------------------------------------------------------------------
static inline int q9_keymap_valid(const struct q9_keymap *map, size_t size)
{
    if (!map || size != sizeof(*map) || map->magic[0] != 'Q' || map->magic[1] != '9' ||
        map->magic[2] != 'K' || map->magic[3] != 'M' || map->version != Q9_KEYMAP_VERSION ||
        (map->flags & ~Q9_KEYMAP_ALTGR) || !map->name[0])
        return 0;
    for (unsigned i = 0; i < Q9_KEYMAP_NAME; i++) {
        char c = map->name[i];
        if (!c) {
            for (; i < Q9_KEYMAP_NAME; i++)
                if (map->name[i]) return 0;
            return 1;
        }
        if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '_')) return 0;
    }
    return 1;
}
#endif
