#ifndef APP_COMMON_H
#define APP_COMMON_H

/*
 * Shared maximum buffer size for file and directory paths across RubusCam.
 */
#define RUBUS_PATH_MAX 512

/*
 * Maximum buffer size for temporary paths (e.g. "<filepath>.tmp").
 */
#define RUBUS_TMP_PATH_MAX (RUBUS_PATH_MAX + 16)

#endif /* APP_COMMON_H */
