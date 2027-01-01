/* The program inside "Suit Yourself.app": becomes the Python in the app, which runs the setup program. */
#include <libgen.h>
#include <limits.h>
#include <mach-o/dyld.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

int main(int count, char **given) {
    char path[PATH_MAX], real[PATH_MAX], python[PATH_MAX + 64], start[PATH_MAX + 64];
    uint32_t size = sizeof path;
    if (_NSGetExecutablePath(path, &size) || !realpath(path, real)) return 1;
    char *contents = dirname(dirname(real));
    snprintf(python, sizeof python, "%s/Resources/python/bin/python3", contents);
    snprintf(start, sizeof start, "%s/Resources/app/start.py", contents);
    char **arguments = calloc(count + 7, sizeof *arguments);
    int n = 0;
    arguments[n++] = python;
    arguments[n++] = "-I";
    arguments[n++] = "-B";
    arguments[n++] = "-X";
    arguments[n++] = "utf8";
    arguments[n++] = start;
    for (int i = 1; i < count; i++) arguments[n++] = given[i];
    execv(python, arguments);
    perror(python);
    return 1;
}
