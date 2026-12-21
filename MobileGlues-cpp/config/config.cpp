// MobileGlues - config/config.cpp
// Copyright (c) 2025-2026 MobileGL-Dev
// Licensed under the GNU Lesser General Public License v2.1:
//   https://www.gnu.org/licenses/old-licenses/lgpl-2.1.txt
// SPDX-License-Identifier: LGPL-2.1-only
// End of Source File Header
#include "config.h"

#include "../gl/log.h"
#include "../gl/mg.h"
#include "cJSON.h"
#include "stats.h"
#include <cerrno>
#include <climits>
#include <dlfcn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <string>
#include <sys/stat.h>
#include <unistd.h>

#define DEBUG 0

char* DEFAULT_MG_DIRECTORY_PATH = "/sdcard/MG";

bool is_custom_mg_dir = false;
char* mg_directory_path = nullptr;
char* config_file_path = nullptr;
char* log_file_path = nullptr;
char* glsl_cache_file_path = nullptr;

static cJSON* config_json = nullptr;

int initialized = 0;

char* concatenate(char* str1, char* str2) {
    std::string str = std::string(str1) + str2;
    char* result = new char[str.size() + 1];
    strcpy(result, str.c_str());
    return result;
}

static std::string resolve_origin_mg_dir() {
    Dl_info info{};
    if (dladdr(reinterpret_cast<void*>(&resolve_origin_mg_dir), &info) == 0 || !info.dli_fname) {
        return {};
    }
    char resolved[PATH_MAX];
    const char* base = realpath(info.dli_fname, resolved) ? resolved : info.dli_fname;
    std::string dir(base);
    size_t slash = dir.find_last_of('/');
    if (slash == std::string::npos) {
        return {};
    }
    dir.resize(slash);
    const char* suffixes[] = {"/../../share/mobileglues", "/../share/mobileglues"};
    for (const char* suffix : suffixes) {
        std::string candidate = dir + suffix;
        std::string cfg = candidate + "/config.json";
        if (access(cfg.c_str(), R_OK) == 0) {
            char canon[PATH_MAX];
            if (realpath(candidate.c_str(), canon)) {
                return std::string(canon);
            }
            return candidate;
        }
    }
    return {};
}

static bool mkdir_p(const std::string& path) {
    if (path.empty()) return false;
    std::string cur;
    size_t pos = 0;
    if (path[0] == '/') {
        cur = "/";
        pos = 1;
    }
    while (pos <= path.size()) {
        size_t next = path.find('/', pos);
        if (next == std::string::npos) next = path.size();
        if (next > pos) {
            if (!cur.empty() && cur.back() != '/') cur.push_back('/');
            cur.append(path, pos, next - pos);
            if (mkdir(cur.c_str(), 0755) != 0 && errno != EEXIST) {
                return false;
            }
        }
        pos = next + 1;
    }
    return true;
}

static std::string resolve_writable_cache_dir() {
    if (const char* xdg = getenv("XDG_CACHE_HOME"); xdg && xdg[0] != '\0') {
        return std::string(xdg) + "/mobileglues";
    }
    if (const char* home = getenv("HOME"); home && home[0] != '\0') {
        return std::string(home) + "/.cache/mobileglues";
    }
    return {};
}

int check_path() {
    std::string origin_dir = resolve_origin_mg_dir();
    if (!mg_directory_path) {
        char* var = getenv("MG_DIR_PATH");
        is_custom_mg_dir = var ? true : false;
        if (var && var[0] != '\0') {
            mg_directory_path = strdup(var);
        } else if (!origin_dir.empty()) {
            // If the bundled origin directory is read-only (e.g. EROFS), keep reading
            // config.json from it while placing writable cache/log files in XDG cache.
            if (access(origin_dir.c_str(), W_OK) == 0) {
                mg_directory_path = strdup(origin_dir.c_str());
            } else {
                std::string cache_dir = resolve_writable_cache_dir();
                mg_directory_path = strdup(!cache_dir.empty() ? cache_dir.c_str() : origin_dir.c_str());
            }
            is_custom_mg_dir = true;
        } else {
            mg_directory_path = DEFAULT_MG_DIRECTORY_PATH;
        }
    }
    std::string local_cfg = std::string(mg_directory_path) + "/config.json";
    if (access(local_cfg.c_str(), R_OK) == 0 || origin_dir.empty()) {
        config_file_path = concatenate(mg_directory_path, "/config.json");
    } else {
        std::string origin_cfg = origin_dir + "/config.json";
        config_file_path = strdup(origin_cfg.c_str());
    }
    log_file_path = concatenate(mg_directory_path, "/latest.log");
    glsl_cache_file_path = concatenate(mg_directory_path, "/glsl_cache.tmp");
    stats_file_path = concatenate(mg_directory_path, "/stats.json");

    if (!mkdir_p(mg_directory_path)) {
        LOG_E("Error creating MG directory.\n")
        return 0;
    }
    return 1;
}

int config_refresh() {
    LOG_D("MG_DIRECTORY_PATH=%s", mg_directory_path)
    LOG_D("CONFIG_FILE_PATH=%s", config_file_path)
    LOG_D("LOG_FILE_PATH=%s", log_file_path)
    LOG_D("GLSL_CACHE_FILE_PATH=%s", glsl_cache_file_path)

    FILE* file = fopen(config_file_path, "r");
    if (file == NULL) {
        LOG_E("Unable to open config file %s", config_file_path);
        return 0;
    }

    fseek(file, 0, SEEK_END);
    long file_size = ftell(file);
    fseek(file, 0, SEEK_SET);

    char* file_content = (char*)malloc(file_size + 1);
    if (file_content == NULL) {
        LOG_E("Unable to allocate memory for file content");
        fclose(file);
        return 0;
    }

    fread(file_content, 1, file_size, file);
    fclose(file);
    file_content[file_size] = '\0';

    config_json = cJSON_Parse(file_content);
    free(file_content);

    if (config_json == NULL) {
        LOG_E("Error parsing config JSON: %s\n", cJSON_GetErrorPtr());
        return 0;
    }

    initialized = 1;
    return 1;
}

int config_get_int(char* name) {
    if (config_json == NULL) {
        return -1;
    }

    cJSON* item = cJSON_GetObjectItem(config_json, name);
    if (item == NULL || !cJSON_IsNumber(item)) {
        LOG_D("Config item '%s' not found or not an integer.\n", name);
        return -1;
    }

    return item->valueint;
}

char* config_get_string(char* name) {
    if (config_json == NULL) {
        return NULL;
    }

    cJSON* item = cJSON_GetObjectItem(config_json, name);
    if (item == NULL || !cJSON_IsString(item)) {
        LOG_D("Config item '%s' not found or not a string.\n", name);
        return "";
    }

    return item->valuestring;
}

void config_cleanup() {
    if (config_json != NULL) {
        cJSON_Delete(config_json);
        config_json = NULL;
    }
}
