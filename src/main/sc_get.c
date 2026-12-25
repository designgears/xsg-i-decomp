#include "common.h"
#include "shared.h"
#include "sc_get.h"

extern void *memset(void *dst, int val, unsigned int n);
extern short _cmdPut;

void scInitScript(void)
{
    int base;
    int i;
    int j;
    int off;
    short *hdr;
    unsigned char *task;

    base = (int)_scriptWork;
    _cmdPut = 0;
    hdr = (short *)(base + 0x440);
    i = 0;
    off = 0;
    do {
        *(int *)(hdr - 0x20) = 0;
        hdr[2] = -1;
        hdr[4] = 0;
        task = (unsigned char *)((char *)((i << 10) + off) + base);
        hdr[3] = 0;
        j = 0;
        hdr[5] = 0;
        do {
            memset(task, 0, 0x80U);
            *(short *)(task + 4) = (short)j;
            j = j + 1;
            *(short *)(task + 6) = (short)i;
            task = task + 0x80;
        } while (j < 8);
        i++;
        hdr += 0x228;
        off += 0x50;
    } while (i < 16);
}

/*
 * scFindScriptData is a genuine tail call (`j sefSearchMapperIndex`, not
 * `jal`) into the mapper-index search main/tu211 (src/main/sef.c) defines;
 * that function is still INCLUDE_ASM there.
 */
extern int sefSearchMapperIndex(int eftNo);

static int scFindScriptData(int eftNo)
{
    return sefSearchMapperIndex(eftNo);
}

static int scCreateTask(int script_index, int task_index, int address, unsigned char *data);
extern int **svGetScript(int eftNo);
extern unsigned char D_004CC790[];

int scCreateScript(unsigned char *data)
{
    short eftNo;
    int idx;
    int i;
    int ret;
    short *tbl;
    short *hdr;
    int base;
    unsigned char *rec;
    int **slot;

    eftNo = *(short *)(data + 0x14);
    idx = scFindScriptData(eftNo);
    if (idx < 0) {
        extern int tracePrint(unsigned char *fmt, unsigned int value);
        tracePrint(D_004CC790, eftNo);
        return idx;
    }
    i = 0;
    base = (int)_scriptWork;
    do {
        hdr = (short *)((char *)(i * 0x450 + 0x440) + base);
        tbl = *(short **)(hdr - 0x20);
        if (tbl != 0 && hdr[5] == eftNo) {
            ret = scCreateTask(i, -1, tbl[*tbl], data);
            if (ret >= 0)
                return ret | (i << 8);
        }
        i++;
    } while (i < 16);
    i = 0;
    rec = _scriptWork;
    do {
        hdr = (short *)(rec + 0x440);
        if (((int *)hdr)[-16] == 0) {
            slot = svGetScript(eftNo);
            if (slot == 0)
                break;
            tbl = (short *)*slot;
            hdr[5] = eftNo;
            hdr[2] = idx;
            *(short **)(hdr - 0x20) = tbl;
            ret = scCreateTask(i, 0, tbl[*tbl], data);
            if (ret >= 0)
                ret |= i << 8;
            return ret;
        }
        i++;
        rec += 0x450;
    } while (i < 16);
    return -1;
}

extern void sefDestroyScriptScheduler(int script_index);
extern void *memset(void *dst, int val, unsigned int n);

void scDestroyScript(int script_index)
{
    int base;
    int offset;
    int *data_ptr;
    short *hdr;
    unsigned char *task;
    int task_index;

    if (script_index < 0) {
        return;
    }
    sefDestroyScriptScheduler(script_index);
    base = (int)_scriptWork;
    offset = script_index * 0x450;
    data_ptr = (int *)((char *)(offset + 0x400) + base);
    if (*data_ptr != 0) {
        hdr = (short *)((char *)(offset + 0x440) + base);
        *data_ptr = 0;
        hdr[2] = -1;
        hdr[4] = 0;
        task = (unsigned char *)((char *)((script_index << 10) + ((script_index * 5) << 4)) + base);
        hdr[3] = 0;
        task_index = 0;
        hdr[5] = 0;
        do {
            memset(task, 0, 0x80U);
            *(short *)(task + 4) = (short)task_index;
            task_index = task_index + 1;
            *(short *)(task + 6) = (short)script_index;
            task = task + 0x80;
        } while (task_index < 8);
    }
}

extern unsigned char D_004CC7B8[];
extern int _nowScript;

/*
 * sefDestroyScriptScheduler2 (main:0x002e5320, defined in main/tu211/sef.c)
 * takes the same script_index/task_index pair scDeleteTask below does; its
 * own accepted definition (src/main/sef.c) documents the match.
 */
extern void sefDestroyScriptScheduler2(int script_index, int task_index);
static void scDeleteTask(int script_index, int task_index);

/*
 * scDestroyScript2 forwards both parameters unchanged to
 * sefDestroyScriptScheduler2, then, when the target script's data table (the
 * same +0x400 pointer scGetTableAdrIdx and its siblings below read) is
 * loaded, also deletes the one task scDeleteTask selects.
 */
void scDestroyScript2(int script_index, int task_index)
{
    /* tracePrint3's other callers in this TU (below) declare it with fewer
     * trailing arguments; this call needs both script_index and task_index. */
    extern int tracePrint3(unsigned char *fmt, int script_index, int task_index) __asm__("tracePrint");

    if ((unsigned int)script_index >= 16u) {
        tracePrint3(D_004CC7B8, script_index, task_index);
        return;
    }
    sefDestroyScriptScheduler2(script_index, task_index);
    if (((ScriptRecord *)(_scriptWork + script_index * 1104))->dataTable != (int *)0) {
        scDeleteTask(script_index, task_index);
        return;
    }
}

extern void scDestroyScript(int script_index);

void scDestroyScriptAll(void)
{
    int script_index;

    for (script_index = 0; script_index < 16; script_index++)
        scDestroyScript(script_index);
}

extern int _nowEvent;
extern int _nowDataIdx;
static int scDispatchScript(ScriptTask *task);
typedef struct ScriptTaskUp {
    ScriptTask t;
    unsigned char pad_74[12];
} ScriptTaskUp;
typedef struct ScriptRecordUp {
    ScriptTaskUp tasks[8];
    int *dataTable;
    int registers[16];
    short dataIndex;
    short eventValue;
    short activeTasks;
    short event;
    unsigned char unmodeled_44C[4];
} ScriptRecordUp;
#ifdef PORT_HOST
extern ScriptRecordUp xsg_view_ScriptWorkRec[] __asm__("_scriptWork");
#define ScriptWorkRec XSG_VIEW(xsg_view_ScriptWorkRec)
#else
extern ScriptRecordUp ScriptWorkRec[] __asm__("_scriptWork");
#endif

static void scExecScript(void)
{
    int script;
    int task;
    ScriptRecordUp *scripts = 0;

    for (script = 0; script < 16; script++) {
        _nowScript = script;
        if (ScriptWorkRec[script].dataTable != 0) {
            _nowDataIdx = ScriptWorkRec[script].dataIndex;
            if (ScriptWorkRec[script].activeTasks == 0) {
                scDestroyScript(script);
            } else {
                for (task = 0; task < 8; task++) {
                    _nowEvent = task;
                    scripts = ScriptWorkRec;
                    scDispatchScript(&scripts[script].tasks[task].t);
                }
            }
        }
    }
}

#ifdef PORT_HOST
/*
 * PC port: whether a script read from effect `eftNo`'s data in the battle image (image mapper 14) still has a task.
 * The battle loads the next attack's effect into that one buffer as soon as the old effect's schedulers are done
 * (svFileLoadScript); a task of its script that waited for them reads its last commands a tick later.  The PS2's disc
 * took frames to fill the buffer, the port's can before that tick, and the task then runs the new file as its script
 * (cf9024, Albedo: "bad function pointer 0x3f800000").  The load waits for these tasks as it does for the effect.  A
 * task that never ends (none seen) is ended after SC_EFFECT_WAIT ticks rather than hold the fight.
 */
#define SC_EFFECT_WAIT 120
int scEffectScriptRunning(int eftNo)
{
    static int waited;
    int script;
    int task;
    int tasks;
    int running = 0;

    for (script = 0; script < 16; script++) {
        if (ScriptWorkRec[script].dataTable != 0 && ScriptWorkRec[script].dataIndex == 14
            && ScriptWorkRec[script].event == eftNo) {
            tasks = 0;
            for (task = 0; task < 8; task++) {
                tasks |= ScriptWorkRec[script].tasks[task].t.flags & 1;
            }
            running |= tasks;
            if (tasks && waited >= SC_EFFECT_WAIT) {
                extern void xsg_logf(const char *fmt, ...);
                xsg_logf("[effect] the script of effect %d still runs after %d ticks: ended for the next effect\n",
                         eftNo, waited);
                scDestroyScript(script);
            }
        }
    }
    if (running && waited < SC_EFFECT_WAIT) {
        waited++;
        return 1;
    }
    waited = 0;
    return 0;
}
#endif

#ifdef PORT_HOST
/* port/runtime/disc_race.c ([debug] disc_race): how many live tasks run commands from lo..hi (game addresses), and
   the script and event of the first */
int xsg_sc_tasks_in(unsigned lo, unsigned hi, int *script_out, int *eft_out)
{
    int script;
    int task;
    int n = 0;

    for (script = 0; script < 16; script++) {
        if (ScriptWorkRec[script].dataTable == 0)
            continue;
        for (task = 0; task < 8; task++) {
            const ScriptTask *t = &ScriptWorkRec[script].tasks[task].t;
            const int depth = t->branch_depth >= 0 && t->branch_depth < 6 ? t->branch_depth : 0;
            /* (the program counter counts halfwords from the script's data table, scGetCmdScript) */
            const unsigned pc = ((unsigned)(unsigned long)ScriptWorkRec[script].dataTable + t->script_pc[depth] * 2u)
                & 0x0fffffffu;
            if ((t->flags & 1) && pc >= lo && pc < hi) {
                if (!n) {
                    *script_out = script;
                    *eft_out = ScriptWorkRec[script].event;
                }
                n++;
            }
        }
    }
    return n;
}
#endif

/* scExecScript (above) is still INCLUDE_ASM; declare it so its caller does
 * not see an implicit declaration. */
static void scExecScript(void);

/*
 * sefExecScheduler runs the effect scheduler's tick; it is defined in
 * main/tu211 (src/main/sef.c), still INCLUDE_ASM there. scExecEffect calls
 * scExecScript, then genuinely tail-calls (`j`, not `jal`) into it.
 */
extern void sefExecScheduler(void);

void scExecEffect(void)
{
    scExecScript();
    sefExecScheduler();
}

extern unsigned char D_004CC7E8[];
extern unsigned char D_004CC800[];
extern struct { long long a, b; } _zeroPos_0041E290;
typedef struct { unsigned char b[32]; int w; } ScTaskCopy36;

static int scCreateTask(int script_index, int task_index, int address, unsigned char *data)
{
    extern int tracePrint(unsigned char *fmt, unsigned int value);
    ScriptTask *task;
    short *hdr;
    int i;
    int *src;

    if (task_index >= 8) {
        tracePrint(D_004CC7E8, task_index);
        return -1;
    }
    if (task_index < 0) {
        for (i = 0; i < 8; i++) {
            task = (ScriptTask *)((char *)(script_index * 0x450 + i * 128) + (int)_scriptWork);
            if (!(task->flags & 1)) {
                task_index = i;
                break;
            }
        }
    }
    if (task_index >= 0) {
        task = (ScriptTask *)((char *)(script_index * 0x450 + task_index * 128) + (int)_scriptWork);
        hdr = (short *)((char *)(script_index * 0x450 + 0x440) + (int)_scriptWork);
        task->flags = 1;
        task->script_pc[task->branch_depth] = address;
        src = (int *)data;
        __builtin_memcpy((int *)task + 12, src, 36);
        task->effect_scheduler = -1;
        *(short *)task->unmodeled_58 = task_index;
        *(long long *)((char *)task + 0x20) = _zeroPos_0041E290.a;
        hdr[3] = task_index;
        hdr[4]++;
        *(long long *)((char *)task + 0x28) = _zeroPos_0041E290.b;
    } else {
        tracePrint(D_004CC800, script_index);
    }
    return task_index;
}

/*
 * Invalidate one task slot and decrement its owning script's active count.
 * The original storage declarations are unavailable; the slot's recovered
 * members are in sc_get.h, and the script header at +0x440 of each script
 * record keeps its measured offsets, because only its active-task counter has
 * an evidenced role here.
 */
static void scDeleteTask(int script_index, int task_index)
{
    ScriptTask *task;
    unsigned char *task_scripts;
    unsigned char *count_scripts;
    ScSchedulerWord *active_task_count;
    int task_offset;
    int remaining_tasks;

    if ((unsigned int)task_index < 9u) {
        if (task_index < 0) {
            task = (ScriptTask *)0;
        } else {
            task_offset =
                script_index * 1104
                + task_index * 128;
            task_scripts = _scriptWork;
            task = (ScriptTask *)(task_scripts + task_offset);
        }

        if (task->flags != 0) {
            count_scripts = _scriptWork;
            active_task_count = (ScSchedulerWord *)(count_scripts
                + script_index * 1104 + 1088);
            remaining_tasks = active_task_count[4];
            remaining_tasks -= 1;
            active_task_count[4] = (ScSchedulerWord)remaining_tasks;
        }

        task->flags = 0;
        task->branch_depth = 0;
        task->script_pc[0] = -1;
    }
}

static void scDeleteTaskAll(int event, int task_index)
{
    int i;
    int j;

    for (i = 0; i < 16; i++) {
        if (event < 0 || i == event) {
            for (j = 0; j < 8; j++) {
                scDeleteTask(i, j);
            }
        }
    }
}

extern int tracePrint(unsigned char *fmt, unsigned int value);
extern unsigned char D_004CC818[];

/*
 * scGetReg resolves a script-register selector the same way scGetRegAdr
 * below does (bit 0x8000 set means "read the register that selector names,
 * then use its value as the real selector"; an out-of-range selector reports
 * the error through tracePrint and reads as 0), but keeps its own copy of the
 * address computation and bound check instead of calling scGetRegAdr.
 */
int scGetReg(int reg)
{
    int *address;
    int value;

    if (reg & 0x8000) {
        reg = scGetReg(reg & ~0x8000);
    }
    if ((unsigned int)reg >= 16u) {
        tracePrint(D_004CC818, reg);
        address = (int *)0;
    } else {
        address = (int *)(_scriptWork + _nowScript * 1104 + 0x404 + reg * 4);
    }
    value = 0;
    if (address != (int *)0) {
        value = *address;
    }
    return value;
}

/* Same indirect-selector and bound-check logic as scGetReg above, writing
 * `value` into the resolved register instead of reading it. */
void scSetReg(int reg, int value)
{
    int *address;

    if (reg & 0x8000) {
        reg = scGetReg(reg & ~0x8000);
    }
    if ((unsigned int)reg >= 16u) {
        tracePrint(D_004CC818, reg);
        address = (int *)0;
    } else {
        address = (int *)(_scriptWork + _nowScript * 1104 + 0x404 + reg * 4);
    }
    if (address != (int *)0) {
        *address = value;
    }
}

int scGetCmdScript(ScriptTask *task)
{
    int pc = task->script_pc[task->branch_depth];
    int depthU = (unsigned short)task->branch_depth;
    short *p = 0;

    if (pc != 0) {
        p = (short *)(*(int *)(_scriptWork + _nowScript * 1104 + 0x400) + pc * 2);
    }
    task->script_pc[(short)depthU]++;
    return *p;
}

extern int scGetCmdScript(ScriptTask *task);
extern int scGetReg(int reg);

int scGetNumScript(ScriptTask *task)
{
    int value;
    short reg;

    value = scGetCmdScript(task);
    if (value & 0x8000) {
        if (!(value & 0x4000)) {
            value &= 0x3FFF;
        }
    } else {
        reg = scGetReg(value);
        value = reg;
    }
    return value;
}

int scGetRegScript(ScriptTask *task)
{
    int operand;
    int resolved_operand;

    operand = scGetCmdScript(task);
    if (operand & 0x8000) {
        resolved_operand = (short)scGetReg(operand & 0xFFFF7FFF);
    } else {
        resolved_operand = operand;
    }

    return resolved_operand;
}

/*
 * scGetAdrScript forwards the running task it was given straight through to
 * scGetCmdScript (register evidence: it sets up no argument of its own before
 * the `jal scGetCmdScript`), and collapses the same 0xFFFF/-1 "no address"
 * sentinels scGetImmAdrImmIdx2 above documents.
 */
extern int scGetCmdScript(ScriptTask *task);

int scGetAdrScript(ScriptTask *task)
{
    int address;

    address = scGetCmdScript(task) & 0xFFFF;
    if (address == 0xFFFF || address == -1) {
        address = 0;
    }
    return address;
}

/*
 * scGetAdrIdx reads the same task->script_pc[task->branch_depth] operand
 * scGetCmdAdrScript below does and resolves it to a data-table base exactly
 * the way scGetTableAdrIdx does, then indexes that base by `index` instead of
 * returning it directly.
 */
unsigned short scGetAdrIdx(ScriptTask *task, int index)
{
    int operand;
    unsigned short *table;
    int value;

    table = (unsigned short *)0;
    operand = task->script_pc[task->branch_depth];
    if (operand != 0) {
        table = (unsigned short *)((int)((ScriptRecord *)(_scriptWork + _nowScript * 1104))->dataTable + operand * 2);
    }
    value = table[index];
    if (value == 0xFFFF || value == -1) {
        value = 0;
    }
    return value;
}

extern int _nowScript;

/*
 * Reads a table-relative entry from the current script's data table (the
 * pointer stored at the script record's +0x400, the same field
 * scGetTableAdrImmIdx, scGetImmAdrImmIdx, scGetTableNumIdx, scAdrToImm and
 * scGetCmdAdrScript below read): `base` selects an optional sub-table before
 * `index` is applied (`base == 0` reads directly at `index * 2`). Same
 * 0xFFFF/-1 "no address" sentinels as scGetAdrScript, scGetImmAdrImmIdx2 and
 * scOfsToAdr collapse to 0.
 */
unsigned short scGetTableAdrIdx(int base, int index)
{
    int table;
    int value;

    table = 0;
    if (base != 0) {
        table = *(int *)(_scriptWork + _nowScript * 1104 + 0x400) + base * 2;
    }
    value = *(unsigned short *)(table + index * 2);
    if (value == 0xFFFF || value == -1) {
        value = 0;
    }
    return value;
}

/*
 * Forwards `base`/`index` to scGetTableAdrIdx and turns the entry it returns
 * into an absolute address in the current script's data table: entry 0
 * stays 0, any other entry is doubled and added to the table pointer.
 */
int scGetTableAdrImmIdx(int base, int index)
{
    unsigned short entry;
    int address;

    entry = scGetTableAdrIdx(base, index);
    address = 0;
    if (entry != 0) {
        address = *(int *)(_scriptWork + _nowScript * 1104 + 0x400) + entry * 2;
    }
    return address;
}

/*
 * Reads a 16-bit entry directly out of `table[index]` (an immediate table
 * the caller passed, not the current script's), normalizes the same
 * 0xFFFF/-1 sentinels scGetTableAdrIdx above collapses, and turns a nonzero
 * entry into an absolute address in the current script's data table.
 */
int scGetImmAdrImmIdx(const unsigned short *table, int index)
{
    int entry;
    int address;

    entry = table[index];
    if (entry == 0xFFFF || entry == -1) {
        entry = 0;
    }
    address = 0;
    if (entry != 0) {
        address = *(int *)(_scriptWork + _nowScript * 1104 + 0x400) + entry * 2;
    }
    return address;
}

/*
 * Resolves a table-indexed operand to an address relative to `base`: the
 * halfword at `table[index]` is a count of halfword units (multiplied by 2
 * below), with the same 0xFFFF/-1 "no address" sentinels as scGetAdrScript
 * collapsing to 0.
 */
int scGetImmAdrImmIdx2(int base, unsigned short *table, int index)
{
    int offset;
    int address;

    offset = table[index];
    if (offset == 0xFFFF || offset == -1) {
        offset = 0;
    }
    address = 0;
    if (offset != 0) {
        address = base + offset * 2;
    }
    return address;
}

short scGetTableNumIdx(int base, int index)
{
    int table;

    table = 0;
    if (base != 0) {
        table = *(int *)(_scriptWork + _nowScript * 1104 + 0x400) + base * 2;
    }
    return *(short *)(table + index * 2);
}

/* Reads a signed 16-bit table entry: `table[index]`. */
short scGetImmNumIdx(short *table, int index)
{
    return table[index];
}

int scGetAdrImmScript(ScriptTask *task)
{
    int table_index;
    ScriptRecord *script_record;
    unsigned short *table;

    table_index = scGetAdrScript(task);
    if (table_index == 0)
        return 0;

    script_record = (ScriptRecord *)(_scriptWork + _nowScript * 1104);
    table = (unsigned short *)script_record->dataTable;
    return (int)&table[table_index];
}

static int scERRORScript(void)
{
    return 0;
}

extern int scGetAdrScript(ScriptTask *task);

/*
 * scGOScript is the script VM's GO opcode wrapper: it stores the resolved
 * address at the branch-stack entry `branch_depth` selects, the same slot
 * scONGOScript above writes.
 */
static int scGOScript(ScriptTask *task)
{
    task->script_pc[task->branch_depth] = scGetAdrScript(task);
    return 1;
}

extern unsigned char D_004CC830[];

static int scGOSUBScript(ScriptTask *task)
{
    int address = scGetAdrScript(task);
    short depth = task->branch_depth;
    int depthU = (unsigned short)task->branch_depth + 1;

    if (depth < 3) {
        task->branch_depth = depthU;
        task->script_pc[(short)depthU] = address;
    } else {
        ((int (*)(unsigned char *))tracePrint)(D_004CC830);
    }
    return 1;
}

extern int tracePrint(unsigned char *fmt, unsigned int value);
extern unsigned char D_004CC850[];

/*
 * scRETURNScript is the script VM's RETURN opcode handler: it pops the
 * branch-stack entry the task's current depth points to (clearing it) and
 * decrements the depth; with nothing left to return to (branch_depth <= 0)
 * it reports the underflow through tracePrint instead.
 */
static int scRETURNScript(ScriptTask *task)
{
    short depth = task->branch_depth;
    int depthU = (unsigned short)task->branch_depth;

    if (depth > 0) {
        task->branch_depth = depthU - 1;
        task->script_pc[depth] = 0;
    } else {
        tracePrint(D_004CC850, depthU);
    }
    return 1;
}

static int scEXITScript(void)
{
    return 0;
}

extern const char D_004CC870[];

static int scBRAScript(ScriptTask *task)
{
    int a;
    int op;
    int b;
    int adr;
    int take;

    take = 0;
    a = scGetNumScript(task);
    op = scGetCmdScript(task);
    b = scGetNumScript(task);
    adr = scGetAdrScript(task);
    switch (op) {
    case 0:
        if (a == b) take = 1;
        break;
    case 1:
        if (a != b) take = 1;
        break;
    case 2:
        if (a > b) take = 1;
        break;
    case 3:
        if (a >= b) take = 1;
        break;
    case 4:
        if (a < b) take = 1;
        break;
    case 5:
        if (a <= b) take = 1;
        break;
    default:
        tracePrint((unsigned char *)D_004CC870, op);
        break;
    }
    if (take) {
        task->script_pc[task->branch_depth] = adr;
    }
    return 1;
}

static int scONGOSUB(ScriptTask *task)
{
    int index = scGetNumScript(task);
    int count = scGetCmdScript(task);
    int next = task->script_pc[task->branch_depth] + count;
    int result;

    if (index >= 0 && index < count) {
        result = scGetAdrIdx(task, index);
    } else {
        result = next;
    }
    task->script_pc[task->branch_depth] = next;
    return result;
}

/*
 * scONGOScript is the script VM's ONGO opcode wrapper.  scONGOSUB performs the
 * operand decoding and branch selection; this wrapper stores the result into
 * the branch-stack entry the task's current depth selects.
 */
static int scONGOScript(ScriptTask *task)
{
    int destination = scONGOSUB(task);
    short branch_depth = task->branch_depth;

    task->script_pc[branch_depth] = destination;
    return 1;
}

static int scONGOSUBScript(ScriptTask *task)
{
    int destination = scONGOSUB(task);
    short depth = task->branch_depth;
    int depthU = (unsigned short)task->branch_depth + 1;

    if (depth < 3) {
        task->branch_depth = depthU;
        task->script_pc[(short)depthU] = destination;
    }
    return 1;
}

/*
 * scCreateTask (main:0x002ea028, still assembly in this TU) takes the
 * script to create the task under, a task-index hint (-1 auto-assigns a free
 * slot, the same sentinel scOBJEVEScript passes below), the branch address to
 * seed script_pc[0] with (sc_get.h's ScriptTask comment) and the 16-byte
 * caller span it copies into the new task's +0x30 (the same comment).
 */
extern int scCreateTask(int script_index, int task_index, int address, unsigned char *data);

/*
 * scOBJEVEScript is the script VM's OBJEVE opcode handler: it decodes a
 * numeric operand and an address operand, creates a task at that address
 * (auto-assigning its slot), and stores the decoded number into the new
 * task's effect_scheduler halfword.
 */
static int scOBJEVEScript(ScriptTask *task)
{
    int number;
    int newTaskIndex;
    ScriptTask *newTask;

    number = scGetNumScript(task);
    newTaskIndex = scCreateTask(_nowScript, -1, scGetAdrScript(task), &task->unmodeled_20[0x10]);
    if (newTaskIndex >= 0) {
        newTask = (ScriptTask *)(_scriptWork + _nowScript * 1104 + newTaskIndex * 128);
        newTask->effect_scheduler = number;
    }
    return 1;
}

extern int _nowEvent;
extern int _nowScript;
static void scDeleteTaskAll(int event, int task_index);
/*
 * scGetNumScript decodes the current script command's next numeric operand.
 * Every opcode handler is called with the running ScriptTask in $a0 (as
 * scONGOScript and scPAUSEScript use it), and the handlers below hand that
 * task on to scGetNumScript: the R*Script handlers save $a0 across
 * scGetCmdScript and reload it before the call (daddu a0,s0 at 0x002eae90),
 * and scABORTScript, whose first call it is, leaves $a0 untouched
 * (0x002eabc4..0x002eabc8). scGetNumScript's own body does not read it.
 */
extern int scGetNumScript(ScriptTask *task);

/*
 * Deletes the task the decoded index selects.  A negative index deletes every
 * task of the given event instead (gp-relative _nowEvent/_nowScript at
 * 0x002eabdc/0x002eabf0).
 *
 * `event` first receives the scGetNumScript(task) result (discarded once
 * `taskIndex` is initialised from the same expression) and only later the
 * _nowEvent load: forms 01-03 (build/form-0{1,2,3}/functions/scABORTScript.json)
 * show that giving `taskIndex` and `event` independent initialisations, in
 * either declaration order, costs the compiler the shared epilogue between
 * the two branches (+8 bytes over the original); the chained assignment
 * below (form04) is what keeps it.
 */
static int scABORTScript(ScriptTask *task)
{
    int taskIndex;
    int event;

    taskIndex = (event = scGetNumScript(task));
    if (taskIndex < 0) {
        event = _nowEvent;
        scDeleteTaskAll(event, taskIndex);
    } else {
        scDeleteTask(_nowScript, taskIndex);
    }
    return 1;
}

static int scPAUSEScript(ScriptTask *task)
{
    task->flags |= 4; /* pause bit; scDispatchScript's `flags & 4` reads it */
    return 1;
}

extern unsigned int strlen(const char *s);

/*
 * scPRINTScript is the script VM's PRINT opcode handler: the current command
 * operand (task->script_pc[task->branch_depth], the same value
 * scGetCmdAdrScript below decodes) is the address, in the script's data
 * table, of an inline null-terminated string; this handler does not print it
 * (that trace call is compiled out of this build), but still has to skip the
 * script reader past the string's bytes, so it advances the same script_pc
 * entry by the string's length, padded to an even count of bytes plus its
 * terminator, in halfword units.
 */
static int scPRINTScript(ScriptTask *task)
{
    char *string;
    int length;

    string = (char *)0;
    if (task->script_pc[task->branch_depth] != 0) {
        string = (char *)((int)((ScriptRecord *)(_scriptWork + _nowScript * 1104))->dataTable
            + task->script_pc[task->branch_depth] * 2);
    }
    length = strlen(string);
    length = (length & 1) ? length + 1 : length + 2;
    task->script_pc[task->branch_depth] += length / 2;
    return 1;
}

/*
 * scGetCmdScript (still asm) decodes the running task's next command
 * operand: it reads the task the handler was given in $a0
 * (`lh $3,0x54($4)` = task->branch_depth at 0x002ea418,
 * `addiu $5,$4,0x8` = task->script_pc at 0x002ea41c).
 */
extern int scGetCmdScript(ScriptTask *task);
extern int scGetReg(int reg);

static int scRPUTScript(ScriptTask *task)
{
    scGetReg(scGetCmdScript(task));
    return 1;
}

extern const char D_004DBB38[];

/*
 * scRDUMPScript dumps the 16 script registers through the trace logger, 8 per
 * line, formatting each as " %04x" and re-terminating the line buffer between
 * lines.
 */
static int scRDUMPScript(void)
{
    char line[128];
    int length;
    int i;
    int j;

    length = 0;
    for (i = 0; i < 2; i++) {
        for (j = 0; j < 8; j++) {
            length += sprintf(line + length, D_004DBB38, scGetReg(i * 8 + j));
        }
        line[0] = 0;
    }
    return 1;
}

extern short _cmdPut;

static int scCMDPUTONScript(void)
{
    _cmdPut = 1;
    return 1;
}

static int scCMDPUTOFFScript(void)
{
    _cmdPut = 0;
    return 1;
}

extern void scSetReg(int reg, int value);

static int scRSETScript(ScriptTask *task)
{
    int reg = scGetCmdScript(task);

    scSetReg(reg, scGetNumScript(task));
    return 1;
}

static int scRINCScript(ScriptTask *task)
{
    int reg = scGetCmdScript(task);

    scSetReg(reg, scGetReg(reg) + 1);
    return 1;
}

static int scRDECScript(ScriptTask *task)
{
    int reg = scGetCmdScript(task);

    scSetReg(reg, scGetReg(reg) - 1);
    return 1;
}

static int scRADDScript(ScriptTask *task)
{
    int reg = scGetCmdScript(task);
    int operand = scGetNumScript(task);

    scSetReg(reg, scGetReg(reg) + operand);
    return 1;
}

static int scRSUBScript(ScriptTask *task)
{
    int reg = scGetCmdScript(task);
    int operand = scGetNumScript(task);

    scSetReg(reg, scGetReg(reg) - operand);
    return 1;
}

static int scRMULScript(ScriptTask *task)
{
    int reg = scGetCmdScript(task);
    int operand = scGetNumScript(task);

    scSetReg(reg, scGetReg(reg) * operand);
    return 1;
}

/*
 * `divisor` duplicates `operand` into its own local: form01
 * (build/form-01/functions/scRDIVScript.json) shows the original keeps a
 * third callee-saved register (s2) holding this value only for the `beql
 * s2,zero` zero-divide guard, separate from the register the `div`
 * instruction itself reads, and drops to two saved registers without it.
 */
static int scRDIVScript(ScriptTask *task)
{
    int reg = scGetCmdScript(task);
    int operand = scGetNumScript(task);
    int divisor = operand;

    if (divisor != 0) {
        scSetReg(reg, scGetReg(reg) / divisor);
    }
    return 1;
}

/* Same compiler-forced extra register as scRDIVScript; see its comment. */
static int scRMODScript(ScriptTask *task)
{
    int reg = scGetCmdScript(task);
    int operand = scGetNumScript(task);
    int divisor = operand;

    if (divisor != 0) {
        scSetReg(reg, scGetReg(reg) % divisor);
    }
    return 1;
}

static int scR_ANDScript(ScriptTask *task)
{
    int reg = scGetCmdScript(task);
    int operand = scGetNumScript(task);

    scSetReg(reg, scGetReg(reg) & operand);
    return 1;
}

static int scR_ORScript(ScriptTask *task)
{
    int reg = scGetCmdScript(task);
    int operand = scGetNumScript(task);

    scSetReg(reg, scGetReg(reg) | operand);
    return 1;
}

static int scR_XORScript(ScriptTask *task)
{
    int reg = scGetCmdScript(task);
    int operand = scGetNumScript(task);

    scSetReg(reg, scGetReg(reg) ^ operand);
    return 1;
}

static int scR_NOTScript(ScriptTask *task)
{
    int reg = scGetCmdScript(task);

    scSetReg(reg, ~scGetReg(reg));
    return 1;
}

static int scR_NEGScript(ScriptTask *task)
{
    int reg = scGetCmdScript(task);

    scSetReg(reg, -scGetReg(reg));
    return 1;
}

static int scRRNDScript(ScriptTask *task)
{
    int reg = scGetCmdScript(task);
    int lo = scGetNumScript(task);
    int hi = scGetNumScript(task);
    int r;

    if (hi < lo) {
        r = hi;
        hi = lo;
        lo = r;
    }
    hi = (short)(hi - lo);
    r = 0;
    if (hi != 0) {
        r = (short)(rand() % hi);
    }
    scSetReg(reg, r + lo);
    return 1;
}

/*
 * scREVEScript is the script VM's REVE opcode handler: it stores the
 * current script's header halfword at +0x446 (the header's other evidenced
 * entry is scDeleteTask's active-task counter at +0x448) into the operand
 * register scGetCmdScript decodes.
 */
static int scREVEScript(ScriptTask *task)
{
    int reg;
    short value;

    reg = scGetCmdScript(task);
    value = *(short *)(_scriptWork + _nowScript * 1104 + 0x446);
    scSetReg(reg, value);
    return 1;
}

static int scWAITCNTScript(ScriptTask *task)
{
    int wait_count;

    wait_count = scGetNumScript(task);
    if (wait_count <= 0)
        return 1;

    task->wait_count = wait_count;
    /* Reuse the local after the count is stored to hold the yielded mode. */
    wait_count = 1;
    task->wait_mode = wait_count;
    return 2;
}

/*
 * scWAITEVEScript is the WAIT-for-event opcode handler: it reads the event
 * number operand, records it as the task's wait_value and sets wait_mode to
 * 2, then returns the parser-yield status 2.
 */
static int scWAITEVEScript(ScriptTask *task)
{
    task->wait_value = scGetNumScript(task);
    task->wait_mode = 2;
    return 2;
}

/*
 * scWAITEFTScript is the WAIT-for-effect opcode handler. It consumes an
 * operand from the script stream (the scGetNumScript(task) call), but the
 * value it waits on is the effect_scheduler handle scEFFECTScript (still
 * asm) already stored in the task: it copies that into wait_value and sets
 * wait_mode to 3.
 */
static int scWAITEFTScript(ScriptTask *task)
{
    scGetNumScript(task);
    task->wait_mode = 3;
    task->wait_value = task->effect_scheduler;
    return 2;
}

/* scWAITMOVIEScript is the WAIT-for-movie opcode handler: no operand of its
 * own, it just sets wait_mode to 4 and yields. */
static int scWAITMOVIEScript(ScriptTask *task)
{
    task->wait_mode = 4;
    return 2;
}

/* scWAITMISSILEScript is the WAIT-for-missile opcode handler: no operand of
 * its own, it just sets wait_mode to 5 and yields. */
static int scWAITMISSILEScript(ScriptTask *task)
{
    task->wait_mode = 5;
    return 2;
}

/* scFADEONScript sets the fade-on bit of the task's flags word and returns
 * the running status 1. */
static int scFADEONScript(ScriptTask *task)
{
    task->flags |= 0x100;
    return 1;
}

extern void func_A31500(void *out, int kind);
extern void func_A31920(int kind, float *params);
extern void *memset(void *dst, int val, unsigned int n);
typedef struct {
    int a;
    int b;
} FreezeIds;
extern int D_004DBB40[4];

static void scFreezeCamera(int effect_no)
{
    float *new_var;
    FreezeIds ids;
    float params[44];
    FreezeIds *new_var2;
    int *p;
    int i;

    if ((unsigned int)(effect_no - 0x7D0) < 0x64u) {
        float *ip;
        ip = params;
        ip = ip + 4;
        new_var = params;
        ids = *(new_var2 = (FreezeIds *)&D_004DBB40[0]);
        p = &ids.a;
        for (i = 1; i >= 0; i--) {
            memset(new_var, 0, sizeof(params));
            func_A31500(ip, *p);
            params[0] = 0.0f;
            params[28] = 0.0f;
            func_A31920(*p, params);
            p += 1;
        }
    }
}

extern void sdvSetAmbState(int state, int effect_no);
extern void sdvSetAmbState2(int state, int effect_no);

/*
 * scSetAmbient is the script VM's ambient-state opcode handler: outside an
 * event it starts (or overrides, when `flags & 0x100`) the ambient state for
 * `effect_no`.
 */
static void scSetAmbient(ScriptTask *task)
{
    short effectNo;

    if (_nowEvent != 0) {
        return;
    }
    effectNo = task->effect_no;
    if (task->flags & 0x100) {
        sdvSetAmbState2(1, effectNo);
        return;
    }
    sdvSetAmbState(1, effectNo);
}

extern int scGetAdrImmScript(ScriptTask *task);

/*
 * sefCreateScheduler (main:0x002e5900) and sefCreateBattleActorTbl
 * (main:0x002e63f0) are still assembly in main/tu211/sef.c. sefCreateScheduler
 * is called here with the task's own two 16-byte spans at +0x20/+0x30 (the
 * same +0x30 span scCreateTask's own comment above documents) and the current
 * script's data table pointer; -1 is the same "auto-assign" sentinel
 * scOBJEVEScript's scCreateTask call above uses for its task-index argument.
 */
extern int sefCreateScheduler(int address, void *taskField0x30, void *taskField0x20, int table, int taskIndex);
extern void sefCreateBattleActorTbl(short effect_no);

/* scFreezeCamera is static; defined above its caller. */
static void scFreezeCamera(int effect_no);

/*
 * scEFFECTScript is the script VM's EFFECT opcode handler: a resolved address
 * creates an effect scheduler seeded from the task's own state, records the
 * scheduler handle in the task's effect_scheduler field (the same field the
 * WAIT-for-effect handler above reads back), and, once the scheduler starts
 * successfully, applies the task's ambient state and freezes the camera for
 * its effect.
 */
static int scEFFECTScript(ScriptTask *task)
{
    int address;
    int schedulerId;

    address = scGetAdrImmScript(task);
    if (address != 0) {
        schedulerId = sefCreateScheduler(address, &task->unmodeled_20[0x10], &task->unmodeled_20[0],
            (int)((ScriptRecord *)(_scriptWork + _nowScript * 1104))->dataTable, -1);
        task->effect_scheduler = schedulerId;
        sefCreateBattleActorTbl(task->effect_no);
        if (schedulerId >= 0) {
            scSetAmbient(task);
            scFreezeCamera(task->effect_no);
        }
    }
    return 1;
}

extern int srsGetEffect2Idx(int effectNo);
static inline int scEff2GetAdr(ScriptTask *task, int idx)
{
    unsigned short value = scGetAdrIdx(task, idx);

    if (value == 0) {
        return 0;
    }
    return (int)((ScriptRecord *)(_scriptWork + _nowScript * 1104))->dataTable + value * 2;
}

static int scEFFECT2Script(ScriptTask *task)
{
    int count;
    int idx;
    int next;
    int address;

    address = 0;
    count = scGetCmdScript(task);
    idx = srsGetEffect2Idx(task->effect_no);
    if ((unsigned short)(task->effect_no - 0xB54) < 0x63) {
        idx = 1;
    }
    next = task->script_pc[task->branch_depth] + count;
    if (idx < count) {
        address = scEff2GetAdr(task, idx);
    }
    task->script_pc[task->branch_depth] = next;
    if (address != 0) {
        task->effect_scheduler = sefCreateScheduler(address, &task->unmodeled_20[0x10], &task->unmodeled_20[0],
            (int)((ScriptRecord *)(_scriptWork + _nowScript * 1104))->dataTable, -1);
        sefCreateBattleActorTbl(task->effect_no);
    }
    return 1;
}

extern int sefCreateScheduler2(int effect_no, int value2, int value3, int value4, int flags, int value5);

static int scEFFECT3Script(ScriptTask *task)
{
    int num;
    int address;
    int address2;
    int table;
    int save34;
    short save46;
    int result;

    num = scGetNumScript(task);
    address = scGetAdrImmScript(task);
    address2 = scGetAdrImmScript(task);
    if (_nowEvent == 0) {
        table = _nowScript;
        save34 = *(int *)&task->unmodeled_20[0x14];
        save46 = *(short *)&task->unmodeled_46[0];
        *(int *)&task->unmodeled_20[0x14] = 0;
        *(short *)&task->unmodeled_46[0] = 0;
        result = sefCreateScheduler(address, &task->unmodeled_20[0x10], &task->unmodeled_20[0],
            (int)((ScriptRecord *)(_scriptWork + table * 1104))->dataTable, -1);
        *(int *)&task->unmodeled_20[0x14] = save34;
        *(short *)&task->unmodeled_46[0] = save46;
        if (result >= 0) {
            scSetAmbient(task);
            scFreezeCamera(task->effect_no);
        }
    }
    task->effect_scheduler = sefCreateScheduler2(address2, (int)&task->unmodeled_20[0x10], (int)&task->unmodeled_20[0],
        (int)((ScriptRecord *)(_scriptWork + _nowScript * 1104))->dataTable, num * _nowEvent, -1);
    sefCreateBattleActorTbl(task->effect_no);
    return 1;
}

extern const char D_004DBB48[];
extern const char D_004CC898[];
extern void func_A32FA8(char *);

static int scMOVIEScript(ScriptTask *task)
{
    char buf[256];
    char *string;
    int length;

    string = (char *)0;
    if (task->script_pc[task->branch_depth] != 0) {
        string = (char *)((int)((ScriptRecord *)(_scriptWork + _nowScript * 1104))->dataTable
            + task->script_pc[task->branch_depth] * 2);
    }
    length = strlen(string);
    length = (length & 1) ? length + 1 : length + 2;
    task->script_pc[task->branch_depth] += length / 2;
    if (_nowEvent == 0) {
        sprintf(buf, D_004DBB48, D_004CC898, string);
        func_A32FA8(buf);
    }
    return 1;
}

extern int scGetAdrImmScript(ScriptTask *task);
extern int srsAnalyzeEftNo(short effectId, unsigned char *charId, int *effectCategory);
extern int _scMslCate;

/*
 * scMISSILEScript is the script VM's MISSILE opcode handler: outside an
 * event, a nonzero resolved address stores itself as `missile_adr`, marks
 * the task missile-active and sets flags bit 0x20, clears the two halfwords
 * at +0x66/+0x68 (no read of either is evidenced in this allocation), and
 * hands the task's `effect_no` to srsAnalyzeEftNo for category analysis.
 */
static int scMISSILEScript(ScriptTask *task)
{
    unsigned char charId;
    int address;

    address = scGetAdrImmScript(task);
    if (address != 0 && _nowEvent == 0) {
        task->missile_adr = address;
        task->missile_active = 1;
        task->flags |= 0x20;
        task->missile_reset0 = 0;
        task->missile_reset1 = 0;
        srsAnalyzeEftNo(task->effect_no, &charId, &_scMslCate);
    }
    return 1;
}

static int scMISSILE3Script(ScriptTask *task)
{
    unsigned char charId;
    int count;
    int address;

    count = scGetNumScript(task);
    address = scGetAdrImmScript(task);
    if (address != 0) {
        task->missile_active = 1;
        task->missile_adr = address;
        task->flags |= 0x20;
        task->missile_reset1 = 0;
        task->missile_reset0 = -count * _nowEvent;
        srsAnalyzeEftNo(task->effect_no, &charId, &_scMslCate);
    }
    return 1;
}

static int scDispatchScript(ScriptTask *task)
{
    unsigned short flags = task->flags;

    if (flags == 0)
        return 0;
    if (flags & 4)
        return 4;

    if (flags & 0x10) {
        scWaitParseScript(task);
        flags = task->flags;
        if (flags & 0x10)
            goto check_move;
    }

    scParseScript(task);
    flags = task->flags;

check_move:
    if (flags & 0x20)
        scMoveParseScript(task);
    return 1;
}

extern int (*_scFuncHandler[0x49])();

static int scParseScript(ScriptTask *task)
{
    int count;
    int ret;
    int cmd;
    unsigned short flags;

    count = 0;
    for (;;) {
        cmd = scGetCmdScript(task);
        ret = _scFuncHandler[cmd](task);
        if (ret == 0) break;
        flags = task->flags;
        if (flags == 0) goto out;
        if (flags & 4) goto out;
        if (ret == 2) {
            task->flags = flags | 0x10;
            goto out;
        }
        if (++count > 2000) {
            goto out;
        }
    }
    scDeleteTask(_nowScript, _nowEvent);
out:
    return 1;
}

extern int **svGetScript(int eftNo);
extern unsigned char D_004CC790[];
static inline unsigned short scCfNormAdr(unsigned short *table)
{
    int value;
    int raw;

    raw = *table;
    value = (short)raw & 0xFFFF;
    if (raw == 0xFFFF || raw == -1) {
        value = 0;
    }
    return value;
}
static inline unsigned short scCfNormAdr2(unsigned short *p)
{
    int value = *p;

    if (value == 0xFFFF || value == -1) {
        value = 0;
    }
    return value;
}

void *scAnalyzeScriptCf(int eftNo, int *out)
{
    int **slot;
    char *data;
    int value;
    short type;
    int idx;
    void *ret;

    idx = scFindScriptData(eftNo);
    *out = 0;
    if (idx < 0) {
        tracePrint(D_004CC790, eftNo);
        return 0;
    }
    slot = svGetScript(eftNo);
    if (slot != 0) {
        data = (char *)*slot;
        if (data != 0) {
            type = *(short *)(data + 0x10);
            value = 0;
            if (type == 0x3C) {
                value = scCfNormAdr((unsigned short *)(data + 0x12));
            } else if (type == 0x3D) {
                idx = srsGetEffect2Idx(eftNo);
                if (idx < *(short *)(data + 0x12)) {
                    value = scCfNormAdr((unsigned short *)(data + idx * 2 + 0x14));
                }
            } else if (type == 0x3E) {
                value = scCfNormAdr2((unsigned short *)(data + 0x14));
            }
            ret = 0;
            if (value != 0) {
                *out = value;
                ret = data;
            }
            return ret;
        }
    }
    return 0;
}

struct EventTask *scGetTaskAdr(int script_index, int task_index)
{
    if (task_index < 0)
        return 0;

    return (struct EventTask *)&_scriptWork[script_index * 1104 + task_index * 128];
}

extern unsigned char D_004CC818[];

/*
 * Resolves a script-register selector (0-15) to the address of its backing
 * storage in the current script's record (+0x404, 16 4-byte slots); an
 * out-of-range selector reports the error through tracePrint and returns
 * NULL instead.
 */
void *scGetRegAdr(unsigned int reg)
{
    if (reg >= 16u) {
        tracePrint(D_004CC818, reg);
        return (void *)0;
    }
    return _scriptWork + _nowScript * 1104 + 0x404 + reg * 4;
}

/*
 * Collapses the same 0xFFFF/-1 "no address" sentinels scGetAdrScript and
 * scGetImmAdrImmIdx2 above document to 0; any other offset is returned as-is.
 */
int scOfsToAdr(int offset)
{
    if (offset == 0xFFFF || offset == -1) {
        offset = 0;
    }
    return offset;
}

/*
 * Converts a halfword-unit immediate index into an absolute address in the
 * current script's data table: 0 stays 0, any other index is doubled and
 * added to the table pointer, the same as scGetTableAdrImmIdx above.
 */
int scAdrToImm(int index)
{
    int address;

    address = 0;
    if (index != 0) {
        address = *(int *)(_scriptWork + _nowScript * 1104 + 0x400) + index * 2;
    }
    return address;
}

/*
 * Reads the running task's next command operand (script_pc[branch_depth],
 * still decoded the same way scGetCmdScript is) and, when nonzero, turns it
 * into an absolute address in the current script's data table the same way
 * scAdrToImm above does.
 */
int scGetCmdAdrScript(ScriptTask *task)
{
    int operand;
    int address;

    address = 0;
    operand = task->script_pc[task->branch_depth];
    if (operand != 0) {
        address = *(int *)(_scriptWork + _nowScript * 1104 + 0x400) + operand * 2;
    }
    return address;
}
