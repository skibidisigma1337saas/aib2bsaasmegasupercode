#pragma once
#include "core/types.h"

// Простейший конфиг: key=value в файле goyware.cfg рядом с Dll1.dll.
void        LoadConfigFile();
void        SaveConfigFile();
const char* GetConfigPath();
