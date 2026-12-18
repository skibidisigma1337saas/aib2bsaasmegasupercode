#pragma once
#include "core/types.h"
#include <vector>

struct BoneLink { int a = 0, b = 0; };
static constexpr BoneLink kSkeletonLinks[] = {
    { 7, 6 },{ 6, 5 },{ 5, 4 },{ 4, 3 },{ 3, 2 },{ 2, 1 },
    { 5, 8 },{ 8, 9 },{ 9, 10 },{ 10, 11 },
    { 5, 13 },{ 13, 14 },{ 14, 15 },
    { 1, 17 },{ 17, 18 },{ 18, 19 },
    { 1, 20 },{ 20, 21 },{ 21, 22 }
};

extern std::vector<CachedPlayer> g_CachedPlayers;
extern int g_LastSlotsScanned;
extern int g_LastBonesOk;

bool IsInClientModule(uintptr_t ptr);
bool ValidatePawnBase(uintptr_t pawn, uintptr_t localVTable, uintptr_t* outScene, Vec3* outOrigin);
bool ValidateBoneArray(uintptr_t boneArr, const Vec3& origin, Vec3 outBones[64]);
bool FindAndReadBones(uintptr_t scene, const Vec3& origin, CachedPlayer& p);
bool IsStandardBoneHierarchy(const Vec3 bones[64], const Vec3& origin);
void UpdateEntityCache(uintptr_t localPawn, uintptr_t localVTable);