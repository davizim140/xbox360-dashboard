#include <stdbool.h>
#include <errno.h>
#include <dirent.h>
#include <sys/stat.h>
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
    MAX_GAMES = 256,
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
static uint32_t filtered_games[MAX_GAMES];
static uint32_t filtered_count;
static char search_query[64];
static XAM_OVERLAPPED keyboard_overlapped;
static uint16_t keyboard_text[64];
static bool keyboard_pending;


enum { MAX_FOLDERS = 8, MAX_DIRECTORY_ENTRIES = 48 };
typedef struct { char name[64]; } FolderEntry;
static char scan_roots[MAX_FOLDERS][GAME_PATH_BYTES];
static uint32_t scan_root_count;
static char browser_path[GAME_PATH_BYTES] = "hdd:/";
static FolderEntry browser_entries[MAX_DIRECTORY_ENTRIES];
static uint32_t browser_count;
static uint32_t browser_selected;
static bool folder_mode;
static const char *const browser_devices[] = { "hdd:/", "usb:/", "usb1:/", "usb2:/" };
static uint32_t browser_device;

static void save_scan_roots(void)
{
    FILE *file = fopen("hdd:/nova-folders.cfg", "w");
    if (file == NULL) {
        xsdk_log_write("dashboard: cannot save folder settings");
        return;
    }
    for (uint32_t i = 0; i < scan_root_count; ++i)
        fprintf(file, "%s\\n", scan_roots[i]);
    fclose(file);
}

static void load_scan_roots(void)
{
    FILE *file = fopen("hdd:/nova-folders.cfg", "r");
    if (file == NULL)
        return;
    char line[GAME_PATH_BYTES];
    while (scan_root_count < MAX_FOLDERS && fgets(line, sizeof line, file) != NULL) {
        size_t n = strlen(line);
        while (n && (line[n - 1] == '\\n' || line[n - 1] == '\\r'))
            line[--n] = '\\0';
        if (n && path_is_directory(line))
            copy_field(scan_roots[scan_root_count++], GAME_PATH_BYTES, line);
    }
    fclose(file);
}

static void open_folder_browser(void)
{
    folder_mode = true;
    browser_device = 0;
    copy_field(browser_path, sizeof browser_path, browser_devices[browser_device]);
    browser_selected = 0;
}

static void list_browser_directories(void)
{
    browser_count = 0;
    DIR *dir = opendir(browser_path);
    if (dir == NULL)
        return;
    struct dirent *entry;
    while ((entry = readdir(dir)) != NULL && browser_count < MAX_DIRECTORY_ENTRIES) {
        if (entry->d_name[0] == '.' &&
            (entry->d_name[1] == '\\0' ||
             (entry->d_name[1] == '.' && entry->d_name[2] == '\\0')))
            continue;
        char full[GAME_PATH_BYTES];
        int n = snprintf(full, sizeof full, "%s%s%s", browser_path,
                         browser_path[strlen(browser_path) - 1] == '/' ? "" : "/",
                         entry->d_name);
        if (n <= 0 || (size_t)n >= sizeof full || !path_is_directory(full))
            continue;
        copy_field(browser_entries[browser_count++].name,
                   sizeof browser_entries[0].name, entry->d_name);
    }
    closedir(dir);
    if (browser_selected >= browser_count)
        browser_selected = browser_count ? browser_count - 1 : 0;
}

static void enter_browser_directory(void)
{
    if (browser_count == 0)
        return;
    char next[GAME_PATH_BYTES];
    int n = snprintf(next, sizeof next, "%s%s%s", browser_path,
                     browser_path[strlen(browser_path) - 1] == '/' ? "" : "/",
                     browser_entries[browser_selected].name);
    if (n > 0 && (size_t)n < sizeof next) {
        copy_field(browser_path, sizeof browser_path, next);
        browser_selected = 0;
        list_browser_directories();
    }
}

static void parent_browser_directory(void)
{
    size_t n = strlen(browser_path);
    while (n > 0 && browser_path[n - 1] == '/')
        browser_path[--n] = '\\0';
    while (n > 0 && browser_path[n - 1] != '/')
        browser_path[--n] = '\\0';
    if (n == 0) {
        copy_field(browser_path, sizeof browser_path, browser_devices[browser_device]);
    } else if (n == 4 && browser_path[3] == ':') {
        browser_path[n] = '\\0';
        strcat(browser_path, "/");
    }
    browser_selected = 0;
    list_browser_directories();
}

static void add_browser_folder(void)
{
    for (uint32_t i = 0; i < scan_root_count; ++i)
        if (strcmp(scan_roots[i], browser_path) == 0)
            return;
    if (scan_root_count >= MAX_FOLDERS)
        return;
    copy_field(scan_roots[scan_root_count++], GAME_PATH_BYTES, browser_path);
    save_scan_roots();
    xsdk_log_write("dashboard: added scan folder %s", browser_path);
}

static void draw_folder_browser(uint32_t width, uint32_t height)
{
    xsdk_text_draw(54, 142, 3, COLOR_WHITE, "Pastas de jogos");
    xsdk_text_draw(56, 212, 1, COLOR_ACCENT, browser_path);
    xsdk_text_draw(56, 250, 1, COLOR_MUTED, "A abrir pasta  Y adicionar pasta  B voltar");
    const uint32_t visible = browser_count < 8 ? browser_count : 8;
    for (uint32_t i = 0; i < visible; ++i)
        xsdk_text_draw(64, 300 + (int32_t)i * 34, 1,
                       i == browser_selected ? COLOR_ACCENT : COLOR_WHITE,
                       browser_entries[i].name);
    char count[64];
    (void)snprintf(count, sizeof count, "%u/%u pastas configuradas",
                   (unsigned)scan_root_count, (unsigned)MAX_FOLDERS);
    xsdk_text_draw(56, (int32_t)height - 94, 1, COLOR_GREEN, count);
    (void)width;
}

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

static char ascii_lower(char ch)
{
    return ch >= 'A' && ch <= 'Z' ? (char)(ch - 'A' + 'a') : ch;
}

static bool has_xex_extension(const char *name)
{
    const char *dot = strrchr(name, '.');
    return dot != NULL && strlen(dot) == 4 &&
           ascii_lower(dot[1]) == 'x' &&
           ascii_lower(dot[2]) == 'e' && ascii_lower(dot[3]) == 'x';
}

static bool path_is_directory(const char *path)
{
    struct stat info;
    return stat(path, &info) == 0 && S_ISDIR(info.st_mode);
}

static void add_xex(const char *path, const char *filename)
{
    if (game_count >= MAX_GAMES)
        return;
    Game *game = &games[game_count];
    const char *dot = strrchr(filename, '.');
    size_t name_length = dot != NULL ? (size_t)(dot - filename) : strlen(filename);
    if (name_length == 0)
        return;
    if (name_length >= sizeof game->name)
        name_length = sizeof game->name - 1;
    memcpy(game->name, filename, name_length);
    game->name[name_length] = '\0';
    copy_field(game->path, sizeof game->path, path);
    game->color = 0x365F88;
    ++game_count;
}

static void scan_directory(const char *directory, unsigned depth)
{
    if (depth > 8 || game_count >= MAX_GAMES)
        return;

    DIR *dir = opendir(directory);
    if (dir == NULL)
        return;

    struct dirent *entry;
    while ((entry = readdir(dir)) != NULL && game_count < MAX_GAMES) {
        if (entry->d_name[0] == '.' &&
            (entry->d_name[1] == '\0' ||
             (entry->d_name[1] == '.' && entry->d_name[2] == '\0')))
            continue;

        char full_path[GAME_PATH_BYTES];
        const int written = snprintf(full_path, sizeof full_path, "%s/%s",
                                     directory, entry->d_name);
        if (written <= 0 || (size_t)written >= sizeof full_path)
            continue;

        if (has_xex_extension(entry->d_name)) {
            add_xex(full_path, entry->d_name);
        } else if (path_is_directory(full_path)) {
            scan_directory(full_path, depth + 1);
        }
    }
    closedir(dir);
}

static char ascii_lower_search(char ch)
{
    return ch >= 'A' && ch <= 'Z' ? (char)(ch - 'A' + 'a') : ch;
}

static bool name_matches(const char *name, const char *query)
{
    if (query[0] == '\0')
        return true;
    for (size_t i = 0; name[i] != '\0'; ++i) {
        size_t j = 0;
        while (query[j] != '\0' && name[i + j] != '\0' &&
               ascii_lower_search(name[i + j]) == ascii_lower_search(query[j]))
            ++j;
        if (query[j] == '\0')
            return true;
    }
    return false;
}

static void rebuild_filter(void)
{
    filtered_count = 0;
    for (uint32_t i = 0; i < game_count; ++i) {
        if (name_matches(games[i].name, search_query))
            filtered_games[filtered_count++] = i;
    }
}

static void scan_games(void)
{
    game_count = 0;
    xsdk_log_write("dashboard: scanning hdd and USB for XEX files");
    scan_directory("hdd:/", 0);
    scan_directory("usb:/", 0);
    scan_directory("usb1:/", 0);
    scan_directory("usb2:/", 0);
    rebuild_filter();
    xsdk_log_write("dashboard: found %u XEX files", (unsigned)game_count);
}

static void accept_keyboard_text(void)
{
    size_t i = 0;
    while (i + 1 < sizeof search_query && keyboard_text[i] != 0) {
        search_query[i] = keyboard_text[i] < 128 ? (char)keyboard_text[i] : '?';
        ++i;
    }
    search_query[i] = '\0';
    rebuild_filter();
}

static void open_search_keyboard(void)
{
    uint32_t user_index = XSDK_XAM_USER_NONE;
    char gamertag[XSDK_XAM_GAMERTAG_BYTES];
    (void)xsdk_xam_signed_in_user(&user_index, gamertag);

    static const uint16_t title[] = { 'B','u','s','c','a','r',' ','X','E','X',0 };
    static const uint16_t description[] = { 'D','i','g','i','t','e',' ','o',' ','n','o','m','e',' ','d','o',' ','j','o','g','o',0 };
    uint16_t default_text[64] = { 0 };
    for (size_t i = 0; i < sizeof search_query && search_query[i] != '\0'; ++i)
        default_text[i] = (uint8_t)search_query[i];

    memset(keyboard_text, 0, sizeof keyboard_text);
    xsdk_xam_prepare(&keyboard_overlapped);
    const uint32_t returned = xsdk_xam_keyboard(user_index, title, description,
        default_text, keyboard_text, 64, &keyboard_overlapped);
    const uint32_t result = xsdk_xam_returned(&keyboard_overlapped, returned);
    if (result == ERROR_IO_PENDING) {
        keyboard_pending = true;
    } else if (result == ERROR_SUCCESS) {
        accept_keyboard_text();
    } else {
        xsdk_log_write("dashboard: keyboard search failed: 0x%08X", (unsigned)result);
    }
}

static void poll_search_keyboard(void)
{
    if (!keyboard_pending)
        return;
    const uint32_t result = xsdk_xam_wait(&keyboard_overlapped, 0, NULL);
    if (result == ERROR_IO_INCOMPLETE)
        return;
    keyboard_pending = false;
    if (result == ERROR_SUCCESS)
        accept_keyboard_text();
    else
        xsdk_log_write("dashboard: keyboard search cancelled/failed: 0x%08X", (unsigned)result);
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
    xsdk_text_draw(54, 142, 3, COLOR_WHITE, "Biblioteca");
    xsdk_text_draw(56, 212, 1, COLOR_MUTED, "Jogos encontrados automaticamente no HD e USB.");

    if (search_query[0] != '\0') {
        char label[96];
        (void)snprintf(label, sizeof label, "BUSCA: %s   [Y] ALTERAR   [B] LIMPAR", search_query);
        xsdk_text_draw(58, 250, 1, COLOR_ACCENT, label);
    } else {
        xsdk_text_draw(58, 250, 1, COLOR_MUTED, "[Y] BUSCAR XEX");
    }

    if (filtered_count == 0) {
        xsdk_text_draw(58, 330, 2, COLOR_ACCENT,
                       search_query[0] ? "NENHUM RESULTADO" : "NENHUM XEX ENCONTRADO");
        xsdk_text_draw(58, 380, 1, COLOR_MUTED,
                       search_query[0] ? "Pressione B para limpar a busca." :
                       "Conecte o HD/USB com jogos e pressione X para atualizar.");
    } else {
        const uint32_t visible = filtered_count < 4 ? filtered_count : 4;
        const uint32_t first = selected < visible ? 0 : selected - visible + 1;
        const uint32_t left = 58;
        const uint32_t top = 300;
        const uint32_t gap = (width - 116) / 4;
        for (uint32_t i = 0; i < visible; ++i) {
            const uint32_t result_index = first + i;
            draw_game_card(left + i * gap, top, filtered_games[result_index],
                           result_index == selected);
        }
        char count_text[64];
        (void)snprintf(count_text, sizeof count_text, "%u RESULTADOS / %u XEX",
                       (unsigned)filtered_count, (unsigned)game_count);
        xsdk_text_draw(58, 470, 1, COLOR_MUTED, count_text);
    }

    xsdk_text_draw(56, (int32_t)height - 94, 1, COLOR_GREEN,
                   "A  INICIAR     Y  BUSCAR     X  ATUALIZAR     B  LIMPAR     BACK  SAIR");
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

        poll_search_keyboard();
        if (pressed(&controller, INPUT_GAMEPAD_BACK))
            break;
        if (pressed(&controller, INPUT_GAMEPAD_Y) && tab == TAB_GAMES && !keyboard_pending)
            open_search_keyboard();
        if (pressed(&controller, INPUT_GAMEPAD_X) && tab == TAB_GAMES && !keyboard_pending) {
            scan_games();
            selected = 0;
        }
        if (pressed(&controller, INPUT_GAMEPAD_B) && search_query[0] != '\0') {
            search_query[0] = '\0';
            rebuild_filter();
            selected = 0;
        }
        if (pressed(&controller, INPUT_GAMEPAD_LEFT_SHOULDER) ||
            pressed(&controller, INPUT_GAMEPAD_RIGHT_SHOULDER))
            tab = (tab + 1) % TAB_COUNT;
        if (pressed(&controller, INPUT_GAMEPAD_DPAD_LEFT) && tab == TAB_GAMES && filtered_count > 0)
            selected = selected == 0 ? filtered_count - 1 : selected - 1;
        if (pressed(&controller, INPUT_GAMEPAD_DPAD_RIGHT) && tab == TAB_GAMES && filtered_count > 0)
            selected = (selected + 1) % filtered_count;
        if (pressed(&controller, INPUT_GAMEPAD_DPAD_UP))
            tab = TAB_GAMES;
        if (pressed(&controller, INPUT_GAMEPAD_DPAD_DOWN))
            tab = TAB_MEDIA;
        if (pressed(&controller, INPUT_GAMEPAD_B))
            tab = TAB_GAMES;
        if (pressed(&controller, INPUT_GAMEPAD_A) && tab == TAB_GAMES && filtered_count > 0 && !keyboard_pending) {
            const Game *game = &games[filtered_games[selected]];
            xsdk_log_write("dashboard: launching %s", game->path);
            if (xsdk_launch(game->path, NULL, 0) != 0)
                xsdk_log_write("dashboard: launch failed for %s (errno %d)", game->path, errno);
        }

        uint32_t address = 0;
        const NTSTATUS status = xsdk_present_begin(&address, BEGIN_TIMEOUT_MS);
        if (!NT_SUCCESS(status)) {
            xsdk_log_write("dashboard: xsdk_present_begin failed: 0x%08X", (unsigned)status);
            break;
        }
        if (folder_mode) {
            xsdk_gpu_set_target(width, height);
            draw_header(width, tab);
            draw_folder_browser(width, height);
            xsdk_gpu_resolve(address, width, height, CLEAR_ARGB);
        } else {
            draw_frame(address, width, height, tab, selected);
        }
        xsdk_present_end();
    }
}

int main(void)
{
    xsdk_log_write("xbox360-dashboard: starting");
    scan_games();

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
