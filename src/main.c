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

// TODO: Refactor sphaghetti code because I wrote it while being tired and
// crunching time
// TODO: Handle SIGTERM and graceful quit
// TODO: Handle SIGWINCH and resize
// TODO: Scan for keyboard layout, change controls with it.
// TODO: Add a clear losing condition
// TODO: Add a clear winning condition with reveal

#define BOARD_CELL_WIDTH 3
#define BOARD_PAD_L 1
#define BOARD_PAD_R 1
#define BOX_TOP_L "┌"
#define BOX_TOP_R "┐"
#define BOX_BTM_L "└"
#define BOX_BTM_R "┘"
#define BOX_HORZ_LN "─"
#define BOX_VERT_LN "│"

enum {
    CELL_REVEALED = 1u << 0,
    CELL_FLAGGED = 1u << 1,
} CellState;

enum {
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
    bool is_running;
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
    board->is_running = true;
    board->has_failed = false;
    board->reveal_count = 0;
    return board;
}

void board_free(Board *board) {
    free(board->cells);
    free(board->states);
    free(board);
}

static inline const char *digit_to_glyph(int v) {
    static const char *d[] = {"0", "1", "2", "3", "4", "5", "6", "7", "8", "9"};
    return (v >= 0 && v <= 9) ? d[v] : "?";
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
    fputs(BOX_TOP_L, stdout);
    for (int i = 0; i < horz_cols; i++) {
        fputs(BOX_HORZ_LN, stdout);
    }
    fputs(BOX_TOP_R, stdout);
    tb_cursor_move_to(row, col + 2);
    fputs(title, stdout);
    // draw contents with side borders and paddings
    int lpad = (BOARD_CELL_WIDTH + 1) / 2;
    int rpad = BOARD_CELL_WIDTH / 2;
    tb_cursor_move_to(++row, col);
    for (int r = 0; r < board->rows; r++) {
        printf("%s%-*s", BOX_VERT_LN, BOARD_PAD_L, " ");
        for (int c = 0; c < board->cols; c++) {
            int i = r * board->cols + c;
            unsigned char st = board->states[i];
            const char *glyph = "·";
            if (st & CELL_FLAGGED) {
                glyph = "F";
            } else if (st & CELL_REVEALED) {
                int value = board->cells[i];
                if (value < 0)
                    glyph = "●"; //"✱";
                else if (value == 0)
                    glyph = " ";
                else
                    glyph = digit_to_glyph(value);
            }
            if (i == board->selected_idx) {
                printf("%s%*s%s%*s%s", "\x1b[7m", 1, "", glyph, rpad, "",
                       "\x1b[0m");
            } else {
                // printf("%*s%c%*s", lpad, "", glyph, rpad, "");
                printf("%*s%s%*s", 1, "", glyph, rpad, "");
            }
        }
        printf("%*s%s", BOARD_PAD_R, " ", BOX_VERT_LN);
        tb_cursor_move_to(++row, col);
    }
    // draw bottom border
    fputs(BOX_BTM_L, stdout);
    for (int i = 0; i < horz_cols; i++) {
        fputs(BOX_HORZ_LN, stdout);
    }
    fputs(BOX_BTM_R, stdout);
    tb_cursor_restore();
}

void render_stats(const Board *board) {
    int row = board->ui_origin_row + 1;
    int col = board->ui_origin_col + board->ui_cols + 1;
    // RENDER CONTROLS
    tb_cursor_move_to(row, col);
    for (int i = 0; i < 30; i++) {
        fputs(BOX_HORZ_LN, stdout);
    }
    tb_cursor_move_to(row, col + 3);
    printf(" Controls ");
    tb_cursor_move_to(++row, col);
    printf("  - move with [wasd/hjkl/arrows]");
    tb_cursor_move_to(++row, col);
    printf("  - [f/?] flag a cell");
    tb_cursor_move_to(++row, col);
    printf("  - [e/enter] dig a cell");
    tb_cursor_move_to(++row, col);
    printf("  - [q] quit the game");
    tb_cursor_move_to(++row, col);
    for (int i = 0; i < 30; i++) {
        fputs(BOX_HORZ_LN, stdout);
    }
    // RENDER STATS
    tb_cursor_move_to(++row, col);
    printf("  - [%d] Mines", board->mines);
    tb_cursor_move_to(++row, col);
    printf("  - [%d] Flags", board->flags);
    fflush(stdout);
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
        // DEBUG:TODO: REMOVE LATER
        tb_cursor_move_to(20, 20);
        printf("MOVED %d -> %d;", mine_idx, i);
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

void board_move_within(Board *b, int dr, int dc) {
    int row = (b->selected_idx / b->cols + dr + b->rows) % b->rows;
    int col = (b->selected_idx % b->cols + dc + b->cols) % b->cols;
    b->selected_idx = row * b->cols + col;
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

    // Easy - 9x9, 10 mines, ~0.1235 density
    // Intermediate - 16x16, 40 mines, 0.15625 density
    // Expert - 30x16, 99 mines, 0.20625 density

    srand(time(NULL)); // rng settings

    bool is_running = true;
    bool should_restart = false;
    while (is_running) {
        should_restart = false;
        Board *board = board_alloc(16, 16, 0.15625, 2, 3);
        render_minefield(board);
        render_stats(board);
        while (!should_restart) {
            char ch = 0;
            ssize_t n = read(STDIN_FILENO, &ch, 1);
            if (n > 0) {
                switch (ch) {
                case 'A': // up arrow
                case 'w':
                    board_move_within(board, -1, 0);
                    break;
                case 'B': // down arrow
                case 'r':
                    board_move_within(board, 1, 0);
                    break;
                case 'C': // right arrow
                case 's':
                    board_move_within(board, 0, 1);
                    break;
                case 'D': // left arrow
                case 'a':
                    board_move_within(board, 0, -1);
                    break;
                case 'q': // quit the game
                    is_running = false;
                    should_restart = true;
                    break;
                case '?':
                case 't': // flag a cell
                    if (!board->has_failed) {
                        toggle_flag(board);
                        render_stats(board);
                    }
                    break;
                case 10:
                case 'f': // dig a cell
                    if (!board->has_failed &&
                        reveal_cell(board, board->selected_idx) == -1) {
                        board->has_failed = true;
                        board->selected_idx = -1;
                        render_minefield(board);
                        render_stats(board);
                    }
                    break;
                case 'p': // restart
                    should_restart = true;
                    break;
                }
                if (!board->has_failed) {
                    render_minefield(board);
                    render_stats(board);
                }
            } else if (n == 0) {
                // non-blocking return, do something
            } else {
                perror("read");
                break;
            }
        }
        board_free(board);
    }

    if (tb_cleanup() != TB_OK) {
        perror("minesweeper: terminal cleanup");
        return EXIT_FAILURE;
    }

    return 0;
}
