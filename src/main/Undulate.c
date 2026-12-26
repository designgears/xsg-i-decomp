#include "port/ps2_asm.h"
#include "common.h"

/*
 * TU-local declarations of main/tu273 (src/main/Undulate.c).
 */

#ifndef SRC_MAIN_UNDULATE_H
#define SRC_MAIN_UNDULATE_H

typedef struct LayoutHeader LayoutHeader;
struct UnduDataHeader;

/* Collision mode in the wall-attribute header. */
typedef struct UnduWallAttrHeader {
    unsigned char unmodeled_00[8];
    unsigned short flags;
} UnduWallAttrHeader;

/* Each wall-attribute table entry consists of two words. */
typedef union UnduWallAttributes {
    unsigned int words[2];
    unsigned long long bits;
} UnduWallAttributes;

typedef struct UnduVertex {
    float x;
    float y;
    float z;
} UnduVertex;

typedef struct UnduTriangle {
    unsigned short wallAttributeIndex;
    unsigned short unmodeled_02;
    float planeOffset;
    unsigned short vertexOffset[3];
    unsigned short normalOffset;
    unsigned char unmodeled_10[8];
} UnduTriangle;

typedef struct UnduResult {
    unsigned short *attribute;
    unsigned short *previousAttribute;
    short flags;
    short collisionType;
    unsigned char unmodeled_0c[8];
    float height;
    unsigned char unmodeled_18[8];
    UnduWallAttributes attributes;
} UnduResult;

typedef struct UnduGroupItem {
    unsigned char unmodeled_00[16];
} UnduGroupItem;

typedef struct UnduColiGroup {
    unsigned short firstIdentifier;
    unsigned short count;
    UnduGroupItem *items;
} UnduColiGroup;

typedef struct UnduColiRecord {
    unsigned short count;
    unsigned char unmodeled_02[2];
    struct UnduDataHeader *headers;
} UnduColiRecord;

typedef struct UnduColiTables {
    unsigned char type;
    unsigned char unmodeled_01[3];
    unsigned char *tables[5];
} UnduColiTables;

typedef struct UnduColiHead {
    unsigned char type;
    unsigned char directCount;
    unsigned char secondCount;
    unsigned char groupCount;
    struct UnduDataHeader *directHeaders;
    struct UnduDataHeader *secondHeaders;
    UnduColiGroup *groups;
    UnduColiRecord *records;
} UnduColiHead;

typedef struct UnduDataHeaderGroup {
    unsigned short firstIdentifier;
    unsigned short headerCount;
    float (*headers)[4];
} UnduDataHeaderGroup;

typedef struct UnduDataHeaderSubList {
    short headerCount;
    unsigned char unmodeled_02[2];
    struct UnduDataHeader *headers;
} UnduDataHeaderSubList;

typedef struct UnduDataHeaderIndex {
    unsigned char type;
    unsigned char firstCount;
    unsigned char secondCount;
    unsigned char groupCount;
    struct UnduDataHeader *firstHeaders;
    struct UnduDataHeader *secondHeaders;
    UnduDataHeaderGroup *groups;
    UnduDataHeaderSubList *subLists;
} UnduDataHeaderIndex;

typedef struct UnduGameLoopState {
    unsigned char unmodeled_00[0x10];
    unsigned int flags;
    unsigned char unmodeled_14[0x48];
    float attributeHeights[32];
} UnduGameLoopState;
extern UnduGameLoopState GameLoopState;

/* Per-map undulation (terrain height) work data. */
typedef struct UnduWork {
    unsigned char unmodeled_00[0x40];
    float sample[3];
    unsigned char unmodeled_4c[4];
    UnduWallAttrHeader *wallAttrHeader;
    int subCount;           /* 0x54: number of collision sub-primitives to test */
    unsigned char *vertexData;
    unsigned char *normalData;
    int subListOffset;      /* 0x60: byte offset of the first sub-primitive; entries are 0x18 bytes apart */
    UnduWallAttributes *wallAttributeTable;
    unsigned char unmodeled_68[8];
    float collisionPoint[3];
    unsigned char unmodeled_7c[4];
    float hitPoint[3];
    unsigned char unmodeled_8c[4];
    int hasCollisionPoint;
    float heightTolerance;
    float collisionHeight;
    unsigned short *collisionAttribute;
    unsigned char unmodeled_a0[2];
    unsigned char collisionType;
    unsigned char unmodeled_a3[5];
    UnduWallAttributes wallAttributes;
    unsigned long long wallAttributeMask;
    unsigned long long wallAttributeValue;
} UnduWork;

/* A collision header is 20 bytes; its identifier is compared by the search. */
typedef struct UnduDataHeader {
    unsigned short subCount;
    unsigned short identifier; /* +0x02 */
    unsigned char *vertexData;
    unsigned char *normalData;
    unsigned char *subList;
    UnduWallAttributes *wallAttributeTable;
} UnduDataHeader;

/* Fields of the per-query collision state, in its original byte order. */
/* The query is also the result passed by UnduCheck to
 * UnduCheckResultCheck. Both views share bytes0x00..0x27. */
typedef union UnduQueryPrefix {
    struct {
    unsigned short *attribute;
    unsigned short *previousAttribute;
    short flags;
    short collisionType;
    unsigned char crossCheckCountX;
    unsigned char crossCheckCountZ;
    unsigned char unmodeled_0e[2];
    float heightLimit;
    float height;
    UnduDataHeader *header;
    UnduWork *scratchpad;
    UnduWallAttributes attributes;
    } parameters;
    UnduResult result;
} UnduQueryPrefix;

typedef struct UnduQuery {
    UnduQueryPrefix prefix;
    unsigned char unmodeled_28[8];
    unsigned long long excludedAttributes;
    unsigned long long includedAttributes;
    float sample[3];
} UnduQuery;

#endif /* SRC_MAIN_UNDULATE_H */


extern unsigned char *CurrentColiHead;


int StudioEntrySkip = 0;

signed char FLAG_FRAME_60 = 0;

static float UnduCheckSub(UnduWork *work, int subOffset);


static int UnduCheckSubHeightCheck(UnduWork *work, int subOffset, float height);


float UnduCheck(float *sample, void *output, UnduQuery *query);

extern float UnduGet2(int flag, float x, float z);

#define UNDU_RELOCATE(field, base) \
    do { \
        if ((field) != 0) \
            (field) = (void *)((unsigned char *)(field) + (unsigned int)(base)); \
    } while (0)

#define UNDU_RELOCATE_HEADER(header, base) \
    do { \
        UNDU_RELOCATE((header)->vertexData, base); \
        UNDU_RELOCATE((header)->normalData, base); \
        UNDU_RELOCATE((header)->subList, base); \
        UNDU_RELOCATE((header)->wallAttributeTable, base); \
    } while (0)

#define UNDU_RELOCATE_HEADERS(header, list, count, index, base) \
    do { \
        (header) = (list); \
        for ((index) = 0; (index) < (count); (index)++, (header)++) \
            UNDU_RELOCATE_HEADER(header, base); \
    } while (0)

/*
 * Types 1 and 2 are walked through volatile pointers: the original reads every
 * pointer field again after its null test, and rereads each list head and count
 * after the stores. The type 0 table is read once per field.
 */
void UnduInit(unsigned char *data)
{
    UnduColiTables *flat = (UnduColiTables *)data;
    volatile UnduColiHead *head = (volatile UnduColiHead *)data;
    volatile UnduDataHeader *header;
    volatile UnduColiGroup *group;
    volatile UnduColiRecord *record;

    CurrentColiHead = data;
    if (data == 0)
        return;
    if (data[0] & 0x80)
        return;
    switch (data[0]) {
    case 0:
        UNDU_RELOCATE(flat->tables[0], data);
        UNDU_RELOCATE(flat->tables[1], data);
        UNDU_RELOCATE(flat->tables[2], data);
        UNDU_RELOCATE(flat->tables[3], data);
        UNDU_RELOCATE(flat->tables[4], data);
        break;
    case 1: {
        int i;

        UNDU_RELOCATE(head->directHeaders, data);
        UNDU_RELOCATE(head->secondHeaders, data);
        UNDU_RELOCATE(head->groups, data);
        UNDU_RELOCATE_HEADERS(header, head->directHeaders, head->directCount, i, data);
        UNDU_RELOCATE_HEADERS(header, head->secondHeaders, head->secondCount, i, data);
        break;
    }
    case 2: {
        int i;

        UNDU_RELOCATE(head->directHeaders, data);
        UNDU_RELOCATE(head->secondHeaders, data);
        UNDU_RELOCATE(head->groups, data);
        UNDU_RELOCATE_HEADERS(header, head->directHeaders, head->directCount, i, data);
        UNDU_RELOCATE_HEADERS(header, head->secondHeaders, head->secondCount, i, data);
        group = head->groups;
        for (i = 0; i < head->groupCount; i++, group++)
            UNDU_RELOCATE(group->items, data);
        if ((void *)&head->records != (void *)head->directHeaders) {
            UNDU_RELOCATE(head->records, data);
            record = head->records;
            while ((short)record->count >= 0) {
                UNDU_RELOCATE(record->headers, data);
                UNDU_RELOCATE_HEADERS(header, record->headers, (short)record->count, i, data);
                record++;
            }
        }
        break;
    }
    default:
        break;
    }
    data[0] |= 0x80;
}

static UnduDataHeader *UnduDataGetHeaderSub(UnduDataHeader *headers,
                                            unsigned int count,
                                            unsigned int identifier)
{
    unsigned int index;
    UnduDataHeader *header;

    if (identifier & 0x8000) {
        identifier &= 0x7fff;
        if (identifier < count)
            return &headers[identifier];
    } else {
        header = headers;
        for (index = 0; index < count; index++, header++) {
            if (header->identifier == identifier)
                return header;
        }
    }
    return 0;
}

LayoutHeader *UnduDataGetHeader(int map_index, int unit_index)
{
    UnduDataHeaderIndex *headerIndex;
    UnduDataHeaderGroup *group;
    UnduDataHeaderSubList *subList;
    float (*header)[4];
    unsigned int group_index;
    unsigned int header_index;
    int entry_index;
    unsigned int identifier;

    headerIndex = (UnduDataHeaderIndex *)CurrentColiHead;
    if (headerIndex == 0) {
        return 0;
    }
    if (headerIndex->type != 0x82) {
        return 0;
    }

    switch ((unsigned int)map_index & 0xff00) {
    case 0:
        return (LayoutHeader *)UnduDataGetHeaderSub(
            headerIndex->firstHeaders, headerIndex->firstCount,
            (unsigned int)unit_index);
    case 0x100:
        return (LayoutHeader *)UnduDataGetHeaderSub(
            headerIndex->secondHeaders, headerIndex->secondCount,
            (unsigned int)unit_index);
    case 0x200:
        group_index = (unsigned int)map_index & 0xff;
        group = headerIndex->groups;
        if (group_index < headerIndex->groupCount) {
            group = &group[group_index];
            if ((unit_index & 0x8000) != 0) {
                header_index = (unsigned int)unit_index & 0x7fff;
                if (header_index < group->headerCount) {
                    return (LayoutHeader *)&group->headers[header_index];
                }
                return 0;
            }
            header = group->headers;
            identifier = group->firstIdentifier;
            for (entry_index = 0; entry_index < group->headerCount;
                 entry_index++, header++, identifier++) {
                if (identifier == (unsigned int)unit_index) {
                    return (LayoutHeader *)header;
                }
            }
        }
        break;
    case 0x300:
        if ((void *)&headerIndex->subLists != (void *)headerIndex->firstHeaders) {
            subList = headerIndex->subLists;
            for (; subList->headerCount >= 0; subList++) {
                if (((unsigned int)map_index & 0xff) == 0) {
                    return (LayoutHeader *)UnduDataGetHeaderSub(
                        subList->headers,
                        (unsigned int)(int)subList->headerCount,
                        (unsigned int)unit_index);
                }
                map_index--;
            }
        }
        break;
    default:
        break;
    }
    return 0;
}

void UnduParamInit(UnduQuery *query)
{
    unsigned char crossCheckCount = 16;
    UnduWork *scratchpad = (UnduWork *)0x70000000;

    query->prefix.result.attribute = 0;
    query->prefix.result.previousAttribute = 0;
    query->prefix.result.flags = 0;
    query->prefix.result.collisionType = 0;
    query->prefix.parameters.crossCheckCountX = crossCheckCount;
    query->prefix.parameters.crossCheckCountZ = crossCheckCount;
    query->prefix.parameters.heightLimit = 1.0f;
    query->prefix.result.height = -1000.0f;
    query->prefix.parameters.header = 0;
    query->prefix.parameters.scratchpad = scratchpad;
    query->prefix.result.attributes.bits = 0;
    query->excludedAttributes = 0;
    query->includedAttributes = 1;
}

#ifdef PORT_HOST
/* EE FPU arithmetic (no Inf/NaN: exponent 255 reads as +-FLT_MAX, results saturate). */
#define EE_FMAX 3.40282347e38f
static float ee_f(float x)
{
    unsigned u;
    __builtin_memcpy(&u, &x, 4);
    if ((u & 0x7f800000u) == 0x7f800000u)
        return (u & 0x80000000u) ? -EE_FMAX : EE_FMAX;
    if ((u & 0x7f800000u) == 0)
        return (u & 0x80000000u) ? -0.0f : 0.0f;
    return x;
}
/* A double to a single: toward zero, as everything on the EE but a division */
static float ee_cut(double v)
{
    volatile float f;
    float r;
    if (v > EE_FMAX) return EE_FMAX;
    if (v < -EE_FMAX) return -EE_FMAX;
    f = (float)v;               /* stored: a single, whatever the FPU keeps */
    r = f;
    if (__builtin_fabs((double)r) > __builtin_fabs(v)) {
        unsigned u;
        __builtin_memcpy(&u, &r, 4);
        --u;
        __builtin_memcpy(&r, &u, 4);
    }
    return ee_f(r);
}
static float ee_mul(float a, float b) { return ee_cut((double)ee_f(a) * (double)ee_f(b)); }
/* The EE adds without IEEE's guard bits: of the smaller operand, shifted to the exponent of the other, only one bit
   below the other's last one takes part.  With a - b that is not the same as the exact sum cut off, and rooms put
   the player exactly on the floor's edges, where that last bit decides (#3):
     MC_KUK12's door (1, -7), on the edge between two triangles: +9.5e-7 when cut off, 0 on the EE.  With the first she
     stood on neither of them, and nothing could move her any more;
     MC_KAS06's side door (6.5, -8.85): 0 both ways, +4.8e-7 with the bits an x87 keeps between the operations. */
static float ee_add(float a, float b)
{
    unsigned x, y;
    int d;

    a = ee_f(a);
    b = ee_f(b);
    __builtin_memcpy(&x, &a, 4);
    __builtin_memcpy(&y, &b, 4);
    d = (int)(x >> 23 & 255) - (int)(y >> 23 & 255);
    if (d > 0)
        y &= d >= 25 ? 0x80000000u : 0xffffffffu << (d - 1);
    else if (d < 0)
        x &= d <= -25 ? 0x80000000u : 0xffffffffu << (-d - 1);
    __builtin_memcpy(&a, &x, 4);
    __builtin_memcpy(&b, &y, 4);
    return ee_cut((double)a + (double)b);
}
static float ee_sub(float a, float b) { return ee_add(a, -b); }
static float ee_div(float a, float b)
{
    a = ee_f(a);
    b = ee_f(b);
    if (b == 0.0f)
        return (__builtin_signbit(a) != 0) != (__builtin_signbit(b) != 0) ? -EE_FMAX : EE_FMAX;
    if (__builtin_fabs((double)a) > __builtin_fabs((double)b) * EE_FMAX)
        return (a < 0.0f) != (b < 0.0f) ? -EE_FMAX : EE_FMAX;
    return ee_f((float)((double)a / (double)b));
}
static float ee_height(const UnduTriangle *triangle, const UnduVertex *normal, const float *point)
{
    return ee_div(ee_sub(ee_sub(triangle->planeOffset, ee_mul(normal->x, point[0])), ee_mul(normal->z, point[2])), normal->y);
}
/* On which side of an edge a point is; the operations and their order are the EE program's.  They lose less than 2^-23
   each of a sum no larger than that of the six products' sizes, so doubles know the sign everywhere but right on an
   edge: a room's whole floor goes through here, several times a frame. */
static float ee_orient(float x0, float z0, float x1, float z1, float x2, float z2)
{
    double a = (double)x0 * z1, b = (double)x1 * z2, c = (double)x2 * z0;
    double d = (double)x0 * z2, e = (double)x1 * z0, f = (double)x2 * z1;
    double size = __builtin_fabs(a) + __builtin_fabs(b) + __builtin_fabs(c) + __builtin_fabs(d) + __builtin_fabs(e) + __builtin_fabs(f);
    float s;

    if (size < 1e38) {      /* nothing saturates; no NaN */
        double sum = a + b + c - d - e - f, slack = size * (1.0 / 262144) + 1e-43;

        if (sum > slack || sum < -slack)
            return (float)sum;
    }
    s = ee_add(ee_mul(x0, z1), ee_mul(x1, z2));
    s = ee_add(s, ee_mul(x2, z0));
    s = ee_sub(s, ee_mul(x0, z2));
    s = ee_sub(s, ee_mul(x1, z0));
    return ee_sub(s, ee_mul(x2, z1));
}
#endif

static float UnduCheckSub(UnduWork *work, int subOffset)
{
    UnduTriangle *triangle = (UnduTriangle *)subOffset;
    UnduVertex *vertexA = (UnduVertex *)(work->vertexData + triangle->vertexOffset[0]);
    UnduVertex *vertexB = (UnduVertex *)(work->vertexData + triangle->vertexOffset[1]);
    UnduVertex *vertexC = (UnduVertex *)(work->vertexData + triangle->vertexOffset[2]);
    float *point = work->hitPoint;
    UnduVertex *normal;
    float edgeAB;
    float edgeBC;
    float edgeCA;
    float height;
    float high;
    float low;
    float highLimit;
    unsigned int flags;
    int inside;
    float py;
    float margin;

#ifdef PORT_HOST
    edgeAB = ee_orient(point[0], point[2], vertexA->x, vertexA->z, vertexB->x, vertexB->z);
    if (edgeAB > 0.0f)
        return -1000.0f;
    edgeBC = ee_orient(point[0], point[2], vertexB->x, vertexB->z, vertexC->x, vertexC->z);
    edgeCA = ee_orient(point[0], point[2], vertexC->x, vertexC->z, vertexA->x, vertexA->z);
#else
    edgeAB = point[0] * vertexA->z + vertexA->x * vertexB->z + vertexB->x * point[2]
           - point[0] * vertexB->z - vertexA->x * point[2] - vertexB->x * vertexA->z;
    edgeBC = point[0] * vertexB->z + vertexB->x * vertexC->z + vertexC->x * point[2]
           - point[0] * vertexC->z - vertexB->x * point[2] - vertexC->x * vertexB->z;
    edgeCA = point[0] * vertexC->z + vertexC->x * vertexA->z + vertexA->x * point[2]
           - point[0] * vertexA->z - vertexC->x * point[2] - vertexA->x * vertexC->z;
#endif
    if (edgeAB <= 0.0f && edgeBC <= 0.0f && edgeCA <= 0.0f) {
        normal = (UnduVertex *)(work->normalData + triangle->normalOffset);
#ifdef PORT_HOST
        /* The EE FPU has no infinities or NaNs: an operand with exponent 255 is +-FLT_MAX, and
           every result saturates to +-FLT_MAX (x / 0 too, sign = sign(x) ^ sign(0)).  The
           camera-area mesh of MC_UTK05 stores a single normal of all-ones words (NaN on the host):
           on a PS2 the plane solve gives a finite height and the triangle is found, so the camera
           knows which area the player is in; here every height was NaN, no area was found, the
           camera stayed at its default spot looking at the floor, and the room showed as a flat
           grey screen with only the radar (#3). */
        height = ee_height(triangle, normal, point);
#else
        height = (triangle->planeOffset - normal->x * point[0] - normal->z * point[2]) / normal->y;
#endif
        flags = work->wallAttrHeader->flags;
        if (flags & 0x400) {
            inside = 0;
            low = vertexA->y;
            high = vertexA->y;
            if (vertexB->y < vertexA->y)
                low = vertexB->y;
            if (vertexC->y < low)
                low = vertexC->y;
            margin = work->heightTolerance;
            low += margin;
            if (high < vertexB->y)
                high = vertexB->y;
            if (high < vertexC->y)
                high = vertexC->y;
            highLimit = high - margin;
            py = point[1];
            if (flags & 0x10) {
                if (highLimit < py) {
                    if (flags & 0x800)
                        inside = 1;
                    else if (py < low)
                        inside = 1;
                }
            } else {
                if (!(flags & 0x800))
                    inside = 1;
                else if (highLimit < py)
                    inside = 1;
            }
            if (inside == 0)
                return -1000.0f;
        }
        return height;
    }
    return -1000.0f;
}

static int UnduCheckSubHeightCheck(UnduWork *work, int subOffset, float height)
{
    UnduTriangle *triangle = (UnduTriangle *)subOffset;
    unsigned short flags = work->wallAttrHeader->flags;
    unsigned int attributes;
    unsigned short *attribute = &triangle->wallAttributeIndex;
    float sampleHeight;
    float tolerance;
    float upperHeight;
    float boundedPreviousHeight;
    float previousHeight;
    int status;

    if (work->wallAttributeTable != 0)
        attributes = work->wallAttributeTable[triangle->wallAttributeIndex].words[0];
    else
        attributes = triangle->wallAttributeIndex;
    if ((flags & 0x20) && (attributes & 0xe000) == 0x4000)
        height = GameLoopState.attributeHeights[(attributes & 0x1f00) >> 8];
    status = 0;
    if (flags & 0x10) {
        sampleHeight = work->hitPoint[1];
        tolerance = work->heightTolerance;
        if (sampleHeight - tolerance < height && height < sampleHeight + tolerance) {
            upperHeight = sampleHeight + tolerance;
            status = 1;
            if (upperHeight < work->collisionHeight)
                status = 2;
        } else if (flags & 0x800) {
            boundedPreviousHeight = work->collisionHeight;
            if (boundedPreviousHeight == -1000.0f || height < sampleHeight + tolerance)
                status = 1;
            else if (height < boundedPreviousHeight)
                status = 1;
        }
    } else if (flags & 0x800) {
        if (height <= work->hitPoint[1] + work->heightTolerance)
            status = 1;
    } else {
        previousHeight = work->collisionHeight;
        if (previousHeight == -1000.0f || height < work->hitPoint[1] + work->heightTolerance)
            status = 1;
        else if (height < previousHeight)
            status = 2;
    }
    if (status != 0) {
        if (status == 2 || work->collisionHeight < height) {
            work->collisionHeight = height;
            work->collisionAttribute = attribute;
            status = 2;
        }
    }
    return status;
}

static void UnduCheckSubCheckAll(UnduWork *work) {
    int subOffset;
    int entryOffset;
    int i;
    float height;

    subOffset = work->subListOffset;
    for (i = 0; i < work->subCount; i++) {
        height = UnduCheckSub(work, subOffset);
        entryOffset = subOffset;
        subOffset += 0x18;
        if (height != -1000.0f) {
            UnduCheckSubHeightCheck(work, entryOffset, height);
        }
    }
}

static int CheckWallAttr(UnduWork *work, const unsigned short *wallAttribute)
{
    unsigned short attributeIndex;
    unsigned long long attributes;
    int wallMode;
    unsigned int wallModeMask;
    UnduWallAttributes *attributeTable;
    UnduWallAttributes *tableEntry;
    UnduWallAttributes *selectedAttributes;

    attributeTable = work->wallAttributeTable;
    if (attributeTable != 0) {
        attributeIndex = *wallAttribute;
        selectedAttributes = &work->wallAttributes;
        tableEntry = &attributeTable[attributeIndex];
        selectedAttributes->words[0] = tableEntry->words[0];
        selectedAttributes->words[1] = tableEntry->words[1];
    } else {
        work->wallAttributes.bits = *wallAttribute;
    }
    attributes = work->wallAttributes.bits;
    if ((attributes & work->wallAttributeMask) == work->wallAttributeValue) {
        return 1;
    }
    if ((attributes & 7) != 0) {
        wallModeMask = 0;
        wallMode = work->wallAttrHeader->flags & 0x300;
        switch (wallMode) {
        case 0x100:
            wallModeMask = 1;
            break;
        case 0x200:
            wallModeMask = 2;
            break;
        case 0x300:
            wallModeMask = 4;
            break;
        default:
            break;
        }
        if ((attributes & wallModeMask) != 0) {
            return 1;
        }
    }
    return 0;
}

extern float atan2f(float y, float x);
extern float xglSin(float x);
extern float xglCos(float x);
extern const float D_004DC3B4[];
extern float D_004D8804;
extern float D_004D8808;
extern float D_004D880C;
extern float D_004D8810;
extern float D_004D8814;
extern float D_004D8818;
#ifdef PORT_HOST
#define UNDU_ORIENT ee_orient
#else
#define UNDU_ORIENT(x0, z0, x1, z1, x2, z2) \
    ((x0) * (z1) + (x1) * (z2) + (x2) * (z0) - (x0) * (z2) - (x1) * (z0) - (x2) * (z1))
#endif
static __inline__ int unduSlopeBits(const float *value)
{
    int bits;

    __builtin_memcpy(&bits, value, 4);
    return bits;
}
typedef struct UnduTriangleUp {
    unsigned short wallAttributeIndex;
    unsigned short unmodeled_02;
    float planeOffset;
    unsigned short vertexOffset[3];
    unsigned short normalOffset;
    short neighbor[3];
    unsigned char unmodeled_16[2];
} UnduTriangleUp;
typedef struct UnduQueryParametersUp {
    unsigned short *attribute;
    unsigned short *previousAttribute;
    short flags;
    short collisionType;
    unsigned char crossCheckCountX;
    unsigned char crossCheckCountZ;
    unsigned char unmodeled_0e[2];
    float heightLimit;
    float height;
    UnduDataHeader *header;
    UnduWork *scratchpad;
    UnduWallAttributes attributes;
} UnduQueryParametersUp;
typedef struct UnduWorkUp {
    unsigned char unmodeled_00[0x40];
    float sample[3];
    unsigned char unmodeled_4c[4];
    UnduWallAttrHeader *wallAttrHeader;
    int subCount;
    unsigned char *vertexData;
    unsigned char *normalData;
    int subListOffset;
    UnduWallAttributes *wallAttributeTable;
    unsigned char unmodeled_68[8];
    float collisionPoint[3];
    unsigned char unmodeled_7c[4];
    float hitPoint[3];
    unsigned char unmodeled_8c[4];
    int hasCollisionPoint;
    float heightTolerance;
    float collisionHeight;
    unsigned short *collisionAttribute;
    unsigned char crossCheckCountX;
    unsigned char crossCheckCountZ;
    unsigned char collisionType;
    unsigned char unmodeled_a3[5];
    UnduWallAttributes wallAttributes;
    unsigned long long wallAttributeMask;
    unsigned long long wallAttributeValue;
} UnduWorkUp;

#ifdef PORT_HOST
/* The step leaves the triangle but no edge test fired: each wants the start inside the edge it is crossed at.  A
   start a hair outside one edge's line (still inside by the rounded test of the triangle she came from) and a target
   outside it too fire none of them, and the step was refused whole.  cf3130's door to cf3140: she slid along the
   0.22-wide strip's straight left wall to 8e-5 outside it, the next triangle's wall slants by 0.0013, and she ran on
   the spot.  Over a shared edge: on into that triangle.  At a wall: the target back inside its line, by that
   hair and no more (more than 1 cm out is no hair: refused as before). */
static int UnduCrossHair(UnduWorkUp *work, UnduTriangleUp **triangle, const UnduVertex *const v[3], const float hit[3])
{
    float *hitPoint = work->hitPoint;
    float *start = work->collisionPoint;
    int j;

    for (j = 0; j < 3; j++) {
        const UnduVertex *a = v[j], *b = v[(j + 1) % 3];
        double gx = (double)a->z - b->z, gz = (double)b->x - a->x, len = __builtin_sqrt(gx * gx + gz * gz), out;
        short next = (*triangle)->neighbor[j];

        if (hit[j] <= 0.0f || len == 0.0
            || UNDU_ORIENT(start[0], start[2], a->x, a->z, b->x, b->z) <= 0.0f)
            continue;
        if (next != -1) {
            UnduTriangleUp *neighbor = (UnduTriangleUp *)(work->subListOffset + next);
            if (CheckWallAttr((UnduWork *)work, &neighbor->wallAttributeIndex) == 0) {
                *triangle = neighbor;
                return 1;
            }
        }
        out = hit[j] / len;
        if (out > 0.01)
            return 0;
        hitPoint[0] = (float)(hitPoint[0] - gx / len * (out + 1e-4));
        hitPoint[2] = (float)(hitPoint[2] - gz / len * (out + 1e-4));
        return 1;
    }
    return 0;
}
#endif

static void UnduCheckSubCrossCheck(UnduWorkUp *work, UnduQuery *query, int subOffset)
{
    UnduTriangleUp *triangle = (UnduTriangleUp *)subOffset;
    UnduQueryParametersUp *parameters = (UnduQueryParametersUp *)&query->prefix.parameters;
    UnduTriangleUp *neighbor;
    UnduVertex *vertexA;
    UnduVertex *vertexB;
    UnduVertex *vertexC;
    UnduVertex *edgeStart;
    UnduVertex *edgeEnd;
    float moveSlope;
    float edgeSlope;
    UnduVertex *normal;
    float *move;
    float edgeAB;
    float edgeBC;
    float edgeCA;
    float edgeQ;
    float sideStart;
    float sideEnd;
    float low;
    float high;
    float margin;
    float py;
    float highLimit;
    float lowZ;
    float highZ;
    float lowX;
    float highX;
    float dx;
    float moveDx;
    float dz;
    float moveDz;
    float edgeDx;
    float edgeDz;
    float crossX;
    float crossZ;
    float moveDistance;
    float distance;
    float scale;
    float crossLength;
    float angle;
    float moveAngle;
    float turn;
    float flipped;
    float *hitPoint = work->hitPoint;
    float *collisionPoint = work->collisionPoint;
    float cx;
    float cz;
    float startX;
    float startZ;
    int status;
    int inside;
    int mode;
    unsigned int flags;

    work->crossCheckCountX = parameters->crossCheckCountX;
    if (work->crossCheckCountX != 0) {
        float nearZeroMax;
        float nearZeroMin;

        nearZeroMin = -0.01f;
        nearZeroMax = 0.01f;

        do {
            vertexC = 0;
            vertexB = 0;
            vertexA = 0;
            status = 0;
            work->crossCheckCountZ = parameters->crossCheckCountZ;
            if (work->crossCheckCountZ != 0) {
                do {
                    vertexA = (UnduVertex *)(work->vertexData + triangle->vertexOffset[0]);
                    vertexB = (UnduVertex *)(work->vertexData + triangle->vertexOffset[1]);
                    vertexC = (UnduVertex *)(work->vertexData + triangle->vertexOffset[2]);
                    edgeAB = UNDU_ORIENT(hitPoint[0], hitPoint[2], vertexA->x, vertexA->z, vertexB->x, vertexB->z);
                    edgeBC = UNDU_ORIENT(hitPoint[0], hitPoint[2], vertexB->x, vertexB->z, vertexC->x, vertexC->z);
                    edgeCA = UNDU_ORIENT(hitPoint[0], hitPoint[2], vertexC->x, vertexC->z, vertexA->x, vertexA->z);
                    if (edgeAB <= 0.0f && edgeBC <= 0.0f && edgeCA <= 0.0f) {
                        flags = (unsigned short)parameters->flags;
                        inside = 0;
                        if (flags & 0x400) {
                            low = vertexA->y;
                            high = vertexA->y;
                            if (vertexA->y > vertexB->y)
                                low = vertexB->y;
                            if (vertexC->y < low)
                                low = vertexC->y;
                            margin = work->heightTolerance;
                            low += margin;
                            if (high < vertexB->y)
                                high = vertexB->y;
                            if (high < vertexC->y)
                                high = vertexC->y;
                            py = hitPoint[1];
                            highLimit = high - margin;
                            if (flags & 0x10) {
                                if (highLimit < py) {
                                    if (flags & 0x800)
                                        inside = 1;
                                    else if (low > py)
                                        inside = 1;
                                }
                            } else {
                                if (!(flags & 0x800) || highLimit < py)
                                    inside = 1;
                            }
                        } else {
                            inside = 1;
                        }
                        if (inside == 1) {
                            normal = (UnduVertex *)(work->normalData + triangle->normalOffset);
                            status = 4;
                            UnduCheckSubHeightCheck((UnduWork *)work, (int)triangle,
                                (triangle->planeOffset - normal->x * work->hitPoint[0]
                                    - normal->z * work->hitPoint[2]) / normal->y);
                            break;
                        }
                    }
                    edgeQ = UNDU_ORIENT(collisionPoint[0], collisionPoint[2], vertexA->x, vertexA->z, vertexB->x, vertexB->z);
                    if (edgeQ <= 0.0f && edgeAB >= 0.0f && (edgeQ != 0.0f || edgeAB != 0.0f)) {
                        sideStart = UNDU_ORIENT(vertexA->x, vertexA->z, collisionPoint[0], collisionPoint[2],
                                                hitPoint[0], hitPoint[2]);
                        sideEnd = UNDU_ORIENT(vertexB->x, vertexB->z, collisionPoint[0], collisionPoint[2],
                                              hitPoint[0], hitPoint[2]);
                        if ((sideStart <= 0.0f && sideEnd >= 0.0f) || (sideStart >= 0.0f && sideEnd <= 0.0f)) {
                            if (triangle->neighbor[0] == -1) {
                                status = 1;
                                break;
                            }
                            neighbor = (UnduTriangleUp *)(work->subListOffset + triangle->neighbor[0]);
                            if (CheckWallAttr((UnduWork *)work, &neighbor->wallAttributeIndex) != 0) {
                                status = 0x101;
                                break;
                            }
                            triangle = neighbor;
                            continue;
                        }
                    }
                    edgeQ = UNDU_ORIENT(collisionPoint[0], collisionPoint[2], vertexB->x, vertexB->z, vertexC->x, vertexC->z);
                    if (edgeQ <= 0.0f && edgeBC >= 0.0f && (edgeQ != 0.0f || edgeBC != 0.0f)) {
                        sideStart = UNDU_ORIENT(vertexB->x, vertexB->z, collisionPoint[0], collisionPoint[2],
                                                hitPoint[0], hitPoint[2]);
                        sideEnd = UNDU_ORIENT(vertexC->x, vertexC->z, collisionPoint[0], collisionPoint[2],
                                              hitPoint[0], hitPoint[2]);
                        if ((sideStart <= 0.0f && sideEnd >= 0.0f) || (sideStart >= 0.0f && sideEnd <= 0.0f)) {
                            if (triangle->neighbor[1] == -1) {
                                status = 2;
                                break;
                            }
                            neighbor = (UnduTriangleUp *)(work->subListOffset + triangle->neighbor[1]);
                            if (CheckWallAttr((UnduWork *)work, &neighbor->wallAttributeIndex) != 0) {
                                status = 0x102;
                                break;
                            }
                            triangle = neighbor;
                            continue;
                        }
                    }
                    edgeQ = UNDU_ORIENT(collisionPoint[0], collisionPoint[2], vertexC->x, vertexC->z, vertexA->x, vertexA->z);
                    if (edgeQ <= 0.0f && edgeCA >= 0.0f && (edgeQ != 0.0f || edgeCA != 0.0f)) {
                        sideStart = UNDU_ORIENT(vertexC->x, vertexC->z, collisionPoint[0], collisionPoint[2],
                                                hitPoint[0], hitPoint[2]);
                        sideEnd = UNDU_ORIENT(vertexA->x, vertexA->z, collisionPoint[0], collisionPoint[2],
                                              hitPoint[0], hitPoint[2]);
                        if ((sideStart <= 0.0f && sideEnd >= 0.0f) || (sideStart >= 0.0f && sideEnd <= 0.0f)) {
                            if (triangle->neighbor[2] == -1) {
                                status = 3;
                                break;
                            }
                            neighbor = (UnduTriangleUp *)(work->subListOffset + triangle->neighbor[2]);
                            if (CheckWallAttr((UnduWork *)work, &neighbor->wallAttributeIndex) != 0) {
                                status = 0x103;
                                break;
                            }
                            triangle = neighbor;
                            continue;
                        }
                    }
#ifdef PORT_HOST
                    {
                        const UnduVertex *const corners[3] = { vertexA, vertexB, vertexC };
                        const float hit[3] = { edgeAB, edgeBC, edgeCA };
                        if (UnduCrossHair(work, &triangle, corners, hit))
                            continue;
                    }
#endif
                    break;
                } while (--work->crossCheckCountZ != 0);
            }
            if (status == 0 || status == 4)
                break;
            work->collisionType = status;
            if ((status & 0xff00) == 0) {
                if (parameters->flags & 0x28) {
                    UnduCheckSubCheckAll((UnduWork *)work);
                    if (work->collisionAttribute != 0) {
                        if (CheckWallAttr((UnduWork *)work, work->collisionAttribute) == 0) {
                            if (parameters->flags & 8) {
                                if (work->hitPoint[1] > work->collisionHeight)
                                    break;
                            } else if (work->collisionHeight > work->hitPoint[1] - work->heightTolerance
                                       && work->collisionHeight < work->hitPoint[1] + work->heightTolerance) {
                                break;
                            }
                        }
                        work->collisionAttribute = 0;
                        work->collisionHeight = -1000.0f;
                    }
                }
            }
            mode = parameters->flags & 7;
            status &= 0xff;
            switch (mode) {
            case 2:
                moveDistance = 0.0f;
                moveAngle = 0.0f;
                angle = 0.0f;
                move = (float *)work->hasCollisionPoint;
                if (move != 0) {
                    moveAngle = atan2f(move[0], move[2]);
                    moveDistance = __builtin_sqrtf(move[0] * move[0] + move[2] * move[2]);
                }
                switch (status) {
                case 1:
                    angle = atan2f(vertexB->x - vertexA->x, vertexB->z - vertexA->z);
                    break;
                case 2:
                    angle = atan2f(vertexC->x - vertexB->x, vertexC->z - vertexB->z);
                    break;
                case 3:
                    angle = atan2f(vertexA->x - vertexC->x, vertexA->z - vertexC->z);
                    break;
                }
                turn = angle - moveAngle;
                while (turn < -1.5707964f)
                    turn += 6.2831855f;
                flipped = turn - 3.1415927f;
                if (0.0f > turn)
                    turn = -turn;
                if (flipped < 0.0f)
                    flipped = -flipped;
                if (turn > flipped) {
                    angle += 3.1415927f;
                    turn = flipped;
                }
                distance = moveDistance * xglCos(turn);
                if (work->hasCollisionPoint != 0) {
                    hitPoint[0] = work->collisionPoint[0] + xglSin(angle) * distance;
                    hitPoint[2] = work->collisionPoint[2] + xglCos(angle) * distance;
                }
                triangle = (UnduTriangleUp *)subOffset;
                status = 0;
                break;
            case 3:
                edgeStart = 0;
                edgeEnd = 0;
                switch (status) {
                case 1:
                    edgeStart = vertexA;
                    edgeEnd = vertexB;
                    break;
                case 2:
                    edgeStart = vertexB;
                    edgeEnd = vertexC;
                    break;
                case 3:
                    edgeStart = vertexC;
                    edgeEnd = vertexA;
                    break;
                }
                cx = collisionPoint[0];
                cz = collisionPoint[2];
                startX = edgeStart->x;
                startZ = edgeStart->z;
                moveDx = hitPoint[0] - cx;
                highZ = hitPoint[2];
                moveDz = hitPoint[2] - cz;
                if (moveDx > nearZeroMin && moveDx < nearZeroMax)
                    moveSlope = 0.0f;
                else if (nearZeroMin < moveDz && moveDz < nearZeroMax)
                    moveSlope = D_004DC3B4[0];
                else
                    moveSlope = moveDz / moveDx;
                edgeDx = edgeEnd->x - startX;
                edgeDz = edgeEnd->z - startZ;
                if (nearZeroMin < edgeDx && edgeDx < nearZeroMax)
                    edgeSlope = 0.0f;
                else if (nearZeroMin < edgeDz && edgeDz < nearZeroMax)
                    edgeSlope = D_004DC3B4[0];
                else
                    edgeSlope = edgeDz / edgeDx;
                if (unduSlopeBits(&moveSlope) == 0) {
                    if (unduSlopeBits(&edgeSlope) == 0) {
                        lowZ = highZ;
                        highZ = startZ;
                        crossX = startX;
                        if (startZ < lowZ) {
                            highZ = lowZ;
                            lowZ = startZ;
                        }
                        if (edgeEnd->z < highZ)
                            highZ = edgeEnd->z;
                        if (highZ < lowZ)
                            highZ = lowZ;
                        crossZ = highZ;
                    } else {
                        crossX = collisionPoint[0];
                        crossZ = edgeSlope * (collisionPoint[0] - startX) + startZ;
                    }
                } else if (unduSlopeBits(&edgeSlope) == 0) {
                    crossX = startX;
                    crossZ = moveSlope * (startX - collisionPoint[0]) + collisionPoint[2];
                } else if (unduSlopeBits(&moveSlope) == 0x80000000) {
                    if (unduSlopeBits(&edgeSlope) == 0x80000000) {
                        highX = startX;
                        lowX = hitPoint[0];
                        if (startX < hitPoint[0]) {
                            highX = hitPoint[0];
                            lowX = startX;
                        }
                        if (highX > edgeEnd->x)
                            highX = edgeEnd->x;
                        if (highX < lowX)
                            highX = lowX;
                        crossX = highX;
                        crossZ = startZ;
                    } else {
                        crossX = (collisionPoint[2] - startZ) / edgeSlope + startX;
                        crossZ = collisionPoint[2];
                    }
                } else if (unduSlopeBits(&edgeSlope) == 0x80000000) {
                    crossX = (startZ - collisionPoint[2]) / moveSlope + collisionPoint[0];
                    crossZ = startZ;
                } else {
                    crossX = (edgeSlope * startX - startZ
                              - moveSlope * collisionPoint[0] + collisionPoint[2])
                        / (edgeSlope - moveSlope);
                    crossZ = moveSlope * (crossX - collisionPoint[0]) + collisionPoint[2];
                }
                dx = crossX - collisionPoint[0];
                dz = crossZ - collisionPoint[2];
                crossLength = __builtin_sqrtf(dx * dx + dz * dz);
                dx = hitPoint[0] - collisionPoint[0];
                dz = hitPoint[2] - collisionPoint[2];
                scale = (crossLength - 0.001f) / __builtin_sqrtf(dx * dx + dz * dz);
                status = 4;
                work->collisionAttribute = &triangle->wallAttributeIndex;
                normal = (UnduVertex *)(work->normalData + triangle->normalOffset);
                crossX = collisionPoint[0] + dx * scale;
                crossZ = collisionPoint[2] + dz * scale;
                work->hitPoint[2] = crossZ;
                work->hitPoint[0] = crossX;
                work->hitPoint[1] = work->collisionHeight = (triangle->planeOffset - normal->x * work->hitPoint[0]
                                     - normal->z * work->hitPoint[2]) / normal->y;
                break;
            case 1:
            default:
                status = 4;
                break;
            }
            if (status == 4)
                break;
        } while (--work->crossCheckCountX != 0);
    }
    if (work->crossCheckCountX == 0) {
        work->collisionAttribute = (unsigned short *)subOffset;
        work->collisionHeight = parameters->height;
        work->hitPoint[0] = work->collisionPoint[0];
        work->hitPoint[1] = work->collisionPoint[1];
        work->hitPoint[2] = work->collisionPoint[2];
    }
}

static float UnduCheckResultCheck(UnduWork *work, UnduResult *result, float *point)
{
    result->flags &= ~0x1000;
    result->collisionType = work->collisionType & 3;
    result->height = work->collisionHeight;
    if (work->collisionAttribute != 0) {
        result->previousAttribute = result->attribute;
        result->attribute = work->collisionAttribute;
        if (work->wallAttributeTable != 0) {
            UnduWallAttributes *entry = &work->wallAttributeTable[*work->collisionAttribute];
            UnduWallAttributes *attributes = &result->attributes;
            attributes->words[0] = entry->words[0];
            attributes->words[1] = entry->words[1];
        } else {
            result->attributes.bits = *work->collisionAttribute;
        }
        if (work->hasCollisionPoint != 0) {
            point[0] = work->hitPoint[0];
            point[1] = work->hitPoint[1];
            point[2] = work->hitPoint[2];
        }
    } else {
        result->attribute = 0;
        result->attributes.bits = 0;
        if ((result->flags & 7) == 1 && work->hasCollisionPoint != 0) {
            point[0] = work->hitPoint[0];
            point[1] = work->hitPoint[1];
            point[2] = work->hitPoint[2];
        }
    }
    return work->collisionHeight;
}

/* Types ported from the derwetterfrosch fork (2026-10-19). */
typedef struct UnduQueryParameters {
    unsigned short *attribute;
    unsigned short *previousAttribute;
    short flags;
    short collisionType;
    unsigned char crossCheckCountX;
    unsigned char crossCheckCountZ;
    unsigned char unmodeled_0e[2];
    float heightLimit;
    float height;
    UnduDataHeader *header;
    UnduWork *scratchpad;
    UnduWallAttributes attributes;
} UnduQueryParameters;

extern int printf(const char *format, ...);
extern const char D_004D26F8[];
extern const char D_004D2718[];
extern const char D_004D2730[];
extern const char D_004D2790[];
extern const char D_004D27B0[];
#ifndef PORT_HOST
#define DEBUG_BREAK() PS2_ASMV("break 0")
#else
#define DEBUG_BREAK() ({ { xsg_vu0_blocks++; } })
#endif

float UnduCheck(float *sample, void *output, UnduQuery *query)
{
    UnduWork *work = query->prefix.parameters.scratchpad;
    /* Return address of this call, stored at the frame bottom by the sw $31
     * below; volatile keeps that store and the later reload by printf in place. */
    unsigned int volatile caller;
    UnduDataHeader *header;
    unsigned char *subList;
    unsigned short *attribute;
    float *offset;
    float height;
    float x;
    float y;
    float z;

#ifndef PORT_HOST
    PS2_ASMV("sw $31,%0" : "=m"(caller));
#else
    {
        void *m_0 = (void *)&(caller);
        __builtin_memcpy(m_0, &xsg_ee_gpr[31], 4);
        xsg_vu0_blocks++;
    }
#endif
    if (work == 0)
        work = (UnduWork *)0x70000000;
    if (CurrentColiHead == 0)
        return 0.0f;
    header = query->prefix.parameters.header;
    if (header == 0) {
        if ((CurrentColiHead[0] & 0x7f) != 2)
            return 0.0f;
        header = ((UnduColiHead *)CurrentColiHead)->directHeaders;
    }
    work->heightTolerance = query->prefix.parameters.heightLimit;
    work->collisionHeight = -1000.0f;
    work->vertexData = header->vertexData;
    work->collisionPoint[0] = sample[0];
    work->collisionPoint[1] = sample[1];
    subList = header->subList;
    work->subCount = header->subCount;
    work->normalData = header->normalData;
    work->subListOffset = (int)subList;
    work->wallAttributeTable = header->wallAttributeTable;
    work->collisionPoint[2] = sample[2];
    work->collisionType = 0;
    work->wallAttributeMask = query->excludedAttributes;
    work->wallAttributeValue = query->includedAttributes;
    work->wallAttrHeader = (UnduWallAttrHeader *)query;
    work->collisionAttribute = 0;
    work->hasCollisionPoint = (int)output;
    if (output != 0
        && (((int *)output)[0] == 0x7fffffff || ((int *)output)[1] == 0x7fffffff
            || ((int *)output)[2] == 0x7fffffff))
        work->hasCollisionPoint = 0;
    if (query->prefix.parameters.previousAttribute == 0
        || (*(long long *)&query->prefix.result.flags & 0x5000)
#ifdef PORT_HOST
        /* The step before was refused: attribute is 0, and previousAttribute the triangle of the step before that one.  The
           PS2 walks on from there.  Where she no longer stands on it, that and every later step is refused too, and nothing
           moves her any more (cf2210: off ladder 0 at its top, then up: it is the strip at the ladder's foot, 3.6 m below).
           Look for the floor she stands on instead. */
        || (work->hasCollisionPoint != 0 && query->prefix.parameters.attribute == 0)
#endif
        || (GameLoopState.flags & 0x20)) {
        work->hitPoint[0] = work->collisionPoint[0];
        work->hitPoint[1] = work->collisionPoint[1];
        work->hitPoint[2] = work->collisionPoint[2];
        UnduCheckSubCheckAll(work);
        height = UnduCheckResultCheck(work, &query->prefix.result, sample);
        if (height == -1000.0f || work->hasCollisionPoint == 0)
            return height;
        work->collisionHeight = -1000.0f;
        work->collisionAttribute = 0;
    }
    if (query->prefix.parameters.attribute != 0)
        attribute = query->prefix.parameters.attribute;
    else
        attribute = query->prefix.parameters.previousAttribute;
    if ((unsigned int)attribute < (unsigned int)work->subListOffset
        && (unsigned int)attribute >= work->subListOffset + work->subCount * 0x18) {
        printf(D_004D26F8, caller);
        if (D_004D2718 != 0) {
            printf(D_004D2730, D_004D2790, D_004D27B0, 1269);
            DEBUG_BREAK();
        }
    }
    x = work->collisionPoint[0];
    y = work->collisionPoint[1];
    z = work->collisionPoint[2];
    offset = (float *)work->hasCollisionPoint;
    if (offset != 0) {
        x += offset[0];
        y += offset[1];
        z += offset[2];
    }
    work->hitPoint[0] = x;
    work->hitPoint[1] = y;
    work->hitPoint[2] = z;
    height = UnduCheckSub(work, (int)attribute);
    if (height != -1000.0f)
        UnduCheckSubHeightCheck(work, (int)attribute, height);
    else if (work->hasCollisionPoint == 0)
        UnduCheckSubCheckAll(work);
    else
        UnduCheckSubCrossCheck(work, query, (int)attribute);
    height = UnduCheckResultCheck(work, &query->prefix.result, sample);
    return height;
}

float UnduGet2(int queryAddress, float x, float z)
{
    UnduQuery *query;
    UnduWork *work;
    int type;
    int hasCollisionData;

    if (CurrentColiHead == 0)
        return 0.0f;
    if (queryAddress == 0) {
        UnduParamInit((UnduQuery *)0x70000000);
        queryAddress = 0x70000000;
    }
    query = (UnduQuery *)queryAddress;
    work = query->prefix.parameters.scratchpad;
    type = CurrentColiHead[0] & 0x7f;
    if (work == 0)
        work = (UnduWork *)0x70000000;
    if (type < 3) {
        hasCollisionData = type != 0;
        if (hasCollisionData) {
            work->sample[0] = x;
            work->sample[2] = z;
            work->sample[1] = 0.0f;
            return UnduCheck(work->sample, 0, query);
        }
    }
    return query->prefix.result.height;
}

float UnduGet(float x, float z)
{
    return UnduGet2(0, x, z);
}
