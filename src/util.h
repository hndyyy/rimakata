#ifndef RK_UTIL_H
#define RK_UTIL_H

#include <stdatomic.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define ARRAY_LEN(a) (sizeof(a) / sizeof((a)[0]))

uint64_t now_ms(void);
uint64_t hash_text(const char *text);
/* Reads at most max bytes and adds a terminating NUL. NULL when missing, too large or unreadable. */
/* The length of what fits into `most` bytes without cutting a letter in two. */
size_t whole_letters(const char *s, size_t most);
/* The name the system gives to the time since it was switched on, or "". */
void boot_name(char out[40]);
char *read_file(const char *path, size_t max, size_t *length);
/* Replaces the file in one step, so a power cut leaves either the old or the new content. */
bool write_file(const char *path, const void *data, size_t length);
/* The same for what nobody may lose on the card: once this returns, the card has it. */
bool write_on_card(const char *path, const void *data, size_t length);
#define FRESH ".baru" /* the end of the name until it takes its place */
/* Puts a finished file of the card where another one may be. Whenever the power goes, one of them is there as a whole. */
bool replace_on_card(const char *from, const char *to);
bool file_exists(const char *path);
/* Memory that can still be had without the system getting into trouble, in bytes. */
double memory_free(void);
bool make_dirs(const char *path);
char *text_dup(const char *text);
/* Copies valid UTF-8 only: control characters become spaces, broken bytes become '?'. */
void text_clean(char *out, size_t size, const char *in);
/* Lower case without accents, other letters as they are. */
void text_plain(char *out, size_t size, const char *in);
const char *path_name(const char *path);
void path_dir(char *out, size_t size, const char *path);
/* Path without its extension. */
void path_stem(char *out, size_t size, const char *path);
/* Remembers what went wrong, for the report; also goes to stderr. */
void note(const char *format, ...) __attribute__((format(printf, 1, 2)));
/* Everything remembered, oldest first; caller frees. */
char *notes(void);
bool has_ext(const char *path, const char *ext);
/* How long ago a process began, or -1 when there is none with this number. */
long process_age_ms(int pid);
/* Runs "sh script command argument" and collects what it prints. Returns its exit code, -1 on time-out or stop. */
int run_script(const char *script, const char *command, const char *argument, char *out, size_t size, int limit_ms, atomic_bool *stop);
/* Of this day in the calendar; month is 1 to 12. */
int64_t days_since_1970(int year, int month, int day);
/* 1.10.0 comes after 1.9.9. False for what is no version. */
bool newer_version(const char *version, const char *than);

#endif
