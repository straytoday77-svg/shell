// Модуль terminal: неканонический ввод строки (termios), стрелки влево/вправо, Backspace, Ctrl-C/D

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <termios.h>
#include <unistd.h>

#include "terminal.h"

// Внутренние коды специальных и управляющих клавиш
typedef enum {
    KEY_EOF = -1,       // Ctrl-D (0x04)
    KEY_CANCEL = -2,    // Ctrl-C (0x03)
    KEY_UNKNOWN = 256,  // неизвестная escape-последовательность
    KEY_LEFT = 257,     // стрелка влево:  ESC [ D
    KEY_RIGHT = 258,    // стрелка вправо: ESC [ C
    KEY_BACKSPACE = 259 // клавиша Backspace (0x7f или 0x08)
} input_key_t;

// Сохранённые исходные настройки терминала для восстановления перед запуском программ
static struct termios original;

// Переводит терминал в raw mode: отключает буферизацию по строкам, эхо и генерацию сигналов
// клавишами
void terminal_init(void) {
    tcgetattr(STDIN_FILENO, &original);

    struct termios mode = original;
    // ICANON - построчный ввод, ECHO - автоматический вывод символов, ISIG - сигналы от Ctrl-C/Z/
    mode.c_lflag &= (tcflag_t) ~(ICANON | ECHO | ISIG);
    mode.c_cc[VMIN] = 1;  // read() ждёт минимум 1 байт
    mode.c_cc[VTIME] = 0; // без таймаута ожидания

    tcsetattr(STDIN_FILENO, TCSANOW, &mode);
}

// Восстанавливает канонический режим терминала (вызывается перед передачей терминала заданию)
void terminal_restore(void) { tcsetattr(STDIN_FILENO, TCSANOW, &original); }

// Читает 1 байт из stdin с автоматическим повтором при прерывании сигналом (EINTR)
static int read_byte(unsigned char *ch) {
    while (1) {
        ssize_t n = read(STDIN_FILENO, ch, 1);
        if (n < 0 && errno == EINTR) continue;
        return (n == 1) ? 1 : 0;
    }
}

// Читает очередное нажатие клавиши и распознаёт управляющие коды и escape-последовательности
// стрелок
static int terminal_input(void) {
    unsigned char ch;

    if (!read_byte(&ch)) return KEY_EOF;

    if (ch == '\x03') // Ctrl-C
        return KEY_CANCEL;

    if (ch == '\x04') // Ctrl-D
        return KEY_EOF;

    if (ch == '\x7f' || ch == '\b') return KEY_BACKSPACE;

    // обычный однобайтовый символ (не ESC) возвращаем как есть
    if (ch != '\x1b') return ch;

    // стрелки передаются терминалом как 3-байтовая последовательность: ESC (0x1b), '[', 'C'/'D'
    unsigned char seq[2];
    if (!read_byte(&seq[0]) || !read_byte(&seq[1])) return KEY_EOF;

    if (seq[0] == '[') {
        switch (seq[1]) {
        default:
            return KEY_UNKNOWN;
        case 'D':
            return KEY_LEFT;
        case 'C':
            return KEY_RIGHT;
        }
    }

    return KEY_UNKNOWN;
}

// Интерактивный редактор строки: поддерживает вставку в середину, стрелки влево/вправо, Backspace,
// Ctrl-C/D
static int terminal_getline(char *buf, size_t cap) {
    if (cap < 2) return TERM_READ_EOF;

    size_t len = 0; // текущая длина введённой строки в байтах
    size_t pos = 0; // текущая позиция курсора в строке (0 <= pos <= len)
    buf[0] = '\0';

    while (1) {
        int key = terminal_input();

        switch (key) {
        case KEY_CANCEL:
            // Ctrl-C при редактировании отбрасывает текущую строку и выводит новое приглашение
            fprintf(stderr, "^C\n");
            fflush(stderr);
            return TERM_READ_CANCEL;

        case KEY_EOF:
            // Ctrl-D завершает интерпретатор только на пустой строке
            // в непустой строке игнорируется
            if (len == 0) {
                fprintf(stderr, "\n");
                fflush(stderr);
                return TERM_READ_EOF;
            }
            break;

        case '\n':
        case '\r':
            buf[len++] = '\n';
            buf[len] = '\0';
            fprintf(stderr, "\n");
            fflush(stderr);
            return TERM_READ_OK;

        case KEY_LEFT:
            if (pos > 0) {
                pos--;
                fprintf(stderr, "\x1b[D"); // ANSI-код сдвига курсора терминала на 1 позицию влево
            }
            break;

        case KEY_RIGHT:
            if (pos < len) {
                pos++;
                fprintf(stderr, "\x1b[C"); // ANSI-код сдвига курсора терминала на 1 позицию вправо
            }
            break;

        case KEY_BACKSPACE:
            if (pos > 0) {
                // сдвигаем хвост строки влево на 1 байт и перерисовываем хвост на экране
                memmove(buf + pos - 1, buf + pos, len - pos);
                pos--;
                len--;

                fprintf(stderr, "\x1b[D");               // сдвигаем курсор влево
                fwrite(buf + pos, 1, len - pos, stderr); // печатаем обновлённый хвост строки
                fprintf(stderr, "\x1b[K"); // очищаем остаток строки справа (Erase Line)

                // возвращаем курсор на позицию pos, если удаление было в середине строки
                if (len > pos) fprintf(stderr, "\x1b[%zuD", len - pos);
            }
            break;

        default:
            // печатаемые символы ASCII (32..126) вставляем в позицию курсора pos
            if (key >= 32 && key <= 126 && len < cap - 2) {
                memmove(buf + pos + 1, buf + pos, len - pos);
                buf[pos] = (char)key;
                pos++;
                len++;

                // перерисовываем вставленный символ и весь хвост справа от него
                fwrite(buf + pos - 1, 1, len - pos + 1, stderr);

                // если курсор был не в конце строки, возвращаем его обратно на pos
                if (len > pos) fprintf(stderr, "\x1b[%zuD", len - pos);
            }
            break;
        }

        fflush(stderr);
    }
}

// Выводит приглашение в stderr: "> " для продолжения команды или "<текущий_каталог>$ "
static void print_prompt(int secondary) {
    if (secondary) {
        fprintf(stderr, "> ");
        fflush(stderr);
        return;
    }
    char *cwd = getcwd(NULL, 0);
    if (cwd) {
        fprintf(stderr, "%s$ ", cwd);
        free(cwd);
    } else {
        fprintf(stderr, "$ ");
    }
    fflush(stderr);
}

// Единая точка чтения строки: из файла/конвейера побайтово или с терминала в raw mode
int terminal_read_line(int interactive, int secondary, char *buf, size_t cap) {
    if (!interactive) {
        size_t len = 0;
        unsigned char ch;
        while (len + 1 < cap && read_byte(&ch)) {
            buf[len++] = (char)ch;
            if (ch == '\n') break;
        }
        buf[len] = '\0';
        return (len > 0) ? TERM_READ_OK : TERM_READ_EOF;
    }

    print_prompt(secondary);
    terminal_init();
    int status = terminal_getline(buf, cap);
    terminal_restore();
    return status;
}