#pragma once
#include "core/types.h"
#include <vector>

enum CalibState : int {
    CALIB_IDLE = 0,
    CALIB_WAIT_MOVE = 1,
    CALIB_TESTING = 2,
    CALIB_OK = 3,
    CALIB_FAILED = 4
};

extern CalibState             g_CalibState;
extern uintptr_t              g_ViewAnglesAddr;
extern std::vector<uintptr_t> g_CalibCands;
extern size_t                 g_CalibIndex;

void StartViewAngleCalibration(const ViewMatrix& vm);
void StepViewAngleCalibration(const ViewMatrix& vm);
float ComputeSmoothStepFraction(float smoothVal, float dt);
void RunAimbot(const ViewMatrix& vm, float screenW, float screenH, const Vec3& localOrigin);