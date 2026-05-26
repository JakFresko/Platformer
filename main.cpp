/*
 * Простой платформер с редактором уровней
 * Зависимость: SDL2
 *
 * Компиляция:
 *   Linux/macOS: g++ -o game main.cpp $(sdl2-config --cflags --libs)
 *   Windows(MinGW): g++ -o game.exe main.cpp -lSDL2 -lSDL2main
 *
 * Управление:
 *   TAB          — переключить режим (редактор / игра)
 *   Ctrl+S       — сохранить уровень в level.txt
 *   Ctrl+L       — загрузить уровень из level.txt
 *   ESC          — выход
 *
 * В режиме редактора:
 *   1            — кисть: блок
 *   2            — кисть: шипы
 *   ЛКМ          — поставить выбранный тайл
 *   ПКМ          — убрать тайл
 *   СКМ (колёсико) — поставить точку спауна
 *
 * В режиме игры:
 *   WASD / стрелки — движение и прыжок
 *   R            — перезапустить с точки спауна
 */

#include <SDL2/SDL.h>
#include <vector>
#include <fstream>
#include <string>
#include <algorithm>

// ─── Константы ───────────────────────────────────────────────────────────────

static const int SW    = 800;   // ширина окна
static const int SH    = 600;   // высота окна
static const int TILE  = 32;    // размер клетки
static const int COLS  = SW / TILE;   // 25
static const int ROWS  = SH / TILE;   // 18

// ─── Данные уровня ────────────────────────────────────────────────────────────

// 0 = пусто, 1 = блок, 2 = шипы
static int g_tiles[ROWS][COLS];
static float g_spawnX = 64, g_spawnY = 100;  // точка спауна

// ─── Игрок ────────────────────────────────────────────────────────────────────

struct Player {
    float x, y;          // позиция (верхний левый угол)
    float vx, vy;        // скорость
    bool  onGround;

    static const int W = 24;
    static const int H = 32;

    void spawn() {
        x = g_spawnX; y = g_spawnY;
        vx = vy = 0.f;
        onGround = false;
    }
};

// ─── Вспомогательные ─────────────────────────────────────────────────────────

static bool solidAt(int col, int row) {
    if (col < 0 || col >= COLS || row < 0 || row >= ROWS) return false;
    return g_tiles[row][col] == 1;
}

static bool spikeAt(int col, int row) {
    if (col < 0 || col >= COLS || row < 0 || row >= ROWS) return false;
    return g_tiles[row][col] == 2;
}

// Проверяет, касается ли игрок хоть одного тайла с шипами
static bool touchesSpike(float px, float py) {
    // Хитбокс шипов — верхние 3/4 тайла (острия), чуть уже тайла
    const int margin = 4;
    int L = (int(px) + margin) / TILE;
    int R = (int(px) + Player::W - 1 - margin) / TILE;
    int T = int(py) / TILE;
    int B = int(py + Player::H - 1) / TILE;
    for (int r = T; r <= B; r++)
        for (int c = L; c <= R; c++)
            if (spikeAt(c, r)) return true;
    return false;
}

// ─── Физика игрока ────────────────────────────────────────────────────────────

static void updatePlayer(Player& p, float dt) {
    const float GRAVITY = 900.f;
    const float SPEED   = 220.f;
    const float JUMP_V  = -430.f;

    const Uint8* k = SDL_GetKeyboardState(nullptr);

    // Горизонтальное движение
    p.vx = 0;
    if (k[SDL_SCANCODE_LEFT]  || k[SDL_SCANCODE_A]) p.vx = -SPEED;
    if (k[SDL_SCANCODE_RIGHT] || k[SDL_SCANCODE_D]) p.vx =  SPEED;

    // Прыжок
    if ((k[SDL_SCANCODE_UP] || k[SDL_SCANCODE_W] || k[SDL_SCANCODE_SPACE]) && p.onGround) {
        p.vy = JUMP_V;
        p.onGround = false;
    }

    // Гравитация
    p.vy += GRAVITY * dt;
    if (p.vy > 900.f) p.vy = 900.f;   // ограничим скорость падения

    // ── Движение по X + коллизии ──
    p.x += p.vx * dt;

    // Границы экрана по X
    if (p.x < 0)             p.x = 0;
    if (p.x + Player::W > SW) p.x = float(SW - Player::W);

    {
        int L = int(p.x) / TILE;
        int R = int(p.x + Player::W - 1) / TILE;
        int T = int(p.y) / TILE;
        int B = int(p.y + Player::H - 1) / TILE;
        for (int r = T; r <= B; r++) {
            if (p.vx > 0 && solidAt(R, r)) { p.x = float(R * TILE - Player::W); p.vx = 0; }
            if (p.vx < 0 && solidAt(L, r)) { p.x = float((L + 1) * TILE);        p.vx = 0; }
        }
    }

    // ── Движение по Y + коллизии ──
    p.y += p.vy * dt;

    // Граница снизу (пол)
    if (p.y + Player::H >= SH) {
        p.y = float(SH - Player::H);
        p.vy = 0;
        p.onGround = true;
    }
    // Граница сверху (потолок)
    if (p.y < 0) { p.y = 0; p.vy = 0; }

    p.onGround = (p.y + Player::H >= SH);   // сбрасываем флаг до проверки тайлов

    {
        int L = int(p.x) / TILE;
        int R = int(p.x + Player::W - 1) / TILE;
        int T = int(p.y) / TILE;
        int B = int(p.y + Player::H - 1) / TILE;
        for (int c = L; c <= R; c++) {
            if (p.vy > 0 && solidAt(c, B)) {
                p.y = float(B * TILE - Player::H);
                p.vy = 0;
                p.onGround = true;
            }
            if (p.vy < 0 && solidAt(c, T)) {
                p.y = float((T + 1) * TILE);
                p.vy = 0;
            }
        }
    }
}

// ─── Сохранение / загрузка ────────────────────────────────────────────────────

static void saveLevel(const char* path) {
    std::ofstream f(path);
    // Первая строка — точка спауна
    f << g_spawnX << " " << g_spawnY << "\n";
    for (int r = 0; r < ROWS; r++) {
        for (int c = 0; c < COLS; c++)
            f << char('0' + g_tiles[r][c]);
        f << "\n";
    }
    SDL_Log("Level saved to %s", path);
}

static void loadLevel(const char* path) {
    std::ifstream f(path);
    if (!f) { SDL_Log("Cannot open %s", path); return; }
    f >> g_spawnX >> g_spawnY;
    std::string line;
    std::getline(f, line);  // съедаем конец строки
    for (int r = 0; r < ROWS && std::getline(f, line); r++)
        for (int c = 0; c < COLS && c < (int)line.size(); c++)
            g_tiles[r][c] = (line[c] >= '0' && line[c] <= '2') ? (line[c] - '0') : 0;
    SDL_Log("Level loaded from %s", path);
}

// ─── Отрисовка текста (простая, без SDL_ttf) ──────────────────────────────────
// Рисуем «плашку» с информацией как цветной прямоугольник + метки

static void drawHUD(SDL_Renderer* ren, bool editMode, int brush) {
    SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(ren, 0, 0, 0, 140);
    SDL_Rect bar = { 0, 0, SW, 22 };
    SDL_RenderFillRect(ren, &bar);
    SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_NONE);

    // Индикатор режима
    SDL_Rect modeRect = { 4, 3, 16, 16 };
    if (editMode)
        SDL_SetRenderDrawColor(ren, 80, 140, 255, 255);
    else
        SDL_SetRenderDrawColor(ren, 255, 80, 80, 255);
    SDL_RenderFillRect(ren, &modeRect);

    // Индикатор текущей кисти (только в редакторе)
    if (editMode) {
        SDL_Rect brushRect = { 28, 3, 16, 16 };
        if (brush == 1) {
            SDL_SetRenderDrawColor(ren, 80, 160, 80, 255);   // зелёный = блок
            SDL_RenderFillRect(ren, &brushRect);
        } else {
            // Красный треугольник = шипы
            SDL_SetRenderDrawColor(ren, 220, 60, 60, 255);
            SDL_Point pts[] = {
                {brushRect.x + 8, brushRect.y},
                {brushRect.x,     brushRect.y + 15},
                {brushRect.x + 15, brushRect.y + 15},
                {brushRect.x + 8, brushRect.y}
            };
            SDL_RenderDrawLines(ren, pts, 4);
        }
    }
}

// ─── main ─────────────────────────────────────────────────────────────────────

int main(int /*argc*/, char* /*argv*/[]) {
    if (SDL_Init(SDL_INIT_VIDEO) != 0) {
        SDL_Log("SDL_Init error: %s", SDL_GetError());
        return 1;
    }

    SDL_Window*   win = SDL_CreateWindow(
        "Platformer  [TAB — сменить режим | Ctrl+S — сохранить | Ctrl+L — загрузить]",
        SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
        SW, SH, 0
    );
    SDL_Renderer* ren = SDL_CreateRenderer(win, -1,
        SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC);

    // Начальный уровень: пол по всему экрану
    for (int c = 0; c < COLS; c++) g_tiles[ROWS - 1][c] = 1;
    // Несколько платформ
    for (int c = 3; c <= 8;  c++) g_tiles[13][c] = 1;
    for (int c = 12; c <= 18; c++) g_tiles[10][c] = 1;
    for (int c = 20; c <= 24; c++) g_tiles[14][c] = 1;
    // Несколько шипов для примера
    for (int c = 5; c <= 7; c++) g_tiles[ROWS - 2][c] = 2;

    bool editMode = true;
    int  brush    = 1;   // 1 = блок, 2 = шипы
    Player player; player.spawn();

    bool running = true;
    Uint32 prevTick = SDL_GetTicks();

    while (running) {
        // ── Delta time ──
        Uint32 now = SDL_GetTicks();
        float  dt  = (now - prevTick) / 1000.f;
        if (dt > 0.05f) dt = 0.05f;
        prevTick = now;

        // ── События ──
        SDL_Event ev;
        while (SDL_PollEvent(&ev)) {
            if (ev.type == SDL_QUIT) { running = false; break; }

            if (ev.type == SDL_KEYDOWN) {
                SDL_Keymod mod = SDL_GetModState();
                switch (ev.key.keysym.scancode) {
                case SDL_SCANCODE_ESCAPE:
                    running = false;
                    break;
                case SDL_SCANCODE_TAB:
                    editMode = !editMode;
                    if (!editMode) player.spawn();   // начинаем с точки спауна
                    break;
                case SDL_SCANCODE_R:
                    if (!editMode) player.spawn();
                    break;
                case SDL_SCANCODE_S:
                    if (mod & KMOD_CTRL) saveLevel("level.txt");
                    break;
                case SDL_SCANCODE_L:
                    if (mod & KMOD_CTRL) loadLevel("level.txt");
                    break;
                case SDL_SCANCODE_1:
                    brush = 1; break;
                case SDL_SCANCODE_2:
                    brush = 2; break;
                default: break;
                }
            }

            // ── Редактор уровня: мышь ──
            if (editMode) {
                bool isDown  = (ev.type == SDL_MOUSEBUTTONDOWN);
                bool isMove  = (ev.type == SDL_MOUSEMOTION);

                if (isDown || isMove) {
                    int mx, my;
                    Uint32 btn = SDL_GetMouseState(&mx, &my);

                    int col = mx / TILE;
                    int row = my / TILE;
                    if (col >= 0 && col < COLS && row >= 0 && row < ROWS) {
                        if (btn & SDL_BUTTON(SDL_BUTTON_LEFT))
                            g_tiles[row][col] = brush;
                        if (btn & SDL_BUTTON(SDL_BUTTON_RIGHT))
                            g_tiles[row][col] = 0;
                    }

                    // Средняя кнопка — точка спауна
                    if (isDown && (btn & SDL_BUTTON(SDL_BUTTON_MIDDLE))) {
                        g_spawnX = float(col * TILE + (TILE - Player::W) / 2);
                        g_spawnY = float(row * TILE);
                    }
                }
            }
        }

        // ── Логика ──
        if (!editMode) {
            updatePlayer(player, dt);

            // Смерть от шипов → возврат в редактор
            if (touchesSpike(player.x, player.y)) {
                editMode = true;
            }
        }

        // ── Отрисовка ──
        SDL_SetRenderDrawColor(ren, 24, 24, 40, 255);
        SDL_RenderClear(ren);

        // Тайлы
        for (int r = 0; r < ROWS; r++) {
            for (int c = 0; c < COLS; c++) {
                SDL_Rect rect = { c * TILE, r * TILE, TILE, TILE };
                int t = g_tiles[r][c];

                if (t == 1) {
                    // ── Блок ──
                    SDL_SetRenderDrawColor(ren, 80, 160, 80, 255);
                    SDL_RenderFillRect(ren, &rect);
                    SDL_SetRenderDrawColor(ren, 50, 110, 50, 255);
                    SDL_RenderDrawRect(ren, &rect);
                    SDL_SetRenderDrawColor(ren, 130, 210, 130, 255);
                    SDL_RenderDrawLine(ren,
                        rect.x + 1, rect.y + 1,
                        rect.x + rect.w - 2, rect.y + 1);

                } else if (t == 2) {
                    // ── Шипы: 2 треугольника в тайле ──
                    int bx = rect.x, by = rect.y + rect.h;  // основание (низ тайла)
                    int tip = rect.y + 2;                    // острие (верх)
                    int mid = bx + TILE / 2;

                    // Тёмная подложка
                    SDL_SetRenderDrawColor(ren, 60, 20, 20, 255);
                    SDL_RenderFillRect(ren, &rect);

                    SDL_SetRenderDrawColor(ren, 220, 60, 60, 255);
                    // Левый треугольник
                    SDL_Point t1[] = {
                        {bx,        by},
                        {bx + TILE/2, tip},
                        {mid,       by},
                        {bx,        by}
                    };
                    SDL_RenderDrawLines(ren, t1, 4);
                    // Правый треугольник
                    SDL_Point t2[] = {
                        {mid,         by},
                        {bx + TILE,   tip},
                        {bx + TILE,   by},
                        {mid,         by}
                    };
                    SDL_RenderDrawLines(ren, t2, 4);
                    // Блик
                    SDL_SetRenderDrawColor(ren, 255, 140, 140, 255);
                    SDL_RenderDrawLine(ren, bx,        by - 1, bx + TILE/2, tip + 2);
                    SDL_RenderDrawLine(ren, mid,       by - 1, bx + TILE,   tip + 2);

                } else if (editMode) {
                    // Сетка в редакторе
                    SDL_SetRenderDrawColor(ren, 40, 40, 60, 255);
                    SDL_RenderDrawRect(ren, &rect);
                }
            }
        }

        // Точка спауна (жёлтый маркер)
        {
            SDL_Rect sp = {
                int(g_spawnX) - 2, int(g_spawnY) - 2,
                Player::W + 4, Player::H + 4
            };
            SDL_SetRenderDrawColor(ren, 255, 220, 0, 255);
            SDL_RenderDrawRect(ren, &sp);
            // Крестик
            SDL_RenderDrawLine(ren,
                sp.x + sp.w/2 - 4, sp.y + sp.h/2,
                sp.x + sp.w/2 + 4, sp.y + sp.h/2);
            SDL_RenderDrawLine(ren,
                sp.x + sp.w/2, sp.y + sp.h/2 - 4,
                sp.x + sp.w/2, sp.y + sp.h/2 + 4);
        }

        // Игрок
        if (!editMode) {
            SDL_Rect pr = { int(player.x), int(player.y), Player::W, Player::H };
            // Тело
            SDL_SetRenderDrawColor(ren, 220, 90, 50, 255);
            SDL_RenderFillRect(ren, &pr);
            // «Голова» — верхняя часть чуть светлее
            SDL_Rect head = { pr.x + 4, pr.y, pr.w - 8, pr.h / 2 };
            SDL_SetRenderDrawColor(ren, 240, 130, 90, 255);
            SDL_RenderFillRect(ren, &head);
            // Контур
            SDL_SetRenderDrawColor(ren, 160, 60, 30, 255);
            SDL_RenderDrawRect(ren, &pr);
        }

        // HUD
        drawHUD(ren, editMode, brush);

        // Подсказка режима: цветная полоска слева
        SDL_Rect stripe = { 0, 0, 3, SH };
        if (editMode)
            SDL_SetRenderDrawColor(ren, 80, 140, 255, 255);
        else
            SDL_SetRenderDrawColor(ren, 255, 80, 80, 255);
        SDL_RenderFillRect(ren, &stripe);

        SDL_RenderPresent(ren);
    }

    SDL_DestroyRenderer(ren);
    SDL_DestroyWindow(win);
    SDL_Quit();
    return 0;
}
