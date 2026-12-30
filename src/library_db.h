#pragma once
#include <string>
struct Library;
namespace librarydb {
bool initialize(std::string& error);
bool saveScanSnapshot(const ::Library& scan, std::string& error);
const char* databasePath();
}
