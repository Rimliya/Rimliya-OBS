// SPDX-License-Identifier: GPL-2.0-only
#pragma once
#include <cstdlib>
constexpr int LOG_ERROR=100;
inline const char *obs_get_locale(){return "zh-CN";}
const char *obs_module_text(const char *);
char *obs_module_file(const char *);
char *obs_module_config_path(const char *);
inline void bfree(void *p){std::free(p);}
