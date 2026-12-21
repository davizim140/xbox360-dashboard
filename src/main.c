#include <stdbool.h>
#include <stdint.h>

#include "xsdk/gpu.h"
#include "xsdk/kernel.h"
#include "xsdk/log.h"
#include "xsdk/present.h"
#include "xsdk/splash.h"
#include "xsdk/text.h"

enum {
    SPLASH_MS = 1200,
    BUFFERS = 2,
    SWAP_INTERVAL = 1,
    BEGIN_TIMEOUT_MS = 5000,
    CLEAR_ARGB = 0xFF080D18,
    COLOR_WHITE = 0xFFF4F7FF,
    COLOR_MUTED = 0xFF8793A8,
    COLOR_ACCENT = 0xFF55A7FF,
    COLOR_ACCENT_SOFT = 0xFF9CCBFF,
    COLOR_GREEN = 0xFF8ED6B0,
    TAB_GAMES = 0,
    TAB_MEDIA = 1,
    TAB_COUNT = 2,
    CARD_COUNT = 4
};

typedef struct {
    uint16_t buttons;
    uint16_t previous_buttons;
} Controller;

static bool pressed(const Controller *controller, uint16_t button)
{
    return (controller->buttons & button) != 0 &&
           (controller->previous_buttons & button) == 0;
}

static void draw_header(uint32_t width, uint32_t tab)
{
    xsdk_text_draw(54, 34, 2, COLOR_WHITE, "NOVA");
    xsdk_text_draw(164, 42, 1, tab == TAB_GAMES ? COLOR_ACCENT : COLOR_MUTED, "JOGOS");
    xsdk_text_draw(250, 42, 1, tab == TAB_MEDIA ? COLOR_ACCENT : COLOR_MUTED, "MIDIA");
    xsdk_text_draw((int32_t)width - 360, 42, 1, COLOR_MUTED, "[Y] BUSCA");
    xsdk_text_draw((int32_t)width - 230, 42, 1, COLOR_MUTED, "[X] AJUSTES");
    xsdk_text_draw((int32_t)width - 92, 42, 1, COLOR_WHITE, "[O]");
    xsdk_text_draw(54, 82, 1, COLOR_MUTED, "XBOX 360  /  DASHBOARD HOME");
}

static void draw_game_card(uint32_t x, uint32_t y, uint32_t index, bool selected)
{
    const uint32_t color = selected ? COLOR_ACCENT : COLOR_MUTED;
    const char *number = index == 0 ? "01" : index == 1 ? "02" : index == 2 ? "03" : "04";
    xsdk_text_draw((int32_t)x, (int32_t)y, 2, color, selected ? ">>" : "  ");
    xsdk_text_draw((int32_t)x + 46, (int32_t)y + 2, 2, selected ? COLOR_WHITE : COLOR_MUTED, number);
    xsdk_text_draw((int32_t)x, (int32_t)y + 54, 1, selected ? COLOR_WHITE : COLOR_MUTED,
                   selected ? "SLOT SELECIONADO" : "SLOT DISPONIVEL");
    xsdk_text_draw((int32_t)x, (int32_t)y + 82, 1, COLOR_MUTED, "Adicione jogos em games.txt");
}

static void draw_games(uint32_t width, uint32_t height, uint32_t selected)
{
    xsdk_text_draw(54, 142, 3, COLOR_WHITE, "Seus jogos");
    xsdk_text_draw(56, 212, 1, COLOR_MUTED, "A sua biblioteca, em um unico lugar.");
    const uint32_t left = 58;
    const uint32_t top = 300;
    const uint32_t gap = 292;
    for (uint32_t i = 0; i < CARD_COUNT; ++i)
        draw_game_card(left + i * gap, top, i, i == selected);
    xsdk_text_draw(56, (int32_t)height - 94, 1, COLOR_GREEN, "A  SELECIONAR     B  VOLTAR     LB/RB  CATEGORIAS");
    xsdk_text_draw((int32_t)width - 310, (int32_t)height - 94, 1, COLOR_MUTED, "V 0.2  /  XSDK");
}

static void draw_media(uint32_t height)
{
    xsdk_text_draw(54, 142, 3, COLOR_WHITE, "Midia");
    xsdk_text_draw(56, 212, 1, COLOR_MUTED, "Atalhos e conteudo multimidia.");
    xsdk_text_draw(58, 310, 2, COLOR_ACCENT, "EM DESENVOLVIMENTO");
    xsdk_text_draw(58, 360, 1, COLOR_MUTED, "Esta area recebera os seus aplicativos e fontes de midia.");
    xsdk_text_draw(56, (int32_t)height - 94, 1, COLOR_GREEN, "LB/RB  TROCAR CATEGORIA     B  VOLTAR");
}

static void draw_frame(uint32_t address, uint32_t width, uint32_t height, uint32_t tab, uint32_t selected)
{
    xsdk_gpu_set_target(width, height);
    draw_header(width, tab);
    if (tab == TAB_GAMES)
        draw_games(width, height, selected);
    else
        draw_media(height);
    xsdk_gpu_resolve(address, width, height, CLEAR_ARGB);
}

static void run(uint32_t width, uint32_t height)
{
    Controller controller = { 0, 0 };
    uint32_t tab = TAB_GAMES;
    uint32_t selected = 0;

    for (;;) {
        INPUT_STATE input = { 0 };
        if (XamInputGetState(0, 0, &input) == ERROR_SUCCESS) {
            controller.previous_buttons = controller.buttons;
            controller.buttons = input.gamepad.buttons;
        } else {
            controller.previous_buttons = controller.buttons;
            controller.buttons = 0;
        }

        if (pressed(&controller, INPUT_GAMEPAD_BACK))
            break;
        if (pressed(&controller, INPUT_GAMEPAD_LEFT_SHOULDER) ||
            pressed(&controller, INPUT_GAMEPAD_RIGHT_SHOULDER))
            tab = (tab + 1) % TAB_COUNT;
        if (pressed(&controller, INPUT_GAMEPAD_DPAD_LEFT) && tab == TAB_GAMES)
            selected = selected == 0 ? CARD_COUNT - 1 : selected - 1;
        if (pressed(&controller, INPUT_GAMEPAD_DPAD_RIGHT) && tab == TAB_GAMES)
            selected = (selected + 1) % CARD_COUNT;
        if (pressed(&controller, INPUT_GAMEPAD_DPAD_UP))
            tab = TAB_GAMES;
        if (pressed(&controller, INPUT_GAMEPAD_DPAD_DOWN))
            tab = TAB_MEDIA;
        if (pressed(&controller, INPUT_GAMEPAD_B))
            tab = TAB_GAMES;
        if (pressed(&controller, INPUT_GAMEPAD_A) && tab == TAB_GAMES)
            xsdk_log_write("dashboard: selected library slot %u; game list integration pending", (unsigned)selected);

        uint32_t address = 0;
        const NTSTATUS status = xsdk_present_begin(&address, BEGIN_TIMEOUT_MS);
        if (!NT_SUCCESS(status)) {
            xsdk_log_write("dashboard: xsdk_present_begin failed: 0x%08X", (unsigned)status);
            break;
        }
        draw_frame(address, width, height, tab, selected);
        xsdk_present_end();
    }
}

int main(void)
{
    xsdk_log_write("xbox360-dashboard: starting visual shell");
    const NTSTATUS splash = xsdk_splash_show(SPLASH_MS);
    if (!NT_SUCCESS(splash))
        xsdk_log_write("dashboard: splash unavailable: 0x%08X", (unsigned)splash);

    NTSTATUS status = xsdk_gpu_open();
    if (!NT_SUCCESS(status)) {
        xsdk_log_write("dashboard: xsdk_gpu_open failed: 0x%08X", (unsigned)status);
        return 1;
    }

    status = xsdk_text_open();
    if (!NT_SUCCESS(status)) {
        xsdk_log_write("dashboard: xsdk_text_open failed: 0x%08X", (unsigned)status);
        xsdk_gpu_close();
        return 1;
    }

    uint32_t width = 0;
    uint32_t height = 0;
    status = xsdk_present_open(XSDK_DISPLAY_720P, BUFFERS, SWAP_INTERVAL, &width, &height);
    if (!NT_SUCCESS(status)) {
        xsdk_log_write("dashboard: xsdk_present_open failed: 0x%08X", (unsigned)status);
        xsdk_text_close();
        xsdk_gpu_close();
        return 1;
    }

    xsdk_log_write("dashboard: visual shell running at %ux%u; press Back to exit",
                   (unsigned)width, (unsigned)height);
    run(width, height);

    xsdk_present_close();
    xsdk_text_close();
    status = xsdk_gpu_close();
    if (!NT_SUCCESS(status))
        xsdk_log_write("dashboard: xsdk_gpu_close failed: 0x%08X", (unsigned)status);
    xsdk_log_write("xbox360-dashboard: stopped");
    return 0;
}
