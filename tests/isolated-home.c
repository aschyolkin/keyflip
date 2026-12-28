// Some desktop apps discover the login home independently of HOME.
// On the test display allow file access to system libraries and temporary
// profiles, excluding the login home, in particular the real kubeconfig.
#define _GNU_SOURCE
#include <fcntl.h>
#include <linux/landlock.h>
#include <stdlib.h>
#include <sys/prctl.h>
#include <sys/syscall.h>
#include <unistd.h>

int main(int argc, char **argv)
{
    struct landlock_ruleset_attr ruleset = {
        .handled_access_fs = LANDLOCK_ACCESS_FS_READ_FILE | LANDLOCK_ACCESS_FS_READ_DIR
                           | LANDLOCK_ACCESS_FS_WRITE_FILE | LANDLOCK_ACCESS_FS_EXECUTE
    };
    int rules = syscall(SYS_landlock_create_ruleset, &ruleset, sizeof(ruleset), 0);
    if (rules < 0 || argc < 2)
        return 1;
    const char *dirs[] = {"/usr", "/lib", "/etc", "/proc", "/dev", "/sys",
                          "/opt", "/run", "/tmp", "/var", NULL};
    for (int i = 0; dirs[i]; ++i) {
        struct landlock_path_beneath_attr path = {
            .parent_fd = open(dirs[i], O_PATH | O_CLOEXEC),
            .allowed_access = ruleset.handled_access_fs
        };
        if (path.parent_fd < 0 || syscall(SYS_landlock_add_rule, rules, LANDLOCK_RULE_PATH_BENEATH, &path, 0))
            return 2;
        close(path.parent_fd);
    }
    if (prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0) || syscall(SYS_landlock_restrict_self, rules, 0))
        return 3;
    close(rules);
    if (chdir(getenv("HOME")))
        return 4;
    execv(argv[1], argv + 1);
    return 5;
}
