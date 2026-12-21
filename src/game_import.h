#pragma once
#include "apps.h"
#include <map>
int importGameJson(std::vector<AppEntry>& out, std::map<std::string, unsigned long long>& sizes, std::string& note);
