/*
    Copyright (C) 1995-2026, The AROS Development Team. All rights reserved.
 */

#include <proto/dos.h>
#include <aros/text.h>

#include <string.h>

#include "Shell.h"

void cliPrompt(ShellState *ss)
{
    struct CommandLineInterface *cli = Cli();
    BSTR prompt = cli->cli_Prompt;
    ULONG length = AROS_BSTR_strlen(prompt);
    BPTR output = Output();
    ULONG i;

    if (cli->cli_Background)
        return;

    for (i = 0; i < length; i++)
    {
        if (AROS_BSTR_getchar(prompt, i) == '%')
        {
            if (++i == length)
                break;

            switch (AROS_BSTR_getchar(prompt, i))
            {
            case 'N': case 'n':
                Printf(AROS_CONST_STRPTR("%ld"), ss->cliNumber);
                break;
            case 'R': case 'r':
                Printf(AROS_CONST_STRPTR("%ld"), cli->cli_ReturnCode);
                break;
            case 'S': case 's':
                FPuts(output, AROS_BSTR_ADDR(cli->cli_SetName));
                break;
            default:
                FPutC(output, '%');
                FPutC(output, AROS_BSTR_getchar(prompt, i));
                break;
            }
        }
        else
            FPutC(output, AROS_BSTR_getchar(prompt, i));
    }

    Flush(output);
}

