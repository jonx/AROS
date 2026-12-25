/*
    Copyright (C) 2026 John KNIPPER <code@jkn.me>
    Licensed under the AROS Public License (APL) Version 1.1

    Desc: getenv() keeps the strings it returned. The program reads two
          variables and the first string must survive the second call, a
          second read of the same variable and a change of its value. Then
          several threads each read a variable of their own, of changing
          length, and every string must hold what that thread asked for.
          stdcio.library and posixc.library each have a getenv(): both run.
*/
#define _GNU_SOURCE
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define THREADS 8
#define ROUNDS  2000
#define SIZES   6

static char names[THREADS][SIZES][32];
static char values[THREADS][SIZES][1024];
static pthread_barrier_t start;

extern char *__stdcio_getenv(const char *name);
extern char *__posixc_getenv(const char *name);
static char *(*lookup)(const char *name);

static void *reader(void *arg)
{
    unsigned id = (unsigned)(size_t)arg;
    unsigned long round, bad = 0;

    pthread_barrier_wait(&start);
    for (round = 0; round < ROUNDS; round++) {
        unsigned size = round % SIZES;
        const char *got = lookup(names[id][size]);

        if (got == NULL || strcmp(got, values[id][size]) != 0)
            bad++;
        /* a missing variable costs a look into ENV: */
        if (round % 64 == 0 && lookup("GETENV_THREADS_NOT_SET") != NULL)
            bad++;
    }
    return (void *)bad;
}

static unsigned long check(void)
{
    pthread_t threads[THREADS];
    const char *first, *again, *other;
    unsigned long bad = 0;
    unsigned i, j;

    setenv("GETENV_A", "first value", 1);
    setenv("GETENV_B", "a second value that is longer than the first", 1);
    first = lookup("GETENV_A");
    other = lookup("GETENV_B");
    if (first == NULL || strcmp(first, "first value") != 0)
        bad++, puts("a second variable changed the first string");
    if (other == NULL || strcmp(other, "a second value that is longer than the first") != 0)
        bad++, puts("wrong second value");
    again = lookup("GETENV_A");
    if (again != first)
        bad++, puts("an unchanged variable moved");
    setenv("GETENV_A", "changed", 1);
    again = lookup("GETENV_A");
    if (again == NULL || strcmp(again, "changed") != 0)
        bad++, puts("the new value is not read");
    if (first == NULL || strcmp(first, "first value") != 0)
        bad++, puts("a change of the variable changed the string");
    setenv("GETENV_A", "", 1);
    again = lookup("GETENV_A");
    if (again == NULL || *again != '\0')
        bad++, puts("an empty value is not empty");
    unsetenv("GETENV_A");
    if (lookup("GETENV_A") != NULL)
        bad++, puts("a removed variable is still there");

    for (i = 0; i < THREADS; i++) {
        for (j = 0; j < SIZES; j++) {
            /* around 256, where a fixed buffer would end */
            static const unsigned lengths[SIZES] = { 1, 40, 255, 256, 257, 1000 };

            snprintf(names[i][j], sizeof(names[i][j]), "GETENV_T%u_%u", i, j);
            memset(values[i][j], 'a' + i, lengths[j]);
            setenv(names[i][j], values[i][j], 1);
        }
    }
    pthread_barrier_init(&start, NULL, THREADS);
    for (i = 0; i < THREADS; i++)
        if (pthread_create(&threads[i], NULL, reader, (void *)(size_t)i) != 0) {
            puts("no thread");
            return bad + 1;
        }
    for (i = 0; i < THREADS; i++) {
        void *result;

        pthread_join(threads[i], &result);
        if (result != NULL)
            printf("thread %u: %lu wrong strings\n", i, (unsigned long)result);
        bad += (unsigned long)result;
    }
    return bad;
}

int main(void)
{
    unsigned long bad;

    puts("stdcio.library");
    lookup = __stdcio_getenv;
    bad = check();
    puts("posixc.library");
    lookup = __posixc_getenv;
    bad += check();
    printf("GETENV_THREADS: %s\n", bad ? "FAILED" : "PASSED");
    return bad ? 20 : 0;
}
