/* Copyright (C) 2026 John KNIPPER <code@jkn.me>
 * Licensed under the AROS Public License (APL) Version 1.1
 *
 * threadstorm SECONDS WORKERS: threads that end at once, on their own or
 * cancelled, before, while and after they are waited for. Checks every
 * result, and that each thread ran exactly as often as it was started. */
#include <pthread.h>
#include <sched.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include <unistd.h>

#define MAX_WORKERS 32
static volatile int stop;
static unsigned long started[MAX_WORKERS], ran[MAX_WORKERS], cancelled[MAX_WORKERS];
static const char *failed;

struct Gate { pthread_mutex_t lock; pthread_cond_t open; int is_open; unsigned long *ran; };

static void *plain(void *arg)
{
    __atomic_add_fetch((unsigned long *)arg, 1, __ATOMIC_RELAXED);
    return arg;
}

static void unlock(void *arg) { pthread_mutex_unlock(arg); }

/* Waits at a gate that is opened, or never: then it is cancelled there */
static void *waits(void *arg)
{
    struct Gate *gate = arg;

    __atomic_add_fetch(gate->ran, 1, __ATOMIC_RELAXED);
    pthread_mutex_lock(&gate->lock);
    pthread_cleanup_push(unlock, &gate->lock);
    while (!gate->is_open)
        pthread_cond_wait(&gate->open, &gate->lock);
    pthread_cleanup_pop(1);
    return arg;
}

#define CHECK(c) do { if (!(c)) { failed = #c; stop = 1; return NULL; } } while (0)

static void *worker(void *arg)
{
    int me = (int)(long)arg, turn = 0;

    while (!stop)
    {
        struct Gate gate = { PTHREAD_MUTEX_INITIALIZER, PTHREAD_COND_INITIALIZER, 0, &ran[me] };
        pthread_t a, b, c;
        void *result;

        /* Finished or not when it is cancelled: the result says which */
        CHECK(pthread_create(&a, NULL, plain, &ran[me]) == 0);
        if (turn & 1)
            sched_yield();
        CHECK(pthread_cancel(a) == 0);
        CHECK(pthread_join(a, &result) == 0);
        CHECK(result == &ran[me] || result == PTHREAD_CANCELED);

        CHECK(pthread_mutex_init(&gate.lock, NULL) == 0 && pthread_cond_init(&gate.open, NULL) == 0);
        CHECK(pthread_create(&b, NULL, waits, &gate) == 0);
        CHECK(pthread_create(&c, NULL, waits, &gate) == 0);
        CHECK(pthread_cancel(c) == 0);
        CHECK(pthread_join(c, &result) == 0 && result == PTHREAD_CANCELED);
        pthread_mutex_lock(&gate.lock);
        gate.is_open = 1;
        pthread_cond_broadcast(&gate.open);
        pthread_mutex_unlock(&gate.lock);
        CHECK(pthread_join(b, &result) == 0 && result == &gate);
        pthread_cond_destroy(&gate.open);
        pthread_mutex_destroy(&gate.lock);
        started[me] += 3;
        cancelled[me]++;
        turn++;
    }
    return NULL;
}

int main(int argc, char **argv)
{
    int seconds = argc > 1 ? atoi(argv[1]) : 10, workers = argc > 2 ? atoi(argv[2]) : 4, i, s;
    pthread_t threads[MAX_WORKERS];
    unsigned long total = 0, seen = 0;

    if (seconds < 1 || workers < 1 || workers > MAX_WORKERS)
        return 10;
    for (i = 0; i < workers; i++)
        if (pthread_create(&threads[i], NULL, worker, (void *)(long)i))
            return 20;
    for (s = 0; s < seconds && !failed; s++)
    {
        sleep(1);
        for (total = 0, i = 0; i < workers; i++)
            total += started[i];
        printf("%d s: %lu threads\n", s + 1, total);
        fflush(stdout);
    }
    stop = 1;
    for (i = 0; i < workers; i++)
        pthread_join(threads[i], NULL);
    for (total = 0, i = 0; i < workers; i++)
    {
        total += started[i];
        seen += ran[i];
    }
    if (!failed && seen != total)
        failed = "a thread that was started did not run once";
    printf("threadstorm %s: %lu threads, %lu ran%s%s\n", failed ? "FAIL" : "PASS", total, seen,
        failed ? ", " : "", failed ? failed : "");
    return failed ? 20 : 0;
}
