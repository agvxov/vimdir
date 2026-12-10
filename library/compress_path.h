/* XXX: NOTE:
 * The name/behaviour was borrowed from Cscope.
 * This function should eventually be implemented and provided by libchad,
 *  however for the time being it is vendored.
 * Please replace at your earliest convenience!
*/

#ifndef COMPRESS_PATH_H
#define COMPRESS_PATH_H

char * compress_path(char *path);

#ifdef COMPRESS_PATH_IMPLEMENTATION

char * compress_path(char *path) {
    if (!path) return NULL;

    char * src = path;
    char * dst = path;

    while (*src != '\0') {
        // Collapse multiple consecutive slashes into a single slash
        if (*src == '/') {
            *dst++ = '/';
            while (*src == '/') {
                src++;
            }
        }
        // Remove trivial redundancies like /./ (DO NOT remove leading ./)
        else if (src[0] == '.' && (src[1] == '/' || src[1] == '\0')) {
            // If preceded by a slash (e.g. "a/./b" or "a/."), remove the /./ or /. component
            if (dst > path && *(dst - 1) == '/') {
                src++;
                if (*src == '/') {
                    src++;
                }
                // If it's a trailing /., remove the trailing slash as well so "a/." becomes "a"
                if (*src == '\0' && dst > path + 1) {
                    dst--;
                }
            } else {
                // Not preceded by slash (e.g. leading "./" or "."), keep it intact!
                *dst++ = *src++;
            }
        } else {
            *dst++ = *src++;
        }
    }

    *dst = '\0';
    return path;
}

#endif

#endif
