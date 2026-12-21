#include <stdbool.h>
#include <stdint.h>
#include "xsdk/gpu.h"
#include "xsdk/kernel.h"
#include "xsdk/log.h"
#include "xsdk/present.h"
#include "xsdk/splash.h"

enum { SPLASH_MS=1200, BUFFERS=2, SWAP_INTERVAL=1, BEGIN_TIMEOUT_MS=5000, CLEAR_ARGB=0xFF101A2B };

int main(void) {
    xsdk_log_write("xbox360-dashboard: starting");
    const NTSTATUS splash=xsdk_splash_show(SPLASH_MS);
    if (!NT_SUCCESS(splash)) xsdk_log_write("dashboard: splash unavailable: 0x%08X",(unsigned)splash);
    NTSTATUS status=xsdk_gpu_open();
    if (!NT_SUCCESS(status)) { xsdk_log_write("dashboard: xsdk_gpu_open failed: 0x%08X",(unsigned)status); return 1; }
    uint32_t width=0, height=0;
    status=xsdk_present_open(XSDK_DISPLAY_720P,BUFFERS,SWAP_INTERVAL,&width,&height);
    if (!NT_SUCCESS(status)) { xsdk_log_write("dashboard: xsdk_present_open failed: 0x%08X",(unsigned)status); return 1; }
    xsdk_log_write("dashboard: display %ux%u; press Back to exit",(unsigned)width,(unsigned)height);
    for (;;) {
        INPUT_STATE input={0};
        if (XamInputGetState(0,0,&input)==ERROR_SUCCESS && (input.gamepad.buttons&INPUT_GAMEPAD_BACK)) break;
        uint32_t address=0;
        status=xsdk_present_begin(&address,BEGIN_TIMEOUT_MS);
        if (!NT_SUCCESS(status)) { xsdk_log_write("dashboard: present_begin failed: 0x%08X",(unsigned)status); break; }
        xsdk_gpu_resolve(address,width,height,CLEAR_ARGB);
        xsdk_present_end();
    }
    xsdk_present_close();
    status=xsdk_gpu_close();
    if (!NT_SUCCESS(status)) xsdk_log_write("dashboard: xsdk_gpu_close failed: 0x%08X",(unsigned)status);
    xsdk_log_write("xbox360-dashboard: stopped");
    return 0;
}
