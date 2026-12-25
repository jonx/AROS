/*
    Copyright (C) 2023, The AROS Development Team. All rights reserved.

    Desc: AROS specific function for environ emulation handling
*/

#include <aros/debug.h>

#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/stdcio.h>

#include "__env.h"

char ***__posixc_get_environptr (void)
{
    return __stdcio_get_environptr();
}
