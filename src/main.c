#include "utils.h"
#define _POSIX_C_SOURCE 199309L // used for nanosleep
#include "termbuf.h"
#include <assert.h>
#include <errno.h>
#include <locale.h>
#include <signal.h>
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
// TODO: Make cells with digit sentinels that are irrelevant for the gameplay OR
// adjacent to a flag gray

static volatile sig_atomic_t sigwinch_received = false;

static void sigwinch_handler(int sig) {
    (void)sig;
    sigwinch_received = true;
}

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
    bool has_won;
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
    if (board->has_won) {
        title = "┤Minesweeper (GAME WON)├";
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
static void move_mines_adjacent(Board *b, int cell_idx) {
    const int size = b->rows * b->cols;
    assert(cell_idx >= 0 && cell_idx < size);
    int r = cell_idx / b->cols;
    int c = cell_idx % b->cols;
    for (int dr = -1; dr <= 1; ++dr) {
        int nr = r + dr;
        if (nr < 0 || nr >= b->rows)
            continue;
        for (int dc = -1; dc <= 1; ++dc) {
            int nc = c + dc;
            if (nc < 0 || nc >= b->cols)
                continue;
            int sorc_idx = nr * b->cols + nc;
            if (b->cells[sorc_idx] != MINE_SENTINEL) {
                continue;
            }
            const int rand_index = rand() % size;
            for (int k = 0; k < size; ++k) {
                int dest_idx =
                    (rand_index + k) % size; // loop around the random start
                if (b->cells[dest_idx] == MINE_SENTINEL)
                    continue;
                const int i_r = dest_idx / b->cols;
                const int i_c = dest_idx % b->cols;
                if (i_r >= r - 1 && i_r <= r + 1 && i_c >= c - 1 &&
                    i_c <= c + 1) {
                    continue;
                }
                b->cells[sorc_idx] = EMPTY_SENTINEL;
                b->cells[dest_idx] = MINE_SENTINEL;
                compute_mine_counts_adjacent(b, sorc_idx / b->cols,
                                             sorc_idx % b->cols);
                compute_mine_counts_adjacent(b, dest_idx / b->cols,
                                             dest_idx % b->cols);
                break;
            }
        }
    }
}

// Returns sentinel of cell under cursor
static int reveal_cell(Board *b, int idx) {
    if (b->states[idx] & (CELL_REVEALED | CELL_FLAGGED))
        return 0;
    // protect first step
    if (b->reveal_count == 0) {
        move_mines_adjacent(b, idx);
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
        b->states[i] &= ~CELL_FLAGGED;
    }
}

typedef enum {
    GAME_CONTINUE,
    GAME_RESTART,
    GAME_QUIT,
    // TODO: ADD FAILED AND WON HERE LATER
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

static GameAction game_read_action(void) {
    char ch;
    int n = tb_getch(&ch);
    // n == 0 when EOF (ctrl+d) AND when VMIN=0
    if (n == 0) {
        return ACTION_TICK;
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

static inline bool game_is_over(const Board *const b) {
    return b->has_failed || b->has_won;
}

// Reveal cell under selected index and check game over conditions
static void game_action_dig(Board *const b) {
    if (reveal_cell(b, b->selected_idx) == MINE_SENTINEL) {
        b->has_failed = true;
        reveal_all(b);
        return;
    }
    const int mineless_cells = (b->rows * b->cols) - b->mines;
    if (b->reveal_count >= mineless_cells) {
        b->has_won = true;
    }
}

// Move selected index on the game board by delta row and delta column
static void game_action_move(Board *const b, int dr, int dc) {
    // NOTE: Movement out of bounds wraps around
    int row = (b->selected_idx / b->cols + dr + b->rows) % b->rows;
    int col = (b->selected_idx % b->cols + dc + b->cols) % b->cols;
    b->selected_idx = row * b->cols + col;
}

// Toggle 'flagged' bit of selected index on the states board
static void game_action_flag(Board *b) {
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

static GameStatus game_apply_action(Board *b, GameAction a) {
    // Meta Actions
    switch (a) {
    case ACTION_TICK:
        // handle resize
        if (sigwinch_received) {
            sigwinch_received = false;
            tb_erase_screen();
            render(b);
        }
        // stick to 60hz refresh rate (16ms sleep)
        nanosleep(&(struct timespec){0, 16 * 1'000'000}, NULL);
        return GAME_CONTINUE;
    case ACTION_NONE:
        return GAME_CONTINUE;
    case ACTION_RESTART:
        return GAME_RESTART;
    case ACTION_QUIT:
        return GAME_QUIT;
    default:
        break;
    }
    // Lock controls on game over
    if (game_is_over(b))
        return GAME_CONTINUE;
    // Controls Actions
    switch (a) {
    case ACTION_MOVE_UP:
        game_action_move(b, -1, 0);
        break;
    case ACTION_MOVE_DOWN:
        game_action_move(b, 1, 0);
        break;
    case ACTION_MOVE_RIGHT:
        game_action_move(b, 0, 1);
        break;
    case ACTION_MOVE_LEFT:
        game_action_move(b, 0, -1);
        break;
    case ACTION_FLAG:
        game_action_flag(b);
        break;
    case ACTION_DIG:
        game_action_dig(b);
        break;
    default:
        break;
    }
    return GAME_CONTINUE;
}

static GameStatus game_play() {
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
        action = game_read_action();
        status = game_apply_action(b, action);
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

    struct sigaction sa;
    sa.sa_handler = sigwinch_handler;
    sigemptyset(&sa.sa_mask);
    sa.sa_flags = 0;
    if (sigaction(SIGWINCH, &sa, NULL) == -1) {
        perror("sigaction");
        return EXIT_FAILURE;
    }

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
        status = game_play();
    } while (status != GAME_QUIT);
    if (tb_cleanup() != TB_OK) {
        perror("minesweeper: terminal cleanup");
        return EXIT_FAILURE;
    }
    return 0;
}
