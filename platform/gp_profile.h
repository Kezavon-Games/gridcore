/* gridcore platform: the players' profiles.
 *
 * A profile is a folder of save files: the first one is the save folder
 * itself (saves/, where a player's files were before there were profiles),
 * the others are its folders p2 to p6. The settings are shared. Two small
 * files in the save folder:
 *   profiles.txt  one line for each profile, "ID NAME"
 *   profile.txt   the folder in use, "." or "p2" to "p6" (run.sh reads it)
 * The program never changes its folder while it runs: it writes profile.txt
 * and ends, and run.sh starts it again.
 */
#ifndef GP_PROFILE_H
#define GP_PROFILE_H

#include <stddef.h>

#define GP_PROFILES 6
#define GP_PROFILE_NAME 13 /* 12 letters */

typedef struct {
    char root[400]; /* the save folder, "saves" */
    struct {
        int id; /* 1 to GP_PROFILES */
        char name[GP_PROFILE_NAME];
    } p[GP_PROFILES];
    int n, cur; /* cur: the index of the one in use */
} GpProfiles;

/* The save folder of FILE, a file of a profile ("saves/p2/campaign.lua":
   "saves"). Returns the profile's id. */
int gp_profile_root(const char *file, char *root, size_t cap);
/* The profiles, with FILE's as the one in use. A folder with no profiles.txt
   has one profile. */
void gp_profiles_load(GpProfiles *s, const char *file);
/* Profile id's folder. */
void gp_profile_dir(const GpProfiles *s, int id, char *out, size_t cap);
/* A new profile (its folder is made). Its index, -1: full or not written. */
int gp_profile_add(GpProfiles *s, const char *name);
int gp_profile_rename(GpProfiles *s, int index, const char *name); /* 0, -1 */
/* Delete a profile and its save files, only the names a save can have. The
   one in use too: the next start uses the one after it
   (the last: the one before), chosen before the files go; the only one: a new
   empty "Player 1" is in its place. The caller then ends the program, as after
   gp_profile_use. 0, -1. */
int gp_profile_delete(GpProfiles *s, int index);
/* The profile the next start uses. 0, -1. */
int gp_profile_use(const GpProfiles *s, int index);

#endif
