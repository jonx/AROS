/*
    Copyright  1995-2017, The AROS Development Team. All rights reserved.
*/

#include <proto/exec.h>
#include <proto/intuition.h>
#include <proto/alib.h>
#include <proto/layers.h>
#include <exec/memory.h>
#include <exec/alerts.h>
#include <exec/interrupts.h>
#include <exec/ports.h>
#include <intuition/intuition.h>
#include <intuition/intuitionbase.h>
#include "intuition_intern.h"

#include "screennotifytask.h"

#undef DEBUG
#define DEBUG 0
#include <aros/debug.h>

/**************************************************************************************************/

/***************************
**  DefaultScreennotifyHandler()  **
***************************/
void DefaultScreennotifyHandler(struct ScreennotifyTaskParams *taskparams)
{
    struct MsgPort          *port = NULL;
    BOOL                     success = FALSE;
    struct Task             *caller = taskparams->Caller;

    if ((port  = CreateMsgPort()))
    {
        success = TRUE;
    } /* if ((mem = AllocMem(sizeof(struct MsgPort), MEMF_PUBLIC | MEMF_CLEAR))) */

    if (success)
    {
        taskparams->ScreennotifyHandlerPort = port;
        taskparams->success = TRUE;
    }

    /* taskparams is on the caller's stack: once done is set the caller
     * may return, so it is not touched after the store */
    __atomic_store_n(&taskparams->done, TRUE, __ATOMIC_RELEASE);
    Signal(caller, SIGF_INTUITION);

    if (!success)
    {
        D(bug("DefaultScreennotifyHandler: initialization failed. waiting for parent task to kill me.\n"));
        Wait(0);
    }

    D(bug("DefaultScreennotifyHandler: initialization ok. Now waiting for messages from Intuition.\n"));

    for(;;)
    {
        struct ScreenNotifyMessage *msg;

        WaitPort(port);
        while((msg = (struct ScreenNotifyMessage *) GetMsg(port)))
        {
            FreeMem((APTR) msg, sizeof(struct ScreenNotifyMessage));
        } /* while((msg = (struct ScreenNotifyMessage *)GetMsg(port))) */

    } /* for(;;) */

    /* should never reach here but just incase.. */
    if (port)
        DeleteMsgPort(port);
}

/**************************************************************************************************/

/*******************************
**  InitDefaultScreennotifyHandler()  **
*******************************/
BOOL InitDefaultScreennotifyHandler(struct IntuitionBase *IntuitionBase)
{
    struct ScreennotifyTaskParams   params;
    struct Task                    *task;
    BOOL                            result = FALSE;

    params.intuitionBase = IntuitionBase;
    params.Caller    = FindTask(NULL);
    params.success   = FALSE;
    params.done      = FALSE;

    SetSignal(0, SIGF_INTUITION);

    task = NewCreateTask(TASKTAG_NAME     , SCREENNOTIFYTASK_NAME,
                         TASKTAG_PRI      , SCREENNOTIFYTASK_PRIORITY,
                         TASKTAG_STACKSIZE, SCREENNOTIFYTASK_STACKSIZE,
                         TASKTAG_PC       , DefaultScreennotifyHandler,
                         TASKTAG_ARG1     , &params,
                         TAG_DONE);

    if (task)
    {
        /* a stray SIGF_INTUITION must not end the wait: see menutask.c */
        while (!__atomic_load_n(&params.done, __ATOMIC_ACQUIRE))
            Wait(SIGF_INTUITION);

        if (params.success)
        {
            result = TRUE;
            GetPrivIBase(IntuitionBase)->ScreenNotifyReplyPort = params.ScreennotifyHandlerPort;
        }
        else
        {
            RemTask(task);
        }

    } /* if ((task = CreateScreennotifyHandlerTask(&params, IntuitionBase))) */

    return result;
}

/**************************************************************************************************/

BOOL EnsureDefaultScreennotifyHandler(struct IntuitionBase *IntuitionBase)
{
    struct IntIntuitionBase *priv = GetPrivIBase(IntuitionBase);
    BOOL result = TRUE;

    ObtainSemaphore(priv->IBaseLock);
    if (!priv->ScreenNotifyReplyPort)
        result = InitDefaultScreennotifyHandler(IntuitionBase);
    ReleaseSemaphore(priv->IBaseLock);

    return result;
}
