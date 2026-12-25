/*
    Copyright (C) 2026 John KNIPPER <code@jkn.me>
    Licensed under the AROS Public License (APL) Version 1.1

    The strings getenv() returns.
*/

#include "__stdc_intbase.h"

#include <stddef.h>
#include <string.h>
#include <proto/exec.h>

/* One value a variable had when the program asked for it. Neither the
   string nor the record changes once it is in the list. */
struct __env_string {
    struct __env_string *next;
    size_t              length;
    char                *name;
    char                value[];
};

/*****************************************************************************

    NAME */
#include <stdlib.h>

        char *__stdc_env_string (

/*  SYNOPSIS */
        const char *name,
        const char *value,
        size_t length)

/*  FUNCTION
        Return the program's own copy of a value of an environment
        variable.

    INPUTS
        name   - Name of the variable.
        value  - The value the variable has now.
        length - Number of characters in value.

    RESULT
        The copy, null-terminated, or NULL with errno set to ENOMEM.

    NOTES
        This function is private to the C runtime.

        The copy never moves and never changes until the program ends:
        any thread may go on using it while others call getenv() or while
        the variable gets another value. A value the program has seen
        before gives the same copy again, so memory is only used for
        values that differ.

    EXAMPLE

    BUGS

    SEE ALSO
        getenv()

    INTERNALS

******************************************************************************/
{
    struct StdCIntBase *StdCBase = (struct StdCIntBase *)__aros_getbase_StdCBase();
    struct __stdc_memctx *ctx = StdCBase->memctx;
    struct __env_string *string;
    size_t name_size = strlen(name) + 1;

    for (string = __atomic_load_n(&ctx->env_strings, __ATOMIC_ACQUIRE); string; string = string->next)
        if (string->length == length && strcmp(string->name, name) == 0 &&
            memcmp(string->value, value, length) == 0)
            return string->value;

    /* From malloc(): it lives as long as the program's memory. */
    string = malloc(offsetof(struct __env_string, value) + length + 1 + name_size);
    if (!string)
        return NULL;
    string->length = length;
    memcpy(string->value, value, length);
    string->value[length] = '\0';
    string->name = string->value + length + 1;
    memcpy(string->name, name, name_size);

    /* No semaphore: exit() stops the other threads anywhere outside
       Forbid(), and the program's end may still call getenv(). Two threads
       that meet the same new value may both add it, which is harmless. */
    Forbid();
    string->next = ctx->env_strings;
    __atomic_store_n(&ctx->env_strings, string, __ATOMIC_RELEASE);
    Permit();

    return string->value;
} /* __stdc_env_string */
