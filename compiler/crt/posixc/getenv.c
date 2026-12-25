/*
    Copyright (C) 1995-2025, The AROS Development Team. All rights reserved.

    C99 function getenv().
*/

#include <proto/stdcio.h>

extern char *__stdcio_getenv(const char *name);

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

    NOTES
        The same function as stdcio.library's: the returned string stays
        valid and does not change until the program ends. It must not be
        modified.

    EXAMPLE

    BUGS

    SEE ALSO

    INTERNALS
        Based on libnix getenv

******************************************************************************/
{
    return __stdcio_getenv(name);
} /* getenv */
