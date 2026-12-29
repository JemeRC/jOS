// A small jOS user program. Pass a path or inspect the current directory.
#include <stdio.h>
#include <sys/stat.h>

int main(int argc, char** argv) {
    const char* path = argc > 1 ? argv[1] : ".";
    struct stat info;
    if (stat(path, &info) < 0) {
        perror(path);
        return 1;
    }

    const char* type = S_ISDIR(info.st_mode) ? "directory" :
                       S_ISREG(info.st_mode) ? "file" : "device";
    if (printf("%s (%s, %lld bytes)\n", path, type, (long long)info.st_size) < 0)
        return 1;
    return 0;
}
