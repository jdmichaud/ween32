/* A C program with a main of its own, and no WinMain, links and runs.
 *
 * The library carries a weak main that calls WinMain, for the programs
 * written the Windows way. A program with its own main must not need a
 * WinMain to link -- but the member that holds the weak main gets into it
 * anyway whenever the linker reads the archive before the program's own
 * objects, which is the order Zig puts them in: the C runtime's start-up
 * has asked for main by then, and the archive is the first thing to offer
 * one. The Makefile links this test in that order, so that this is the
 * case being checked rather than the kind one. */

#include <stdio.h>

#include <ween32.h>

int main(void)
{
    /* One call into the library, so that it is really linked against; and
     * reaching this line at all says that this main is the one that ran. */
    if (lstrlenA("abc") != 3 || GetSystemMetrics(SM_CXSCREEN) <= 0) {
        printf("FAIL a program with its own main calls the library\n");
        return 1;
    }
    printf("ok   a program with its own main calls the library\n");
    printf("main_test: all passed\n");
    return 0;
}
