#!/usr/bin/env python3
# Copyright (C) 2026 John KNIPPER <code@jkn.me>
# Licensed under the AROS Public License (APL) Version 1.1.
"""A CPU does not go on with a task it has given to the others.

Runs core_Switch() and core_Dispatch() of each SMP scheduler, taken from the
sources, with modeled locks and lists. Between the switch and the dispatch
another CPU takes the task, which then ends there, or is freed. The first CPU
has nothing else to run and must go idle: it used to resume the task a second
time, on the stack the other CPU was using. HOST only."""
import re, subprocess, tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[5]
HEAD = r'''
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#define __AROSEXEC_SMP__ 1
typedef int BOOL; typedef int32_t LONG; typedef uint32_t ULONG; typedef unsigned char UBYTE;
typedef signed char BYTE; typedef uintptr_t IPTR; typedef unsigned cpuid_t;
#define TRUE 1
#define FALSE 0
#define TS_INVALID 0
#define TS_ADDED 1
#define TS_RUN 2
#define TS_READY 3
#define TS_WAIT 4
#define TS_REMOVED 6
#define TS_TOMBSTONED 7
#define TS_SPIN 8
#define TS_FROZEN 9
#define TF_SWITCH 64
#define TF_LAUNCH 128
#define IETF_WOKEN 1
#define IETF_FREEZE_PENDING 2
#define EXECF_CPUAffinity 1
#define AN_StackProbe 1
#define SPINLOCK_MODE_WRITE 1
#define STALL_SWITCH 0
#define STALL_QUANTUM 0
#define STALL_FIRST 0
#define STALL_RUN 0
#define STALL_IDLE 0
#define D(x)
#define DSCHED(x)
#define DEBUGCOLOR_SET
#define DEBUGCOLOR_RESET
#define DEBUGFUNCCOLOR_SET
#define bug(...) ((void)0)
#define _bug(...) ((void)0)
#define CORE_SCHEDULER_BUG(...) ((void)0)
#define CORE_SCHEDULER_TIME_AVAILABLE() 0
#define CORE_SCHEDULER_TIME_US() 0
#define core_Trace(...) ((void)0)
#define AROS_UFC1NR(...) ((void)0)
#define Alert(x) ((void)0)
#define Exec_StackProbe(...) ((void)0)
#define AROS_ATOMIC_INC(x) (++(x))
struct Node { struct Node *ln_Succ, *ln_Pred; BYTE ln_Pri; const char *ln_Name; };
struct List { struct Node *head; };
struct IntETask { IPTR iet_CpuNumber; void *iet_CpuAffinity; UBYTE iet_FreezeFlags; ULONG iet_FrozenState, iet_QuantumLeft; };
struct Task { struct Node tc_Node; UBYTE tc_State, tc_Flags; BYTE tc_IDNestCnt, tc_TDNestCnt;
    IPTR tc_SPReg, tc_SPLower, tc_SPUpper; ULONG tc_SigWait; struct IntETask et; };
typedef int spinlock_t;
struct ExecBase { struct List TaskReady, TaskWait, TaskSpinning, TaskRunning;
    spinlock_t TaskRunningSpinLock, TaskReadySpinLock, TaskWaitSpinLock, TaskSpinningLock;
    ULONG IntFlags, DispCount, IdleCount; struct Task *this; };
static struct ExecBase base, *SysBase = &base;
static uint64_t core_dispatched_us[32];
static int cpu_evict, cpu_park, cpu_quantum, cpu_idnest = -1, cpu_tdnest = -1, cpu_elapsed;
#define PrivExecBase(b) (b)
#define GetIntETask(t) (&(t)->et)
#define GetCPUNumber() 0
#define KrnGetCPUNumber() 0
#define krnRVCPUNumber() 0
#define EXEC_IRQFIQ_DISABLE() 0
#define EXEC_IRQFIQ_RESTORE(x) ((void)(x))
#define GET_THIS_TASK (base.this)
#define SET_THIS_TASK(t) (base.this = (t))
#define SET_THIS_TASK_LOCKED(t) (base.this = (t), Enqueue(&base.TaskRunning, &(t)->tc_Node))
#define IDNESTCOUNT_GET cpu_idnest
#define IDNESTCOUNT_SET(x) (cpu_idnest = (x))
#define TDNESTCOUNT_GET cpu_tdnest
#define SCHEDELAPSED_GET cpu_elapsed
#define SCHEDELAPSED_SET(x) (cpu_elapsed = (x))
#define SCHEDQUANTUM_GET 4
#define FLAG_SCHEDQUANTUM_ISSET cpu_quantum
#define FLAG_SCHEDQUANTUM_CLEAR (cpu_quantum = 0)
#define FLAG_SCHEDSWITCH_SET ((void)0)
#define FLAG_SCHEDPARK_ISSET cpu_park
#define FLAG_SCHEDPARK_CLEAR (cpu_park = 0)
#define FLAG_SCHEDEVICT_ISSET cpu_evict
#define FLAG_SCHEDEVICT_SET (cpu_evict = 1)
#define FLAG_SCHEDEVICT_CLEAR (cpu_evict = 0)
#define core_AffinityMatch(t, m) 1
#define core_FreezePending(t) 0
#define core_APIC_CPUInMask(c, m) 1
#define core_HigherPriorityReady(t, m) 0
#define core_EnqueueReadyFirst(t) ((void)0)
#define GetHead(l) ((l)->head)
#define GetSucc(n) (((struct Node *)(n))->ln_Succ)
static struct List *on(struct Node *n)
{
    struct List *all[] = { &base.TaskReady, &base.TaskWait, &base.TaskSpinning, &base.TaskRunning };
    for (int i = 0; i < 4; i++)
        for (struct Node *x = all[i]->head; x; x = x->ln_Succ) if (x == n) return all[i];
    return NULL;
}
static void Enqueue(struct List *l, struct Node *n) { assert(!on(n)); n->ln_Succ = l->head; l->head = n; }
static void Remove(struct Node *n)
{
    struct List *l = on(n);
    assert(l);
    for (struct Node **at = &l->head; *at; at = &(*at)->ln_Succ) if (*at == n) { *at = n->ln_Succ; break; }
}
#define REMOVE(n) Remove(n)
static struct Task a;
/* What the other CPU does with the task once it may, or nothing */
static int other = -1;
static void KrnSpinLock(spinlock_t *l, void *hook, int mode) { (void)hook; (void)mode; assert(!*l); *l = 1; }
static void KrnSpinUnLock(spinlock_t *l)
{
    assert(*l); *l = 0;
    if (l != &base.TaskRunningSpinLock || other < 0 || base.TaskReadySpinLock || !on(&a.tc_Node) ||
        on(&a.tc_Node) == &base.TaskRunning) return;
    Remove(&a.tc_Node);
    a.tc_State = other; a.et.iet_CpuNumber = 1;
    if (other == TS_ADDED) { memset(&a, 0, sizeof(a)); a.tc_State = TS_ADDED; }   /* freed, and a new task there */
    other = -1;
}
'''
TAIL = r'''
static void reset(int state)
{
    memset(&base, 0, sizeof(base)); memset(&a, 0, sizeof(a));
    a.tc_State = state; a.tc_SPReg = 8; a.tc_SPUpper = 16; a.tc_IDNestCnt = -1;
    base.this = &a; cpu_evict = cpu_park = cpu_quantum = 0; other = -1;
    if (state != TS_TOMBSTONED) Enqueue(&base.TaskRunning, &a.tc_Node);
}
int main(void)
{
    static const int states[] = { TS_TOMBSTONED, TS_REMOVED, TS_RUN, TS_INVALID, TS_ADDED };
    for (unsigned i = 0; i < sizeof(states) / sizeof(*states); i++) {
        reset(TS_RUN); other = states[i];
        core_Switch();
        assert(other < 0);
        assert(core_Dispatch() == NULL);                    /* idle */
        assert(!on(&a.tc_Node) && a.tc_State == states[i]); /* and the task untouched */
    }
    /* Nobody took it: this CPU does, from the list */
    reset(TS_RUN); core_Switch();
    assert(a.tc_State == TS_READY && core_Dispatch() == &a && a.tc_State == TS_RUN && !cpu_evict);
    /* It was woken in the meantime and runs here again */
    reset(TS_RUN); core_Switch(); Remove(&a.tc_Node); Enqueue(&base.TaskWait, &a.tc_Node); a.tc_State = TS_WAIT;
    assert(core_Dispatch() == NULL);
    Remove(&a.tc_Node); Enqueue(&base.TaskReady, &a.tc_Node); a.tc_State = TS_READY;
    assert(core_Dispatch() == &a && !cpu_evict);
#if ENDS_HERE
    /* One that ends here and is switched away finishes here */
    reset(TS_REMOVED); core_Switch();
    assert(a.tc_State == TS_TOMBSTONED && core_Dispatch() == &a);
#endif
    /* One that spins for a lock tries again */
    reset(TS_SPIN); core_Switch();
    assert(core_Dispatch() == &a && a.tc_State == TS_RUN);
    puts("PASS given up task");
    return 0;
}
'''

def function(text, name):
    start = text.index('\n%s(void)\n{' % name) + 1
    return text[start:text.index('\n}\n', start) + 3]

def run(name, code, good, ends_here):
    with tempfile.TemporaryDirectory() as d:
        d = Path(d)
        (d / 't.c').write_text(HEAD + 'struct Task *core_Dispatch(void);\n' + code + TAIL)
        subprocess.run(['clang', '-O1', '-g', '-fsanitize=address,undefined', '-w', '-DENDS_HERE=%d' % ends_here,
                        str(d / 't.c'), '-o', str(d / 't')], check=True)
        try:
            r = subprocess.run([str(d / 't')], capture_output=True, text=True, timeout=5)
            passed = r.returncode == 0
        except subprocess.TimeoutExpired:   # all-pc switched and dispatched the task for ever
            passed = False
        assert passed == good, (name, r.stdout, r.stderr)
        print('PASS' if good else 'REJECTED', name)

for port in ('aarch64-native', 'arm-native', 'riscv-native', 'all-pc'):
    text = (ROOT / 'arch' / port / 'kernel/kernel_scheduler.c').read_text(encoding='latin-1')
    code = function(text, 'void core_Switch') + function(text, 'struct Task *core_Dispatch')
    # all-pc reports a task that ends and does not launch it
    run(port, code, True, port != 'all-pc')
    given = re.sub(r'(if \(newState != TS_SPIN\)\s*)?FLAG_SCHEDEVICT_SET;', '', code)
    assert given != code
    run(port + ' without the mark', given, False, port != 'all-pc')
