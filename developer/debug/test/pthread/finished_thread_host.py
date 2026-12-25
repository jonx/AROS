#!/usr/bin/env python3
# Copyright (C) 2026 John KNIPPER <code@jkn.me>
# Licensed under the AROS Public License (APL) Version 1.1
"""Call pthread_cancel() and pthread_getaffinity_np() of compiler/pthread
off-target on threads that have finished, and end a thread with a joiner.

A thread sets finished under thread_sem and its task is freed soon after.
Whoever uses the task of another thread does so with the semaphore held and
only when finished is not set; a finished thread is still a valid argument
until it is joined. The thread's end signals its joiner before it releases
the semaphore: a joiner awake for another reason returns as soon as it has
it, and may end. Each rule is dropped once and must then be noticed.
"""
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[4] / 'compiler/pthread'
HOST = r'''
#include <assert.h>
#include <errno.h>
#include <stddef.h>
#include <stdio.h>
#undef ESRCH
#define ESRCH 3
#define D(x)
#define TRUE 1
#include <string.h>
#define FALSE 0
typedef int BOOL; typedef unsigned long ULONG; typedef unsigned pthread_t; typedef int cpu_set_t;
enum { PTHREAD_CANCEL_DEFERRED, PTHREAD_CANCEL_ASYNCHRONOUS };
enum { PTHREAD_CANCEL_ENABLE, PTHREAD_CANCEL_DISABLE };
#define SIGBREAKF_CTRL_C 0x1000
#define SIGF_PARENT 4
struct Task { int gone, signals; };
typedef struct { struct Task *task, *parent, *waiter; int canceled, canceltype, cancelstate, finished, detached, held; } ThreadInfo;
static struct Task me, worker, joiner;
static ThreadInfo info;
static int thread_sem, exits, asked;
#define GET_THIS_TASK (&me)
static ThreadInfo *GetThreadInfo(pthread_t t) { return t == 1 ? &info : NULL; }
static void ObtainSemaphore(int *s) { ++*s; }
/* What another CPU may do once the semaphore is free */
static void ReleaseSemaphore(int *s)
{
    assert(*s > 0);
    if (!--*s && info.finished) { worker.gone = 1; joiner.gone = 1; }
}
static void use(struct Task *t) { assert(t && !t->gone && "task still there"); assert(thread_sem && "with the semaphore"); }
static void Signal(struct Task *t, ULONG set) { use(t); t->signals |= set; }
static void Forbid(void) {}
static void pthread_testcancel(void) { assert(!thread_sem); exits++; }
static int _pthread_task_to_cpuset(struct Task *t, size_t n, cpu_set_t *c) { use(t); (void)n; *c = 1; asked++; return 0; }
int pthread_cancel(pthread_t thread)
@CANCEL@
int pthread_getaffinity_np(pthread_t thread, size_t cpusetsize, cpu_set_t *cpuset)
@AFFINITY@
static void end_of_thread(ThreadInfo *inf)
{
    struct Task *waiter;
@END@
}
static void live(struct Task *t)
{
    me = worker = joiner = (struct Task){ 0 };
    info = (ThreadInfo){ .task = t, .parent = &me };
}
int main(void)
{
    cpu_set_t set = 0;

    /* A running thread is signalled once and told apart from no thread */
    live(&worker);
    assert(pthread_cancel(1) == 0 && worker.signals == SIGBREAKF_CTRL_C && info.canceled && !thread_sem);
    assert(pthread_cancel(1) == ESRCH && pthread_cancel(2) == ESRCH && !thread_sem);
    assert(pthread_getaffinity_np(1, 4, &set) == 0 && set == 1 && asked == 1 && !thread_sem);

    /* The caller itself: deferred by a signal, asynchronous at once */
    live(&me);
    assert(pthread_cancel(1) == 0 && me.signals == SIGBREAKF_CTRL_C && !exits);
    live(&me);
    info.canceltype = PTHREAD_CANCEL_ASYNCHRONOUS;
    assert(pthread_cancel(1) == 0 && !me.signals && exits == 1);

    /* The end: the joiner is signalled while it cannot have returned */
    live(&worker);
    info.waiter = &joiner;
    end_of_thread(&info);
    assert(joiner.signals == SIGF_PARENT && info.finished && !thread_sem && worker.gone);

    /* Finished, not joined: cancel is accepted and touches no task */
    assert(pthread_cancel(1) == 0 && info.canceled && !thread_sem);
    assert(pthread_getaffinity_np(1, 4, &set) == ESRCH && asked == 1 && !thread_sem);
    puts("PASS");
    return 0;
}
'''


def body(name):
    s = (ROOT / name).read_text(encoding='latin-1')
    return s[s.index('\n{') + 1:s.rindex('\n}') + 2]


def one(text, old, new):
    assert text.count(old) == 1, old
    return text.replace(old, new)


cancel, affinity = body('pthread_cancel.c'), body('pthread_getaffinity_np.c')
s = (ROOT / 'pthread_create.c').read_text(encoding='latin-1')
start = s.index('    // decide under thread_sem: pthread_detach() and pthread_join() may run')
end = s[start:s.index('\n}', start)]
wake = '        Signal(waiter, SIGF_PARENT);\n'
release = '    ReleaseSemaphore(&thread_sem);'
late = one(one(end, '    if (waiter)\n' + wake, ''), release, release + '\n    if (waiter)\n' + wake)
cases = {'production': (cancel, affinity, end, True),
         'cancel-finished': (one(cancel, '!inf->finished && ', ''), affinity, end, False),
         'cancel-unlocked': (cancel.replace('ObtainSemaphore(&thread_sem);', '').replace('ReleaseSemaphore(&thread_sem);', ''), affinity, end, False),
         'affinity-finished': (cancel, one(affinity, ' && !inf->finished', ''), end, False),
         'joiner-signalled-late': (cancel, affinity, late, False)}
with tempfile.TemporaryDirectory(prefix='finished-thread-') as tmp:
    for name, (c, a, e, passes) in cases.items():
        f = Path(tmp) / (name + '.c')
        f.write_text(HOST.replace('@CANCEL@', c).replace('@AFFINITY@', a).replace('@END@', e))
        subprocess.run(['clang', '-std=gnu11', '-Wall', '-Wextra', '-Werror', '-fsanitize=address,undefined',
                        '-g', str(f), '-o', str(f.with_suffix(''))], check=True)
        r = subprocess.run([str(f.with_suffix(''))], capture_output=True, text=True, timeout=10)
        assert (r.returncode == 0) == passes and (passes or 'task still there' in r.stderr or 'with the semaphore' in r.stderr), (name, r.stderr)
        print(name, 'PASS' if passes else 'rejected')
