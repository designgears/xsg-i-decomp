/*
 * The native PC menu, game side: Ether.  See pm_ether.h; the rules' sources are in port/docs/spec/ether.md.
 *
 * MenuEther() (menu_ether.c) keeps its rules inside its state machine and reads the choices from MenuWork,
 * so what is quoted here by line is ported; the rest calls the game's functions.
 */
#include "pm_ether.h"
#include "pm_common.h"

#include "../xsg_rt.h"

/* menu_ether.c */
extern void MenuEtherCapSet(void);
extern int MenuEtherJoutoCheck(int id);
extern int MenuEtherWhoCheck(int id);
extern signed char MenuEtherTypeGet(int etherId);
extern int MenuEtherUseCheck(unsigned short id);
extern void *MenuEtherDataGet(int id);
extern unsigned char *MenuEtherDataBuf;
extern char D_004C8870[]; /* the tree's file, "data\endou\ether\etree.bin" */
/* menu_1.c, party.c, xgl_cd.c */
extern int MenuMainCharCheck(int charId);
extern int MenuMaryIdChange(int characterId);
extern int MenuCharHpCheck(int id); /* 1: HP full; -1: everybody's */
extern unsigned char *PartyDataGet(void);
extern int PartyFriendLockCheck(int id, int flag);
extern int PartyAttackerCheck(int party_id);
extern int PartyAllPartyGet(int *out, int mode);
extern int xglCdReadFile(const char *name, void *buffer, int mode, int flags);
/* ov01: data_unit_org_get.c, calc.c */
extern void *dataUnitOrgGet(int unitOrgId);
extern void *dataPlChaGet(int cid);
extern unsigned char *dataEthGet(int index);
extern unsigned char *dataTecGet(int index);
extern int dataEtherLearnGet(int cid, int id);
extern void dataEtherLearnSet(int cid, int id, int selector);
extern void *calcTotalParaMenu(int charaId, int *attack, int *defense);
extern int calcTakeEpGetMenu(int charaId, int etherId);
extern int calcUseEtherMenu(int charaId, int target, int etherId);

/* ether_tree.c: the PS2 tree screen's nodes (EtherTreeObjectData), 80 of them */
typedef struct TreeNode {
    unsigned short id;
    unsigned short pad_02;
    struct TreeNode *parent;
    unsigned short child_count;
    unsigned short pad_0a;
    struct TreeNode *child[3];
    unsigned char flags;        /* 4: a node of the tree (the root above the first ones has none) */
    unsigned char pad_19[7];
    float pos[4];
    unsigned char pad_30[0x40];
} TreeNode;
_Static_assert(sizeof(TreeNode) == 0x70, "ether_tree.h EtherTreeObjectData");
extern TreeNode *EtherTreeObject;
extern unsigned char *EtherTreeSystem;
extern int EtherTreeInit(int arenaBase);
extern void EtherTreeObjectGetClear(void);
extern void subParentChildSet(void);
extern int subPosSet(TreeNode *object);
extern void subPosSet2(TreeNode *object, float *parentPosition);
extern void subPosSet3(void);
extern void sub2JoutoYGet(TreeNode *object, float *y);

#define WT_MAX 12
#define CHARS 8 /* party ids 1..7 */

/* The tree never changes: read and laid out once. */
static int tree_ready;
static struct {
    unsigned char in, parent, child[PM_ETHER_CHILDREN];
    short x, y;
} tree[PM_ETHERS];
static short tree_bottom[CHARS]; /* y of the lowest node of a character's tree */

static short s16(const unsigned char *p)
{
    short v;
    memcpy(&v, p, 2);
    return v;
}

/* dataUnitOrgGet's record (menu_ether.c EtherUnitRecord) */
static signed char *org_wt(int chr) { return (signed char *)dataUnitOrgGet(chr) + 0x17; }
static short *org_hp(int chr) { return (short *)((char *)dataUnitOrgGet(chr) + 0x34); }
static short *org_ep(int chr) { return (short *)((char *)dataUnitOrgGet(chr) + 0x36); }
static short *org_ether(int chr) { return (short *)((char *)dataUnitOrgGet(chr) + 0x8e); }
static int *ether_pts(int chr) { return (int *)((char *)dataPlChaGet(chr) + 0x10); }

/* dataEthGet's record (menu_ether.c EtherStatus) */
static int eth_wt(int id) { return s16(dataEthGet(id) + 4); }
static int eth_tec(int id) { return s16(dataEthGet(id) + 6); }
static int eth_pts(int id) { return s16(dataEthGet(id) + 8); }

static int knows(int chr, int id) { return dataEtherLearnGet(chr, id) != 0; }

/* 59..71 are placeholders, the Ethers of party id 4, who does not exist */
static int is_ether(int id)
{
    const int who = id > 0 && id < PM_ETHERS ? MenuEtherWhoCheck(id) : 0;
    return who != 0 && who != 4;
}

static int slot_of(int chr, int id)
{
    const short *p = org_ether(chr);
    for (int i = 0; i < PM_ETHER_SLOTS; i++)
        if (p[i] == id)
            return i + 1;
    return 0;
}

/* who the PS2 page lists: the front line, then the friends in reserve (menu_ether.c:3039-3052) */
static int party_get(int *ids)
{
    const unsigned char *slot = PartyDataGet() + 0x30;
    int n = 0;

    for (int i = 0; i < 3; i++, slot += 4) {
        const int id = slot[0] | slot[1] << 8;
        if (id)
            ids[n++] = MenuMaryIdChange(id);
    }
    for (int id = 1; id < CHARS; id++)
        if (PartyFriendLockCheck(id, 1) != 0 && PartyAttackerCheck(id) == 0)
            ids[n++] = MenuMaryIdChange(id);
    return n;
}

static int listed(int chr)
{
    int ids[PM_ETHER_PARTY];
    const int n = party_get(ids);
    for (int i = 0; i < n; i++)
        if (ids[i] == chr)
            return 1;
    return 0;
}

/* ---- the tree --------------------------------------------------------------------- */

/* Reads the tree and has the game lay it out (ether_tree.c EtherTreeObjectSet, without the nodes' state):
   its functions work in the block EtherTreeInit is given, here one of our own. */
static void tree_load(void)
{
    static unsigned char file[0x1000], arena[0x4000];

    MenuEtherDataBuf = (unsigned char *)(((unsigned)file + 0x7ff) & ~0x7ffu);
    if (xglCdReadFile(D_004C8870, MenuEtherDataBuf, 0, 1) <= 0) {
        xsg_logf("[pm] ether: cannot read %s\n", D_004C8870);
        return;
    }
    for (int chr = 1; chr < CHARS; chr++) {
        const unsigned short who = (unsigned short)chr;
        float y = 0.0f;

        if (chr == 4)
            continue;
        EtherTreeInit((int)arena);
        memcpy(EtherTreeSystem + 2, &who, 2);
        EtherTreeObjectGetClear();
        subParentChildSet();
        subPosSet(EtherTreeObject);
        subPosSet2(EtherTreeObject, 0);
        subPosSet3();
        sub2JoutoYGet(EtherTreeObject, &y);
        tree_bottom[chr] = (short)y;
        for (int i = 0; i < 80; i++) {
            const TreeNode *n = &EtherTreeObject[i];
            if (!(n->flags & 4) || !is_ether(n->id))
                continue;
            tree[n->id].in = 1;
            tree[n->id].x = (short)n->pos[0];
            tree[n->id].y = (short)n->pos[1];
            memcpy(tree[n->id].child, MenuEtherDataGet(n->id), PM_ETHER_CHILDREN);
            for (int k = 0; k < PM_ETHER_CHILDREN; k++)
                if (is_ether(tree[n->id].child[k]))
                    tree[tree[n->id].child[k]].parent = (unsigned char)n->id;
        }
    }
    tree_ready = 1;
}

/* What MenuEther() does once on entry (menu_ether.c:3002, 3037): the Wt in use is counted anew. */
void pm_ether_open(void)
{
    MenuEtherCapSet();
    if (!tree_ready)
        tree_load();
}

/* ---- the rules -------------------------------------------------------------------- */

/* menu_ether.c:3201 (only what is set is listed), 2559-2569, 3209-3228, 3271-3301 */
static int why_cast(int chr, int id, const int *ids, int n)
{
    const int use = MenuEtherUseCheck((unsigned short)id);

    if (!knows(chr, id))
        return PM_ETHER_WHY_UNKNOWN;
    if (use == PM_ETHER_FIELD_NONE)
        return PM_ETHER_WHY_BATTLE;
    if (!slot_of(chr, id))
        return PM_ETHER_WHY_NOT_SET;
    if (calcTakeEpGetMenu(chr, id) > *org_ep(chr))
        return PM_ETHER_WHY_EP;
    if (use == PM_ETHER_FIELD_ALL)
        return MenuCharHpCheck(-1) ? PM_ETHER_WHY_HP_FULL : PM_ETHER_WHY_OK;
    if (use == PM_ETHER_FIELD_SELF)
        return MenuCharHpCheck(chr) ? PM_ETHER_WHY_HP_FULL : PM_ETHER_WHY_OK;
    for (int i = 0; i < n; i++)
        if (!MenuCharHpCheck(ids[i]))
            return PM_ETHER_WHY_OK;
    return PM_ETHER_WHY_HP_FULL;
}

/* menu_ether.c:2590 (Wt), 2727-2741 */
static int why_set(int chr, int id)
{
    if (!knows(chr, id))
        return PM_ETHER_WHY_UNKNOWN;
    if (slot_of(chr, id))
        return PM_ETHER_WHY_OK;
    if (*org_wt(chr) + eth_wt(id) > WT_MAX)
        return PM_ETHER_WHY_WT;
    return slot_of(chr, 0) ? PM_ETHER_WHY_OK : PM_ETHER_WHY_SLOTS;
}

/* menu_ether.c:3396 and 3435 (owner), 3440, 3504-3507: the price is the parent's own */
static int why_evolve(int chr, int id)
{
    int children = 0, open = 0;

    if (!knows(chr, id))
        return PM_ETHER_WHY_UNKNOWN;
    if (MenuEtherWhoCheck(id) != chr)
        return PM_ETHER_WHY_TRANSFERRED;
    if (!tree_ready)
        return PM_ETHER_WHY_NO_TREE;
    for (int k = 0; k < PM_ETHER_CHILDREN; k++)
        if (tree[id].child[k]) {
            children++;
            open += !knows(chr, tree[id].child[k]);
        }
    if (!children)
        return PM_ETHER_WHY_TOP;
    if (!open)
        return PM_ETHER_WHY_ALL_KNOWN;
    return *ether_pts(chr) < eth_pts(id) ? PM_ETHER_WHY_PTS : PM_ETHER_WHY_OK;
}

/* menu_ether.c:3435, 3449-3450, 3570-3575 (never to a guest), 3595 */
static int why_transfer(int chr, int id, const int *ids, int n)
{
    int others = 0, open = 0;

    if (!knows(chr, id))
        return PM_ETHER_WHY_UNKNOWN;
    if (MenuEtherWhoCheck(id) != chr)
        return PM_ETHER_WHY_TRANSFERRED;
    if (!MenuEtherJoutoCheck(id))
        return PM_ETHER_WHY_FIXED;
    for (int i = 0; i < n; i++)
        if (ids[i] != chr && MenuMainCharCheck(ids[i])) {
            others++;
            open += !knows(ids[i], id);
        }
    if (!others)
        return PM_ETHER_WHY_ALONE;
    if (!open)
        return PM_ETHER_WHY_ALL_KNOWN;
    return *ether_pts(chr) < eth_pts(id) / 2 ? PM_ETHER_WHY_PTS : PM_ETHER_WHY_OK;
}

/* ---- the snapshot ----------------------------------------------------------------- */

static void publish_char(PmEtherChar *c, int chr, const int *ids, int n)
{
    const short *para = calcTotalParaMenu(chr, 0, 0); /* a shared buffer; cuts HP and EP to the maxima */
    int any = 0, received = 0;

    c->id = chr;
    c->hp_max = para[0];
    c->ep_max = para[1];
    c->hp = *org_hp(chr);
    c->ep = *org_ep(chr);
    c->front = PartyAttackerCheck(chr) != 0;
    c->usable = MenuMainCharCheck(chr);
    pm_name(c->name, sizeof c->name, PM_PACK(PM_CAT_CHAR, chr));
    if (!c->usable)
        return;
    c->pts = *ether_pts(chr);
    c->wt = *org_wt(chr);
    for (int i = 0; i < PM_ETHER_SLOTS; i++) {
        c->slot[i] = org_ether(chr)[i];
        c->slot_count += c->slot[i] != 0;
    }
    for (int id = 1; id < PM_ETHERS; id++)
        any |= knows(chr, id);
    for (int id = 1; id < PM_ETHERS; id++) {
        PmEtherEntry *e = &c->e[id];
        const int own = MenuEtherWhoCheck(id) == chr;

        if (!is_ether(id))
            continue;
        e->known = knows(chr, id);
        if (e->known) {
            e->slot = slot_of(chr, id);
            e->ep = calcTakeEpGetMenu(chr, id);
        }
        e->next = !e->known && own && tree[id].parent && knows(chr, tree[id].parent);
        e->why_cast = why_cast(chr, id, ids, n);
        e->why_set = why_set(chr, id);
        e->why_evolve = why_evolve(chr, id);
        e->why_transfer = why_transfer(chr, id, ids, n);
        if (!tree_ready || !any) /* ether_tree.c:637: no tree at all for who knows nothing */
            continue;
        if (own && tree[id].in) {
            e->drawn = 1;
            e->x = tree[id].x;
            e->y = tree[id].y;
        } else if (!own && e->known) { /* ether_tree.c subJoutoPosSet: rows of four, by id */
            e->drawn = 2;
            e->x = 57 + received % 4 * 57;
            e->y = tree_bottom[chr] + 72 + received / 4 * 72;
            received++;
        }
    }
}

void pm_ether_publish(PmEther *out)
{
    int ids[PM_ETHER_PARTY];
    const int n = party_get(ids);

    out->tree_ready = tree_ready;
    out->wt_max = WT_MAX;
    out->party_count = n;
    /* everybody's HP is cut to the maximum first: the "HP full" checks compare the two */
    for (int i = 0; i < n; i++)
        calcTotalParaMenu(ids[i], 0, 0);
    for (int i = 0; i < n; i++)
        publish_char(&out->party[i], ids[i], ids, n);

    for (int id = 1; id < PM_ETHERS; id++) {
        PmEtherDef *d = &out->ether[id];
        int kind;

        if (!is_ether(id))
            continue;
        d->id = id;
        d->owner = MenuEtherWhoCheck(id);
        kind = MenuEtherTypeGet(id); /* ether_tree.c:550-562 */
        d->kind = kind == 0 ? PM_ETHER_KIND_ATTACK : kind == 1 || kind == 2 ? PM_ETHER_KIND_HEAL : PM_ETHER_KIND_SUPPORT;
        d->parent = tree[id].parent;
        for (int k = 0; k < PM_ETHER_CHILDREN; k++)
            d->child[k] = tree[id].child[k];
        for (int i = 0; i < n; i++)
            d->revealed |= out->party[i].e[id].known || out->party[i].e[id].next;
        if (!d->revealed)
            continue;
        d->field_use = MenuEtherUseCheck((unsigned short)id);
        d->wt = eth_wt(id);
        d->ep = (signed char)dataTecGet(eth_tec(id))[1];
        d->evolve_pts = tree[id].child[0] ? eth_pts(id) : 0;
        d->transfer_pts = MenuEtherJoutoCheck(id) ? eth_pts(id) / 2 : 0;
        pm_name(d->name, sizeof d->name, PM_PACK(PM_CAT_ETHER, id));
        pm_desc(d->desc, sizeof d->desc, PM_PACK(PM_CAT_ETHER, id));
    }
}

/* ---- the ops ---------------------------------------------------------------------- */

static int deny_why(PmReply *r, int why, int chr, int id, int price)
{
    char who[PM_NAME], ether[PM_NAME];

    pm_name(who, sizeof who, PM_PACK(PM_CAT_CHAR, chr));
    pm_name(ether, sizeof ether, PM_PACK(PM_CAT_ETHER, id));
    switch (why) {
    case PM_ETHER_WHY_UNKNOWN: return pm_deny(r, "%s has not learned this Ether.", who);
    case PM_ETHER_WHY_NOT_SET: return pm_deny(r, "%s has to be equipped first.", ether);
    case PM_ETHER_WHY_BATTLE: return pm_deny(r, "%s is only available during battle.", ether);
    case PM_ETHER_WHY_EP: return pm_deny(r, "Not enough EP.");
    case PM_ETHER_WHY_HP_FULL: return pm_deny(r, "HP is already full.");
    case PM_ETHER_WHY_WT:
        return pm_deny(r, "Too heavy: %s weighs %d, and %s has %d of %d left.", ether, eth_wt(id), who,
                       WT_MAX - *org_wt(chr), WT_MAX);
    case PM_ETHER_WHY_SLOTS: return pm_deny(r, "All %d slots are taken.", PM_ETHER_SLOTS);
    case PM_ETHER_WHY_TRANSFERRED: return pm_deny(r, "Transferred Ethers cannot be evolved or transferred to others.");
    case PM_ETHER_WHY_TOP: return pm_deny(r, "%s is at the highest level of evolution.", ether);
    case PM_ETHER_WHY_PTS: return pm_deny(r, "Not enough E.Pts: it takes %d, and %s has %d.", price, who, *ether_pts(chr));
    case PM_ETHER_WHY_FIXED: return pm_deny(r, "%s cannot be transferred.", ether);
    case PM_ETHER_WHY_ALONE: return pm_deny(r, "There is nobody to transfer it to.");
    case PM_ETHER_WHY_NO_TREE: return pm_deny(r, "The Ether tree could not be read from the disc.");
    default: return pm_bad(r, "ether: unknown reason");
    }
}

static int deny_known(PmReply *r, int chr, int id)
{
    char who[PM_NAME], ether[PM_NAME];

    pm_name(who, sizeof who, PM_PACK(PM_CAT_CHAR, chr));
    pm_name(ether, sizeof ether, PM_PACK(PM_CAT_ETHER, id));
    return pm_deny(r, "%s already knows %s.", who, ether);
}

/* menu_ether.c:3271-3301.  Trying it runs the game's own function and puts the records back: what it heals
   depends on both sides' equipment, skills and status. */
static int cmd_cast(int chr, int id, int target, int try, PmReply *r)
{
    static unsigned char saved[16][0x180]; /* everybody it can touch: party ids 1..12 */
    const int use = MenuEtherUseCheck((unsigned short)id);
    int ids[PM_ETHER_PARTY], hit[16] = {0};
    const int n = party_get(ids);
    char name[PM_NAME];
    int why, count = 1;

    for (int i = 0; i < n; i++)
        calcTotalParaMenu(ids[i], 0, 0);
    if ((why = why_cast(chr, id, ids, n)) != PM_ETHER_WHY_OK)
        return deny_why(r, why, chr, id, 0);
    if (use == PM_ETHER_FIELD_ALL) {
        const unsigned char *slot = PartyDataGet() + 0x30;
        target = slot[0] | slot[1] << 8;
        if (!target) /* the PS2 page plays its OK sound and casts nothing */
            return pm_deny(r, "The first place of the front line is empty.");
        count = PartyAllPartyGet(hit, 0);
    } else {
        if (!listed(target))
            return pm_bad(r, "ether: cast on nobody of the party");
        pm_name(name, sizeof name, PM_PACK(PM_CAT_CHAR, use == PM_ETHER_FIELD_SELF ? chr : target));
        if (use == PM_ETHER_FIELD_SELF && target != chr)
            return pm_deny(r, "It can only be cast on %s.", name);
        if (MenuCharHpCheck(target))
            return pm_deny(r, "%s's HP is already full.", name);
        hit[0] = target;
    }
    if (count > 6)
        count = 6;

    r->val[0] = calcTakeEpGetMenu(chr, id);
    r->val[1] = *org_ep(chr);
    r->val[3] = count;
    for (int i = 0; i < count; i++) {
        r->val[4 + i * 3] = hit[i];
        r->val[5 + i * 3] = *org_hp(hit[i]);
    }
    memcpy(saved, dataUnitOrgGet(1), sizeof saved);
    calcUseEtherMenu(chr, target, id);
    r->val[2] = *org_ep(chr);
    for (int i = 0; i < count; i++)
        r->val[6 + i * 3] = *org_hp(hit[i]);
    if (try)
        memcpy(dataUnitOrgGet(1), saved, sizeof saved);
    return PM_OK;
}

/* MenuEtherEquip, menu_ether.c:2726-2742 */
static int cmd_set(int chr, int id, int try, PmReply *r)
{
    const int why = why_set(chr, id);
    int slot;

    if (why != PM_ETHER_WHY_OK)
        return deny_why(r, why, chr, id, 0);
    if (slot_of(chr, id)) {
        char name[PM_NAME];
        pm_name(name, sizeof name, PM_PACK(PM_CAT_ETHER, id));
        return pm_deny(r, "%s is already equipped.", name);
    }
    slot = slot_of(chr, 0);
    r->val[0] = *org_wt(chr);
    r->val[1] = *org_wt(chr) + eth_wt(id);
    r->val[2] = slot;
    if (!try) {
        org_ether(chr)[slot - 1] = (short)id;
        *org_wt(chr) = (signed char)r->val[1];
    }
    return PM_OK;
}

/* MenuEtherEquip, menu_ether.c:2717-2725 and 2744-2758: the slots after it move up */
static int cmd_unset(int chr, int id, int try, PmReply *r)
{
    const int slot = slot_of(chr, id);
    short *p = org_ether(chr);

    if (!slot) {
        char name[PM_NAME];
        if (!knows(chr, id))
            return deny_why(r, PM_ETHER_WHY_UNKNOWN, chr, id, 0);
        pm_name(name, sizeof name, PM_PACK(PM_CAT_ETHER, id));
        return pm_deny(r, "%s is not equipped.", name);
    }
    r->val[0] = *org_wt(chr);
    r->val[1] = *org_wt(chr) - eth_wt(id);
    if (!try) {
        for (int i = slot - 1; i < PM_ETHER_SLOTS - 1; i++)
            p[i] = p[i + 1];
        p[PM_ETHER_SLOTS - 1] = 0;
        *org_wt(chr) = (signed char)r->val[1];
    }
    return PM_OK;
}

/* arg0 pays, `who` learns `id` */
static int buy(int chr, int who, int id, int price, int try, PmReply *r)
{
    int *pts = ether_pts(chr);

    r->val[0] = price;
    r->val[1] = *pts;
    r->val[2] = *pts - price;
    if (!try) {
        dataEtherLearnSet(who, id, 0);
        *pts -= price;
    }
    return PM_OK;
}

/* menu_ether.c:3503-3513, 3533-3539 */
static int cmd_evolve(int chr, int id, int child, int try, PmReply *r)
{
    const int why = why_evolve(chr, id);
    int k = 0;

    if (why != PM_ETHER_WHY_OK && why != PM_ETHER_WHY_ALL_KNOWN && why != PM_ETHER_WHY_PTS)
        return deny_why(r, why, chr, id, 0);
    while (k < PM_ETHER_CHILDREN && tree[id].child[k] != child)
        k++;
    if (!child || k == PM_ETHER_CHILDREN)
        return pm_bad(r, "ether: evolve into something that is not its child");
    if (knows(chr, child))
        return deny_known(r, chr, child);
    if (why != PM_ETHER_WHY_OK)
        return deny_why(r, why, chr, id, eth_pts(id));
    return buy(chr, chr, child, eth_pts(id), try, r);
}

/* menu_ether.c:3594-3602, 3622-3631 */
static int cmd_transfer(int chr, int id, int target, int try, PmReply *r)
{
    int ids[PM_ETHER_PARTY];
    const int n = party_get(ids);
    const int why = why_transfer(chr, id, ids, n);
    char name[PM_NAME];

    if (why != PM_ETHER_WHY_OK && why != PM_ETHER_WHY_ALL_KNOWN && why != PM_ETHER_WHY_PTS)
        return deny_why(r, why, chr, id, 0);
    if (!listed(target))
        return pm_bad(r, "ether: transfer to nobody of the party");
    if (!MenuMainCharCheck(target)) {
        pm_name(name, sizeof name, PM_PACK(PM_CAT_CHAR, target));
        return pm_deny(r, "%s cannot be chosen.", name);
    }
    if (knows(target, id)) /* the character's own, too: they know it */
        return deny_known(r, target, id);
    if (why != PM_ETHER_WHY_OK)
        return deny_why(r, why, chr, id, eth_pts(id) / 2);
    return buy(chr, target, id, eth_pts(id) / 2, try, r);
}

int pm_ether_cmd(const PmCmd *c, PmReply *r)
{
    const int chr = c->arg[0], id = c->arg[1], to = c->arg[2], try = c->arg[PM_ETHER_ARG_TRY] != 0;

    if (c->op < PM_ETHER_CAST || c->op > PM_ETHER_TRANSFER)
        return pm_bad(r, "ether: no such op");
    if (!listed(chr))
        return pm_bad(r, "ether: nobody of the party");
    if (!is_ether(id))
        return pm_bad(r, "ether: no such Ether");
    if (!MenuMainCharCheck(chr)) { /* menu_ether.c:3111 */
        char name[PM_NAME];
        pm_name(name, sizeof name, PM_PACK(PM_CAT_CHAR, chr));
        return pm_deny(r, "%s cannot be chosen.", name);
    }
    switch (c->op) {
    case PM_ETHER_CAST: return cmd_cast(chr, id, to, try, r);
    case PM_ETHER_SET: return cmd_set(chr, id, try, r);
    case PM_ETHER_UNSET: return cmd_unset(chr, id, try, r);
    case PM_ETHER_EVOLVE: return cmd_evolve(chr, id, to, try, r);
    default: return cmd_transfer(chr, id, to, try, r);
    }
}

/* PM_ITEMS_HEAL's first part (pm_items.c): of the Ethers the party has set that heal outside a fight, the one that gives
   back the most HP for its EP to `target` and whoever else it reaches, cast for real.  Its id, or 0 when none helps (no
   EP, none set, the target not of the page's party).  Each is tried by the page's own cast, which puts the records
   back. */
int pm_ether_heal(int target)
{
    int ids[PM_ETHER_PARTY], best = 0, best_chr = 0;
    long best_score = 0;
    const int n = party_get(ids);
    PmReply r;

    if (!listed(target))
        return 0;
    for (int c = 0; c < n; c++) {
        if (!MenuMainCharCheck(ids[c]))
            continue;
        for (int s = 0; s < PM_ETHER_SLOTS; s++) {
            const int id = org_ether(ids[c])[s];
            int gain = 0;
            if (id <= 0 || !is_ether(id))
                continue;
            memset(&r, 0, sizeof r);
            if (cmd_cast(ids[c], id, target, 1, &r) != PM_OK)
                continue;
            for (int i = 0; i < r.val[3]; i++)
                gain += r.val[6 + i * 3] - r.val[5 + i * 3];
            if (gain > 0 && (long)gain * 1000 / (r.val[0] > 0 ? r.val[0] : 1) > best_score) {
                best_score = (long)gain * 1000 / (r.val[0] > 0 ? r.val[0] : 1);
                best = id;
                best_chr = ids[c];
            }
        }
    }
    memset(&r, 0, sizeof r);
    return best && cmd_cast(best_chr, best, target, 0, &r) == PM_OK ? best : 0;
}
