#pragma once
#include "core/types.h"

void        InitChams();
void        EnsureChamsMaterials();
void        UpdateChamsTargets(uintptr_t localPawn, uint8_t localTeam);
void        ShutdownChamsBegin();
void        ShutdownChamsEnd();
const char* GetChamsStatusText();