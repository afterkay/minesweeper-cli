#include "termbuf.h"
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/ioctl.h>
#include <termios.h>
#include <time.h>
#include <unistd.h>

int main(void) {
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

    const int width = 10;
    const int height = 10;
    TbTermSize termsize = tb_termsize_get();

    if (termsize.rows < height || termsize.cols < width * 2) {
        fprintf(stderr,
                "minesweeper: terminal is too small, adjust and run again.\n");
        return EXIT_FAILURE;
    }

    srand(time(NULL)); // rng settings

    bool is_running = true;
    while (is_running) {
        char ch = 0;
        ssize_t n = read(STDIN_FILENO, &ch, 1);
        if (n > 0) {
            switch (ch) {
            case 'k':; // up
                tb_cursor_move_up(1);
                break;
            case 'j':; // down
                tb_cursor_move_down(1);
                break;
            case 'l':; // right
                tb_cursor_move_forward(1);
                break;
            case 'h':; // left
                tb_cursor_move_back(1);
                break;
            case 'q': // exit
                is_running = false;
                break;
            }
            // draw debug info
            TbCursorPos pos = tb_cursor_get();
            TbTermSize size = tb_termsize_get();
            tb_cursor_save();
            tb_cursor_move_to(1, 1);
            tb_clear_line();
            printf("DEBUG: row: %d; col: %d; rows: %d; cols: %d;", pos.row,
                   pos.col, size.rows, size.cols);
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

    if (tb_cleanup() != TB_OK) {
        perror("minesweeper: terminal cleanup");
        return EXIT_FAILURE;
    }

    return 0;
}
