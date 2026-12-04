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

typedef struct {
    char * name;
    struct stat st;
    bool is_mentioned;
} entry_t;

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

static inline
char * next_field(const char * s) {
    while (*s != '\t'
       &&  *s != '\n'
       &&  *s != '\0') {
       ++s;
    }
    if (*s != '\0') {
        ++s;
    }
    return (char*)s;
}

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

int execute_directive_file(FILE * f) {
    #define NEXT_FIELD do { \
            if (*(sp = next_field(sp)) == '\0') { \
                errorn(E_FORMAT); \
                goto recovery; \
            } \
        } while (0)
    #define CHECK(x) do { \
        if (x) { goto recovery; } \
    } while (0)
    #define CHECK_FORMAT(n, x) do { \
        if (n != x) { \
            errorn(E_FORMAT); \
            goto recovery; \
        } \
    } while (0)
    /* IO buffering
     */
    const int LINE_SIZE = 4096;
    char line[LINE_SIZE];
    char buffer[LINE_SIZE/2];
    /* String pointer indexing `line`
     */
    char * sp;
    /* Alias reference to the current entry being operated on
     */
    entry_t * entry;
    /* since new files will be missing from `entries`,
     *  but we only need the latest one,
     *  we buffer it on the stack
     */
    char touch_buffer[LINE_SIZE/2];
    entry_t touch_entry;

    while (fgets(line, LINE_SIZE, f) != NULL) {
        if (is_null_entry(line)) {
            continue;
        }

        sp = line;

        // ID
        do {
            int id;
            int e = sscanf(sp, "%d\t", &id);
            if (e == 1) { // normal entry
                NEXT_FIELD;

                if (id < 0) {
                    errorn(E_INDEX, id);
                    goto recovery;
                }

                if (id == 0
                ||  id > entries.n) {
                    goto creation;
                }

                /* Remove offset applied by make_directive_file().
                 */
                int index = id - 1;
                entry = &kv_A(entries, index);
            } else { // creation
                creation:
                char * const saved_sp = sp;
                // skip to the name
                if (do_permissions) { NEXT_FIELD; }
                if (do_owner)       { NEXT_FIELD; }

                CHECK_FORMAT(1, sscanf(sp, "%s\n", touch_buffer));

                mytouch(touch_buffer);

                struct stat file_stat;
                int es = stat(touch_buffer, &file_stat);
                CHECK_OPEN(!(es == -1), touch_buffer, goto recovery);

                trim_trailing_slashes(touch_buffer);

                touch_entry = (entry_t) {
                    .name         = touch_buffer,
                    .st           = file_stat,
                    .is_mentioned = false,
                };
                entry = &touch_entry;

                sp = saved_sp;
            }
        } while (0);

        // Copy
        if (entry->is_mentioned) {
            char * const saved_sp = sp;
            // skip to the name
            if (do_permissions) { NEXT_FIELD; }
            if (do_owner)       { NEXT_FIELD; }

            CHECK_FORMAT(1, sscanf(sp, "%s\n", buffer));

            mycopy(entry->name, buffer);

            sp = saved_sp;
        }

        // Permission
        if (do_permissions) {
            mode_t mode;
            CHECK_FORMAT(1, sscanf(sp, "%s\t", buffer));

            mode = str_to_mode(buffer);

            if (entry->st.st_mode != mode) {
                CHECK(mychmod(entry->name, mode));
            }
            NEXT_FIELD;
        }

        // Owner
        if (do_owner) {
            char buffer2[113];
            CHECK_FORMAT(2, sscanf(sp, "%[^:]:%s\t", buffer, buffer2));

            struct passwd * usr = getpwuid(entry->st.st_uid);
            struct group  * grp = getgrgid(entry->st.st_gid);

            if (strcmp(usr->pw_name, buffer)
            ||  strcmp(grp->gr_name, buffer2)) {
                CHECK(mychown(entry->name, buffer, buffer2));
            }
            NEXT_FIELD;
        }

        // Name (move)
        do {
            if (entry->is_mentioned) {
                break;
            }

            CHECK_FORMAT(1, sscanf(sp, "%[^\n]", buffer));

            trim_trailing_slashes(buffer);

            if (!path_cmp(entry->name, buffer)) {
                break;
            }

            if (access(buffer, F_OK)) {
                mymove(entry->name, buffer);
            } else {
                move_data_t move = mytempmove(entry->name, buffer);
                if (!move.orig_name) {
                    errorn(E_FILE_SWAP, entry->name, buffer);
                    goto recovery;
                }

                kv_push(move_data_t, move_data, move);
            }
        } while (0);
        
        // -- Poke
        entry->is_mentioned = true;
    }

    // Deletion
    for (size_t i = 0; i < entries.n; i++) {
        entry_t * entry = &kv_A(entries, i);
        if (!entry->is_mentioned) {
            CHECK(mydelete(entry->name));
        }
    }

    // Swap (move)
    for (size_t i = 0; i < move_data.n; i++) {
        move_data_t move = kv_A(move_data, i);
        // NOTE: we could be overwritting here;
        //        thats the behaviour the user would expect
        int result = mymove(move.curt_name, move.dest_name);
        // on the otherhand, upon error,
        //  you dont want your files replaced
        if (result
        &&  !access(move.orig_name, F_OK)) {
            // the result of this is intentionally unchecked
            mymove(move.curt_name, move.orig_name);
        }
    }

    #undef NEXT_FIELD
    #undef CHECK
    #undef CHECK_FORMAT
    return 0;

  recovery:
    /* If an error is encountered, we wish to leave the filesystem in a "valid" state.
     * Therefor, files waiting to be swapped (possessing a temporary name) are restored back
     *  (if possible, if we run into another error, theres not much to do).
     */
    for (size_t i = 0; i < move_data.n; i++) {
        move_data_t move = kv_A(move_data, i);
        if (!access(move.orig_name, F_OK)) {
            mymove(move.curt_name, move.orig_name);
        }
    }
    return 1;
}
