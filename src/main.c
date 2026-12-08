#include "termbuf.h"
#include <errno.h>
#include <locale.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <termios.h>
#include <time.h>
#include <unistd.h>

// TODO: Refactor sphaghetti code because I wrote it while being tired and crunching
// time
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

typedef struct {
    int width, height;          // playing field, not ui
    int origin_row, origin_col; //
    int selected;               // selected cell index
    int *cells;                 //
} Board;

Board *board_alloc(int width, int height, int origin_row, int origin_col) {
    Board *board = (Board *)calloc(1, sizeof(Board));
    board->width = width;
    board->height = height;
    board->origin_row = origin_row;
    board->origin_col = origin_col;
    board->cells = (int *)calloc(width * height, sizeof(int));
    return board;
}

void board_free(Board *board) {
    free(board->cells);
    free(board);
}

void board_render(const Board *board) {
    int row = board->origin_row;
    int col = board->origin_col;
    int horz_width =
        board->width * BOARD_CELL_WIDTH + BOARD_PAD_L + BOARD_PAD_R;
    char title[] = "Minesweeper"; // TODO: Make generic
    tb_cursor_save();
    // TODO: optionally add padding on all sides
    // draw top border
    tb_cursor_move_to(row, col);
    fputs(BOX_TOP_L, stdout);
    for (int i = 0; i < horz_width; i++) {
        fputs(BOX_HORZ_LN, stdout);
    }
    fputs(BOX_TOP_R, stdout);
    tb_cursor_move_to(row, col + 2);
    fputs(title, stdout);
    // draw contents with side borders and paddings
    int lpad = (BOARD_CELL_WIDTH + 1) / 2;
    int rpad = BOARD_CELL_WIDTH / 2;
    tb_cursor_move_to(++row, col);
    for (int r = 0; r < board->height; r++) {
        printf("%s%-*s", BOX_VERT_LN, BOARD_PAD_L, " ");
        for (int c = 0; c < board->width; c++) {
            int i = r * board->width + c;
            int cell = board->cells[i];
            if (i == board->selected) {
                printf("%s%*d%*s%s", "\x1b[7m", lpad, cell, rpad, "",
                       "\x1b[0m");
            } else {
                printf("%*d%*s", lpad, cell, rpad, "");
            }
        }
        printf("%*s%s", BOARD_PAD_R, " ", BOX_VERT_LN);
        tb_cursor_move_to(++row, col);
    }
    // draw bottom border
    fputs(BOX_BTM_L, stdout);
    for (int i = 0; i < horz_width; i++) {
        fputs(BOX_HORZ_LN, stdout);
    }
    fputs(BOX_BTM_R, stdout);
    tb_cursor_restore();
}

void board_move_within(Board *b, int dr, int dc) {
    int row = (b->selected / b->width + dr + b->height) % b->height;
    int col = (b->selected % b->width + dc + b->width) % b->width;
    b->selected = row * b->width + col;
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

    int board_width = 10;
    int board_height = 10;
    TbTermSize termsize = tb_termsize_get();

    if (termsize.rows < board_height || termsize.cols < board_width * 2) {
        fprintf(stderr,
                "minesweeper: terminal is too small, adjust and run again.\n");
        return EXIT_FAILURE;
    }

    srand(time(NULL)); // rng settings
    Board *board = board_alloc(board_width, board_height, 2, 3);
    bool is_running = true;
    board_render(board);

    while (is_running) {
        char ch = 0;
        ssize_t n = read(STDIN_FILENO, &ch, 1);
        if (n > 0) {
            switch (ch) {
            case 'A':  // up arrow
            case 'k':; // up vim
                board_move_within(board, -1, 0);
                break;
            case 'B':  // down arrow
            case 'j':; // down vim
                board_move_within(board, 1, 0);
                break;
            case 'C':  // right arrow
            case 'l':; // right vim
                board_move_within(board, 0, 1);
                break;
            case 'D':  // left arrow
            case 'h':; // left vim
                board_move_within(board, 0, -1);
                break;
            case 'q': // exit
                is_running = false;
                break;
            }
            board_render(board);
            // debug info
            tb_cursor_save();
            tb_cursor_move_to(termsize.rows, 1);
            tb_clear_line();
            printf("idx: %d; ch: %c", board->selected, ch);
            fflush(stdout);
            tb_cursor_restore();
        } else if (n == 0) {
            // non-blocking return, do something
        } else {
            // handle read error
            perror("read");
            break;
        }
    }

    board_free(board);
    if (tb_cleanup() != TB_OK) {
        perror("minesweeper: terminal cleanup");
        return EXIT_FAILURE;
    }

    return 0;
}
