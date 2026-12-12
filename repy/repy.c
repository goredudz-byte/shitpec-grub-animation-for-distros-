#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <ctype.h>
#include <sys/stat.h>

#define ROOT "/boot/grub-animated"
#define DRAFT "/root/shitpsec/config.p"
#define LIMIT 32768

static char *trim(char *s)
{
    while (isspace((unsigned char)*s)) s++;
    size_t n = strlen(s);
    while (n && isspace((unsigned char)s[n-1]))
        s[--n] = 0;
    if (n >= 2 && s[0] == '"' && s[n-1] == '"') {
        s[n-1] = 0;
        s++;
    }
    return s;
}

static int valid_asset(const char *s)
{
    char path[1024];
    char resolved[4096];
    char assets[4096];
    struct stat st;

    if (!*s || *s == '/' || strstr(s, "..") ||
        strchr(s, '(') || strchr(s, ')') ||
        strchr(s, '\\'))
        return 0;

    if (snprintf(path, sizeof(path),
                 ROOT "/assets/%s", s) >= sizeof(path))
        return 0;

    if (!realpath(ROOT "/assets", assets))
        return 0;

    if (!realpath(path, resolved))
        return 0;

    size_t n = strlen(assets);

    if (strncmp(assets, resolved, n) ||
        resolved[n] != '/')
        return 0;

    if (stat(resolved, &st))
        return 0;

    return S_ISDIR(st.st_mode) ||
           (S_ISREG(st.st_mode) &&
            st.st_size > 0 &&
            st.st_size <= 8 * 1024 * 1024);
}


static int distro_exists(const char *name)
{
    FILE *f = fopen(ROOT "/grub.cfg", "r");
    char *line = NULL;
    size_t capacity = 0;
    size_t n = strlen(name);
    int found = 0;

    if (!f)
        return -1;

    while (getline(&line, &capacity, f) >= 0) {
        char *p = trim(line);

        if (strncmp(p, "menuentry ", 10))
            continue;

        p += 10;

        while (*p == ' ' || *p == '\t')
            p++;

        if (*p != '\'' && *p != '"')
            continue;

        char quote = *p++;
        char *end = strchr(p, quote);

        if (!end)
            continue;

        *end = 0;

        if (!strncmp(p, name, n) &&
            (p[n] == 0 || p[n] == ' ' || p[n] == '(')) {
            found = 1;
            break;
        }
    }

    free(line);
    fclose(f);
    return found;
}

static int check_entry(const char *name,
                       const char *image)
{
    if (!*name || !*image) {
        fprintf(stderr, "FAIL: Missing name or image\n");
        return 0;
    }


    int ok = 1;
    int distro = distro_exists(name);

    if (distro < 0) {
        fprintf(stderr,
            "\033[31mFAIL: Cannot read GRUB menu.\033[0m\n");
        ok = 0;
    } else if (!distro) {
        fprintf(stderr,
            "\033[31mFAIL: \"%s\" not found, "
            "maybe a typo fellow larper.\033[0m\n", name);
        fprintf(stderr,
            "\033[1;31mgrub: fym \"%s\" exist thats some fantasy\033[0m\n",
            name);

        ok = 0;
    }

    if (!valid_asset(image)) {
        fprintf(stderr,
            "\033[31mFAIL: \"%s\" not found or unsafe, "
            "maybe a typo fellow larper.\033[0m\n", image);
        ok = 0;
    }

    if (!ok)
        return 0;

    printf("PASS: %s -> %s\n", name, image);
    return 1;
}


static int number_range(const char *s,
                        unsigned min, unsigned max)
{
    unsigned n = 0;

    if (!*s) return 0;

    while (*s) {
        if (*s < '0' || *s > '9')
            return 0;

        unsigned digit = *s++ - '0';

        if (n > max / 10 ||
            (n == max / 10 && digit > max % 10))
            return 0;

        n = n * 10 + digit;
    }

    return n >= min && n <= max;
}

static int valid_boolean(const char *s)
{
    return !strcmp(s, "true") ||
           !strcmp(s, "false") ||
           !strcmp(s, "1") ||
           !strcmp(s, "0");
}

static int valid_movement(const char *s)
{
    unsigned count = 0;
    char *copy = strdup(s);
    char *p = copy;
    int ok = 0;

    if (!copy) return 0;

    while (*p) {
        char *next = strchr(p, '>');
        char extra;
        unsigned x, y, ms;
        int used = 0;

        if (next) *next = 0;

        char *step = trim(p);

        if (++count > 64)
            goto done;

        if (sscanf(step, "x%u y%u %ums%n",
                   &x, &y, &ms, &used) == 3 &&
            step[used] == 0) {

            if (!ms || ms > 10000)
                goto done;

        } else if (!next &&
                   sscanf(step, "x%u y%u %c",
                          &x, &y, &extra) == 2) {
            /* Final hold defaults to 43 ms. */
        } else {
            goto done;
        }

        if (x > 10000 || y > 10000)
            goto done;

        if (!next) {
            ok = 1;
            break;
        }

        p = next + 1;
    }

done:
    free(copy);
    return ok;
}

static int valid_option(const char *key,
                        const char *value,
                        int global)
{
    if (global) {
        if (!strcmp(key, "wrapper_timeout"))
            return number_range(value, 1, 30);

        /* No unsupported global options. */
        return 0;
    }

    if (!strcmp(key, "name"))
        return *value && strlen(value) < 256;

    if (!strcmp(key, "image"))
        return *value && strlen(value) < 512;

    if (!strcmp(key, "animation"))
        return !strcmp(value, "auto") ||
               !strcmp(value, "static") ||
               !strcmp(value, "sequence");

    if (!strcmp(key, "effect"))
        return !strcmp(value, "none") ||
               !strcmp(value, "bounce") ||
               !strcmp(value, "slide") ||
               !strcmp(value, "shake") ||
               !strcmp(value, "float") ||
               !strcmp(value, "custom");

    if (!strcmp(key, "movement"))
        return strlen(value) < 2048 &&
               valid_movement(value);

    if (!strcmp(key, "frames"))
        return number_range(value, 1, 120);

    if (!strcmp(key, "delay"))
        return number_range(value, 16, 5000);

    if (!strcmp(key, "duration"))
        return number_range(value, 100, 10000);

    if (!strcmp(key, "amplitude"))
        return number_range(value, 0, 200);

    if (!strcmp(key, "enabled") ||
        !strcmp(key, "effect_loop"))
        return valid_boolean(value);

    return 0;
}

static int confirm_apply(void)
{
    char answer[32];

    fprintf(stderr,
        "\033[1;31m\n"
        "========================================\n"
        "       SHITPSEC SECURITY WARNING\n"
        "========================================\n"
        "DO NOT APPLY UNLESS YOU ARE SURE IT IS SAFE.\n"
        "Custom assets may crash animated GRUB.\n"
        "\033[0m\n"
        "Original EFI and SafeBoot remain unchanged.\n"
        "Type APPLY to continue: ");

    if (!isatty(STDIN_FILENO)) {
        fprintf(stderr,
                "\nInteractive confirmation required.\n");
        return 0;
    }

    if (!fgets(answer, sizeof(answer), stdin))
        return 0;

    return !strcmp(trim(answer), "APPLY");
}

static int validate(const char *data)
{
    char *copy = strdup(data);
    char *save, *line;
    char name[256] = {0};
    char image[512] = {0};
    int active = 0, global = 0, entries = 0;
    int ok = 1;

    if (!copy) return 0;

    for (line = strtok_r(copy, "\n", &save);
         line;
         line = strtok_r(NULL, "\n", &save)) {

        char *s = trim(line);

        if (!*s || *s == '#' || *s == ';')
            continue;

        if (*s == '[') {
            if (active) {
                if (!check_entry(name, image))
                    ok = 0;
                entries++;
            }

            active = !strcmp(s, "[distro]");
            global = !strcmp(s, "[global]");

            if (!active && !global)
                ok = 0;

            name[0] = image[0] = 0;
            continue;
        }

        char *eq = strchr(s, '=');

        if (!eq || (!active && !global)) {
            ok = 0;
            continue;
        }

        *eq++ = 0;
        char *key = trim(s);
        char *value = trim(eq);

        if (!*key || !*value) {
            ok = 0;
            continue;
        }

        if (!valid_option(key, value, global)) {
            fprintf(stderr,
                    "\033[31mFAIL: Invalid option %s = %s\033[0m\n",
                    key, value);
            ok = 0;
            continue;
        }

        if (active && !strcmp(key, "name")) {
            if (strlen(value) >= sizeof(name))
                ok = 0;
            else
                strcpy(name, value);
        } else if (active && !strcmp(key, "image")) {
            if (strlen(value) >= sizeof(image))
                ok = 0;
            else
                strcpy(image, value);
        }
    }

    if (active) {
        if (!check_entry(name, image))
            ok = 0;
        entries++;
    }

    free(copy);
    return ok && entries;
}

static char *read_config(const char *path)
{
    int fd = open(path, O_RDONLY | O_NOFOLLOW);
    struct stat st;
    char *buf;
    size_t done = 0;

    if (fd < 0) return NULL;

    if (fstat(fd, &st) || !S_ISREG(st.st_mode) ||
        st.st_size <= 0 || st.st_size > LIMIT) {
        close(fd);
        return NULL;
    }

    buf = calloc(1, st.st_size + 1);

    if (!buf) {
        close(fd);
        return NULL;
    }

    while (done < (size_t)st.st_size) {
        ssize_t n = read(fd, buf + done,
                         st.st_size - done);
        if (n <= 0) {
            free(buf);
            close(fd);
            return NULL;
        }
        done += n;
    }

    close(fd);

    if (memchr(buf, 0, done)) {
        free(buf);
        return NULL;
    }

    return buf;
}

static int atomic_save(const char *target,
                       const char *data)
{
    char tmp[] = ROOT "/.repy-XXXXXX";
    int fd = mkstemp(tmp);

    if (fd < 0) return 0;

    size_t len = strlen(data);
    size_t done = 0;
    int ok = 1;

    while (done < len) {
        ssize_t n = write(fd, data + done, len - done);

        if (n <= 0) {
            ok = 0;
            break;
        }

        done += n;
    }

    if (fchmod(fd, 0644) || fsync(fd))
        ok = 0;

    if (close(fd))
        ok = 0;

    if (ok && rename(tmp, target))
        ok = 0;

    if (!ok) {
        unlink(tmp);
        return 0;
    }

    int dir = open(ROOT, O_RDONLY | O_DIRECTORY);

    if (dir >= 0) {
        if (fsync(dir))
            fprintf(stderr, "WARN: Directory sync failed\n");
        close(dir);
    }

    return 1;
}

int main(int argc, char **argv)
{
    if (argc < 2) {
        puts("REPY v0.3");
        puts("repy check [config]");
        puts("repy apply [config]");
        puts("repy restore");
        puts("repy status");
        puts("repy edit");
        return 0;
    }

    const char *cmd = argv[1];

    if (!strcmp(cmd, "status")) {
        char *data = read_config(ROOT "/config.p");
        if (!data) return 1;
        printf("%s", data);
        free(data);
        return 0;
    }

    if (!strcmp(cmd, "edit")) {
        execl("/usr/bin/nano", "nano", DRAFT, NULL);
        perror("nano");
        return 1;
    }

    int restore = !strcmp(cmd, "restore");
    int apply = !strcmp(cmd, "apply");
    int check = !strcmp(cmd, "check");

    if (!restore && !apply && !check) {
        fprintf(stderr, "Unknown command\n");
        return 1;
    }

    const char *source = restore
        ? ROOT "/config.p.repy-backup"
        : argc > 2 ? argv[2] : DRAFT;

    char *data = read_config(source);

    if (!data || !validate(data)) {
        fprintf(stderr, "REPY: Validation failed. Nothing applied. \n");
        free(data);
        return 1;
    }

    if (check) {
        puts("PASS: Configuration validated");
        free(data);
        return 0;
    }

    if (geteuid() != 0) {
        fprintf(stderr, "Root required to apply configuration\n");
        free(data);
        return 1;
    }

    if (!restore && !confirm_apply()) {
        puts("Cancelled. Nothing changed.");
        free(data);
        return 1;
    }

    char *old = read_config(ROOT "/config.p");

    if (!old) {
        fprintf(stderr, "Cannot read existing configuration\n");
        free(data);
        return 1;
    }

    if (!atomic_save(ROOT "/config.p.repy-backup", old) ||
        !atomic_save(ROOT "/config.p", data)) {
        fprintf(stderr, "REPY: Write failed\n");
        free(old);
        free(data);
        return 1;
    }

    free(old);
    free(data);

    puts("PASS: Configuration applied");
    puts("PASS: No EFI or normal GRUB modifications");

    return 0;
}
