// Читает загрузку процессора, температуру, память и время работы.

#include "system_stats.h"

#include <glob.h>
#include <stdio.h>
#include <string.h>
#include <sys/sysinfo.h>

static void sample_cpu(struct SystemStats *stats)
{
    FILE *file = fopen("/proc/stat", "r");
    if (!file) {
        return;
    }

    unsigned long long user, nice, system, idle, wait, irq, softirq, steal;
    int fields = fscanf(file, "cpu %llu %llu %llu %llu %llu %llu %llu %llu",
                       &user, &nice, &system, &idle, &wait, &irq, &softirq, &steal);
    fclose(file);
    if (fields != 8) {
        return;
    }

    idle += wait;
    unsigned long long total = user + nice + system + idle + irq + softirq + steal;
    if (stats->cpu_total > 0 && total > stats->cpu_total && idle >= stats->cpu_idle) {
        unsigned long long elapsed = total - stats->cpu_total;
        unsigned long long idle_delta = idle - stats->cpu_idle;
        if (idle_delta <= elapsed) {
            stats->cpu_percent = (int)(100 * (elapsed - idle_delta) / elapsed);
        }
    }
    stats->cpu_total = total;
    stats->cpu_idle = idle;
}

static void sample_temperature(struct SystemStats *stats)
{
    glob_t zones{};
    if (glob("/sys/class/thermal/thermal_zone*/type", 0, nullptr, &zones) == 0) {
        for (size_t index = 0; index < zones.gl_pathc; ++index) {
            const char *path = zones.gl_pathv[index];
            FILE *file = fopen(path, "r");
            if (!file) {
                continue;
            }

            char type[64];
            int is_cpu = fscanf(file, "%63s", type) == 1 && strcmp(type, "cpu-thermal") == 0;
            fclose(file);
            if (!is_cpu) {
                continue;
            }

            char temperature_path[128];
            int length = snprintf(temperature_path, sizeof(temperature_path), "%.*stemp",
                                  (int)(strlen(path) - 4), path);
            if (length < 0 || (size_t)length >= sizeof(temperature_path)) {
                break;
            }

            file = fopen(temperature_path, "r");
            if (file) {
                long millidegrees;
                if (fscanf(file, "%ld", &millidegrees) == 1) {
                    stats->temperature = millidegrees / 1000.0;
                }
                fclose(file);
            }
            break;
        }
    }
    globfree(&zones);
}

void stats_sample(struct SystemStats *stats)
{
    sample_cpu(stats);
    sample_temperature(stats);

    FILE *file = fopen("/proc/meminfo", "r");
    if (file) {
        unsigned long available = 0;
        char line[128];
        while (fgets(line, sizeof(line), file)) {
            if (sscanf(line, "MemTotal: %lu kB", &stats->ram_total) == 1) {
                continue;
            }
            if (sscanf(line, "MemAvailable: %lu kB", &available) == 1) {
                stats->ram_used = stats->ram_total > available ? stats->ram_total - available : 0;
                break;
            }
        }
        fclose(file);
    }

    struct sysinfo info;
    if (sysinfo(&info) == 0 && info.uptime >= 0) {
        stats->uptime = (unsigned long)info.uptime;
    }
}
