#ifndef TERMBUF_H
#define TERMBUF_H 1

// TODO: Add own print function with a buffer
// TODO: Transition from a singleton to a struct

// fputs() and printf() and other writing functions MOVE cursor to the right,
// termbuf DOES NOT track that. Use tb_cursor_save() before and
// tb_cursor_restore() and after writing.

#include <errno.h>
#include <stdbool.h>
#include <stdio.h>
#include <sys/ioctl.h>
#include <termios.h>
#include <unistd.h>

typedef struct {
    int row, col;
} TbCursorPos;

typedef struct {
    int rows, cols;
} TbTermSize;

typedef enum {
    TB_ERR = -1,
    TB_OK = 0,
} TbStatus;

// Initializes termbuf, enabling noncanonical input, updating terminal size and
// enabling alternative buffer.
// Requires `tb_cleanup()` to be called when the application is finished.
//
// Returns TB_OK on success or TB_ERR on failure; system-call failures set
// errno.
int tb_init(void);

// Restores the terminal settings changed by termbuf and disables alternative
// buffer.
// Safe to call more than once. Call explicitly during normal shutdown.
//
// Returns TB_OK on success or TB_ERR on failure; system-call failures set
// errno.
int tb_cleanup(void);

// Enables or disables terminal alternative buffer.
int tb_alt_buf_set(bool enable);

// Enables or disables noncanonical input mode (ICANON, ECHO, VMIN, VTIME).
//
// Returns TB_OK on success or TB_ERR on failure; system-call failures set
// errno.
int tb_raw_mode_set(bool enable);

// Refreshes the cached terminal size.
// Returns TB_OK on success or TB_ERR on failure; system-call failures set
// errno.
int tb_termsize_update(void);

// Returns cached terminal size
TbTermSize tb_termsize_get(void);

TbCursorPos tb_cursor_get(void);
void tb_cursor_home(void);
void tb_cursor_move_to(int row, int col);
void tb_cursor_move_by(int drows, int dcols);
void tb_cursor_save(void);
void tb_cursor_restore(void);

void tb_cursor_hide(void);
void tb_cursor_show(void);

void tb_clear_line(void);

int tb_getch(char* ch);

void tb_erase_screen();

#endif // !TERMBUF_H
