#include "termbuf.h"

#define ESC "\x1b"
#define RESET ESC "[0m"
#define ALT_BUF_ON ESC "[?1049h"
#define ALT_BUF_OFF ESC "[?1049l"
#define CURSOR_ON ESC "[?25h"
#define CURSOR_OFF ESC "[?25l"
#define CURSOR_MOV_UP ESC "[A"
#define CURSOR_MOV_DOWN ESC "[B"
#define CURSOR_MOV_FORWARD ESC "[C"
#define CURSOR_MOV_BACK ESC "[D"
#define CURSOR_HOME ESC "[H"

static TbCursorPos g_cursor = {};
static TbCursorPos g_cursor_save = {};
static TbTermSize g_termsize = {};

int tb_init(void) {
    if (!isatty(STDIN_FILENO) || !isatty(STDOUT_FILENO)) {
        return TB_ERR;
    }
    if (tb_termsize_update() == TB_ERR) {
        return TB_ERR;
    }
    if (tb_alt_buf_set(true) == TB_ERR) {
        return TB_ERR;
    }
    if (tb_raw_mode_set(true) == TB_ERR) {
        int saved_errno = errno;
        (void)tb_alt_buf_set(false);
        errno = saved_errno;
        return TB_ERR;
    }
    tb_cursor_home();
    return TB_OK;
}

int tb_cleanup(void) {
    int res = TB_OK;
    int saved_errno = 0;
    if (tb_raw_mode_set(false) == TB_ERR) {
        res = TB_ERR;
        saved_errno = errno;
    }
    if (tb_alt_buf_set(false) == TB_ERR) {
        if (res == TB_OK) {
            res = TB_ERR;
            saved_errno = errno;
        }
    }
    if (res == TB_ERR) {
        errno = saved_errno;
    }
    return res;
}

int tb_alt_buf_set(bool enable) {
    static bool is_enabled;
    if (enable == is_enabled) {
        return TB_OK;
    }
    const char *seq = enable ? ALT_BUF_ON : ALT_BUF_OFF;
    if (fputs(seq, stdout) == EOF || fflush(stdout) == EOF) {
        is_enabled = false;
        return TB_ERR;
    }
    is_enabled = enable;
    return TB_OK;
}

int tb_raw_mode_set(bool enable) {
    static struct termios old_term;
    static bool is_enabled;
    if (!enable) {
        // already disabled
        if (!is_enabled) {
            return TB_OK;
        }
        // disable
        if (tcsetattr(STDIN_FILENO, TCSANOW, &old_term) == -1) {
            is_enabled = false;
            return TB_ERR;
        }
        is_enabled = false;
        return TB_OK;
    }
    // already enabled
    if (is_enabled) {
        return TB_OK;
    }
    // enable
    struct termios new_term;
    if (tcgetattr(STDIN_FILENO, &old_term) == -1) {
        return TB_ERR;
    }
    new_term = old_term;
    new_term.c_lflag &= ~(ICANON | ECHO);
    new_term.c_cc[VMIN] = 0; // NOTE: use 1 to block until a char arrives
    new_term.c_cc[VTIME] = 0;
    if (tcsetattr(STDIN_FILENO, TCSANOW, &new_term) == -1) {
        return TB_ERR;
    }
    is_enabled = true;
    return TB_OK;
}

int tb_termsize_update(void) {
    struct winsize ws;
    if (ioctl(STDOUT_FILENO, TIOCGWINSZ, &ws) == -1) {
        return TB_ERR;
    }
    g_termsize.rows = ws.ws_row;
    g_termsize.cols = ws.ws_col;
    return TB_OK;
}

TbTermSize tb_termsize_get(void) { return g_termsize; }

TbCursorPos tb_cursor_get() { return g_cursor; }

static inline int clamp(int value, int min, int max) {
    if (value < min)
        return min;
    if (value > max)
        return max;
    return value;
}

void tb_cursor_move_to(int row, int col) {
    g_cursor.row = clamp(row, 1, g_termsize.rows);
    g_cursor.col = clamp(col, 1, g_termsize.cols);
    printf("\x1b[%d;%dH", g_cursor.row, g_cursor.col);
    fflush(stdout);
}

void tb_cursor_move_by(int drows, int dcols) {
    tb_cursor_move_to(g_cursor.row + drows, g_cursor.col + dcols);
}

inline void tb_cursor_move_up(int drows) { tb_cursor_move_by(-drows, 0); }

inline void tb_cursor_move_down(int drows) { tb_cursor_move_by(drows, 0); }

inline void tb_cursor_move_forward(int dcols) { tb_cursor_move_by(0, dcols); }

inline void tb_cursor_move_back(int dcols) { tb_cursor_move_by(0, -dcols); }

void tb_cursor_home() {
    fputs(CURSOR_HOME, stdout);
    fflush(stdout);
    g_cursor.row = g_cursor.col = 1;
}

void tb_cursor_save() { g_cursor_save = g_cursor; }

void tb_cursor_restore() {
    g_cursor = g_cursor_save;
    printf("\x1b[%d;%dH", g_cursor.row, g_cursor.col);
    fflush(stdout);
}

void tb_clear_line() {
    fputs("\x1b[2K", stdout);
    fflush(stdout);
}
