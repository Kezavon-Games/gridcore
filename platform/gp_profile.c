/* gridcore platform: the players' profiles. See gp_profile.h. */
#define _POSIX_C_SOURCE 200809L
#include "gp_profile.h"

#include <dirent.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>

int gp_profile_root(const char *file, char *root, size_t cap)
{
    const char *sl = strrchr(file, '/');
    int n = sl ? (int)(sl - file) : 0, id = 1;
    snprintf(root, cap, "%.*s", n, file);
    if (!sl)
        snprintf(root, cap, ".");
    char *last = strrchr(root, '/');
    if (last && last[1] == 'p' && last[2] >= '2' && last[2] < '1' + GP_PROFILES && last[3] == '\0') {
        id = last[2] - '0';
        *last = '\0';
    }
    return id;
}

void gp_profile_dir(const GpProfiles *s, int id, char *out, size_t cap)
{
    if (id <= 1)
        snprintf(out, cap, "%s", s->root);
    else
        snprintf(out, cap, "%s/p%d", s->root, id);
}

/* a whole file or none: written beside, on the card, then renamed over */
static int write_whole(const GpProfiles *s, const char *name, const char *text)
{
    char path[440], tmp[448];
    snprintf(path, sizeof path, "%s/%s", s->root, name);
    snprintf(tmp, sizeof tmp, "%s.tmp", path);
    FILE *f = fopen(tmp, "wb");
    if (!f)
        return -1;
    int ok = fputs(text, f) >= 0 && fflush(f) == 0 && fsync(fileno(f)) == 0;
    ok = fclose(f) == 0 && ok;
    if (!ok || rename(tmp, path) != 0) {
        remove(tmp);
        return -1;
    }
    return 0;
}

static int save(const GpProfiles *s)
{
    char text[GP_PROFILES * 24] = "";
    size_t l = 0;
    for (int i = 0; i < s->n; i++)
        l += (size_t)snprintf(text + l, sizeof text - l, "%d %s\n", s->p[i].id, s->p[i].name);
    return write_whole(s, "profiles.txt", text);
}

/* printable letters only, no space at an end; an empty one: "Player ID" */
static void set_name(GpProfiles *s, int i, const char *name)
{
    char *o = s->p[i].name;
    int n = 0;
    while (*name == ' ')
        name++;
    for (; *name && n < GP_PROFILE_NAME - 1; name++)
        if (*name >= ' ' && *name < 127)
            o[n++] = *name;
    while (n > 0 && o[n - 1] == ' ')
        n--;
    o[n] = '\0';
    if (n == 0)
        snprintf(o, GP_PROFILE_NAME, "Player %d", s->p[i].id);
}

void gp_profiles_load(GpProfiles *s, const char *file)
{
    memset(s, 0, sizeof *s);
    int id = gp_profile_root(file, s->root, sizeof s->root), used = 0;
    char path[440], line[80];
    snprintf(path, sizeof path, "%s/profiles.txt", s->root);
    FILE *f = fopen(path, "rb");
    while (f && s->n < GP_PROFILES && fgets(line, sizeof line, f)) {
        int k = line[0] - '0';
        line[strcspn(line, "\r\n")] = '\0';
        if (k < 1 || k > GP_PROFILES || line[1] != ' ' || (used >> k & 1))
            continue;
        used |= 1 << k;
        s->p[s->n].id = k;
        set_name(s, s->n++, line + 2);
    }
    if (f)
        fclose(f);
    if (!(used >> id & 1)) { /* the one in use is always there (a lost or damaged list) */
        if (s->n == GP_PROFILES)
            s->n--;
        s->p[s->n].id = id;
        set_name(s, s->n++, "");
    }
    for (int i = 0; i < s->n; i++)
        if (s->p[i].id == id)
            s->cur = i;
}

int gp_profile_add(GpProfiles *s, const char *name)
{
    int id = 0;
    for (int k = 1; k <= GP_PROFILES && !id; k++) {
        int used = 0;
        for (int i = 0; i < s->n; i++)
            used |= s->p[i].id == k;
        id = used ? 0 : k;
    }
    if (!id || s->n >= GP_PROFILES)
        return -1;
    char dir[420];
    struct stat st;
    gp_profile_dir(s, id, dir, sizeof dir);
    if (id > 1)
        mkdir(dir, 0777);
    if (stat(dir, &st) != 0 || !S_ISDIR(st.st_mode))
        return -1;
    s->p[s->n].id = id;
    set_name(s, s->n, name);
    s->n++;
    if (save(s) != 0) {
        s->n--;
        return -1;
    }
    return s->n - 1;
}

int gp_profile_rename(GpProfiles *s, int index, const char *name)
{
    if (index < 0 || index >= s->n)
        return -1;
    set_name(s, index, name);
    return save(s);
}

/* a save file of a profile, by its name */
static int is_save(const char *n)
{
    static const char *const k_name[] = { "achievements.txt", "stats.txt", "pilots.txt", "hangar.txt", "traveler.txt", "campaign_tiles",
                                          "achievements.txt.tmp", "stats.txt.tmp" };
    for (size_t i = 0; i < sizeof k_name / sizeof *k_name; i++)
        if (strcmp(n, k_name[i]) == 0)
            return 1;
    return strncmp(n, "campaign.lua", 12) == 0 || strncmp(n, "battle.session", 14) == 0;
}

int gp_profile_delete(GpProfiles *s, int index)
{
    if (index < 0 || index >= s->n)
        return -1;
    int next = index != s->cur ? -1 : index + 1 < s->n ? index + 1 : index - 1, was = s->cur, last = s->n == 1;
    if (last) { /* the only one: the first folder is used next, an empty one */
        if (write_whole(s, "profile.txt", ".\n") != 0)
            return -1;
    } else if (next >= 0) { /* before the files go: a power off in between starts the other one */
        if (gp_profile_use(s, next) != 0)
            return -1;
        s->cur = next;
    }
    char dir[420], path[700];
    int id = s->p[index].id, bad = 0;
    gp_profile_dir(s, id, dir, sizeof dir);
    /* the files first: a power off in between leaves an empty profile, not files without one */
    for (int again = 1; again && !bad;) { /* from the start after each: the folder changes while it is read */
        again = 0;
        DIR *d = opendir(dir);
        struct dirent *e;
        while (d && !again && (e = readdir(d)) != NULL)
            if (is_save(e->d_name)) {
                snprintf(path, sizeof path, "%s/%s", dir, e->d_name);
                again = remove(path) == 0;
                bad |= !again;
            }
        if (d)
            closedir(d);
    }
    if (bad) {
        if (next >= 0 && gp_profile_use(s, was) == 0)
            s->cur = was;
        return -1;
    }
    if (id > 1)
        rmdir(dir); /* stays when it holds a file that is not ours */
    if (last) {
        s->p[0].id = 1;
        set_name(s, 0, "");
        return save(s);
    }
    for (int i = index; i + 1 < s->n; i++)
        s->p[i] = s->p[i + 1];
    s->n--;
    if (s->cur > index)
        s->cur--;
    return save(s);
}

int gp_profile_use(const GpProfiles *s, int index)
{
    char t[8] = ".\n";
    if (index < 0 || index >= s->n)
        return -1;
    if (s->p[index].id > 1)
        snprintf(t, sizeof t, "p%d\n", s->p[index].id);
    return write_whole(s, "profile.txt", t);
}
