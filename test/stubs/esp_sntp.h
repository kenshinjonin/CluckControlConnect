#pragma once
#include <sys/time.h>
inline void sntp_set_time_sync_notification_cb(void (*)(struct timeval *)) {}
void configTzTime(const char *tz, const char *server);
