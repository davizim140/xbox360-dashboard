#include <stdbool.h>
#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "xsdk/gpu.h"
#include "xsdk/kernel.h"
#include "xsdk/log.h"
#include "xsdk/present.h"
#include "xsdk/splash.h"
#include "xsdk/text.h"
#include "xsdk/xam.h"

enum {
    SPLASH_MS = 1200,
    BUFFERS = 2,
    SWAP_INTERVAL = 1,
    BEGIN_TIMEOUT_MS = 5000,
    CLEAR_ARGB = 0xFF080D18,
    COLOR_WHITE = 0xFFF4F7FF,
    COLOR_MUTED = 0xFF8793A8,
    COLOR_ACCENT = 0xFF55A7FF,
    COLOR_GREEN = 0xFF8ED6B0,
    TAB_GAMES = 0,
    TAB_MEDIA = 1,
    TAB_COUNT = 2,
    MAX_GAMES = 32,
    GAME_NAME_BYTES = 64,
    GAME_PATH_BYTES = 256,
    LINE_BYTES = 384
};

typedef struct {
    char name[GAME_NAME_BYTES];
    char path[GAME_PATH_BYTES];
    uint32_t color;
} Game;

typedef struct {
    uint16_t buttons;
    uint16_t previous_buttons;
} Controller;

static Game games[MAX_GAMES];
static uint32_t game_count;

static bool pressed(const Controller *controller, uint16_t button)
{
    return (controller->buttons & button) != 0 &&
           (controller->previous_buttons & button) == 0;
}

static void copy_field(char *destination, size_t capacity, const char *source)
{
    size_t length = strlen(source);
    if (length >= capacity)
        length = capacity - 1;
    memcpy(destination, source, length);
    destination[length] = '\0';
}

static uint32_t parse_color(const char *text)
{
    char *end = NULL;
    const unsigned long value = strtoul(text, &end, 16);
    if (end == text || *end != '\0' || value > 0xFFFFFFUL)
        return 0x365F88;
    return (uint32_t)value;
}

static void trim_line(char *line)
{
    size_t length = strlen(line);
    while (length > 0 && (line[length - 1] == '\n' || line[length - 1] == '\r'))
        line[--length] = '\0';
}

static void load_games(void)
{
    FILE *file = fopen("game:/games.txt", "r");
    if (file == NULL)
        file = fopen("games.txt", "r");
    if (file == NULL) {
        xsdk_log_write("dashboard: games.txt not found beside the XEX");
        return;
    }

    char line[LINE_BYTES];
    while (game_count < MAX_GAMES && fgets(line, sizeof line, file) != NULL) {
        trim_line(line);
        if (line[0] == '\0' || line[0] == '#')
            continue;

        char *name = line;
        char *path = strchr(name, '|');
        if (path == NULL)
            continue;
        *path++ = '\0';
        char *color = strchr(path, '|');
        if (color == NULL)
            continue;
        *color++ = '\0';

        if (name[0] == '\0' || path[0] == '\0' || color[0] == '\0')
            continue;

        Game *game = &games[game_count++];
        copy_field(game->name, sizeof game->name, name);
        copy_field(game->path, sizeof game->path, path);
        game->color = parse_color(color);
        xsdk_log_write("dashboard: game %u: %s -> %s", (unsigned)game_count, game->name, game->path);
    }

    fclose(file);
    xsdk_log_write("dashboard: loaded %u games", (unsigned)game_count);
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
    const Game *game = &games[index];
    const uint32_t color = selected ? COLOR_ACCENT : COLOR_MUTED;
    xsdk_text_draw((int32_t)x, (int32_t)y, 2, color, selected ? ">>" : "  ");
    xsdk_text_draw((int32_t)x + 46, (int32_t)y + 2, 1,
                   selected ? COLOR_WHITE : COLOR_MUTED, game->name);
    xsdk_text_draw((int32_t)x, (int32_t)y + 42, 1,
                   selected ? game->color | 0xFF000000U : COLOR_MUTED,
                   selected ? "JOGO SELECIONADO" : "BIBLIOTECA");
    xsdk_text_draw((int32_t)x, (int32_t)y + 70, 1, COLOR_MUTED,
                   selected ? "Pressione A para iniciar" : " ");
}

static void draw_games(uint32_t width, uint32_t height, uint32_t selected)
{
    xsdk_text_draw(54, 142, 3, COLOR_WHITE, "Seus jogos");
    xsdk_text_draw(56, 212, 1, COLOR_MUTED, "A sua biblioteca, em um unico lugar.");

    if (game_count == 0) {
        xsdk_text_draw(58, 310, 2, COLOR_ACCENT, "BIBLIOTECA VAZIA");
        xsdk_text_draw(58, 360, 1, COLOR_MUTED, "Adicione entradas em games.txt ao lado do xbox360_dashboard.xex.");
        xsdk_text_draw(58, 392, 1, COLOR_MUTED, "Formato: Nome|hdd:\\Jogos\\Jogo\\default.xex|36A2EB");
    } else {
        const uint32_t visible = game_count < 4 ? game_count : 4;
        const uint32_t first = selected < visible ? 0 : selected - visible + 1;
        const uint32_t left = 58;
        const uint32_t top = 300;
        const uint32_t gap = (width - 116) / 4;
        for (uint32_t i = 0; i < visible; ++i) {
            const uint32_t game_index = first + i;
            draw_game_card(left + i * gap, top, game_index, game_index == selected);
        }
        if (game_count > 4)
            xsdk_text_draw(58, 420, 1, COLOR_MUTED, "Use esquerda/direita para percorrer a biblioteca.");
        char count_text[48];
        (void)snprintf(count_text, sizeof count_text, "%u JOGOS NA BIBLIOTECA", (unsigned)game_count);
        xsdk_text_draw(58, 470, 1, COLOR_MUTED, count_text);
    }

    xsdk_text_draw(56, (int32_t)height - 94, 1, COLOR_GREEN,
                   "A  INICIAR JOGO     LB/RB  CATEGORIAS     BACK  SAIR");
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
        controller.previous_buttons = controller.buttons;
        if (XamInputGetState(0, 0, &input) == ERROR_SUCCESS)
            controller.buttons = input.gamepad.buttons;
        else
            controller.buttons = 0;

        if (pressed(&controller, INPUT_GAMEPAD_BACK))
            break;
        if (pressed(&controller, INPUT_GAMEPAD_LEFT_SHOULDER) ||
            pressed(&controller, INPUT_GAMEPAD_RIGHT_SHOULDER))
            tab = (tab + 1) % TAB_COUNT;
        if (pressed(&controller, INPUT_GAMEPAD_DPAD_LEFT) && tab == TAB_GAMES && game_count > 0)
            selected = selected == 0 ? game_count - 1 : selected - 1;
        if (pressed(&controller, INPUT_GAMEPAD_DPAD_RIGHT) && tab == TAB_GAMES && game_count > 0)
            selected = (selected + 1) % game_count;
        if (pressed(&controller, INPUT_GAMEPAD_DPAD_UP))
            tab = TAB_GAMES;
        if (pressed(&controller, INPUT_GAMEPAD_DPAD_DOWN))
            tab = TAB_MEDIA;
        if (pressed(&controller, INPUT_GAMEPAD_B))
            tab = TAB_GAMES;
        if (pressed(&controller, INPUT_GAMEPAD_A) && tab == TAB_GAMES && game_count > 0) {
            xsdk_log_write("dashboard: launching %s", games[selected].path);
            if (xsdk_launch(games[selected].path, NULL, 0) != 0)
                xsdk_log_write("dashboard: launch failed for %s (errno %d)",
                               games[selected].path, errno);
        }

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
    xsdk_log_write("xbox360-dashboard: starting");
    load_games();

    const NTSTATUS splash = xsdk_splash_show(SPLASH_MS);
    if (!NT_SUCCESS(splash))
        xsdk_log_write("dashboard: xsdk_splash_show failed: 0x%08X", (unsigned)splash);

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
