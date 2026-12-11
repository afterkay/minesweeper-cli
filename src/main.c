#include "utils.h"
#define _POSIX_C_SOURCE 199309L // used for nanosleep
#include "termbuf.h"
#include <assert.h>
#include <errno.h>
#include <locale.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <termios.h>
#include <time.h>
#include <unistd.h>

// TODO: Handle SIGTERM and graceful quit
// TODO: Handle SIGWINCH and resize
// TODO: Scan for keyboard layout, change controls with it.
// TODO: Add a clear losing condition
// TODO: Add a clear winning condition with reveal
// TODO: Make cells with digit sentinels that are irrelevant for the gameplay OR
// adjacent to a flag gray

static constexpr int BOARD_CELL_WIDTH = 3;
static constexpr int BOARD_PAD_L = 1;
static constexpr int BOARD_PAD_R = 1;

static constexpr char BOX_CORNER_TL[] = "┌";
static constexpr char BOX_CORNER_TR[] = "┐";
static constexpr char BOX_CORNER_BL[] = "└";
static constexpr char BOX_CORNER_BR[] = "┘";
static constexpr char BOX_LINE_HORZ[] = "─";
static constexpr char BOX_LINE_VERT[] = "│";

static constexpr char GLYPH_HIDN[] = "·";
static constexpr char GLYPH_FLAG[] = "F";
static constexpr char GLYPH_MINE[] = "●";
static constexpr char GLYPH_EMPT[] = " ";
static const char *const GLYPH_DIGITS[] = {
    "0", "1", "2", "3", "4", "5", "6", "7", "8",
};

typedef enum {
    CELL_REVEALED = 1u << 0,
    CELL_FLAGGED = 1u << 1,
} CellState;

typedef enum {
    MINE_SENTINEL = -1,
    EMPTY_SENTINEL = 0,
} CellSentinel;

typedef struct {
    // ui
    int ui_origin_row, ui_origin_col;
    int ui_rows, ui_cols;
    // game logic
    int *cells;
    unsigned char *states;
    int selected_idx;
    int rows, cols;
    float density;
    bool has_failed;
    // counters
    int mines;
    int flags;
    int reveal_count;
} Board;

// Shuffle first 'k' elements around 'a' of size 'n'
static void yates_shuffle(int *a, int n, int k) {
    for (int i = 0; i < k; ++i) {
        int j = i + rand() % (n - i);
        int t = a[i];
        a[i] = a[j];
        a[j] = t;
    }
}

// Counts mines adjacent to rc.
// This does NOT check if rc is a mine.
// Returns count.
static int count_adjacent_mines(int *cells, int rows, int cols, int r, int c) {
    int count = 0;
    for (int dr = -1; dr <= 1; ++dr) {
        int nr = r + dr;
        if (nr < 0 || nr >= rows)
            continue;
        for (int dc = -1; dc <= 1; ++dc) {
            if (dc == 0 && dr == 0)
                continue;
            int nc = c + dc;
            if (nc < 0 || nc >= cols)
                continue;
            if (cells[nr * cols + nc] == -1)
                count++;
        }
    }
    return count;
}

// Computes mine counts around the whole board
static void compute_mine_counts(int *cells, int rows, int cols) {
    for (int r = 0; r < rows; ++r) {
        for (int c = 0; c < cols; ++c) {
            int i = r * cols + c;
            if (cells[i] == -1)
                continue;
            cells[i] = count_adjacent_mines(cells, rows, cols, r, c);
        }
    }
}

Board *board_alloc(int rows, int cols, float density, int origin_row,
                   int origin_col) {
    Board *board = (Board *)calloc(1, sizeof(Board));
    board->rows = rows;
    board->cols = cols;
    // 2 is border width/height
    board->ui_rows = rows + 2;
    board->ui_cols = cols * BOARD_CELL_WIDTH + BOARD_PAD_L + BOARD_PAD_R + 2;
    board->ui_origin_row = origin_row;
    board->ui_origin_col = origin_col;
    board->cells = (int *)calloc(cols * rows, sizeof(int));
    int mines = (rows * cols) * density;
    board->mines = mines;
    memset(board->cells, 0xFF, mines * sizeof(*board->cells));
    yates_shuffle(board->cells, rows * cols, mines);
    compute_mine_counts(board->cells, rows, cols);
    board->states = (unsigned char *)calloc(cols * rows, sizeof(unsigned char));
    board->has_failed = false;
    board->reveal_count = 0;
    return board;
}

void board_free(Board *board) {
    free(board->cells);
    free(board->states);
    free(board);
}

static const char *get_glyph(CellState st, int v) {
    if (st & CELL_FLAGGED) {
        return GLYPH_FLAG;
    }
    if (!(st & CELL_REVEALED)) {
        return GLYPH_HIDN;
    }
    if (v == MINE_SENTINEL) {
        return GLYPH_MINE;
    }
    if (v == EMPTY_SENTINEL) {
        return GLYPH_EMPT;
    }
    // NOTE: No bounds are checked
    return GLYPH_DIGITS[v];
}

void render_minefield(const Board *board) {
    int row = board->ui_origin_row;
    int col = board->ui_origin_col;
    int horz_cols = board->ui_cols - 2; // -2 for the border
    const char *title = "┤Minesweeper├";
    if (board->has_failed) {
        title = "┤Minesweeper (GAME OVER)├";
    }
    tb_cursor_save();
    // draw top border
    tb_cursor_move_to(row, col);
    fputs(BOX_CORNER_TL, stdout);
    for (int i = 0; i < horz_cols; i++) {
        fputs(BOX_LINE_HORZ, stdout);
    }
    fputs(BOX_CORNER_TR, stdout);
    tb_cursor_move_to(row, col + 2);
    fputs(title, stdout);
    // draw contents with side borders and paddings
    int pad = BOARD_CELL_WIDTH / 2;
    tb_cursor_move_to(++row, col);
    for (int r = 0; r < board->rows; r++) {
        printf("%s%-*s", BOX_LINE_VERT, BOARD_PAD_L, " ");
        for (int c = 0; c < board->cols; c++) {
            int i = r * board->cols + c;
            const char *glyph = get_glyph(board->states[i], board->cells[i]);
            if (i == board->selected_idx) {
                printf("%s%*s%s%*s%s", "\x1b[7m", pad, "", glyph, pad, "",
                       "\x1b[0m");
            } else {
                printf("%*s%s%*s", pad, "", glyph, pad, "");
            }
        }
        printf("%*s%s", BOARD_PAD_R, " ", BOX_LINE_VERT);
        tb_cursor_move_to(++row, col);
    }
    // draw bottom border
    fputs(BOX_CORNER_BL, stdout);
    for (int i = 0; i < horz_cols; i++) {
        fputs(BOX_LINE_HORZ, stdout);
    }
    fputs(BOX_CORNER_BR, stdout);
    tb_cursor_restore();
}

void render_stats(const Board *board) {
    int row = board->ui_origin_row + 1;
    int col = board->ui_origin_col + board->ui_cols + 1;
    // RENDER CONTROLS
    tb_cursor_move_to(row, col);
    for (int i = 0; i < 30; i++) {
        fputs(BOX_LINE_HORZ, stdout);
    }
    tb_cursor_move_to(row, col + 3);
    printf(" Controls ");
    tb_cursor_move_to(++row, col);
    printf("  - [wars/arrows] movement");
    tb_cursor_move_to(++row, col);
    printf("  - [t/?] flag a cell");
    tb_cursor_move_to(++row, col);
    printf("  - [f/Enter] dig a cell");
    tb_cursor_move_to(++row, col);
    printf("  - [p] restart");
    tb_cursor_move_to(++row, col);
    printf("  - [q] quit the game");
    tb_cursor_move_to(++row, col);
    for (int i = 0; i < 30; i++) {
        fputs(BOX_LINE_HORZ, stdout);
    }
    tb_cursor_move_to(row, col + 3);
    printf(" Stats ");
    // RENDER STATS
    tb_cursor_move_to(++row, col);
    printf("  - [%d] Mines", board->mines);
    tb_cursor_move_to(++row, col);
    printf("  - [%d] Flags", board->flags);
    fflush(stdout);
}

void render(const Board *board) {
    render_minefield(board);
    render_stats(board);
}

static void toggle_flag(Board *b) {
    if (b->states[b->selected_idx] & CELL_REVEALED)
        return; /* can't flag what you've dug */
    if (b->states[b->selected_idx] & CELL_FLAGGED) {
        b->states[b->selected_idx] &= ~CELL_FLAGGED;
        b->flags--;
    } else {
        b->states[b->selected_idx] |= CELL_FLAGGED;
        b->flags++;
    }
}

// Compute mine counts adjacent to rc
static void compute_mine_counts_adjacent(Board *b, int r, int c) {
    for (int dr = -1; dr <= 1; ++dr) {
        int nr = r + dr;
        if (nr < 0 || nr >= b->rows)
            continue;
        for (int dc = -1; dc <= 1; ++dc) {
            int nc = c + dc;
            if (nc < 0 || nc >= b->cols)
                continue;
            int i = nr * b->cols + nc;
            if (b->cells[i] == MINE_SENTINEL)
                continue;
            b->cells[i] =
                count_adjacent_mines(b->cells, b->rows, b->cols, nr, nc);
        }
    }
}

// Moves mine from mine_idx to random point and recomputes mine counts
static void move_mine_rand(Board *b, int mine_idx) {
    // Mine density is ALWAYS less than 1.0, so we don't need a failsafe. There
    // will be free space.
    const int size = b->rows * b->cols;
    assert(b->cells[mine_idx] == MINE_SENTINEL);
    assert(mine_idx >= 0 && mine_idx < size);
    const int start = rand() % size;
    for (int k = 0; k < size; ++k) {
        int i = (start + k) % size; // loop around the random start
        if (b->cells[i] == MINE_SENTINEL)
            continue;
        b->cells[i] = MINE_SENTINEL;
        b->cells[mine_idx] = EMPTY_SENTINEL;
        compute_mine_counts_adjacent(b, i / b->cols, i % b->cols);
        compute_mine_counts_adjacent(b, mine_idx / b->cols, mine_idx % b->cols);
        return;
    }
    assert(!"move_mine_and_recount: no free cell to move mine to");
}

static int reveal_cell(Board *b, int idx) {
    if (b->states[idx] & (CELL_REVEALED | CELL_FLAGGED))
        return 0;
    // protect first step
    if (b->cells[idx] == MINE_SENTINEL && b->reveal_count == 0) {
        move_mine_rand(b, idx);
    }
    b->states[idx] |= CELL_REVEALED;
    if (b->cells[idx] != MINE_SENTINEL) {
        b->reveal_count++;
    }
    if (b->cells[idx] != EMPTY_SENTINEL)
        return b->cells[idx]; // number or mine, stop
    int r = idx / b->cols, c = idx % b->cols;
    for (int dr = -1; dr <= 1; ++dr)
        for (int dc = -1; dc <= 1; ++dc) {
            int nr = r + dr, nc = c + dc;
            if (nr < 0 || nr >= b->rows || nc < 0 || nc >= b->cols)
                continue;
            reveal_cell(b, nr * b->cols + nc);
        }
    return 0;
}

static void reveal_all(Board *b) {
    for (int i = 0; i < b->rows * b->cols; ++i) {
        b->states[i] |= CELL_REVEALED;
    }
}

void board_move_within(Board *b, int dr, int dc) {
    int row = (b->selected_idx / b->cols + dr + b->rows) % b->rows;
    int col = (b->selected_idx % b->cols + dc + b->cols) % b->cols;
    b->selected_idx = row * b->cols + col;
}

typedef enum {
    GAME_CONTINUE,
    GAME_RESTART,
    GAME_QUIT,
} GameStatus;

typedef enum {
    ACTION_NONE, // unrecognized key
    ACTION_TICK, // no key this frame
    ACTION_MOVE_UP,
    ACTION_MOVE_DOWN,
    ACTION_MOVE_RIGHT,
    ACTION_MOVE_LEFT,
    ACTION_FLAG,
    ACTION_DIG,
    ACTION_RESTART,
    ACTION_QUIT,
} GameAction;

static GameAction read_action(void) {
    char ch;
    ssize_t n;
    do {
        n = read(STDIN_FILENO, &ch, 1);
    } while (n == -1 && errno == EINTR);
    // EOF (ctrl+d)
    if (n == 0) {
        return ACTION_TICK; // VMIN=0: nothing pending
    }
    if (n == -1) {
        perror("read");
        return ACTION_QUIT;
    }
    switch (ch) {
    case 'A': // arrow up
    case 'w':
        return ACTION_MOVE_UP;
    case 'B': // arrow down
    case 'r':
        return ACTION_MOVE_DOWN;
    case 'C': // arrow right
    case 's':
        return ACTION_MOVE_RIGHT;
    case 'D': // arrow left
    case 'a':
        return ACTION_MOVE_LEFT;
    case '?':
    case 't':
        return ACTION_FLAG;
    case '\n':
    case 'f':
        return ACTION_DIG;
    case 'p':
        return ACTION_RESTART;
    case 'q':
        return ACTION_QUIT;
    default:
        return ACTION_NONE;
    }
}

static GameStatus apply_action(Board *b, GameAction a) {
    switch (a) {
    case ACTION_TICK:
        break;
    case ACTION_MOVE_UP:
        board_move_within(b, -1, 0);
        break;
    case ACTION_MOVE_DOWN:
        board_move_within(b, 1, 0);
        break;
    case ACTION_MOVE_RIGHT:
        board_move_within(b, 0, 1);
        break;
    case ACTION_MOVE_LEFT:
        board_move_within(b, 0, -1);
        break;
    case ACTION_FLAG:
        if (!b->has_failed) {
            toggle_flag(b);
        }
        break;
    case ACTION_DIG:
        if (!b->has_failed && reveal_cell(b, b->selected_idx) == -1) {
            b->has_failed = true;
            // TODO: Lock movement on game over
            reveal_all(b);
        }
        break;
    case ACTION_RESTART:
        return GAME_RESTART;
    case ACTION_QUIT:
        return GAME_QUIT;
    case ACTION_NONE:
        break;
    }
    return GAME_CONTINUE;
}

static GameStatus play_one_game() {
    // Easy - 9x9, 10 mines, ~0.1235 density
    // Intermediate - 16x16, 40 mines, 0.15625 density
    // Expert - 30x16, 99 mines, 0.20625 density
    const int game_origin_row = 2;
    const int game_origin_col = 3;
    Board *b = board_alloc(16, 16, 0.15625, game_origin_row, game_origin_col);
    render(b);
    GameStatus status;
    GameAction action;
    do {
        action = read_action();
        // throttle to 60hz
        if (action == ACTION_TICK) {
            nanosleep(&(struct timespec){0, 16 * 1'000'000}, NULL);
            continue;
        }
        status = apply_action(b, action);
        if (status == GAME_CONTINUE) {
            render(b);
        }
    } while (status == GAME_CONTINUE);
    board_free(b);
    return status;
}

int main(void) {
    if (!setlocale(LC_ALL, ""))
        fprintf(stderr, "warning: locale not set; UTF-8 width math may fail\n");
    if (tb_init() != TB_OK) {
        perror("minesweeper: error initializing termbuf");
        switch (errno) {
        case ENOTTY:
            fprintf(stderr,
                    "minesweeper: do not pipe the game output/input.\n");
            break;
        }
        return EXIT_FAILURE;
    }
    srand(time(NULL)); // rng settings
    GameStatus status;
    do {
        status = play_one_game();
    } while (status != GAME_QUIT);
    if (tb_cleanup() != TB_OK) {
        perror("minesweeper: terminal cleanup");
        return EXIT_FAILURE;
    }
    return 0;
}
