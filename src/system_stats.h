// Описывает данные о состоянии системы для рабочего экрана.

#ifndef SYSTEM_STATS_H
#define SYSTEM_STATS_H

#include <limits>

struct SystemStats {
    unsigned long long cpu_total = 0;
    unsigned long long cpu_idle = 0;
    int cpu_percent = -1;
    double temperature = std::numeric_limits<double>::quiet_NaN();
    unsigned long ram_used = 0;
    unsigned long ram_total = 0;
    unsigned long uptime = 0;
};

void stats_sample(struct SystemStats *stats);

#endif
