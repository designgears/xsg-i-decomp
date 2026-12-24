/*
 * OV12 original TU 69: 0x00a380d8..0x00a3c6a0 (103 functions)
 */
#include "common.h"
#include "shared.h"
#include "ov12/rg_bxx.h"
#include "ov12/rg_piclist.h"
#include "ov12/rg_draw.h"
#include "rg_select_agws.h"
#ifdef PORT_HOST
#include "port/runtime/xsg_mouse.h"
#endif

/* Player highlight colour record (upstream recovery of s_aPlayerCol). */
typedef struct XrgPlayerColor { int r; int g; int b; int a; } XrgPlayerColor;

/*
 * The 2D paint context (defined by ov12/tu086 xrg_paint2d.c); this TU only
 * forwards the pointer to the XrgPaint2D* calls, matching src/ov12/
 * rg_announce.h's own opaque typedef for the same handle.
 */
typedef struct XrgPaint2D XrgPaint2D;

extern void XrgPaint2DUseTexture(XrgPaint2D *paint, void *pic);
extern void XrgPaint2DAlpha(XrgPaint2D *paint, int blendMode);
extern void XrgPaint2DDrawXYWH(XrgPaint2D *paint, int mode, int x, int y,
                               int width, int height);

/*
 * XrgPaint2DDrawXYWH's mode word: bit 0x20 takes the drawn extent from the
 * bound picture instead of the width/height arguments (same convention as
 * src/ov12/rg_announce.h's XRG_PAINT2D_MODE_USE_PIC_SIZE).
 */
#define XRG_PAINT2D_MODE_USE_PIC_SIZE 0x20
#define XRG_PAINT2D_BLEND_LINEAR 0

static void _disp_pic(XrgPaint2D *paint, void *pic, int x, int y)
{
    XrgPaint2DUseTexture(paint, pic);
    XrgPaint2DAlpha(paint, XRG_PAINT2D_BLEND_LINEAR);
    XrgPaint2DDrawXYWH(paint, XRG_PAINT2D_MODE_USE_PIC_SIZE, x, y, 0, 0);
}

/*
 * Each entry is one player's paint tint, copied wholesale into the paint
 * context by XrgPaint2DColor with a single quadword (the same 0x10-byte
 * record src/ov12/rg_title.c's own XrgColor names, owned by that TU);
 * s_aPlayerCol's own size:0x20 (config/symbols/ov12.txt) is two such
 * entries, indexed here without completing that type.
 */
extern void XrgPaint2DColor(XrgPaint2D *paint, const void *color);
extern unsigned char s_aPlayerCol[2][0x10];

static void _disp_pic_pl(XrgPaint2D *paint, void *pic, int x, int y,
                         int playerIndex)
{
    XrgPaint2DUseTexture(paint, pic);
    XrgPaint2DAlpha(paint, XRG_PAINT2D_BLEND_LINEAR);
    XrgPaint2DColor(paint, s_aPlayerCol[playerIndex]);
    XrgPaint2DDrawXYWH(paint, XRG_PAINT2D_MODE_USE_PIC_SIZE, x, y, 0, 0);
}

extern unsigned char s_aFontTbl_0[];

extern int CreateRgFont(void *table, int glyphCount, int pic);

static int _CreateSelectWepFont(int pic)
{
    return CreateRgFont(s_aFontTbl_0, 0x29, pic);
}

static void _SinInit(void)
{
    s_fSinRad = 0.0f;
}

static void _SinPassTime(void)
{
    float phase = s_fSinRad + 0.3926991f;
    while (phase > 3.1415928f)
        phase -= 6.2831855f;
    while (phase < -3.1415928f)
        phase += 6.2831855f;
    s_fSinRad = phase;
}

static int _SinGet(int amplitude)
{
    return (int)(sinf(s_fSinRad) * (float)amplitude);
}

extern int RgEquipCheckConfrict(int *equipData, int slot);

/*
 * The essence handle values evidenced by _GetNameOnCursorSelWep also carry
 * an equip sub-record at this offset; the only field _CheckEquipWeps
 * evidences on it (docs/style.md, "Struct fields, not offset casts" --
 * narrowly evidenced scalar access).
 */
#define WEP_ESSENCE_EQUIP_OFFSET 0x70

static int _CheckEquipWeps(int *essences, int slot)
{
    int equipData[3];
    unsigned int i;

    for (i = 0; i < 3; i++) {
        equipData[i] = essences[i] + WEP_ESSENCE_EQUIP_OFFSET;
    }
    return RgEquipCheckConfrict(equipData, slot);
}

extern int s_aeCharTbl[6];

static int _CharCursorToCharID(int charCursor)
{
    if ((unsigned int) charCursor >= 6) {
        return -1;
    }
    return s_aeCharTbl[charCursor];
}

static int _CharIDToCharCursor(int charID)
{
    unsigned int i;

    for (i = 0; i < 6; i++) {
        if (s_aeCharTbl[i] == charID) {
            return i;
        }
    }
    return 6;
}

extern void assert_prog(const char *expression, const char *source_file,
                        int line);

extern const char D_00A56650[]; /* "pSelChar != NIL" */
extern const char D_00A56660[]; /* "../rg_select_agws.euc.c" */

static void _InitSelectChar(SelChar *pSelChar)
{
    if (pSelChar == 0) {
        assert_prog(D_00A56650, D_00A56660, 0xD0);
    }
    pSelChar->cursor = 6;
    pSelChar->selectableMask = 0x40;
}

/* Defined above (scaffold); returns s_aeCharTbl[charCursor], or -1 past the table. */
static int _CharCursorToCharID(int charCursor);

static int _GetSelectChar(SelChar *pSelChar)
{
    if (pSelChar == 0) {
        assert_prog(D_00A56650, D_00A56660, 0xD8);
    }
    return _CharCursorToCharID(pSelChar->cursor);
}

static int _GetSelectCursor(SelChar *pSelChar)
{
    if (pSelChar == 0) {
        assert_prog(D_00A56650, D_00A56660, 0xDE);
    }
    return pSelChar->cursor;
}

static void _SetSelectableSelectChar(SelChar *pSelChar, unsigned int charIDMask)
{
    unsigned int i;

    if (pSelChar == 0) {
        assert_prog(D_00A56650, D_00A56660, 0xE7);
    }
    pSelChar->selectableMask = 0;
    for (i = 0; i < 6; i++) {
        if (charIDMask & (1 << i)) {
            pSelChar->selectableMask |= 1 << _CharIDToCharCursor(i);
        }
    }
    pSelChar->selectableMask |= 0x40;
    if (!(pSelChar->selectableMask & (1 << pSelChar->cursor))) {
        for (i = 0; i < 7; i++) {
            if (pSelChar->selectableMask & (1 << i)) {
                pSelChar->cursor = i;
                break;
            }
        }
    }
}

extern const char D_00A56678[];

static void _SetCharSelectChar(SelChar *pSelChar, int charID)
{
    int cursor;
    unsigned int i;

    if (pSelChar == 0) {
        assert_prog(D_00A56650, D_00A56660, 0xFE);
    }
    if (charID == -1) {
        assert_prog(D_00A56678, D_00A56660, 0xFF);
    }
    cursor = _CharIDToCharCursor(charID);
    if (pSelChar->selectableMask & (1 << cursor)) {
        pSelChar->cursor = cursor;
    } else {
        for (i = 0; i < 7; i++) {
            if (pSelChar->selectableMask & (1 << i)) {
                pSelChar->cursor = i;
            }
        }
    }
}

static int _IsExistItemUpper(SelChar *pSelChar)
{
    if (pSelChar == 0) {
        assert_prog(D_00A56650, D_00A56660, 0x10F);
    }
    return (pSelChar->selectableMask & ((1 << pSelChar->cursor) - 1)) != 0;
}

static int _IsExistItemLower(SelChar *pSelChar)
{
    int cursorBit;

    if (pSelChar == 0) {
        assert_prog(D_00A56650, D_00A56660, 0x119);
    }
    cursorBit = 1 << pSelChar->cursor;
    return (pSelChar->selectableMask & ~((cursorBit - 1) | cursorBit)) != 0;
}

static int _GetSelectableSelectChar(SelChar *pSelChar)
{
    int var_18;
    unsigned int var_16;
    int cursor;
    int cursorBit;

    if (pSelChar == 0) {
        assert_prog(D_00A56650, D_00A56660, 0x126);
    }
    var_18 = 0;
    for (var_16 = 0; var_16 < 6; var_16++) {
        cursor = _CharIDToCharCursor(var_16);
        cursorBit = 1 << cursor;
        if (pSelChar->selectableMask & cursorBit) {
            var_18 |= 1 << var_16;
        }
    }
    return var_18;
}

extern int XrgPadIsUp(void);
extern int XrgPadIsDown(void);
extern void XrgSoundSystemCursor(void);
#ifdef PORT_HOST
extern int xsg_ui_modern(void);
#endif

static void _PassTimeSelectChar(SelChar *pSelChar, float deltaTime)
{
    int cursor;
    int old;
    int dir;

    if (pSelChar == 0) {
        assert_prog(D_00A56650, D_00A56660, 0x133);
    }
    cursor = pSelChar->cursor;
    old = cursor;
    if (XrgPadIsUp()) {
        dir = -1;
    } else {
        dir = XrgPadIsDown() != 0;
    }
    if (dir != 0) {
        do {
            cursor += dir;
#ifdef PORT_HOST
            if (cursor == 6 && xsg_ui_modern()) {   /* EXIT is the back button there */
                cursor = pSelChar->cursor;
                break;
            }
#endif
            if ((unsigned)cursor >= 7) {
                cursor = pSelChar->cursor;
                break;
            }
        } while (!(pSelChar->selectableMask & (1 << cursor)));
    }
    pSelChar->cursor = cursor;
    if (cursor != old) {
        XrgSoundSystemCursor();
    }
}

extern const char D_00A56698[]; /* "pSelWep != NIL" */

static void _InitSelWep(SelWep *pSelWep)
{
    if (pSelWep == 0) {
        assert_prog(D_00A56698, D_00A56660, 0x157);
    }
    pSelWep->cursor = 0;
    pSelWep->m_uSize = 0;
}

extern const char D_00A566A8[]; /* "uSize > 0" */
extern const char D_00A566B8[]; /* "uSize <= WEP_MAX" */

/*
 * Fills `list` with the weapons matching the filter and returns their count.
 * The first call passes no list and its count is checked against WEP_MAX
 * before the second fills pSelWep->list; both forward the same
 * characterID/weaponType (the first call leaves a1/a2 untouched).
 */
extern unsigned int RgSelectWeapons(int *list, int characterID, int weaponType);

/*
 * characterID/weaponType are the two forwarded filter arguments of
 * RgSelectWeapons, named from this function's own role ("CharType" weapon
 * selection): which character's equippable list this is and which weapon
 * type it is being filtered to. The callee itself is unresolved, so no
 * stronger evidence for these two roles exists within this allocation.
 */
static void _InitCharTypeSelWep(SelWep *pSelWep, int characterID,
                                int weaponType)
{
    unsigned int uSize;

    uSize = RgSelectWeapons(0, characterID, weaponType);
    if (uSize == 0) {
        assert_prog(D_00A566A8, D_00A56660, 0x160);
    }
    if (uSize > WEP_MAX) {
        assert_prog(D_00A566B8, D_00A56660, 0x161);
    }
    if (pSelWep == 0) {
        assert_prog(D_00A56698, D_00A56660, 0x162);
    }
    uSize = RgSelectWeapons(pSelWep->list, characterID, weaponType);
    pSelWep->cursor = 0;
    pSelWep->m_uSize = uSize;
}

extern const char D_00A566D0[]; /* "pSelWep->m_uSize > 0" */

static int _GetEssSelWep(SelWep *pSelWep)
{
    if (pSelWep == 0) {
        assert_prog(D_00A56698, D_00A56660, 0x16A);
    }
    if (pSelWep->m_uSize == 0) {
        assert_prog(D_00A566D0, D_00A56660, 0x16B);
    }
    return pSelWep->list[pSelWep->cursor];
}

static int *_GetEssListSelWep(SelWep *pSelWep)
{
    if (pSelWep == 0) {
        assert_prog(D_00A56698, D_00A56660, 0x172);
    }
    return pSelWep->list;
}

static unsigned int _GetEssListSizeSelWep(SelWep *pSelWep)
{
    if (pSelWep == 0) {
        assert_prog(D_00A56698, D_00A56660, 0x179);
    }
    return pSelWep->m_uSize;
}

static int _GetCursorSelWep(SelWep *pSelWep)
{
    if (pSelWep == 0) {
        assert_prog(D_00A56698, D_00A56660, 0x180);
    }
    return pSelWep->cursor;
}

extern const char D_00A566E8[]; /* "0 <= nCur && nCur < pSelWep->m_uSize" */

static void _SetCursorSelWep(SelWep *pSelWep, int nCur)
{
    if (pSelWep == 0) {
        assert_prog(D_00A56698, D_00A56660, 0x187);
    }
    if (nCur < 0 || (unsigned int) nCur >= pSelWep->m_uSize) {
        assert_prog(D_00A566E8, D_00A56660, 0x188);
    }
    pSelWep->cursor = nCur;
}

extern int strcmp(const char *a, const char *b);
extern const char D_00A56710[];

static int _SetCursorByNameSelWep(SelWep *pSelWep, const char *pszName)
{
    unsigned int i;

    if (pSelWep == 0) {
        assert_prog(D_00A56698, D_00A56660, 0x191);
    }
    if (pszName == 0) {
        assert_prog(D_00A56710, D_00A56660, 0x192);
    }
    pSelWep->cursor = 0;
    for (i = 0; i < pSelWep->m_uSize; i++) {
        if (strcmp((const char *)(pSelWep->list[i] + 0x330), pszName) == 0) {
            pSelWep->cursor = i;
            return 1;
        }
    }
    return 0;
}

/*
 * Name field offset within an unrecovered weapon-essence record; only this
 * field is evidenced by _GetNameOnCursorSelWep (docs/style.md, "Struct
 * fields, not offset casts" -- narrowly evidenced scalar access).
 */
#define WEP_ESSENCE_NAME_OFFSET 0x330

extern char *strcpy(char *destination, const char *source);

static void _GetNameOnCursorSelWep(SelWep *pSelWep, char *name)
{
    if (pSelWep == 0) {
        assert_prog(D_00A56698, D_00A56660, 0x1A1);
    }
    if (pSelWep->m_uSize != 0) {
        strcpy(name, (const char *) (pSelWep->list[pSelWep->cursor] +
                                     WEP_ESSENCE_NAME_OFFSET));
        return;
    }
    *name = '\0';
}

extern int XrgPadIsUp(void);
extern int XrgPadIsDown(void);
extern void XrgSoundSystemCursor(void);

static void _PassTimeSelWep(SelWep *pSelWep)
{
    int cursor;
    int previousCursor;

    if (pSelWep == 0) {
        assert_prog(D_00A56698, D_00A56660, 0x1AD);
    }
    if (pSelWep->m_uSize == 0) {
        assert_prog(D_00A566D0, D_00A56660, 0x1AE);
    }
    cursor = pSelWep->cursor;
    previousCursor = cursor;
    if (XrgPadIsUp() != 0 && cursor > 0) {
        cursor--;
    }
    if (XrgPadIsDown() != 0 && (unsigned int) cursor < pSelWep->m_uSize - 1) {
        cursor++;
    }
    pSelWep->cursor = cursor;
    if (cursor != previousCursor) {
        XrgSoundSystemCursor();
    }
}

extern const char D_00A56720[]; /* "unknown type select ID %d" */
extern void RgError(const char *message, const char *source_file, int line, ...);

static int _EquipCurIDToEquipType(int curID)
{
    int eType;

    eType = -1;
    switch (curID) {
    case 0:
        eType = 0;
        break;
    case 1:
        eType = 1;
        break;
    case 2:
        eType = 2;
        break;
    case 3:
    case 4:
        break;
    default:
        RgError(D_00A56720, D_00A56660, 0x1EC, curID);
        break;
    }
    return eType;
}

extern const char D_00A56758[]; /* "pSelType != NIL" */

static void _SetSelTypeCursor(SelType *pSelType, int mode)
{
    int cursor;

    if (pSelType == 0) {
        assert_prog(D_00A56758, D_00A56660, 0x1F5);
    }
    cursor = pSelType->cursor;
    if (cursor != mode) {
        pSelType->oldCursor = cursor;
        pSelType->cursor = mode;
    }
}

static void _ResumeSelTypeOldCursor(SelType *pSelType)
{
    pSelType->cursor = pSelType->oldCursor;
}

extern const char D_00A56758[]; /* "pSelType != NIL" */

static int _GetCursorSelType(SelType *pSelType)
{
    if (pSelType == 0) {
        assert_prog(D_00A56758, D_00A56660, 517);
    }
    return pSelType->cursor;
}

static int _GetTypeSelType(SelType *pSelType)
{
    if (pSelType == 0) {
        assert_prog(D_00A56758, D_00A56660, 524);
    }
    return _EquipCurIDToEquipType(pSelType->cursor);
}

/*
 * ov12:0x00a56768 "eType != RG_EQUIP_TYPE_INVALID" names the -1 "unknown
 * type" result of _EquipCurIDToEquipType (RG_EQUIP_TYPE_INVALID, defined
 * below where its own assert bound first needs it); this function's own
 * evidence for the same -1 sentinel is the empty-pointer result it returns
 * for it.
 */
static SelWep *_GetCurSelType(SelType *pSelType)
{
    int eType;

    if (pSelType == 0) {
        assert_prog(D_00A56758, D_00A56660, 533);
    }
    eType = _EquipCurIDToEquipType(pSelType->cursor);
    if (eType == -1) {
        return 0;
    }
    return &pSelType->wepList[eType];
}

static SelWep *_GetSelWepSelType(SelType *pSelType, int equipType)
{
    if (pSelType == 0) {
        assert_prog(D_00A56758, D_00A56660, 544);
    }
    return &pSelType->wepList[equipType];
}

static int _GetConfrictSelType(SelType *pSelType, int charIndex)
{
    if (pSelType == 0) {
        assert_prog(D_00A56758, D_00A56660, 551);
    }
    return pSelType->confrict[charIndex];
}

static void _SetDetermModeSelType(SelType *pSelType)
{
    if (pSelType == 0) {
        assert_prog(D_00A56758, D_00A56660, 558);
    }
    _SetSelTypeCursor(pSelType, 3);
}

static void _SetSpecModeSelType(SelType *pSelType, int mode)
{
    if (pSelType == 0) {
        assert_prog(D_00A56758, D_00A56660, 566);
    }
    _SetSelTypeCursor(pSelType, mode);
}

/*
 * ov12:0x00a56768 "eType != RG_EQUIP_TYPE_INVALID": the original bound on
 * _EquipCurIDToEquipType's -1 "unknown type" result, which both functions
 * below fail on.
 */
#define RG_EQUIP_TYPE_INVALID (-1)
extern const char D_00A56768[]; /* "eType != RG_EQUIP_TYPE_INVALID" */

static int _GetCurrentConfrictSelType(SelType *pSelType)
{
    int eType;

    if (pSelType == 0) {
        assert_prog(D_00A56758, D_00A56660, 0x23F);
    }
    eType = _EquipCurIDToEquipType(pSelType->cursor);
    if (eType == RG_EQUIP_TYPE_INVALID) {
        assert_prog(D_00A56768, D_00A56660, 0x241);
    }
    return pSelType->confrict[eType];
}

static int _GetCurrentWeaponSelType(SelType *pSelType)
{
    int eType;

    if (pSelType == 0) {
        assert_prog(D_00A56758, D_00A56660, 0x24A);
    }
    eType = _EquipCurIDToEquipType(pSelType->cursor);
    if (eType == RG_EQUIP_TYPE_INVALID) {
        assert_prog(D_00A56768, D_00A56660, 0x24C);
    }
    return _GetEssSelWep(&pSelType->wepList[eType]);
}

static void _GetAllSelType(SelType *pSelType, int *out)
{
    unsigned int i;

    for (i = 0; i < RG_EQUIP_TYPE_NUM; i++) {
        out[i] = _GetEssSelWep(&pSelType->wepList[i]);
    }
}

extern const char D_00A56788[];

static void _GetAllNameOnCursorSelType(SelType *pSelType, char *names)
{
    unsigned int i;

    if (pSelType == 0) {
        assert_prog(D_00A56758, D_00A56660, 0x25C);
    }
    if (names == 0) {
        assert_prog(D_00A56788, D_00A56660, 0x25D);
    }
    for (i = 0; i < 3; i++) {
        _GetNameOnCursorSelWep(&pSelType->wepList[i], names + i * 32);
    }
}

static void _CheckConfrictSelType(SelType *pSelType)
{
    int essences[RG_EQUIP_TYPE_NUM];
    unsigned int i;

    for (i = 0; i < RG_EQUIP_TYPE_NUM; i++) {
        essences[i] = _GetEssSelWep(&pSelType->wepList[i]);
    }
    for (i = 0; i < RG_EQUIP_TYPE_NUM; i++) {
        pSelType->confrict[i] = _CheckEquipWeps(essences, i);
    }
}

extern const char D_00A56788[];

static void _SetAllCursorByNameSelType(SelType *pSelType, char *aszName)
{
    unsigned int i;

    if (pSelType == 0) {
        assert_prog(D_00A56758, D_00A56660, 0x272);
    }
    if (aszName == 0) {
        assert_prog(D_00A56788, D_00A56660, 0x273);
    }
    for (i = 0; i < RG_EQUIP_TYPE_NUM; i++) {
        _SetCursorByNameSelWep(&pSelType->wepList[i], aszName + i * 0x20);
    }
    _CheckConfrictSelType(pSelType);
}

/*
 * ov12:0x00a568f0 "_GetSelectChar(&pSel->m_inChar) != RG_ACTOR_CHAR_NOP"
 * (_TransitToWeaponSelect below) is this allocation's own evidence for the
 * original sentinel value _InitSelType resets SelType::charID to.
 */
#define RG_ACTOR_CHAR_NOP (-1)

static void _InitSelType(SelType *pSelType)
{
    unsigned int i;

    if (pSelType == 0) {
        assert_prog(D_00A56758, D_00A56660, 0x283);
    }
    pSelType->cursor = 0;
    pSelType->oldCursor = 0;
    for (i = 0; i < RG_EQUIP_TYPE_NUM; i++) {
        _InitSelWep(&pSelType->wepList[i]);
        pSelType->confrict[i] = 0;
    }
    pSelType->charID = RG_ACTOR_CHAR_NOP;
}

static void _InitByCharSelType(SelType *pSelType, int charID)
{
    unsigned int i;

    if (pSelType == 0) {
        assert_prog(D_00A56758, D_00A56660, 0x293);
    }
    _InitSelType(pSelType);
    for (i = 0; i < RG_EQUIP_TYPE_NUM; i++) {
        _InitCharTypeSelWep(&pSelType->wepList[i], charID, i);
    }
    pSelType->charID = charID;
    _CheckConfrictSelType(pSelType);
}

extern int XrgPadIsLeft(void);
extern int XrgPadIsRight(void);

static void _PassTimeSelType(SelType *pSelType, float deltaTime)
{
    int old;
    int cursor;
    int eType;

    if (pSelType == 0) {
        assert_prog(D_00A56758, D_00A56660, 0x2A3);
    }
    old = pSelType->cursor;
    cursor = old;
    eType = _EquipCurIDToEquipType(old);
    if (eType != RG_EQUIP_TYPE_INVALID) {
        ((void (*)(SelWep *, float))_PassTimeSelWep)(&pSelType->wepList[eType], deltaTime);
    }
#ifdef PORT_HOST
    if (old != 3 && !xsg_ui_modern()) {     /* xsgPcArm does it */
#else
    if (old != 3) {
#endif
        if (XrgPadIsLeft() && old != 0) {
            cursor = old - 1;
            if (cursor == 3) {
                cursor = 2;
            }
        }
        if (XrgPadIsRight() && (unsigned)cursor < 4) {
            cursor++;
            if (cursor == 3) {
                cursor = 4;
            }
        }
    }
    _SetSelTypeCursor(pSelType, cursor);
    if (pSelType->cursor != old) {
        XrgSoundSystemCursor();
    }
    _CheckConfrictSelType(pSelType);
}

static int _DetachWeaponIfConfrictSelType(SelType *pSelType)
{
    int type;
    unsigned int conf;
    int i;

    if (pSelType == 0) {
        assert_prog(D_00A56758, D_00A56660, 0x2CA);
    }
    type = _EquipCurIDToEquipType(pSelType->cursor);
    if (type != -1) {
        conf = pSelType->confrict[type];
        if (conf != 0) {
            for (i = 0; i < RG_EQUIP_TYPE_NUM; i++) {
                if (conf & (1 << i) & ~0) {
                    _SetCursorSelWep(&pSelType->wepList[i], 0);
                }
            }
            _CheckConfrictSelType(pSelType);
            return 1;
        }
    }
    return 0;
}

extern const char D_00A56798[];
extern void *RgBxxGetPic(RgBxx *pBxx, const char *pszName);
extern const char D_00A567A8[];
extern const char D_00A567B8[];
extern const char D_00A567C8[];
extern const char D_00A567D8[];
extern const char D_00A567F0[];

static void _InitWepListDisp(WepListDisp *pDisp, int equipType)
{
    void *pTex;

    if (pDisp == 0) {
        assert_prog(D_00A56798, D_00A56660, 0x2EC);
    }
    pTex = RgBxxGetPic((RgBxx *)equipType, D_00A567A8);
    if (pTex == 0) {
        assert_prog(D_00A567B8, D_00A56660, 0x2EF);
    }
    pDisp->font = _CreateSelectWepFont((int)pTex);
    *(void **)&pDisp->unmodeled_00c[0] = RgBxxGetPic((RgBxx *)equipType, D_00A567C8);
    *(void **)&pDisp->unmodeled_00c[4] = RgBxxGetPic((RgBxx *)equipType, D_00A567D8);
    *(void **)&pDisp->unmodeled_00c[8] = RgBxxGetPic((RgBxx *)equipType, D_00A567F0);
    *(int *)&pDisp->unmodeled_00c[12] = 0x238;
    *(int *)&pDisp->unmodeled_00c[16] = 0xA8;
    pDisp->topIndex = 0;
    pDisp->pSelType = 0;
    pDisp->pSelWep = 0;
}

extern RgHeap *InstanceOfRgHeap(void);
extern void *RgHeapAlloc(void *heap, unsigned int size,
                         const char *source_file, int line);

/*
 * _InitWepListDisp (above) is still INCLUDE_ASM; declare it so its caller
 * does not see an implicit declaration. equipType is _CreateWepListDisp's
 * own argument, forwarded unchanged; the callee itself is unresolved, so
 * no stronger evidence for this role exists within this allocation.
 */
static void _InitWepListDisp(WepListDisp *pDisp, int equipType);

static WepListDisp *_CreateWepListDisp(int equipType)
{
    WepListDisp *pDisp;

    pDisp = RgHeapAlloc(InstanceOfRgHeap(), sizeof(WepListDisp), D_00A56660,
                        767);
    _InitWepListDisp(pDisp, equipType);
    return pDisp;
}

extern void DisposeRgFont(int font);
extern const char D_00A56798[]; /* "pDisp != NIL" */

static void _DestructWepListDisp(WepListDisp *pDisp)
{
    if (pDisp == 0) {
        assert_prog(D_00A56798, D_00A56660, 775);
    }
    if (pDisp->font != 0) {
        DisposeRgFont(pDisp->font);
    }
}

extern void RgHeapFree(void *heap, void *ptr, const char *source_file,
                       int line);

static void _DisposeWepListDisp(WepListDisp *pDisp)
{
    if (pDisp == 0) {
        assert_prog(D_00A56798, D_00A56660, 0x30F);
    }
    _DestructWepListDisp(pDisp);
    RgHeapFree(InstanceOfRgHeap(), pDisp, D_00A56660, 0x311);
}

static void _SetSelectorWepListDisp(WepListDisp *pDisp, SelType *pSelType)
{
    if (pDisp == 0) {
        assert_prog(D_00A56798, D_00A56660, 791);
    }
    pDisp->pSelType = pSelType;
    pDisp->pSelWep = 0;
    pDisp->topIndex = 0;
}

#define WEP_LIST_ROWS 7
#define WEP_LIST_ROW_HEIGHT 23
#define SEL_ARROW_BOB 4
#define WLD_FRAME(p) (*(void **)&(p)->unmodeled_00c[0])
#define WLD_UP(p) (*(void **)&(p)->unmodeled_00c[4])
#define WLD_DOWN(p) (*(void **)&(p)->unmodeled_00c[8])
#define WLD_X(p) (*(int *)&(p)->unmodeled_00c[12])
#define WLD_Y(p) (*(int *)&(p)->unmodeled_00c[16])
typedef struct AgwsEss {
    char pad[0x330];
    char databaseName[0x20];
    char displayName[0x30];
} AgwsEss;
typedef struct AgwsFontColor { int r, g, b, a; } AgwsFontColor;
extern AgwsFontColor s_aRed_1[2];
extern AgwsFontColor s_aWhite_2[2];
extern const char D_00A56808[];
extern const char D_00A56820[];
extern void RgFontSetColor(int font, AgwsFontColor *color);
extern void RgFontSetDefaultColor(int font);
extern void RgFontStr(XrgPaint2D *paint, int font, const char *text, int x, int y, int flag);
extern int RgFontPut(XrgPaint2D *paint, int font, int ch, int x, int y, int flag);
extern void XrgDispMainFont(int x, int y, const char *pszString, int bright);

static void _DrawWepListDisp(WepListDisp *pDisp, XrgPaint2D *paint, int ofsX,
                             int ofsY)
{
    int equipType;
    int xBase;
    int yBase;
    int cursor;
    int essSize;
    int *pSlot;
    int endIdx;
    int maxTop;
    int x;
    int y;
    int i;
    int selected;
    int confrict;
    int topIndex;
    int *essList;
    unsigned int curConfrict;
    AgwsEss *ess;
    SelWep *pCur;
    int essences[RG_EQUIP_TYPE_NUM + 1];

    if (pDisp == 0) {
        assert_prog(D_00A56798, D_00A56660, 813);
    }
    if (pDisp->pSelType == 0) {
        return;
    }
    _GetCursorSelType(pDisp->pSelType);
    equipType = _GetTypeSelType(pDisp->pSelType);
    pCur = _GetCurSelType(pDisp->pSelType);
    if (pCur == 0) {
        return;
    }
    _GetAllSelType(pDisp->pSelType, essences);
    if (pCur != pDisp->pSelWep) {
        pDisp->pSelWep = pCur;
        pDisp->topIndex = _GetCursorSelWep(pCur) - 3;
    }
    topIndex = pDisp->topIndex;
    cursor = _GetCursorSelWep(pCur);
    essSize = _GetEssListSizeSelWep(pCur);
    if (topIndex > cursor - 2) {
        topIndex = cursor - 2;
    }
    if (topIndex < cursor - 4) {
        topIndex = cursor - 4;
    }
    maxTop = essSize - WEP_LIST_ROWS;
    if (maxTop < 0) {
        maxTop = 0;
    }
    if (topIndex < 0) {
        topIndex = 0;
    } else if (topIndex > maxTop) {
        topIndex = maxTop;
    }
    pDisp->topIndex = topIndex;
    x = WLD_X(pDisp) + ofsX;
    y = WLD_Y(pDisp) + ofsY;
    xBase = x;
    yBase = y;
    essList = _GetEssListSelWep(pCur);
    endIdx = topIndex + WEP_LIST_ROWS;

    for (i = topIndex; i < endIdx && i < essSize; i++) {
        selected = (i == cursor);
        ess = (AgwsEss *)essList[i];
        pSlot = &essences[equipType];
        *pSlot = (int)ess;
        confrict = _CheckEquipWeps(essences, equipType);
        if (selected != 0) {
            XrgPaint2DUseTexture(paint, WLD_FRAME(pDisp));
            XrgPaint2DAlpha(paint, XRG_PAINT2D_BLEND_LINEAR);
            XrgPaint2DDrawXYWH(paint, XRG_PAINT2D_MODE_USE_PIC_SIZE, x - 9, y - 8, 0, 0);
        }
        if (!confrict) {
            RgFontSetColor(pDisp->font, &s_aWhite_2[selected]);
        } else {
            RgFontSetColor(pDisp->font, &s_aRed_1[selected]);
        }
        RgFontStr(paint, pDisp->font, ess->databaseName, x, y, 0);
        y += WEP_LIST_ROW_HEIGHT;
    }

    if (topIndex < cursor) {
        x += 108;
        y = yBase - _SinGet(SEL_ARROW_BOB) + 58;
        XrgPaint2DUseTexture(paint, WLD_UP(pDisp));
        XrgPaint2DAlpha(paint, XRG_PAINT2D_BLEND_LINEAR);
        XrgPaint2DDrawXYWH(paint, XRG_PAINT2D_MODE_USE_PIC_SIZE, x, y, 0, 0);
    }
    if (cursor < essSize - 1) {
        x = xBase + 108;
        y = yBase + _SinGet(SEL_ARROW_BOB) + 102;
        XrgPaint2DUseTexture(paint, WLD_DOWN(pDisp));
        XrgPaint2DAlpha(paint, XRG_PAINT2D_BLEND_LINEAR);
        XrgPaint2DDrawXYWH(paint, XRG_PAINT2D_MODE_USE_PIC_SIZE, x, y, 0, 0);
    }

    RgFontSetDefaultColor(pDisp->font);
    if (topIndex > 0) {
        RgFontPut(paint, pDisp->font, '@', xBase + 32, yBase - 20, 1);
    }
    if (topIndex < essSize - WEP_LIST_ROWS) {
        RgFontPut(paint, pDisp->font, '!', xBase + 32, yBase + 156, 1);
    }

    x = xBase - 48;
    y = yBase + 192;
    ess = (AgwsEss *)_GetCurrentWeaponSelType(pDisp->pSelType);
    curConfrict = _GetCurrentConfrictSelType(pDisp->pSelType);
    if (!curConfrict) {
        XrgDispMainFont(x, y, ess->displayName, 0);
    } else if (curConfrict & (1 << equipType)) {
        XrgDispMainFont(x, y, D_00A56808, 0);
    } else {
        XrgDispMainFont(x, y, D_00A56820, 0);
    }
}

extern const char D_00A56838[]; /* "pSelDat != NIL" */

/*
 * InitRgSelectAGWSData (ov12:0x00a3c248) is still INCLUDE_ASM; this call
 * only forwards the confrict scratch address below, so no stronger
 * prototype is evidenced within this allocation.
 */
extern void InitRgSelectAGWSData(int *confrict);

/*
 * _InitByCharSelType (ov12:0x00a39458) is still INCLUDE_ASM; it tail-calls
 * _CheckConfrictSelType (ov12:0x00a39280, also unallocated), so its return
 * type follows that unresolved callee. This call's own result is unused.
 */
static void _InitByCharSelType(SelType *pSelType, int charID);

static void _InitSelectData(SelDat *pSelDat)
{
    SelChar *pSelChar;
    SelType *pSelType;

    pSelChar = &pSelDat->selChar;
    pSelType = &pSelDat->selType;
    if (pSelDat == 0) {
        assert_prog(D_00A56838, D_00A56660, 0x3CD);
    }
    pSelDat->mode = 0;
    pSelDat->playerMode = 0;
    _InitSelectChar(pSelChar);
    _InitSelType(pSelType);
    _InitByCharSelType(pSelType, _GetSelectChar(pSelChar));
    InitRgSelectAGWSData(&pSelType->confrict[3]);
}

extern void XrgLog(const char *format, const char *source_file, int line, ...);
extern const char D_00A56848[];
extern const char D_00A56878[];
extern const char D_00A56898[];
typedef struct SelDump {
    int cursor;
    unsigned int selectableMask;
    char name[6][3][32];
} SelDump;

static void _DumpSelect__(SelDump *p, int a, int b)
{
    unsigned int i;
    unsigned int j;

    XrgLog(D_00A56848, D_00A56660, 0x3DD, a, b);
    XrgLog(D_00A56878, D_00A56660, 0x3DE, p->cursor, p->selectableMask);
    for (i = 0; i < 6; i++) {
        for (j = 0; j < 3; j++) {
            XrgLog(D_00A56898, D_00A56660, 0x3E1, i, j, p->name[i][j]);
        }
    }
}

extern const char D_00A568C0[]; /* "pData != NIL" */

/*
 * _GetSelectableSelectChar (ov12, still INCLUDE_ASM) is a sibling of the
 * accepted _SetSelectableSelectChar below; declare it so this caller does
 * not see an implicit declaration.
 */
static int _GetSelectableSelectChar(SelChar *pSelChar);

static void _SaveCharSelectData(SelDat *pSelDat, int *pData)
{
    if (pSelDat == 0) {
        assert_prog(D_00A56838, D_00A56660, 0x3E9);
    }
    if (pData == 0) {
        assert_prog(D_00A568C0, D_00A56660, 0x3EA);
    }
    pData[0] = _GetSelectChar(&pSelDat->selChar);
    pData[1] = _GetSelectableSelectChar(&pSelDat->selChar);
}

/*
 * _GetAllNameOnCursorSelType (ov12, still INCLUDE_ASM) walks the weapon list
 * of every equip type and copies the name on each cursor into successive
 * WEP_NAME_SIZE-byte slots; declare it so this caller does not see an
 * implicit declaration.
 */
static void _GetAllNameOnCursorSelType(SelType *pSelType, char *names);

/*
 * Number of character slots the weapon-name save area holds, one per
 * character-select cursor position (_InitSelectChar's own initial cursor 6 is
 * the first value outside the range this bound tests).
 */
#define RG_ACTOR_CHAR_NUM 6

/*
 * Layout of one character's slot inside the save area _SaveToBaseData passes:
 * RG_EQUIP_TYPE_NUM weapon names of WEP_NAME_SIZE bytes each
 * (_GetAllNameOnCursorSelType's own 0x20 stride), the first slot starting two
 * words after the character data _SaveCharSelectData stores.
 */
#define WEP_NAME_SIZE 0x20
#define WEP_NAME_LIST_OFFSET 8

/*
 * The result is declared int although no caller (_TransitToCharSelect and
 * _SaveToBaseData below) reads it: the original enters
 * _GetAllNameOnCursorSelType with jal and returns through this function's
 * own epilogue, instead of releasing the frame and jumping to it as a void
 * result would allow.
 */
static int _SaveWepSelectData(SelDat *pSelDat, int *pData)
{
    SelType *pSelType;
    int charID;
    int nameIndex;

    if (pSelDat == 0) {
        assert_prog(D_00A56838, D_00A56660, 1012);
    }
    if (pData == 0) {
        assert_prog(D_00A568C0, D_00A56660, 1013);
    }
    charID = _GetSelectChar(&pSelDat->selChar);
    pSelType = &pSelDat->selType;
    nameIndex = charID * RG_EQUIP_TYPE_NUM;
    if ((unsigned int) charID < RG_ACTOR_CHAR_NUM) {
        _GetAllNameOnCursorSelType(pSelType,
                                   (char *) pData + WEP_NAME_LIST_OFFSET +
                                       nameIndex * WEP_NAME_SIZE);
    }
}

extern const char D_00A56838[]; /* "pSelDat != NIL" */
extern const char D_00A568C0[]; /* "pData != NIL" */

/*
 * _SetCharSelectChar/_SetSelectableSelectChar (above) are still INCLUDE_ASM;
 * declare them so this caller does not see an implicit declaration.
 */
static void _SetCharSelectChar(SelChar *pSelChar, int charID);
static void _SetSelectableSelectChar(SelChar *pSelChar, unsigned int charIDMask);

static void _LoadCharSelectData(SelDat *pSelDat, int *pData)
{
    if (pSelDat == 0) {
        assert_prog(D_00A56838, D_00A56660, 1027);
    }
    if (pData == 0) {
        assert_prog(D_00A568C0, D_00A56660, 1028);
    }
    _SetCharSelectChar(&pSelDat->selChar, pData[0]);
    _SetSelectableSelectChar(&pSelDat->selChar, pData[1]);
}

static void _LoadWepSelectData(SelDat *pSel, int *pData)
{
    SelType *pSelType;
    int charID;
    char *namePtr;
    void (*func)(SelType *, char *);

    pSelType = &pSel->selType;
    if (pSel == 0) {
        assert_prog(D_00A56838, D_00A56660, 0x40E);
    }
    if (pData == 0) {
        assert_prog(D_00A568C0, D_00A56660, 0x40F);
    }
    charID = _GetSelectChar(&pSel->selChar);
    _InitByCharSelType(pSelType, charID);
    if ((unsigned int)charID < RG_ACTOR_CHAR_NUM) {
        namePtr = (char *)pData + charID * 0x60 + 8;
        func = _SetAllCursorByNameSelType;
        func(pSelType, namePtr);
    }
}

extern const char D_00A568D0[];
typedef struct { long long d[0x49]; } BaseSelData;

static void _GetBaseSelectData(SelDat *pSelDat, void *pResult)
{
    if (pSelDat == 0) {
        assert_prog(D_00A56838, D_00A56660, 0x422);
    }
    if (pResult == 0) {
        assert_prog(D_00A568D0, D_00A56660, 0x423);
    }
    *(BaseSelData *)pResult = *(BaseSelData *)((char *)pSelDat + 0x660);
}

static void _SetBaseSelectData(SelDat *pSelDat, void *pData)
{
    if (pSelDat == 0) {
        assert_prog(D_00A56838, D_00A56660, 0x42C);
    }
    if (pData == 0) {
        assert_prog(D_00A568C0, D_00A56660, 0x42D);
    }
    *(BaseSelData *)((char *)pSelDat + 0x660) = *(BaseSelData *)pData;
    _LoadCharSelectData(pSelDat, pData);
    _LoadWepSelectData(pSelDat, pData);
}

static int _GetModeSelectData(SelDat *pSelDat)
{
    if (pSelDat == 0) {
        assert_prog(D_00A56838, D_00A56660, 1084);
    }
    return pSelDat->mode;
}

static SelDat *_CreateSelectData(void)
{
    SelDat *pSelDat;

    pSelDat = RgHeapAlloc(InstanceOfRgHeap(), sizeof(SelDat), D_00A56660,
                          1091);
    _InitSelectData(pSelDat);
    return pSelDat;
}

extern void RgHeapFree(void *heap, void *ptr, const char *source_file,
                       int line);

static void _DisposeSelectData(SelDat *pSelDat)
{
    if (pSelDat == 0) {
        assert_prog(D_00A56838, D_00A56660, 1099);
    }
    RgHeapFree(InstanceOfRgHeap(), pSelDat, D_00A56660, 1100);
}

extern const char D_00A568E0[]; /* "pSel != NIL" */
extern const char D_00A568F0[]; /* "_GetSelectChar(&pSel->m_inChar) != RG_ACTOR_CHAR_NOP" */

/*
 * _LoadWepSelectData (ov12, still INCLUDE_ASM) mirrors the accepted
 * _LoadCharSelectData(SelDat *, int *) shape; declare it so this caller does
 * not see an implicit declaration.
 */
static void _LoadWepSelectData(SelDat *pSel, int *pData);

static void _TransitToWeaponSelect(SelDat *pSel)
{
    int *pData;

    pData = &pSel->selType.confrict[3];
    if (pSel == 0) {
        assert_prog(D_00A568E0, D_00A56660, 0x452);
    }
    if (_GetSelectChar(&pSel->selChar) == RG_ACTOR_CHAR_NOP) {
        assert_prog(D_00A568F0, D_00A56660, 0x453);
    }
    pSel->mode = 1;
    _SaveCharSelectData(pSel, pData);
    _LoadWepSelectData(pSel, pData);
}

static void _TransitToCharSelect(SelDat *pSel)
{
    int *pData;

    pData = &pSel->selType.confrict[3];
    if (pSel == 0) {
        assert_prog(D_00A568E0, D_00A56660, 0x462);
    }
    _SaveWepSelectData(pSel, pData);
    _LoadCharSelectData(pSel, pData);
    pSel->mode = 0;
}

static void _SaveToBaseData(SelDat *pSel)
{
    int *pData;

    pData = &pSel->selType.confrict[3];
    _SaveWepSelectData(pSel, pData);
    _SaveCharSelectData(pSel, pData);
}

extern const char D_00A568E0[]; /* "pSel != NIL" */

static void _TransitToOffSelect(SelDat *pSel)
{
    if (pSel == 0) {
        assert_prog(D_00A568E0, D_00A56660, 1143);
    }
    pSel->mode = 2;
}

static void _SetPlayerModeSelectData(SelDat *pSelDat, int mode)
{
    if (pSelDat == 0) {
        assert_prog(D_00A568E0, D_00A56660, 1150);
    }
    pSelDat->playerMode = mode;
}

static int _GetPlayerModeSelectData(SelDat *pSel)
{
    if (pSel == 0) {
        assert_prog(D_00A568E0, D_00A56660, 1157);
    }
    return pSel->playerMode;
}

extern void XrgPadSetID(int pad_id);

/*
 * _PassTimeSelectChar/_PassTimeSelType (above) are still INCLUDE_ASM;
 * declare them so this caller does not see an implicit declaration.
 */
static void _PassTimeSelectChar(SelChar *pSelChar, float deltaTime);
static void _PassTimeSelType(SelType *pSelType, float deltaTime);

static void _PassTimeSelectData(SelDat *pSel, float deltaTime)
{
    if (pSel == 0) {
        assert_prog(D_00A568E0, D_00A56660, 1164);
    }
    if (pSel->playerMode == 0) {
        XrgPadSetID(0);
    } else {
#ifdef PORT_HOST
        XrgPadSetID(xsg_ui_modern() ? 2 : 1);   /* either player's: one of them has the keyboard */
#else
        XrgPadSetID(1);
#endif
    }
    switch (pSel->mode) {
    case 1:
        _PassTimeSelType(&pSel->selType, deltaTime);
        return;
    do {
    case 0:
        _PassTimeSelectChar(&pSel->selChar, deltaTime);
        return;
    } while (0);
    }
}

static int _GetSelectCharID(SelDat *pSelDat)
{
    if (pSelDat == 0) {
        assert_prog(D_00A568E0, D_00A56660, 1187);
    }
    return _GetSelectChar(&pSelDat->selChar);
}

static void _GetSelectWeps(SelDat *pSel, int *essences, int *confricts)
{
    SelType *pSelType;
    unsigned int i;

    if (pSel == 0) {
        assert_prog(D_00A568E0, D_00A56660, 0x4AC);
    }
    pSelType = &pSel->selType;
    _GetAllSelType(pSelType, essences);
    for (i = 0; i < RG_EQUIP_TYPE_NUM; i++) {
        confricts[i] = _GetConfrictSelType(pSelType, i);
    }
}

static int _GetWepSelection(SelDat *pSelDat, int *apCollects)
{
    SelType *pSelType;
    SelWep *pSelWep;
    int *pEssList;
    unsigned int i;
    int mask;

    pSelType = &pSelDat->selType;
    mask = 0;
    for (i = 0; i < RG_EQUIP_TYPE_NUM; i++) {
        pSelWep = _GetSelWepSelType(pSelType, i);
        if (pSelWep == 0) {
            assert_prog(D_00A56698, D_00A56660, 0x4C0);
        }
        pEssList = _GetEssListSelWep(pSelWep);
        if (_GetConfrictSelType(pSelType, i) != 0) {
            mask |= 1 << i;
            *apCollects = *pEssList;
        } else {
            *apCollects = _GetEssSelWep(pSelWep);
        }
        apCollects++;
    }
    return mask;
}

extern const char D_00A56928[];
extern const char D_00A56938[];
extern const char D_00A56948[];
extern void *RgBxxGetPic(RgBxx *pBxx, const char *pszName);

static void _DrawPlayerMode(XrgPaint2D *paint, RgBxx *pBxx, int playerMode)
{
    void *pic = 0;

    if (pBxx == 0) {
        assert_prog(D_00A56928, D_00A56660, 0x4D4);
    }
    switch (playerMode) {
    case 0:
        pic = RgBxxGetPic(pBxx, D_00A56938);
        break;
    case 1:
        pic = RgBxxGetPic(pBxx, D_00A56948);
        break;
    }
    if (pic != 0) {
        _disp_pic_pl(paint, pic, 4, 0x2C, playerMode);
    }
}

#define SEL_CHAR_CURSOR_NOP RG_ACTOR_CHAR_NUM
typedef void RgPic;
typedef struct RgSelCharPicEntry {
    int m_idx[6];
} RgSelCharPicEntry;
extern RgSelCharPicEntry s_ainPics_3[6];
extern const char D_00A56958[];
extern void *RgPicListGetPic(RgPicList *pList, int index);
extern void RgPicSetAlpha(void *pic, int alpha);
extern void RgPicSetDark(void *pic, int dark);
extern void RgPicNotDraw(void *pic, int notDraw);
extern void RgPicSetOfsXY(void *pic, int x, int y);

static void _SetCharSelDisp(RgPicList *pList, SelChar *pSelChar, int playerMode)
{
    int i;
    unsigned int cursor;
    int flag;
    unsigned int selectable;
    unsigned int selChar;
    int off;
    void *pA;
    void *pB;
    RgPic *pUp;
    const char *table = (const char *) s_ainPics_3;
    RgPic *pDown;

    if (pList == 0) {
        assert_prog(D_00A56958, D_00A56660, 1292);
    }
    if (pSelChar == 0) {
        assert_prog(D_00A56650, D_00A56660, 1293);
    }
    i = 0;
    off = 0;
    selChar = _GetSelectChar(pSelChar);
    cursor = _GetSelectCursor(pSelChar);
    selectable = _GetSelectableSelectChar(pSelChar);

    for (; i < RG_ACTOR_CHAR_NUM; i++, off += 24) {
        if ((unsigned int) i < RG_ACTOR_CHAR_NUM) {
            RgPic *pC;
            RgPic *pD;
            RgPic *pE;
            pA = RgPicListGetPic(pList, ((const RgSelCharPicEntry *) (table + off))->m_idx[2]);
            table = pA;
            if (pA != 0) {
                table = (const char *) s_ainPics_3;
            } else if (selChar != 0) {
                table = (const char *) s_ainPics_3;
            } else {
                table = (const char *) s_ainPics_3;
            }
            pB = RgPicListGetPic(pList, ((const RgSelCharPicEntry *) (off + table))->m_idx[3]);
            table = pB;
            pC = RgPicListGetPic(pList, s_ainPics_3[i].m_idx[4]);
            pD = RgPicListGetPic(pList, s_ainPics_3[i].m_idx[5]);
            pE = RgPicListGetPic(pList, s_ainPics_3[i].m_idx[1]);
            table = (const char *) s_ainPics_3;
            if ((selectable & (1 << i)) != 0) {
                if (pA) {
                    RgPicSetAlpha(pA, 3);
                    if (selChar == i) {
                        RgPicNotDraw(pA, 0);
                    } else {
                        RgPicNotDraw(pA, 1);
                    }
                }
                if (0 != pB) {
                    RgPicSetAlpha(pB, 3);
                    RgPicSetDark(pB, 1);
                    if (selChar == i) {
                        RgPicNotDraw(pB, 1);
                    } else {
                        RgPicNotDraw(pB, 0);
                    }
                }
                if (0 != pC) {
                    RgPicNotDraw(pC, 1);
                }
                if (0 != pD) {
                    RgPicNotDraw(pD, 1);
                }
                if (0 != pE) {
                    RgPicNotDraw(pE, 0);
                }
            } else {
                if (pA != 0) {
                    RgPicNotDraw(pA, 1);
                }
                if (pB != 0) {
                    RgPicNotDraw(pB, 1);
                }
                if (pE != 0) {
                    RgPicNotDraw(pE, 1);
                }
                if (pC != 0) {
                    RgPicNotDraw(pC, 0);
                }
                if (pD != 0) {
                    RgPicNotDraw(pD, 0);
                    RgPicSetDark(pD, 1);
                }
            }
        }
    }

    flag = (cursor != SEL_CHAR_CURSOR_NOP);
    RgPicSetDark(RgPicListGetPic(pList, 44), flag);
    RgPicSetDark(RgPicListGetPic(pList, 57), flag);

    for (i = 0; RG_ACTOR_CHAR_NUM > i; i++) {
        if ((unsigned int) i < RG_ACTOR_CHAR_NUM) {
            pA = RgPicListGetPic(pList, s_ainPics_3[i].m_idx[0]);
            pB = RgPicListGetPic(pList, s_ainPics_3[i].m_idx[1]);
            if (pA != 0) {
                if (selChar == i) {
                    RgPicSetDark(pA, 0);
                } else {
                    RgPicSetDark(pA, 1);
                }
            }
            if (pB != 0) {
                if (selChar == i) {
                    RgPicSetDark(pB, 0);
                } else {
                    RgPicSetDark(pB, 1);
                }
            }
        }
    }

    {
        pUp = RgPicListGetPic(pList, 58);

        if (pUp != 0) {
            if (_IsExistItemUpper(pSelChar) != 0) {
                RgPicNotDraw(pUp, 0);
            } else {
                RgPicNotDraw(pUp, 1);
            }
            RgPicSetOfsXY(pUp, 0, -_SinGet(SEL_ARROW_BOB));
        }
    }
    {
        pDown = RgPicListGetPic(pList, 59);

        if (pDown != 0) {
            if (_IsExistItemLower(pSelChar) != 0) {
                RgPicNotDraw(pDown, 0);
            } else {
                RgPicNotDraw(pDown, 1);
            }
            RgPicSetOfsXY(pDown, 0, _SinGet(SEL_ARROW_BOB));
        }
    }
}

extern void *RgBxxGetPic(RgBxx *pBxx, const char *pszName);

extern const char D_00A56968[]; /* "frm11on_ul.bmp" */
extern const char D_00A56978[]; /* "frm11on_ur.bmp" */
extern const char D_00A56988[]; /* "frm11on_bl.bmp" */
extern const char D_00A56998[]; /* "frm11on_br.bmp" */
extern const char D_00A569A8[]; /* "frm11on_cl.bmp" */
extern const char D_00A569B8[]; /* "frm11on_cr.bmp" */
extern const char D_00A569C8[]; /* "frm11on_cc.bmp" */
extern const char D_00A569D8[]; /* "icon_leftarrow.bmp" */
extern const char D_00A569F0[]; /* "icon_rightarrow.bmp" */
extern const char D_00A56A08[]; /* "say_yes.bmp" */
extern const char D_00A56A18[]; /* "say_no.bmp" */
extern const char D_00A56A28[]; /* "pWinInfo->m_pTop[0] != NIL" */
extern const char D_00A56A48[]; /* "pWinInfo->m_pTop[1] != NIL" */
extern const char D_00A56A68[]; /* "pWinInfo->m_pBtm[0] != NIL" */
extern const char D_00A56A88[]; /* "pWinInfo->m_pBtm[1] != NIL" */
extern const char D_00A56AA8[]; /* "pWinInfo->m_pSide[0] != NIL" */
extern const char D_00A56AC8[]; /* "pWinInfo->m_pSide[1] != NIL" */
extern const char D_00A56AE8[]; /* "pWinInfo->m_pInner != NIL" */
extern const char D_00A56B08[]; /* "pWinInfo->m_pLeft != NIL" */
extern const char D_00A56B28[]; /* "pWinInfo->m_pRight != NIL" */
extern const char D_00A56B48[]; /* "pWinInfo->m_pMaru != NIL" */
extern const char D_00A56B68[]; /* "pWinInfo->m_pBatu != NIL" */

static void _InitDetermWin(WinInfo *pWinInfo, RgBxx *pBxx, int value0, int value1)
{
    void *pBatu;

    pWinInfo->m_pTop[0] = RgBxxGetPic(pBxx, D_00A56968);
    pWinInfo->m_pTop[1] = RgBxxGetPic(pBxx, D_00A56978);
    pWinInfo->m_pBtm[0] = RgBxxGetPic(pBxx, D_00A56988);
    pWinInfo->m_pBtm[1] = RgBxxGetPic(pBxx, D_00A56998);
    pWinInfo->m_pSide[0] = RgBxxGetPic(pBxx, D_00A569A8);
    pWinInfo->m_pSide[1] = RgBxxGetPic(pBxx, D_00A569B8);
    pWinInfo->m_pInner = RgBxxGetPic(pBxx, D_00A569C8);
    pWinInfo->m_pLeft = RgBxxGetPic(pBxx, D_00A569D8);
    pWinInfo->m_pRight = RgBxxGetPic(pBxx, D_00A569F0);
    pWinInfo->m_pMaru = RgBxxGetPic(pBxx, D_00A56A08);
    pBatu = RgBxxGetPic(pBxx, D_00A56A18);
    pWinInfo->m_nValue0 = value0;
    pWinInfo->m_pBatu = pBatu;
    pWinInfo->m_nValue1 = value1;
    if (pWinInfo->m_pTop[0] == 0) {
        assert_prog(D_00A56A28, D_00A56660, 1434);
    }
    if (pWinInfo->m_pTop[1] == 0) {
        assert_prog(D_00A56A48, D_00A56660, 1435);
    }
    if (pWinInfo->m_pBtm[0] == 0) {
        assert_prog(D_00A56A68, D_00A56660, 1436);
    }
    if (pWinInfo->m_pBtm[1] == 0) {
        assert_prog(D_00A56A88, D_00A56660, 1437);
    }
    if (pWinInfo->m_pSide[0] == 0) {
        assert_prog(D_00A56AA8, D_00A56660, 1438);
    }
    if (pWinInfo->m_pSide[1] == 0) {
        assert_prog(D_00A56AC8, D_00A56660, 1439);
    }
    if (pWinInfo->m_pInner == 0) {
        assert_prog(D_00A56AE8, D_00A56660, 1440);
    }
    if (pWinInfo->m_pLeft == 0) {
        assert_prog(D_00A56B08, D_00A56660, 1441);
    }
    if (pWinInfo->m_pRight == 0) {
        assert_prog(D_00A56B28, D_00A56660, 1442);
    }
    if (pWinInfo->m_pMaru == 0) {
        assert_prog(D_00A56B48, D_00A56660, 1443);
    }
    if (pWinInfo->m_pBatu == 0) {
        assert_prog(D_00A56B68, D_00A56660, 1444);
    }
}

extern void XrgDispMainFont(int x, int y, const char *pszString, int bright);
extern const char D_00A56B88[];
extern const char D_00A56B90[];
extern const char D_00A56B98[];
extern const char D_00A56BA0[];
extern const char D_00A56BA8[];
typedef struct DetermPic {
    char pad[0x34];
    int w;
    int h;
} DetermPic;

static void _DispDetermWindow(XrgPaint2D *paint, WinInfo *pWin, SelDat *pSelDat)
{
    int apCollects[RG_EQUIP_TYPE_NUM];
    unsigned int i, j;
    int x, y, x0, y0, mask, px;

    x = pWin->m_nValue0;
    y = pWin->m_nValue1;
    px = x;
    _disp_pic(paint, pWin->m_pTop[0], x, y);
    x0 = x;
    y0 = y;
    x += ((DetermPic *)pWin->m_pTop[0])->w;
    _disp_pic(paint, pWin->m_pTop[1], x, y);
    x = px;
    y += ((DetermPic *)pWin->m_pTop[1])->h;
    for (i = 0; i < 8; i++) {
        DetermPic *l = pWin->m_pSide[0];
        DetermPic *c = pWin->m_pInner;
        DetermPic *r = pWin->m_pSide[1];
        _disp_pic(paint, l, x, y);
        _disp_pic(paint, c, x + l->w, y);
        _disp_pic(paint, r, x + l->w + c->w, y);
        y += c->h;
    }
    _disp_pic(paint, pWin->m_pBtm[0], x, y);
    x += ((DetermPic *)pWin->m_pBtm[0])->w;
    _disp_pic(paint, pWin->m_pBtm[1], x, y);
    _disp_pic(paint, pWin->m_pMaru, x0 + 0x119, y0 + 0x82);
    _disp_pic(paint, pWin->m_pBatu, x0 + 0x119, y0 + 0x9A);
    x = 0xB8;
    y = 0xB7;
    mask = _GetWepSelection(pSelDat, apCollects);
    _GetSelectCharID(pSelDat);
    for (j = 0; j < RG_EQUIP_TYPE_NUM; j++) {
        switch (j) {
        case 0:
            XrgDispMainFont(x, y, D_00A56B88, 0);
            break;
        case 1:
            XrgDispMainFont(x, y, D_00A56B90, 0);
            break;
        case 2:
            XrgDispMainFont(x, y, D_00A56B98, 0);
            break;
        }
        XrgDispMainFont(0xE8, y, (const char *)apCollects[j] + 0x350, mask & (1 << j));
        y += 0x1A;
    }
    XrgDispMainFont(0x174, y + 0xC, D_00A56BA0, 0);
    XrgDispMainFont(0x174, y + 0x24, D_00A56BA8, 0);
}

extern const char D_00A56BB0[]; /* "pDat->m_apPic[0] != NIL" */
extern const char D_00A56BC8[]; /* "pDat->m_apPic[1] != NIL" */

static void _InitFloatArrowHori(FloatArrow *pDat, RgBxx *pBxx)
{
    pDat->pic0 = RgBxxGetPic(pBxx, D_00A569D8);
    pDat->pic1 = RgBxxGetPic(pBxx, D_00A569F0);
    if (pDat->pic0 == 0) {
        assert_prog(D_00A56BB0, D_00A56660, 1534);
    }
    if (pDat->pic1 == 0) {
        assert_prog(D_00A56BC8, D_00A56660, 1535);
    }
    pDat->visibility_mask = 0;
    pDat->x0 = 0;
    pDat->x1 = 0;
    /*
     * gcc 2.96 -O2 reorders an unbroken run of independent stores by moving
     * the last one to the front; grouping this trailing pair in its own
     * scope keeps them in the original in-order sequence.
     */
    do {
        pDat->y0 = 0;
        pDat->y1 = 0;
    } while (0);
}

static void _SetFloatArrowPos(FloatArrow *arrow, int first_x, int first_y,
                              int second_x, int second_y, int offset_x,
                              int offset_y)
{
    arrow->x0 = first_x + offset_x;
    arrow->y0 = first_y + offset_y;
    arrow->x1 = second_x + offset_x;
    arrow->y1 = second_y + offset_y;
}

typedef struct { int v[2]; } FloatArrowDir;
extern const FloatArrowDir D_00A56BE0;

static void _DispFloatArrow(XrgPaint2D *paint, FloatArrow *pDat)
{
    FloatArrowDir dir = D_00A56BE0;
    unsigned int i;
    void *pic;

    for (i = 0; i < 2; i++) {
        if (pDat->visibility_mask & (1 << i)) {
            pic = (&pDat->pic0)[i];
            if (pic != 0) {
                _disp_pic(paint, pic,
                          (&pDat->x0)[i] + dir.v[i] * _SinGet(4), (&pDat->y0)[i]);
            }
        }
    }
}

typedef struct { int v[3]; } WepSelPicTbl;
typedef struct { int r, g, b, a; } __attribute__((aligned(8))) WepSelColor;
extern const WepSelPicTbl D_00A56BE8;
extern WepSelColor D_00A56C00;
extern WepSelColor D_00A56C10;
extern void *RgPicListGetPic(RgPicList *pList, int index);
extern void RgPicSetAlpha(void *pic, int alpha);
extern void RgPicSetDark(void *pic, int dark);
extern void RgPicNotDraw(void *pic, int notDraw);
extern void RgPicSetColor(void *pic, const WepSelColor *color);

static void _SetWepSelPicList(RgPicList *pList, SelDat *pSelDat)
{
    WepSelPicTbl tbl = D_00A56BE8;
    SelType *pSelType;
    unsigned int i;
    unsigned int cursor;
    int type;
    void *pic;

    if (_GetModeSelectData(pSelDat) == 1) {
        pSelType = &pSelDat->selType;
        cursor = _GetCursorSelType(pSelType);
        type = _GetTypeSelType(pSelType);
        RgPicNotDraw(RgPicListGetPic(pList, 0x11), 1);
        RgPicNotDraw(RgPicListGetPic(pList, 0x12), 1);
        RgPicNotDraw(RgPicListGetPic(pList, 4), 1);
        RgPicNotDraw(RgPicListGetPic(pList, 3), 1);
        for (i = 0; i < 3; i++) {
            WepSelColor on = D_00A56C00;
            WepSelColor off = D_00A56C10;
            pic = RgPicListGetPic(pList, tbl.v[i]);
            RgPicSetDark(pic, 1);
            if (_GetConfrictSelType(pSelType, i) != 0) {
                RgPicSetColor(pic, &on);
            } else {
                RgPicSetColor(pic, &off);
            }
        }
        RgPicSetDark(RgPicListGetPic(pList, 0x10), 1);
        RgPicSetDark(RgPicListGetPic(pList, 0xF), 1);
        pic = RgPicListGetPic(pList, 0xE);
        RgPicSetAlpha(pic, 2);
        switch (cursor) {
        case 0:
        case 1:
        case 2:
            RgPicSetDark(pic, 0);
            break;
        default:
            RgPicSetDark(pic, 1);
            break;
        }
        switch (cursor) {
        case 0:
        case 1:
        case 2:
            RgPicSetDark(RgPicListGetPic(pList, tbl.v[type]), 0);
            break;
        case 4:
            RgPicSetDark(RgPicListGetPic(pList, 0x10), 0);
            RgPicSetDark(RgPicListGetPic(pList, 0xF), 0);
            break;
        }
    }
}

extern const char D_00A56C20[];

static void _DispWepSelOverlaps(XrgPaint2D *paint, RgBxx *pBxx, SelDat *pSelDat, int ofsX, int ofsY)
{
    WinInfo win;
    FloatArrow arrow;
    int type;

    if (paint == 0) {
        assert_prog(D_00A56C20, D_00A56660, 0x673);
    }
    if (pBxx == 0) {
        assert_prog(D_00A56928, D_00A56660, 0x674);
    }
    if (pSelDat == 0) {
        assert_prog(D_00A56838, D_00A56660, 0x675);
    }
    if (_GetModeSelectData(pSelDat) == 1) {
        _InitFloatArrowHori(&arrow, pBxx);
        type = _GetCursorSelType(&pSelDat->selType);
        _SetFloatArrowPos(&arrow, 0x100, 0x67, 0x1CF, 0x68, 0x100, 0);
        switch (type) {
        case 0:
            arrow.visibility_mask = 3;
            break;
        case 1:
            arrow.visibility_mask = 3;
            break;
        case 2:
            arrow.visibility_mask = 3;
            break;
        case 3:
            _InitDetermWin(&win, pBxx, 0xA7 - ofsX, 0x90 - ofsY);
            _DispDetermWindow(paint, &win, pSelDat);
            arrow.visibility_mask = 0;
            break;
        case 4:
            _SetFloatArrowPos(&arrow, 0x161, 0x19B, 0, 0, -ofsX, -ofsY);
            arrow.visibility_mask = 1;
            break;
        }
        _DispFloatArrow(paint, &arrow);
    }
}

/*
 * Local helpers still unallocated in this TU. Their own definitions stay
 * INCLUDE_ASM; these forward declarations only let the wrapper accessors
 * below call them (docs/tu-worker.md, "static for LOCAL symbols").
 */
static void _InitSelect(RgSelectAGWS *pSel);
static void _Destruct(RgSelectAGWS *pSel);
static void _PassTime(RgSelectAGWS *pSel, float deltaTime);
static void _Disp(RgSelectAGWS *pSel);
static void _SetBaseSelectData(SelDat *pSelDat, void *pData);
static int _GetWepSelection(SelDat *pSelDat, int *apCollects);
static int _GetSelectCharID(SelDat *pSelDat);
static void _SetPlayerModeSelectData(SelDat *pSelDat, int mode);

extern RgHeap *InstanceOfRgHeap(void);
extern void *RgHeapAlloc(void *heap, unsigned int size,
                         const char *source_file, int line);
extern void RgHeapFree(void *heap, void *ptr, const char *source_file,
                       int line);

extern void RgDrawViewInit(RgDrawView *pView);

extern const char D_00A56C48[]; /* "pView != NIL" */

static void _init_camera(RgDrawView *pView)
{
    if (pView == 0) {
        assert_prog(D_00A56C48, D_00A56660, 1751);
    }
    RgDrawViewInit(pView);
}

extern void XrgClearVector(RgVector vector);
extern void RgDrawViewSetPosition(RgDrawView *pView, RgVector position);
extern void RgDrawViewSetRotateX(RgDrawView *pView, float angle);
extern void RgDrawViewSetRotateY(RgDrawView *pView, float angle);
extern void RgDrawViewSetRotateZ(RgDrawView *pView, float angle);

static void _set_camera(RgDrawView *pView)
{
    RgVector position;

    XrgClearVector(position);
    position[1] = 1.0f;
    position[2] = 4.0f;
    RgDrawViewSetPosition(pView, position);
    RgDrawViewSetRotateX(pView, 0.0f);
    RgDrawViewSetRotateY(pView, 0.0f);
    RgDrawViewSetRotateZ(pView, 0.0f);
}

extern const char D_00A568E0[]; /* "pSel != NIL" */

extern void DisposeXrgPaint2D_sub(XrgPaint2D *paint, const char *source_file,
                                  int line);
extern void DisposeRgPicList(RgPicList *pList);
extern void DisposeRgSelectRobot(RgSelectRobot *pRobot);
extern void DisposeRgBxx_sub(RgBxx *pBxx, const char *pszFile, int nLine);

void _Destruct(RgSelectAGWS *pSel) {
    if (pSel == 0) {
        assert_prog(D_00A568E0, D_00A56660, 0x6F0);
    }
    DisposeXrgPaint2D_sub(pSel->paint, D_00A56660, 0x6F2);
    DisposeRgPicList(pSel->pWepSel);
    DisposeRgPicList(pSel->pWepSelTop);
    DisposeRgPicList(pSel->pAgwsSel);
    DisposeRgPicList(pSel->pAgwsSelTop);
    _DisposeSelectData(pSel->pSelDat);
    _DisposeWepListDisp(pSel->pWepListDisp);
    DisposeRgSelectRobot(pSel->pRobot);
    DisposeRgBxx_sub(pSel->pBxx, D_00A56660, 0x6FA);
}

extern int XrgPadIsMaru(void);
extern int XrgPadIsBatu(void);
extern int XrgPadIsLR(void);
extern int XrgPadIsL12(void);
extern int XrgPadIsR12(void);
extern void XrgSoundSystemOk(void);
extern void XrgSoundSystemCancel(void);
extern void XrgSoundSystemNG(void);
extern void RgSelectRobotScreenPos(RgSelectRobot *pRobot, float pos);
extern void RgSelectRobotSetMode(RgSelectRobot *pRobot, int mode);
extern void RgSelectRobotPassTime(RgSelectRobot *pRobot, float deltaTime);
extern void RgSelectRobotSet(RgSelectRobot *pRobot, int *selection);
extern void RgPicListSetDrawEnable(RgPicList *pList, int enable);
extern const char D_00A56C58[];
static inline void _CancelOffSelect(RgSelectAGWS *pSel, SelDat *pSelDat)
{
    pSel->state = 2;
    _TransitToOffSelect(pSelDat);
    XrgSoundSystemCancel();
}

#ifdef PORT_HOST
/* The modern UI (port/gpu/ui/agws.cpp) draws both screens around the machine, which stays the game's model.  What is
   under the cursor of a slot's list is what the slot has, as here. */
extern int xsg_ui_modern(void);
extern void xsg_rg_choose(int player, int players, int sel, const int *order, int have);
extern void xsg_rg_arm(int player, int players, int chara, int slot, int ask, int sel, int n, const int *list, const int worn[3],
                       const int worn_clash[3], int (*clash)(void *with, int essence), void *with);
int xsg_rg_players = 1;                     /* rg_main.c: how many choose, one after the other */

static void xsgPcMouse(RgSelectAGWS *pSel, SelDat *pSelDat)
{
    const XsgMouse *m = xsg_mouse();

    if (pSel->state == 0 && pSelDat->mode == 0) {
        SelChar *c = &pSelDat->selChar;
        const int n = xsg_mouse_ui_pick(XSG_UI_RG, RG_ACTOR_CHAR_NUM, c->cursor, 0);    /* rows it can take only */
        if (n < RG_ACTOR_CHAR_NUM && (c->selectableMask & (1u << n)))
            c->cursor = n;
    } else if (pSel->state == 1 && pSelDat->mode == 1) {
        SelType *t = &pSelDat->selType;
        xsg_mouse_capture();
        if (m->ui_kind != XSG_UI_RG)
            return;
        xsg_mouse_hot();
        if (!xsg_mouse_click(XSG_MB_LEFT))          /* pointing alone does not change what the machine carries */
            return;
        if (m->ui_index >= 100 && m->ui_index < 100 + RG_EQUIP_TYPE_NUM) {
            _SetSelTypeCursor(t, m->ui_index - 100);
            XrgSoundSystemCursor();
        } else {
            SelWep *w = _GetCurSelType(t);
            if (w != 0 && m->ui_index >= 0 && (unsigned int)m->ui_index < _GetEssListSizeSelWep(w)) {
                _SetCursorSelWep(w, m->ui_index);
                XrgSoundSystemCursor();
            }
        }
    }
}

typedef struct { int essences[RG_EQUIP_TYPE_NUM + 1], slot; } XsgWorn;
static int xsgClash(void *with, int essence)        /* the slots in the way of this one, were it taken */
{
    XsgWorn worn = *(XsgWorn *)with;
    worn.essences[worn.slot] = essence;
    return _CheckEquipWeps(worn.essences, worn.slot);
}

static void xsgSelectShow(RgSelectAGWS *pSel, SelDat *pSelDat)
{
    const int player = _GetPlayerModeSelectData(pSelDat);

    if (pSel->state == 6 || pSel->state == 7)
        return;
    if (pSel->state == 0 || pSel->state == 2 || pSel->state == 4) {
        xsg_rg_choose(player, xsg_rg_players, pSelDat->selChar.cursor, s_aeCharTbl, _GetSelectableSelectChar(&pSelDat->selChar));
    } else {
        SelType *t = &pSelDat->selType;
        const int slot = t->cursor < RG_EQUIP_TYPE_NUM ? t->cursor : t->oldCursor < RG_EQUIP_TYPE_NUM ? t->oldCursor : 0;
        SelWep *w = _GetSelWepSelType(t, slot);
        XsgWorn worn;

        if (w->m_uSize == 0)                        /* the first frame of the change */
            return;
        _GetAllSelType(t, worn.essences);
        worn.slot = slot;
        xsg_rg_arm(player, xsg_rg_players, t->charID, slot, 0, w->cursor, (int)w->m_uSize, w->list, worn.essences, t->confrict, xsgClash,
                   &worn);
    }
}

/* Select Weapons on a PC: the shoulder buttons go through the slots, OK is ready to fight.  A weapon that is in the way
   of another takes its place then, as it did.  1: the pad has been seen to. */
static int xsgPcArm(RgSelectAGWS *pSel, SelDat *pSelDat)
{
    SelType *t = &pSelDat->selType;
    int slot = t->cursor, i;

    if (!xsg_ui_modern())
        return 0;
    if (XrgPadIsL12() != 0 || XrgPadIsLeft() != 0)
        slot--;
    else if (XrgPadIsR12() != 0 || XrgPadIsRight() != 0)
        slot++;
    if (slot != t->cursor) {
        if (slot >= 0 && slot < RG_EQUIP_TYPE_NUM) {
            _SetSelTypeCursor(t, slot);
            XrgSoundSystemCursor();
        }
    } else if (XrgPadIsMaru() != 0) {
        for (i = 0; i < RG_EQUIP_TYPE_NUM && t->confrict[i] == 0; i++)
            ;
        if (_DetachWeaponIfConfrictSelType(t) != 0) {
            XrgSoundSystemOk();
        } else if (i < RG_EQUIP_TYPE_NUM) {         /* two others are in each other's way: look at those */
            _SetSelTypeCursor(t, i);
            XrgSoundSystemNG();
        } else {
            pSel->state = 6;
            XrgSoundSystemOk();
        }
    } else if (XrgPadIsBatu() != 0) {
        pSel->state = 2;
        _TransitToOffSelect(pSelDat);
        XrgSoundSystemCancel();
    }
    return 1;
}

/* The mouse (port/docs/MOUSE.md): both screens are 2D pictures (agwssel.r2d, wepsel.r2d; only the
   preview is a model), hit as drawn.  Select A.G.W.S.: the six rows and EXIT (unselectable rows
   skipped).  Select Weapons: the L / R / L+R tabs and EXIT (a click on a tab selects it), the
   weapon list as _DrawWepListDisp places it (a click selects and confirms), then the equip
   window's Confirm / Cancel. */
static void xsgSelectMouse(RgSelectAGWS *pSel, SelDat *pSelDat)
{
    int i, n;

    if (xsg_ui_modern()) {
        xsgPcMouse(pSel, pSelDat);
        return;
    }

    if (pSel->state == 0 && pSelDat->mode == 0) {
        static const short rows[7][4] = {{33, 95, 202, 46}, {33, 150, 202, 46}, {33, 196, 202, 46}, {33, 251, 202, 46},
                                         {33, 297, 202, 46}, {33, 352, 202, 46}, {0, 404, 128, 32}};
        SelChar *c = &pSelDat->selChar;
        short r[7][4];
        for (i = 0; i < 7; i++) {
            r[i][0] = rows[i][0], r[i][1] = rows[i][1], r[i][3] = rows[i][3];
            r[i][2] = (c->selectableMask & (1u << i)) ? rows[i][2] : 0;
        }
        n = xsg_mouse_rects((const short (*)[4])r, 7, c->cursor);
        if (n != c->cursor) {
            c->cursor = n;
            XrgSoundSystemCursor();
        }
    } else if (pSel->state == 1 && pSelDat->mode == 1 && xsg_mouse()->active) {
        static const short tabs[5][4] = {{293, 94, 33, 38}, {341, 94, 35, 38}, {390, 94, 60, 38}, {0, 0, 0, 0}, {385, 404, 127, 32}};
        SelType *t = &pSelDat->selType;
        const XsgMouse *m = xsg_mouse();
        SelWep *w;
        WepListDisp *d = pSel->pWepListDisp;
        xsg_mouse_capture();
        if (t->cursor == 3) {   /* the equip window: Confirm (CIRCLE) / Cancel (CROSS) */
            for (i = 0; i < 2; i++)
                if (xsg_mouse_in(365, 272 + 24 * i, 105, 24)) {
                    xsg_mouse_hot();
                    if (xsg_mouse_click(XSG_MB_LEFT))
                        xsg_mouse_tap(i == 0 ? XSG_PAD_CIRCLE : XSG_PAD_CROSS);
                }
            return;
        }
        for (i = 0; i < 5; i++)
            if (tabs[i][2] > 0 && xsg_mouse_in(tabs[i][0], tabs[i][1], tabs[i][2], tabs[i][3])) {
                xsg_mouse_hot();
                if (xsg_mouse_click(XSG_MB_LEFT)) {
                    if (i == 4 && t->cursor == 4)
                        xsg_mouse_tap(XSG_PAD_CIRCLE);   /* EXIT again: leave */
                } else if (!(m->moved && m->hover)) {
                    break;
                }
                if (i != t->cursor) {
                    _SetSelTypeCursor(t, i);
                    XrgSoundSystemCursor();
                }
                return;
            }
        w = _GetCurSelType(t);
        if (w != 0 && d != 0 && d->pSelWep == w) {
            const int size = (int)_GetEssListSizeSelWep(w), cur = _GetCursorSelWep(w);
            int act;
            n = xsg_mouse_list(WLD_X(d) + pSel->ofsX - 9, WLD_Y(d) + pSel->ofsY - 8, 200, WEP_LIST_ROW_HEIGHT, d->topIndex,
                               size - d->topIndex < WEP_LIST_ROWS ? size - d->topIndex : WEP_LIST_ROWS, size, cur, &act);
            if (n != cur) {
                _SetCursorSelWep(w, n);
                XrgSoundSystemCursor();
            }
            if (act)
                xsg_mouse_tap(XSG_PAD_CIRCLE);
        }
    }
}
#endif
static void _PassTime(RgSelectAGWS *pSel, float deltaTime)
{
    int buf[7];
    SelDat *pSelDat;
    SelType *pSelType;
    int *pData;
    int state;
    unsigned int cur;
    int ofs;

    pSelDat = pSel->pSelDat;
    if (pSel == 0) {
        assert_prog(D_00A568E0, D_00A56660, 0x706);
    }
    state = pSel->state;
    switch (state) {
    case 0:
        pData = &pSelDat->selType.confrict[3];
        RgSelectRobotScreenPos(pSel->pRobot, 0.0f);
        RgSelectRobotSetMode(pSel->pRobot, -1);
        _SaveCharSelectData(pSelDat, pData);
        _LoadWepSelectData(pSelDat, pData);
#ifdef PORT_HOST
        if (xsg_ui_modern() && XrgPadIsBatu() != 0) {
            pSel->state = 7;
            XrgSoundSystemCancel();
        } else
#endif
        if (XrgPadIsRight() != 0 && _GetSelectCharID(pSelDat) != -1) {
            pSel->state = 3;
            _TransitToOffSelect(pSelDat);
            XrgSoundSystemCursor();
        } else if (XrgPadIsMaru() != 0) {
            if (_GetSelectCharID(pSelDat) == -1) {
                pSel->state = 7;
                XrgSoundSystemCancel();
            } else {
                pSel->state = 3;
                _TransitToOffSelect(pSelDat);
                XrgSoundSystemOk();
            }
        }
        break;
    case 1:
        pSelType = &pSelDat->selType;
        cur = _GetCursorSelType(pSelType);
        RgSelectRobotSetMode(pSel->pRobot, _GetTypeSelType(pSelType));
        RgSelectRobotScreenPos(pSel->pRobot, 1.0f);
        _SaveWepSelectData(pSelDat, &pSelDat->selType.confrict[3]);
#ifdef PORT_HOST
        if (xsgPcArm(pSel, pSelDat))
            break;
#endif
        if (XrgPadIsLR() != 0) {
            if (cur != 3) {
                _SetSpecModeSelType(pSelType, 2);
                XrgSoundSystemCursor();
            }
        } else if (XrgPadIsL12() != 0) {
            if (cur != 3) {
                _SetSpecModeSelType(pSelType, 0);
                XrgSoundSystemCursor();
            }
        } else if (XrgPadIsR12() != 0) {
            if (cur != 3) {
                _SetSpecModeSelType(pSelType, 1);
                XrgSoundSystemCursor();
            }
        } else if (XrgPadIsLeft() != 0) {
            if (cur == 0) {
                pSel->state = 2;
                _TransitToOffSelect(pSelDat);
                XrgSoundSystemCursor();
            }
        } else if (XrgPadIsMaru() != 0) {
            if (cur != 3) {
                if ((unsigned int)cur >= 3) {
                    if (cur != 4) {
                    } else {
                        goto cancel_blk;
                    }
                } else {
                    if (_DetachWeaponIfConfrictSelType(pSelType) == 0) {
                        _SetDetermModeSelType(pSelType);
                        XrgSoundSystemOk();
                    } else {
                        XrgSoundSystemNG();
                    }
                }
            } else {
                pSel->state = 6;
                XrgSoundSystemOk();
            }
        } else if (XrgPadIsBatu() != 0) {
            if (cur != 3) {
cancel_blk:
                pSel->state = 2;
                _TransitToOffSelect(pSelDat);
                XrgSoundSystemCancel();
            } else {
                _ResumeSelTypeOldCursor(pSelType);
                XrgSoundSystemCancel();
            }
        }
case1_end:
        break;
    case 2:
        ofs = pSel->ofsX;
        if (ofs < 0) {
            int t = ofs + 0x20;
            int t2 = (t > 0) ? 0 : t;
            pSel->ofsX = t2;
            ofs = t2;
            if (ofs >= 0) {
                pSel->state = 4;
            }
        } else {
            pSel->state = 4;
        }
        RgSelectRobotScreenPos(pSel->pRobot, (float)-ofs * 0.00390625f);
        break;
    case 3:
        ofs = pSel->ofsX;
        if (ofs >= -0xFF) {
            int t = ofs - 0x20;
            pSel->ofsX = t;
            if (t < -0x100) {
                pSel->ofsX = -0x100;
            }
            if (pSel->ofsX < -0xFF) {
                pSel->state = 5;
            }
        } else {
            pSel->state = 5;
        }
        _TransitToWeaponSelect(pSelDat);
        RgSelectRobotScreenPos(pSel->pRobot, (float)-pSel->ofsX * 0.00390625f);
        break;
    case 4:
        pSel->state = 0;
        RgPicListSetDrawEnable(pSel->pAgwsSelTop, 1);
        RgPicListSetDrawEnable(pSel->pWepSelTop, 0);
        _TransitToCharSelect(pSelDat);
        break;
    case 6:
    case 7:
        break;
    case 5:
        pSel->state = 1;
        RgPicListSetDrawEnable(pSel->pAgwsSelTop, 0);
        RgPicListSetDrawEnable(pSel->pWepSelTop, 1);
        _SetSelectorWepListDisp(pSel->pWepListDisp, &pSelDat->selType);
        break;
    default:
        RgError(D_00A56C58, D_00A56660, 0x7C3, state);
        break;
    }
#ifdef PORT_HOST
    xsgSelectMouse(pSel, pSelDat);
#endif
    _PassTimeSelectData(pSelDat, deltaTime);
    RgSelectRobotPassTime(pSel->pRobot, deltaTime);
    buf[0] = _GetSelectCharID(pSelDat);
    _GetSelectWeps(pSelDat, &buf[1], &buf[4]);
    RgSelectRobotSet(pSel->pRobot, buf);
}

/*
 * The picture handle RgPicListGetPic indexes out of a RgPicList (owned by
 * ov12/tu075, src/ov12/rg_piclist.c, RgPic tag not published yet). This
 * allocation only forwards it to RgPicSetAlpha and never dereferences it,
 * so it is passed as void *, matching src/ov12/rg_disp_wpn2p.h's own
 * convention for a foreign handle its own TU only forwards.
 */
extern void RgPicListDraw(RgPicList *pList, XrgPaint2D *paint);
extern void *RgPicListGetPic(RgPicList *pList, int index);
extern void RgPicSetAlpha(void *pic, int alpha);
extern void RgPicListSetOffset(RgPicList *pList, int ofsX, int ofsY);
extern void RgSelectRobotDisp(RgSelectRobot *pRobot);
extern void XrgPaint2DFlush(XrgPaint2D *paint);
extern void _DispWepSelOverlaps(XrgPaint2D *paint, RgBxx *pBxx, SelDat *pSelDat,
                                int ofsX, int ofsY);
extern void _DrawPlayerMode(XrgPaint2D *paint, RgBxx *pBxx, int playerMode);
extern void _DrawWepListDisp(WepListDisp *pDisp, XrgPaint2D *paint, int ofsX,
                             int ofsY);
extern void _SetCharSelDisp(RgPicList *pList, SelChar *pSelChar, int playerMode);
extern void _SetWepSelPicList(RgPicList *pList, SelDat *pSelDat);

void _Disp(RgSelectAGWS *pSel) {
    SelDat *pSelDat;

    if (pSel == 0) {
        assert_prog(D_00A568E0, D_00A56660, 0x7DA);
    }
    pSelDat = pSel->pSelDat;
    _SinPassTime();
    RgSelectRobotDisp(pSel->pRobot);
#ifdef PORT_HOST
    if (xsg_ui_modern()) {
        xsgSelectShow(pSel, pSelDat);
        return;
    }
#endif
    _DrawPlayerMode(pSel->paint, pSel->pBxx, _GetPlayerModeSelectData(pSelDat));
    _SetCharSelDisp(pSel->pAgwsSel, &pSelDat->selChar, _GetPlayerModeSelectData(pSelDat));
    _SetWepSelPicList(pSel->pWepSel, pSelDat);
    _DrawWepListDisp(pSel->pWepListDisp, pSel->paint, pSel->ofsX, pSel->ofsY);
    RgPicSetAlpha(RgPicListGetPic(pSel->pAgwsSelTop, 0), 3);
    RgPicSetAlpha(RgPicListGetPic(pSel->pWepSelTop, 0x19), 3);
    RgPicListDraw(pSel->pAgwsSelTop, pSel->paint);
    RgPicListDraw(pSel->pWepSelTop, pSel->paint);
    RgPicListSetOffset(pSel->pAgwsSel, pSel->ofsX, pSel->ofsY);
    RgPicListSetOffset(pSel->pWepSel, pSel->ofsX, pSel->ofsY);
    RgPicListDraw(pSel->pAgwsSel, pSel->paint);
    RgPicListDraw(pSel->pWepSel, pSel->paint);
    _DispWepSelOverlaps(pSel->paint, pSel->pBxx, pSelDat, pSel->ofsX, pSel->ofsY);
    XrgPaint2DFlush(pSel->paint);
}

extern RgFileSys *InstanceOfRgFileSys(void);
extern RgFileSysData *RgFileSysRead(RgFileSys *pSys, const char *pszName,
                                    const char *pszRoot);
extern void DisposeRgFileSysData_sub(RgFileSysData *pFile, const char *pszFile,
                                     int iLine);

/*
 * Opaque handle: CreateRgPicListFromBinary is defined by ov12/tu070
 * (src/ov12/rg_piclist.c), still INCLUDE_ASM there, and this call only
 * forwards its result, so an incomplete type is enough here.
 */
struct RgPicList;

extern struct RgPicList *CreateRgPicListFromBinary(struct RgBxx *pBxx, void *pData);

extern const char D_00A56928[]; /* "pBxx != NIL" */
extern const char D_00A56C90[]; /* "pszFileName != NIL" */
extern const char D_00A56CA8[]; /* "data\\nisimori\\" */

static struct RgPicList *_LoadPicList(const char *pszFileName, struct RgBxx *pBxx)
{
    RgFileSysData *pFile;
    struct RgPicList *pList;

    if (pBxx == 0) {
        assert_prog(D_00A56928, D_00A56660, 2052);
    }
    if (pszFileName == 0) {
        assert_prog(D_00A56C90, D_00A56660, 2053);
    }
    pFile = RgFileSysRead(InstanceOfRgFileSys(), pszFileName, D_00A56CA8);
    if (pFile == 0) {
        assert_prog(D_00A568C0, D_00A56660, 2056);
    }
    pList = CreateRgPicListFromBinary(pBxx, pFile->data);
    DisposeRgFileSysData_sub(pFile, D_00A56660, 2058);
    return pList;
}

/*
 * This TU's own declaration of CreateRgSelectRobot: _InitSelect forwards
 * its studio handle to it, while the accepted definition
 * (ov12/rg_select_robot.c) takes and ignores no argument at all.
 */
extern RgSelectRobot *CreateRgSelectRobot(RgDrawStudio *pStudio);
extern XrgPaint2D *CreateXrgPaint2D_sub(const char *source_file, int line);
extern RgDraw *InstanceOfRgDraw(void);
extern RgBxx *LoadRgBxx_sub(const char *pszName, const char *pszArchiveName,
                            int nMode);
extern RgDrawStudio *RgDrawGetStudio(RgDraw *pDraw, int screenIndex);
extern RgDrawView *RgDrawStudioGetView(RgDrawStudio *pStudio);
extern void RgPicListSetDrawEnable(RgPicList *pList, int enable);

extern const char D_00A56CB8[]; /* "select.bxx" */
extern const char D_00A56CC8[]; /* "cannot load select.bxx" */
extern const char D_00A56CE0[]; /* "agwsseltop.r2d" */
extern const char D_00A56CF0[]; /* "agwssel.r2d" */
extern const char D_00A56D00[]; /* "wepseltop.r2d" */
extern const char D_00A56D10[]; /* "wepsel.r2d" */

void _InitSelect(RgSelectAGWS *pSel) {
    RgBxx *pBxx;
    RgDrawStudio *pStudio;

    if (pSel == 0) {
        assert_prog(D_00A568E0, D_00A56660, 0x810);
    }
    pSel->state = 4;
    pSel->pSelDat = _CreateSelectData();
    pStudio = RgDrawGetStudio(InstanceOfRgDraw(), 0);
    pSel->pStudio = pStudio;
    _init_camera(RgDrawStudioGetView(pStudio));
    _set_camera(RgDrawStudioGetView(pSel->pStudio));
    pBxx = LoadRgBxx_sub(D_00A56CB8, D_00A56660, 0x827);
    pSel->pBxx = pBxx;
    if (pBxx == 0) {
        RgError(D_00A56CC8, D_00A56660, 0x829);
    }
    pSel->pAgwsSelTop = _LoadPicList(D_00A56CE0, pSel->pBxx);
    pSel->pAgwsSel = _LoadPicList(D_00A56CF0, pSel->pBxx);
    pSel->pWepSelTop = _LoadPicList(D_00A56D00, pSel->pBxx);
    pSel->pWepSel = _LoadPicList(D_00A56D10, pSel->pBxx);
    RgPicListSetOffset(pSel->pAgwsSelTop, 0, 0);
    RgPicListSetOffset(pSel->pAgwsSel, 0, 0);
    RgPicListSetOffset(pSel->pWepSelTop, 0, 0);
    RgPicListSetOffset(pSel->pWepSel, 0, 0);
    RgPicListSetDrawEnable(pSel->pAgwsSelTop, 1);
    RgPicListSetDrawEnable(pSel->pAgwsSel, 1);
    RgPicListSetDrawEnable(pSel->pWepSelTop, 0);
    RgPicListSetDrawEnable(pSel->pWepSel, 1);
    pSel->ofsY = 0;
    pSel->ofsX = 0;
    pSel->pWepListDisp = _CreateWepListDisp((int) pSel->pBxx);
    pSel->paint = CreateXrgPaint2D_sub(D_00A56660, 0x841);
    pSel->pRobot = CreateRgSelectRobot(pSel->pStudio);
    _SinInit();
}

extern const char D_00A568C0[]; /* "pData != NIL" */

/*
 * The per-character weapon-name record within pData's caller-owned buffer:
 * one WEP_NAME_LEN-byte slot per equip type (RG_EQUIP_TYPE_NUM), preceded by
 * WEP_NAME_LIST_OFFSET bytes this function does not touch. This function's
 * own byte-store pattern (charID*CHAR_WEP_RECORD_SIZE + i*WEP_NAME_LEN) is
 * this allocation's evidence for both strides.
 */
#define WEP_NAME_LEN 0x20
#define WEP_NAME_LIST_OFFSET 8
#define CHAR_WEP_RECORD_SIZE (RG_EQUIP_TYPE_NUM * WEP_NAME_LEN)

void InitRgSelectAGWSData(int *pData)
{
    unsigned char *pNames;
    unsigned int charID;
    unsigned int i;

    if (pData == 0) {
        assert_prog(D_00A568C0, D_00A56660, 2129);
    }
    pData[0] = 0;
    pData[1] = 1;
    pNames = (unsigned char *) pData + WEP_NAME_LIST_OFFSET;
    for (charID = 0; charID < 6; charID++) {
        for (i = 0; i < RG_EQUIP_TYPE_NUM; i++) {
            pNames[charID * CHAR_WEP_RECORD_SIZE + i * WEP_NAME_LEN] = 0;
        }
    }
}

extern const char D_00A568E0[]; /* "pSel != NIL" */
extern const char D_00A568C0[]; /* "pData != NIL" */

void RgSelectAGWSSetSelectData(RgSelectAGWS *pSel, void *pData)
{
    if (pSel == 0) {
        assert_prog(D_00A568E0, D_00A56660, 2143);
    }
    if (pData == 0) {
        assert_prog(D_00A568C0, D_00A56660, 2144);
    }
    _SetBaseSelectData(pSel->pSelDat, pData);
}

/*
 * _GetBaseSelectData (ov12, still INCLUDE_ASM) mirrors the accepted
 * _SetBaseSelectData(SelDat *, void *) shape above (RgSelectAGWSSetSelectData's
 * own counterpart call); declare it so this caller does not see an implicit
 * declaration.
 */
static void _GetBaseSelectData(SelDat *pSelDat, void *pData);

extern const char D_00A568E0[]; /* "pSel != NIL" */
extern const char D_00A568C0[]; /* "pData != NIL" */

void RgSelectAGWSGetSelectData(RgSelectAGWS *pSel, void *pData)
{
    if (pSel == 0) {
        assert_prog(D_00A568E0, D_00A56660, 2152);
    }
    if (pData == 0) {
        assert_prog(D_00A568C0, D_00A56660, 2153);
    }
    _SaveToBaseData(pSel->pSelDat);
    _GetBaseSelectData(pSel->pSelDat, pData);
}

extern const char D_00A56D20[]; /* "apCollects != NIL" */

int RgSelectAGWSGetCollectData(RgSelectAGWS *pSel, int *apCollects)
{
    SelDat *pSelDat;

    if (pSel == 0) {
        assert_prog(D_00A568E0, D_00A56660, 2169);
    }
    if (apCollects == 0) {
        assert_prog(D_00A56D20, D_00A56660, 2170);
    }
    pSelDat = pSel->pSelDat;
    _GetWepSelection(pSelDat, apCollects);
    return _GetSelectCharID(pSelDat);
}

void RgSelectAGWSSetMode(RgSelectAGWS *pSel, int mode)
{
    _SetPlayerModeSelectData(pSel->pSelDat, mode);
}

extern const char D_00A568E0[]; /* "pSel != NIL" */

int RgSelectAGWSIsEnd(RgSelectAGWS *pSel)
{
    int result;

    if (pSel == 0) {
        assert_prog(D_00A568E0, D_00A56660, 2194);
    }
    switch (pSel->state) {
    case 6:
        result = 1;
        break;
    case 7:
        result = 2;
        break;
    default:
        result = 0;
        break;
    }
    return result;
}

int RgSelectAGWSGetCharacter(RgSelectAGWS *pSel)
{
    if (pSel == 0) {
        assert_prog(D_00A568E0, D_00A56660, 2213);
    }
    return _GetSelectCharID(pSel->pSelDat);
}

void RgSelectAGWSGetWeapon(RgSelectAGWS *pSel, int *apCollects)
{
    if (pSel == 0) {
        assert_prog(D_00A568E0, D_00A56660, 2221);
    }
    _GetWepSelection(pSel->pSelDat, apCollects);
}

RgSelectAGWS *CreateRgSelectAGWS(void)
{
    RgSelectAGWS *pSel;

    pSel = RgHeapAlloc(InstanceOfRgHeap(), RG_SELECT_AGWS_SIZE, D_00A56660,
                       2231);
    _InitSelect(pSel);
    return pSel;
}

void DisposeRgSelectAGWS(RgSelectAGWS *pSel)
{
    if (pSel == 0) {
        assert_prog(D_00A568E0, D_00A56660, 2239);
    }
    _Destruct(pSel);
    RgHeapFree(InstanceOfRgHeap(), pSel, D_00A56660, 2241);
}

void RgSelectAGWSPassTime(RgSelectAGWS *pSel, float deltaTime)
{
    if (pSel == 0) {
        assert_prog(D_00A568E0, D_00A56660, 2249);
    }
    _PassTime(pSel, deltaTime);
}

void RgSelectAGWSDisp(RgSelectAGWS *pSel)
{
    if (pSel == 0) {
        assert_prog(D_00A568E0, D_00A56660, 2256);
    }
    _Disp(pSel);
}
