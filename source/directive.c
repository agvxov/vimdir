#include "directive.h"

#include <stdio.h>
#include <errno.h>
#include <dirent.h>
#include <string.h>
#include <unistd.h>
#include <pwd.h>
#include <grp.h>
#include <sys/stat.h>
#include <linux/limits.h>

#include "kvec.h"
#include "global.h"
#include "error.h"
#include "file_utils.h"
#define COMPRESS_PATH_IMPLEMENTATION
#include "compress_path.h"

typedef struct {
    char * name;
    struct stat st;
    bool is_mentioned;
} entry_t;

enum {
    PARSE_NULL_ENTRY = -1,
    PARSE_ERROR      = -2,
};

typedef struct {
    int id;
    mode_t permissions;
    const char * owner;
    const char * group;
    const char * name;
    int n_fields;
} directive_t;

// ---

static inline
int path_cmp(const char * a, const char * b) {
    while (*a == *b) {
        if (!(*a)) { goto end; }
        ++a;
        ++b;
    }

    if (*a == '/' && *b != '\0') { return -1; }
    if (*b == '/' && *a != '\0') { return  1; }

  end:
    return *(const unsigned char *)a - *(const unsigned char *)b;
}

static
int entry_cmp(const void * a, const void * b) { // For qsort()
    const entry_t * const A = a;
    const entry_t * const B = b;
    return path_cmp(A->name, B->name);
}

static kvec_t(entry_t) entries;
static kvec_t(const char*) directory_queue;

static kvec_t(move_data_t) move_data;

// ---

static
char * opendir_errno_to_str(int e) {
    #define MAX_SIZE 8
    static char r[MAX_SIZE];

    switch (e) {
       case EACCES:  memcpy(r, "EACCES",  sizeof("EACCES"));  break;
       case EBADF:   memcpy(r, "EBADF",   sizeof("EBADF"));   break;
       case EMFILE:  memcpy(r, "EMFILE",  sizeof("EMFILE"));  break;
       case ENFILE:  memcpy(r, "ENFILE",  sizeof("ENFILE"));  break;
       case ENOENT:  memcpy(r, "ENOENT",  sizeof("ENOENT"));  break;
       case ENOMEM:  memcpy(r, "ENOMEM",  sizeof("ENOMEM"));  break;
       case ENOTDIR: memcpy(r, "ENOTDIR", sizeof("ENOTDIR")); break;
    }

    return r;
    #undef MAX_SIZE
}

static
int add_directory(const char * const folder) {
    DIR * dir = opendir(folder);
    if (!dir) {
        errorn(E_DIR_ACCESS, folder, opendir_errno_to_str(errno));
        return 1;
    }

    char full_path[PATH_MAX];
    struct dirent * mydirent;
    struct stat file_stat;
    entry_t entry;
    while ((mydirent = readdir(dir)) != NULL) {
        if (strcmp(mydirent->d_name, ".")  == 0
        ||  strcmp(mydirent->d_name, "..") == 0) {
            continue;
        }

        sprintf(full_path, "%s/%s",
            folder,
            mydirent->d_name
        );

        int e = stat(full_path, &file_stat);
        CHECK_OPEN(!(e == -1), full_path, return 1);

        entry = (entry_t) {
            .name         = strdup(full_path),
            .st           = file_stat,
            .is_mentioned = false,
        };
        kv_push(entry_t, entries, entry);

        if (is_recursive
        && (kv_A(entries, entries.n-1).st.st_mode & S_IFDIR)) {
            kv_push(const char*, directory_queue, kv_A(entries, entries.n-1).name);
        }
    }

    closedir(dir);
    return 0;
}

// ---

int init_directive_c(const char * const folder) {
    init_file_utils(is_dry_run, custom_rm);
    kv_init(entries);
    kv_init(directory_queue);
    kv_init(move_data);

    kv_push(const char*, directory_queue, folder);
    while (directory_queue.n) {
        if (add_directory(kv_pop(directory_queue))) {
            return 1;
        }
    }

    qsort(
        entries.a,
        entries.n,
        sizeof(entry_t),
        entry_cmp
    );

    return 0;
}

int deinit_directive_c(void) {
    for (size_t i = 0; i < entries.n; i++) {
        free(kv_A(entries, i).name);
    }

    for (size_t i = 0; i < move_data.n; i++) {
        move_data_t move = kv_A(move_data, i);
        free(move.orig_name);
        free(move.curt_name);
        free(move.dest_name);
    }

    kv_destroy(directory_queue);
    kv_destroy(entries);
    kv_destroy(move_data);
    deinit_file_utis();

    return 0;
}

// ---

int make_directive_file(FILE * outfile) {
    for (size_t i = 0; i < entries.n; i++) {
        entry_t * entry = &kv_A(entries, i);
        // ID
        fprintf(outfile, "%03ld",
            /* Entry numbering is offset by one,
             *  such that id 000 can be used for
             *  creating a new file by the user.
             */
            i + 1
        );
        // Permissions
        if (do_permissions) {
            char permissions[11];

            fprintf(outfile, "\t%s",
                mode_to_str(entry->st.st_mode, permissions)
            );
        }
        // Owner
        if (do_owner) {
            struct passwd * usr = getpwuid(entry->st.st_uid);
            struct group  * grp = getgrgid(entry->st.st_gid);

            fprintf(outfile, "\t%s:%s",
                usr->pw_name,
                grp->gr_name
            );
        }
        // Name
        fprintf(outfile, "\t%s",
            entry->name
        );
        // if Directory
        if (entry->st.st_mode & S_IFDIR) {
            putc('/', outfile);
        }

        putc('\n', outfile);
    }

    return 0;
}

// ---

static inline
bool is_null_entry(const char * line) {
    const char * sp = line;

    // leading whitespace
    while (*sp == ' '
       ||  *sp == '\t') {
        ++sp;
    }

    // comment or empty line
    if (*sp == '#'
    ||  *sp == '\n') {
        return true;
    }

    return false;
}

/* Copies a bounded slice into the destination arena buffer and null-terminates it.
 */
static inline
char * buffer_push(char ** bp, const char * src, size_t len) {
    char * ret = *bp;
    memcpy(ret, src, len);
    ret[len] = '\0';
    *bp += len + 1;
    return ret;
}

/* Slices the next tab-delimited token from *sp.
 * Advances *sp past the tab delimiter or to the end of the string.
 */
static inline
bool extract_field(const char ** sp, const char ** tok, size_t * len) {
    if (!*sp || **sp == '\0') { return false; }

    *tok = *sp;
    while (**sp != '\t' && **sp != '\0') {
        (*sp)++;
    }
    *len = *sp - *tok;
    if (**sp == '\t') {
        (*sp)++;
    }
    return true;
}

/* NOTE:
 *  Relevant fields are copied and NULL-separated inside buffer.
 *  The return value points into buffer.
 *  Returns .id = PARSE_NULL_ENTRY on comments or blank lines.
 *  Returns .id = PARSE_ERROR on format violations.
 */
directive_t parse_directive_from_line(const char * line, char * buffer) {
    directive_t r = {
        .id          = 0,
        .permissions = 0,
        .owner       = NULL,
        .group       = NULL,
        .name        = NULL,
        .n_fields    = 0,
    };

    const char * sp = line;
    char * bp = buffer;

    do { // Check for comment or empty line
        while (*sp == ' '
           ||  *sp == '\t') {
            sp++;
        }
        if (*sp == '#'
        ||  *sp == '\0') {
            r.id = PARSE_NULL_ENTRY;
            return r;
        }

        sp = line;
    } while (0);

    // Detect column layout: verify if an optional/leading ID column is present
    int tabs = 0;
    for (const char * p = line; *p != '\0'; p++) {
        if (*p == '\t') {
            tabs++;
        }
    }

    int expected_tabs_without_id = (do_permissions ? 1 : 0) + (do_owner ? 1 : 0);
    const char * tok;
    size_t len;

    // 1. ID field
    if (tabs > expected_tabs_without_id) {
        if (!extract_field(&sp, &tok, &len)) {
            r.id = PARSE_ERROR;
            return r;
        }
        if (len == 0) {
            r.id = 0; // Explicit empty field before tab -> creation
        } else {
            char * endptr;
            long val = strtol(tok, &endptr, 10);
            if (endptr != tok + len || val < 0) {
                r.id = PARSE_ERROR;
                return r;
            }
            r.id = (int)val;
        }
        r.n_fields++;
    } else {
        r.id = 0; // Omitted ID column -> creation
    }

    // 2. Permission field
    if (do_permissions) {
        if (!extract_field(&sp, &tok, &len) || len == 0) {
            r.id = PARSE_ERROR;
            return r;
        }

        char perm_buf[32];
        if (len >= sizeof(perm_buf)) {
            r.id = PARSE_ERROR;
            return r;
        }
        memcpy(perm_buf, tok, len);
        perm_buf[len] = '\0';

        r.permissions = str_to_mode(perm_buf);
        r.n_fields++;
    }

    // 3. Owner & Group field (format: user:group)
    if (do_owner) {
        if (!extract_field(&sp, &tok, &len)
        || len == 0) {
            r.id = PARSE_ERROR;
            return r;
        }

        const char * colon = memchr(tok, ':', len);
        if (!colon
        || colon == tok
        || colon == tok + len - 1) {
            r.id = PARSE_ERROR;
            return r;
        }

        r.owner = buffer_push(&bp, tok, colon - tok);
        r.group = buffer_push(&bp, colon + 1, (tok + len) - (colon + 1));
        r.n_fields++;
    }

    // 4. Name field (remainder of line)
    if (*sp == '\0') {
        r.id = PARSE_ERROR;
        return r;
    }

    len = strlen(sp);
    r.name = buffer_push(&bp, sp, len);
    compress_path((char*)r.name);
    trim_trailing_slashes((char*)r.name);
    r.n_fields++;

    return r;
}

int execute_directive_file(FILE * f) {
    #define CHECK(x) do { \
        if (x) { goto recovery; } \
    } while (0)

    const int LINE_SIZE = 4096;
    char line[LINE_SIZE];
    char parse_buffer[LINE_SIZE];
    int lineno = 0;

    entry_t * entry;
    entry_t touch_entry;

    while (fgets(line, LINE_SIZE, f) != NULL) {
        ++lineno;

        // Uniform newline removal for accurate reporting and parsing
        line[strcspn(line, "\r\n")] = '\0';

        directive_t directive = parse_directive_from_line(line, parse_buffer);

        if (directive.id == PARSE_NULL_ENTRY) {
            continue;
        }

        if (directive.id == PARSE_ERROR) {
            errorn(E_FORMAT, lineno, line);
            goto recovery;
        }

        // Target entry resolution
        if (directive.id > 0 && directive.id <= (int)entries.n) {
            entry = &kv_A(entries, directive.id - 1);
        } else {
            // Creation: directive.id == 0 or directive.id > entries.n
            CHECK(mytouch(directive.name));

            struct stat file_stat;
            int es = stat(directive.name, &file_stat);
            CHECK_OPEN(!(es == -1), directive.name, goto recovery);

            touch_entry = (entry_t) {
                .name         = (char*)directive.name,
                .st           = file_stat,
                .is_mentioned = false,
            };
            entry = &touch_entry;
        }

        // Copy
        if (entry->is_mentioned) {
            CHECK(mycopy(entry->name, directive.name));
        }

        // Permission
        if (do_permissions) {
            if (entry->st.st_mode != directive.permissions) {
                CHECK(mychmod(entry->name, directive.permissions));
            }
        }

        // Owner & Group
        if (do_owner) {
            struct passwd * usr = getpwuid(entry->st.st_uid);
            struct group  * grp = getgrgid(entry->st.st_gid);

            if (strcmp(usr->pw_name, directive.owner)
            ||  strcmp(grp->gr_name, directive.group)) {
                CHECK(mychown(entry->name, directive.owner, directive.group));
            }
        }

        // Move / Rename
        do {
            if (entry->is_mentioned) {
                break;
            }

            if (!path_cmp(entry->name, directive.name)) {
                break;
            }

            if (access(directive.name, F_OK)) {
                CHECK(mymove(entry->name, directive.name));
            } else {
                move_data_t move = mytempmove(entry->name, directive.name);
                if (!move.orig_name) {
                    errorn(E_FILE_SWAP, entry->name, directive.name);
                    goto recovery;
                }

                kv_push(move_data_t, move_data, move);
            }
        } while (0);

        // Mark as processed
        entry->is_mentioned = true;
    }

    // Deletion
    for (size_t i = 0; i < entries.n; i++) {
        entry_t * e = &kv_A(entries, i);

        if (!e->is_mentioned) {
            CHECK(mydelete(e->name));
        }
    }

    // Swap (move)
    for (size_t i = 0; i < move_data.n; i++) {
        move_data_t move = kv_A(move_data, i);
        int result = mymove(move.curt_name, move.dest_name);

        if (result
        && !access(move.orig_name, F_OK)) {
            mymove(move.curt_name, move.orig_name);
        }
    }

    #undef CHECK
    return 0;

  recovery:
    for (size_t i = 0; i < move_data.n; i++) {
        move_data_t move = kv_A(move_data, i);

        if (!access(move.orig_name, F_OK)) {
            mymove(move.curt_name, move.orig_name);
        }
    }
    return 1;
}
