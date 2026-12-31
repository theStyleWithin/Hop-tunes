// Hop-tunes PS4 port - diagnostic test 3.
// Fills the screen with a solid colour straight away, then changes colour every second and
// moves a white square, so a black screen can be told apart from a frozen app. Every step is
// also written to a log file (first writable location wins) so a failure leaves a trace.
#include <stdio.h>
#include <string.h>
#include <errno.h>

#include "../../_common/graphics.h"
#include "../../_common/log.h"

#define FRAME_WIDTH   1920
#define FRAME_HEIGHT  1080
#define FRAME_DEPTH      4

std::stringstream debugLogStream;

static FILE *g_log = NULL;

static void openLog()
{
    const char *paths[] = {
        "/data/hoptunes_diag.log",
        "/mnt/usb0/hoptunes_diag.log",
        "/mnt/usb1/hoptunes_diag.log",
        "/user/data/hoptunes_diag.log",
        "/app0/hoptunes_diag.log",
        NULL
    };
    for (int i = 0; paths[i]; i++) {
        g_log = fopen(paths[i], "w");
        if (g_log) { fprintf(g_log, "log opened at %s\n", paths[i]); fflush(g_log); return; }
    }
}

static void logf_(const char *msg, long a = 0, long b = 0)
{
    printf("%s %ld %ld\n", msg, a, b);
    if (g_log) { fprintf(g_log, "%s %ld %ld\n", msg, a, b); fflush(g_log); }
}

int main()
{
    setvbuf(stdout, NULL, _IONBF, 0);
    openLog();
    logf_("hoptunes diag 0.03 start; log file open (1=yes):", g_log != NULL);

    auto scene = new Scene2D(FRAME_WIDTH, FRAME_HEIGHT, FRAME_DEPTH);
    logf_("scene object created");

    bool ok = scene->Init(0xC000000, 2);
    logf_("scene Init returned (1=ok):", ok);
    if (!ok) {
        logf_("Init FAILED, errno:", errno);
        for (;;) sceKernelUsleep(1000000);
    }

    const Color palette[] = {
        {255, 106,   0},   // orange
        {200,   0, 120},   // magenta
        {  0, 120, 255},   // blue
        {  0, 180,  90},   // green
    };

    int frameID = 0;
    for (;;)
    {
        Color bg = palette[(frameID / 60) % 4];
        scene->FrameBufferFill(bg);

        int x = (frameID * 8) % (FRAME_WIDTH - 200);
        Color white = {255, 255, 255};
        scene->DrawRectangle(x, 440, 200, 200, white);

        scene->SubmitFlip(frameID);
        scene->FrameWait(frameID);
        scene->FrameBufferSwap();

        if (frameID < 5 || frameID % 60 == 0)
            logf_("frame submitted:", frameID, (frameID / 60) % 4);
        frameID++;
    }
    return 0;
}
