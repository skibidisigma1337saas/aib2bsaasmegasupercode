#pragma once
#include "common.h"

void StartCalibration();
void NextCalibCandidate();
size_t GetCalibCandidateCount();
const char* GetCalibStatus();

void RenderESPAndAim(float sw, float sh);