/*
    Copyright (C) 1995-2020, The AROS Development Team. All rights reserved.

    C99 function getenv().
*/

#include <proto/exec.h>
#include <proto/dos.h>

#include <errno.h>
#include <clib/stdc_protos.h>

#include "__stdcio_intbase.h"

#include <aros/debug.h>

#include "debug.h"

/*****************************************************************************

    NAME */
#include <stdlib.h>

        char *getenv (

/*  SYNOPSIS */
        const char *name)

/*  FUNCTION
        Get an environment variable.

    INPUTS
        name - Name of the environment variable.

    RESULT
        Pointer to the variable's value, or NULL on failure.
        When no memory is available errno will be set to ENOMEM.

    NOTES
        The returned string stays valid and does not change until the
        program ends, whatever other calls to getenv(), setenv() or
        unsetenv() any thread of the program makes. It must not be
        modified.

    EXAMPLE

    BUGS

    SEE ALSO

    INTERNALS
        Based on libnix getenv

******************************************************************************/
{
    char  small[256];
    char *buffer = small, *result = NULL;
    LONG  size = sizeof(small);

    for (;;)
    {
        LONG got = GetVar((char *)name, buffer, size, GVF_BINARY_VAR);
        LONG length;

        if (got < 0)
        {
            D(bug("[%s] %s: Variable not found\n", STDCNAME, __func__));
            break;
        }

        /* The whole length, which the variable may have changed since the
           previous turn */
        length = IoErr();
        if (length < size)
        {
            result = __stdc_env_string(name, buffer, got);
            break;
        }

        if (buffer != small)
            free(buffer);
        size = length + 1;
        buffer = malloc(size);
        if (!buffer)
            break;
    }

    if (buffer && buffer != small)
        free(buffer);

    return result;
} /* getenv */
