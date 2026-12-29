// File: ./user/echo.c
#include "jos_user.h"

int main(int argc, char** argv) {
    for (int i = 1; i < argc; i++) {
        if (i > 1 && u_puts(" ") < 0) return 1;
        if (u_puts(argv[i]) < 0) return 1;
    }
    return u_puts("\n") < 0;
}
