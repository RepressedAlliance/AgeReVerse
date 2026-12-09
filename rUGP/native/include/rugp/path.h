/* pathlib-compatible path strings (Windows rules on _WIN32, POSIX elsewhere).
 *
 * rugp_path_display(arg)   heap copy of str(pathlib.Path(arg)): separators
 *                          normalized, empty and "." parts dropped, "" -> ".".
 * rugp_path_name(display)  pointer to Path.name inside `display` ("" for roots).
 * rugp_path_equal(a, b)    pathlib equality (case-insensitive str.lower() on
 *                          Windows, exact elsewhere).
 * rugp_path_normpath(p)    heap copy of os.path.normpath(p).
 * rugp_path_isabs(p)       os.path.isabs(p).
 * rugp_path_join2(a, b)    heap copy of os.path.join(a, b).
 * rugp_path_split(p, &head, &tail) os.path.split (both heap strings).
 */
#ifndef RUGP_PATH_H
#define RUGP_PATH_H

#include "base.h"

char *rugp_path_display(const char *arg);
const char *rugp_path_name(const char *display);
int rugp_path_equal(const char *a, const char *b);
char *rugp_path_normpath(const char *path);
int rugp_path_isabs(const char *path);
char *rugp_path_join2(const char *a, const char *b);
void rugp_path_split(const char *path, char **head, char **tail);

#endif
