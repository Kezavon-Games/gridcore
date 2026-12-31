/* Our own words in the game's languages: texts of this version for which the
 * game has none (the Miyoo's buttons, the profiles, our options). The words of
 * the game itself come from its files by their id; WORDS_ID in pr_words.c names
 * the id where one of our fixed English words is a text of the game. */
#ifndef PR_WORDS_H
#define PR_WORDS_H

#include <stddef.h>

/* ENGLISH in the language in use (pr_lang_now), ENGLISH itself when there is no
   translation. The result stays valid until the language changes. */
const char *pr_word(const char *english);
/* the game's text ID, EN without it */
const char *pr_text_or(const char *id, const char *en);
/* a mech or weapon class of the scripts ("Prime", "TechnoVek") as the game
   writes it (Skill_Class...: "Prime", "Cyborg") */
const char *pr_class_word(const char *cls);
/* the same with "$1" replaced by ARG, to OUT */
void pr_word_arg(char *out, size_t cap, const char *english, const char *arg);
/* a play time in the language's units (the forms of the game's text.lua) */
void pr_time_text(char *out, size_t cap, long hours, long minutes, long seconds);

#endif
