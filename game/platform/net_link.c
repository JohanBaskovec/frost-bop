/* The connection to an online room (platform.h). Only the web version can
 * play online; elsewhere there's no connection to make. */
#include "game.h"

bool net_platform_available(void) { return false; }
void net_platform_connect(const char *path) { (void)path; }
void net_platform_send(const uint8_t *data, int n) { (void)data, (void)n; }
void net_platform_close(void) {}
