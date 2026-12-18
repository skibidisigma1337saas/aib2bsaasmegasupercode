#include "ui/menu.h"
#include "core/types.h"
#include "core/config_io.h"
#include "features/aimbot.h"
#include "features/entities.h"
#include "features/chams.h"
#include "features/camera.h"
#include "imgui.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace {
    int s_ActiveTab = 0;
    int s_ActiveSubTab = 0;

    constexpr const char* RU_TAB_SHOOTING = "\xD0\xA1\xD1\x82\xD1\x80\xD0\xB5\xD0\xBB\xD1\x8C\xD0\xB1\xD0\xB0";
    constexpr const char* RU_TAB_VISUALS = "\xD0\x92\xD0\xB8\xD0\xB7\xD1\x83\xD0\xB0\xD0\xBB\xD1\x8B";
    constexpr const char* RU_TAB_PLAYER = "\xD0\x98\xD0\xB3\xD1\x80\xD0\xBE\xD0\xBA";
    constexpr const char* RU_TAB_WORLD = "\xD0\x9C\xD0\xB8\xD1\x80";
    constexpr const char* RU_TAB_EFFECTS = "\xD0\xAD\xD1\x84\xD1\x84\xD0\xB5\xD0\xBA\xD1\x82\xD1\x8B";
    constexpr const char* RU_TAB_WEAPON = "\xD0\x9E\xD1\x80\xD1\x83\xD0\xB6\xD0\xB8\xD0\xB5";
    constexpr const char* RU_TAB_MISC = "\xD0\xA0\xD0\xB0\xD0\xB7\xD0\xBD\xD0\xBE\xD0\xB5";
    constexpr const char* RU_TAB_DIAG = "\xD0\x94\xD0\xB8\xD0\xB0\xD0\xB3\xD0\xBD\xD0\xBE\xD1\x81\xD1\x82\xD0\xB8\xD0\xBA\xD0\xB0";

    constexpr const char* RU_SUB_VEC = "\xD0\x92\xD0\x95\xD0\x9A\xD0\xA2\xD0\x9E\xD0\xA0\xD0\x9D\xD0\xAB\xD0\x99 \xD0\x90\xD0\x98\xD0\x9C\xD0\x91\xD0\x9E\xD0\xA2";
    constexpr const char* RU_SUB_TRIG = "\xD0\xA2\xD0\xA0\xD0\x98\xD0\x93\xD0\x93\xD0\x95\xD0\xA0";
    constexpr const char* RU_SUB_CALIB = "\xD0\x9A\xD0\x90\xD0\x9B\xD0\x98\xD0\x91\xD0\xA0\xD0\x9E\xD0\x92\xD0\x9A\xD0\x90";
    constexpr const char* RU_SUB_ESP = "ESP \xD0\x9E\xD0\x92\xD0\x95\xD0\xA0\xD0\x9B\xD0\x95\xD0\x99";
    constexpr const char* RU_SUB_CHAMS = "\xD0\xA7\xD0\x90\xD0\x9C\xD0\xA1\xD0\xAB";
    constexpr const char* RU_SUB_DEBUG = "\xD0\x9E\xD0\xA2\xD0\x9B\xD0\x90\xD0\x94\xD0\x9A\xD0\x90";
    constexpr const char* RU_SUB_GENERAL = "\xD0\x9E\xD0\xA1\xD0\x9D\xD0\x9E\xD0\x92\xD0\x9D\xD0\xAB\xD0\x95";
    constexpr const char* RU_SUB_SYSINFO = "\xD0\xA1\xD0\x98\xD0\xA1\xD0\xA2\xD0\x95\xD0\x9C\xD0\x90";

    constexpr const char* RU_ON_AIM = "\xD0\x92\xD0\xBA\xD0\xBB\xD1\x8E\xD1\x87\xD0\xB5\xD0\xBD: \xD0\x92\xD0\xB5\xD0\xBA\xD1\x82\xD0\xBE\xD1\x80\xD0\xBD\xD1\x8B\xD0\xB9 \xD0\xB0\xD0\xB8\xD0\xBC\xD0\xB1\xD0\xBE\xD1\x82";
    constexpr const char* RU_OFF_AIM = "\xD0\x92\xD1\x8B\xD0\xBA\xD0\xBB\xD1\x8E\xD1\x87\xD0\xB5\xD0\xBD: \xD0\x92\xD0\xB5\xD0\xBA\xD1\x82\xD0\xBE\xD1\x80\xD0\xBD\xD1\x8B\xD0\xB9 \xD0\xB0\xD0\xB8\xD0\xBC\xD0\xB1\xD0\xBE\xD1\x82";
    constexpr const char* RU_ON_TRIG = "\xD0\x92\xD0\xBA\xD0\xBB\xD1\x8E\xD1\x87\xD0\xB5\xD0\xBD: \xD0\xA2\xD1\x80\xD0\xB8\xD0\xB3\xD0\xB3\xD0\xB5\xD1\x80\xD0\xB1\xD0\xBE\xD1\x82";
    constexpr const char* RU_OFF_TRIG = "\xD0\x92\xD1\x8B\xD0\xBA\xD0\xBB\xD1\x8E\xD1\x87\xD0\xB5\xD0\xBD: \xD0\xA2\xD1\x80\xD0\xB8\xD0\xB3\xD0\xB3\xD0\xB5\xD1\x80\xD0\xB1\xD0\xBE\xD1\x82";
    constexpr const char* RU_ON_ESP = "\xD0\x92\xD0\xBA\xD0\xBB\xD1\x8E\xD1\x87\xD0\xB5\xD0\xBD: ESP \xD0\xBE\xD0\xB2\xD0\xB5\xD1\x80\xD0\xBB\xD0\xB5\xD0\xB9";
    constexpr const char* RU_OFF_ESP = "\xD0\x92\xD1\x8B\xD0\xBA\xD0\xBB\xD1\x8E\xD1\x87\xD0\xB5\xD0\xBD: ESP \xD0\xBE\xD0\xB2\xD0\xB5\xD1\x80\xD0\xBB\xD0\xB5\xD0\xB9";
    constexpr const char* RU_ON_CHAMS = "\xD0\x92\xD0\xBA\xD0\xBB\xD1\x8E\xD1\x87\xD0\xB5\xD0\xBD\xD1\x8B: \xD0\x9C\xD0\xBE\xD0\xB4\xD0\xB5\xD0\xBB\xD1\x8C\xD0\xBD\xD1\x8B\xD0\xB5 \xD1\x87\xD0\xB0\xD0\xBC\xD1\x81\xD1\x8B";
    constexpr const char* RU_OFF_CHAMS = "\xD0\x92\xD1\x8B\xD0\xBA\xD0\xBB\xD1\x8E\xD1\x87\xD0\xB5\xD0\xBD\xD1\x8B: \xD0\x9C\xD0\xBE\xD0\xB4\xD0\xB5\xD0\xBB\xD1\x8C\xD0\xBD\xD1\x8B\xD0\xB5 \xD1\x87\xD0\xB0\xD0\xBC\xD1\x81\xD1\x8B";

    constexpr const char* RU_DIST_M = "\xD0\x94\xD0\x98\xD0\xA1\xD0\xA2\xD0\x90\xD0\x9D\xD0\xA6\xD0\x98\xD0\xAF (\xD0\x9C)";
    constexpr const char* RU_RAD_FOV = "\xD0\xA0\xD0\x90\xD0\x94\xD0\x98\xD0\xA3\xD0\xA1 (FOV)";
    constexpr const char* RU_SMOOTH = "\xD0\x9F\xD0\x9B\xD0\x90\xD0\x92\xD0\x9D\xD0\x9E\xD0\xA1\xD0\xA2\xD0\xAC (1=\xD0\xA0\xD0\x95\xD0\x97\xD0\x9A\xD0\x9E, 10=\xD0\x9C\xD0\x95\xD0\x94\xD0\x9B.)";
    constexpr const char* RU_BONES_SET = "\xD0\xA6\xD0\x95\xD0\x9B\xD0\x95\xD0\x92\xD0\x90\xD0\xAF \xD0\x9A\xD0\x9E\xD0\xA1\xD0\xA2\xD0\xAC";
    constexpr const char* RU_DRAW_RAD = "\xD0\xA0\xD0\x98\xD0\xA1\xD0\x9E\xD0\x92\xD0\x90\xD0\xA2\xD0\xAC FOV (<85)";
    constexpr const char* RU_AIM_KEY = "\xD0\x9A\xD0\x9B\xD0\x90\xD0\x92\xD0\x98\xD0\xA8\xD0\x90 \xD0\x90\xD0\x98\xD0\x9C\xD0\x90";

    constexpr const char* RU_BONE_HEAD = "\xD0\x93\xD0\x9E\xD0\x9B\xD0\x9E\xD0\x92\xD0\x90 (7)";
    constexpr const char* RU_BONE_NECK = "\xD0\xA8\xD0\x95\xD0\xAF (6)";
    constexpr const char* RU_BONE_CHEST = "\xD0\x93\xD0\xA0\xD0\xA3\xD0\x94\xD0\xAC (4)";
    constexpr const char* RU_KEY_ALWAYS = "\xD0\x92\xD0\xA1\xD0\x95\xD0\x93\xD0\x94\xD0\x90";

    constexpr const char* RU_TRIG_DELAY = "\xD0\x97\xD0\x90\xD0\x94\xD0\x95\xD0\xA0\xD0\x96\xD0\x9A\xD0\x90 (\xD0\x9C\xD0\xA1)";
    constexpr const char* RU_TRIG_CD = "\xD0\x9F\xD0\x90\xD0\xA3\xD0\x97\xD0\x90 \xD0\x92\xD0\xAB\xD0\xA1\xD0\xA2\xD0\xA0\xD0\x95\xD0\x9B\xD0\x90 (\xD0\x9C\xD0\xA1)";
    constexpr const char* RU_TRIG_HB = "\xD0\xA5\xD0\x98\xD0\xA2\xD0\x91\xD0\x9E\xD0\x9A\xD0\xA1";
    constexpr const char* RU_TRIG_KEY = "\xD0\x9A\xD0\x9B\xD0\x90\xD0\x92\xD0\x98\xD0\xA8\xD0\x90 \xD0\xA2\xD0\xA0\xD0\x98\xD0\x93\xD0\x93\xD0\x95\xD0\xA0\xD0\x90";
    constexpr const char* RU_HB_ALL = "\xD0\x92\xD0\xA1\xD0\x81 \xD0\xA2\xD0\x95\xD0\x9B\xD0\x9E + \xD0\x93\xD0\x9E\xD0\x9B\xD0\x9E\xD0\x92\xD0\x90";
    constexpr const char* RU_HB_HEAD = "\xD0\xA2\xD0\x9E\xD0\x9B\xD0\xAC\xD0\x9A\xD0\x9E \xD0\x93\xD0\x9E\xD0\x9B\xD0\x9E\xD0\x92\xD0\x90";

    constexpr const char* RU_CALIB_TITLE = "\xD0\x9A\xD0\x90\xD0\x9B\xD0\x98\xD0\x91\xD0\xA0\xD0\x9E\xD0\x92\xD0\x9A\xD0\x90 \xD0\xA3\xD0\x93\xD0\x9B\xD0\x9E\xD0\x92 \xD0\x9E\xD0\x91\xD0\x97\xD0\x9E\xD0\xA0\xD0\x90 \xD0\x92 \xD0\x9F\xD0\x90\xD0\x9C\xD0\xAF\xD0\xA2\xD0\x98";
    constexpr const char* RU_CALIB_DESC = "\xD0\x90\xD0\xB8\xD0\xBC\xD0\xB1\xD0\xBE\xD1\x82 \xD0\xBF\xD0\xB8\xD1\x88\xD0\xB5\xD1\x82 \xD1\x83\xD0\xB3\xD0\xBB\xD1\x8B \xD0\xBE\xD0\xB1\xD0\xB7\xD0\xBE\xD1\x80\xD0\xB0 \xD0\xBD\xD0\xB0\xD0\xBF\xD1\x80\xD1\x8F\xD0\xBC\xD1\x83\xD1\x8E \xD0\xB2 \xD0\xBF\xD0\xB0\xD0\xBC\xD1\x8F\xD1\x82\xD1\x8C (\xD1\x87\xD1\x83\xD0\xB2\xD1\x81\xD1\x82\xD0\xB2\xD0\xB8\xD1\x82\xD0\xB5\xD0\xBB\xD1\x8C\xD0\xBD\xD0\xBE\xD1\x81\xD1\x82\xD1\x8C \xD0\xBC\xD1\x8B\xD1\x88\xD0\xB8 \xD0\xBD\xD0\xB5 \xD0\xB2\xD0\xB0\xD0\xB6\xD0\xBD\xD0\xB0). \xD0\x97\xD0\xB0\xD0\xB9\xD0\xB4\xD0\xB8\xD1\x82\xD0\xB5 \xD0\xBD\xD0\xB0 \xD0\xBA\xD0\xB0\xD1\x80\xD1\x82\xD1\x83 \xD0\xB8 \xD0\xBD\xD0\xB5\xD0\xBC\xD0\xBD\xD0\xBE\xD0\xB3\xD0\xBE \xD0\xBF\xD0\xBE\xD1\x88\xD0\xB5\xD0\xB2\xD0\xB5\xD0\xBB\xD0\xB8\xD1\x82\xD0\xB5 \xD0\xBC\xD1\x8B\xD1\x88\xD0\xBA\xD0\xBE\xD0\xB9.";
    constexpr const char* RU_CALIB_BTN = "\xD0\x90\xD0\x92\xD0\xA2\xD0\x9E-\xD0\x9A\xD0\x90\xD0\x9B\xD0\x98\xD0\x91\xD0\xA0\xD0\x9E\xD0\x92\xD0\x9A\xD0\x90 \xD0\x9F\xD0\x90\xD0\x9C\xD0\xAF\xD0\xA2\xD0\x98";
    constexpr const char* RU_CALIB_WAIT = "\xD0\x9D\xD0\xB5\xD0\xBC\xD0\xBD\xD0\xBE\xD0\xB3\xD0\xBE \xD0\xBF\xD0\xBE\xD1\x88\xD0\xB5\xD0\xB2\xD0\xB5\xD0\xBB\xD0\xB8\xD1\x82\xD0\xB5 \xD0\xBC\xD1\x8B\xD1\x88\xD0\xBA\xD0\xBE\xD0\xB9 (>2.5 \xD0\xB3\xD1\x80\xD0\xB0\xD0\xB4) \xD0\xB4\xD0\xBB\xD1\x8F \xD0\xBF\xD0\xBE\xD0\xB8\xD1\x81\xD0\xBA\xD0\xB0 ViewAngles...";
    constexpr const char* RU_CALIB_TEST = "\xD0\x9F\xD1\x80\xD0\xBE\xD0\xB2\xD0\xB5\xD1\x80\xD0\xBA\xD0\xB0 \xD0\xBA\xD0\xB0\xD0\xBD\xD0\xB4\xD0\xB8\xD0\xB4\xD0\xB0\xD1\x82\xD0\xB0 %zu / %zu...";
    constexpr const char* RU_CALIB_OK = "\xD0\x9E\xD1\x82\xD0\xBA\xD0\xB0\xD0\xBB\xD0\xB8\xD0\xB1\xD1\x80\xD0\xBE\xD0\xB2\xD0\xB0\xD0\xBD\xD0\xBE \xD0\xB8 \xD0\xB7\xD0\xB0\xD1\x84\xD0\xB8\xD0\xBA\xD1\x81\xD0\xB8\xD1\x80\xD0\xBE\xD0\xB2\xD0\xB0\xD0\xBD\xD0\xBE: 0x%llX";
    constexpr const char* RU_CALIB_FAIL = "\xD0\x9D\xD0\xB5 \xD0\xBD\xD0\xB0\xD0\xB9\xD0\xB4\xD0\xB5\xD0\xBD\xD0\xBE. \xD0\x97\xD0\xB0\xD0\xB9\xD0\xB4\xD0\xB8\xD1\x82\xD0\xB5 \xD0\xBD\xD0\xB0 \xD0\xBA\xD0\xB0\xD1\x80\xD1\x82\xD1\x83 \xD0\xB8 \xD0\xBF\xD0\xBE\xD0\xB2\xD1\x82\xD0\xBE\xD1\x80\xD0\xB8\xD1\x82\xD0\xB5 \xD0\xBF\xD0\xBE\xD0\xBF\xD1\x8B\xD1\x82\xD0\xBA\xD1\x83.";
    constexpr const char* RU_CALIB_IDLE = "\xD0\xA1\xD1\x82\xD0\xB0\xD1\x82\xD1\x83\xD1\x81: \xD0\x9D\xD0\xB5 \xD0\xBE\xD1\x82\xD0\xBA\xD0\xB0\xD0\xBB\xD0\xB8\xD0\xB1\xD1\x80\xD0\xBE\xD0\xB2\xD0\xB0\xD0\xBD\xD0\xBE";

    constexpr const char* RU_ESP_BOX = "\xD0\xA3\xD0\x93\xD0\x9B\xD0\x9E\xD0\x92\xD0\xAB\xD0\x95 \xD0\xA0\xD0\x90\xD0\x9C\xD0\x9A\xD0\x98";
    constexpr const char* RU_ESP_SKEL = "\xD0\xA1\xD0\x9A\xD0\x95\xD0\x9B\xD0\x95\xD0\xA2";
    constexpr const char* RU_ESP_HDOT = "\xD0\xA2\xD0\x9E\xD0\xA7\xD0\x9A\xD0\x90 \xD0\x93\xD0\x9E\xD0\x9B\xD0\x9E\xD0\x92\xD0\xAB";
    constexpr const char* RU_ESP_SNAP = "\xD0\x9B\xD0\x98\xD0\x9D\xD0\x98\xD0\x98 \xD0\x9A \xD0\xA6\xD0\x95\xD0\x9B\xD0\x98";
    constexpr const char* RU_ESP_HP = "\xD0\x9F\xD0\x9E\xD0\x9B\xD0\x9E\xD0\xA1\xD0\x90 \xD0\x97\xD0\x94\xD0\x9E\xD0\xA0\xD0\x9E\xD0\x92\xD0\xAC\xD0\xAF";
    constexpr const char* RU_ESP_DIST = "\xD0\x94\xD0\x98\xD0\xA1\xD0\xA2\xD0\x90\xD0\x9D\xD0\xA6\xD0\x98\xD0\xAF \xD0\x98 HP";
    constexpr const char* RU_ESP_THICK = "\xD0\xA2\xD0\x9E\xD0\x9B\xD0\xA9\xD0\x98\xD0\x9D\xD0\x90 \xD0\xA1\xD0\x9A\xD0\x95\xD0\x9B\xD0\x95\xD0\xA2\xD0\x90";

    constexpr const char* RU_CHAMS_VIS = "\xD0\x92\xD0\x98\xD0\x94\xD0\x98\xD0\x9C\xD0\xAB\xD0\x95 \xD0\xA7\xD0\x90\xD0\x9C\xD0\xA1\xD0\xAB";
    constexpr const char* RU_CHAMS_XQZ = "\xD0\xA1\xD0\x9A\xD0\x92\xD0\x9E\xD0\x97\xD0\xAC \xD0\xA1\xD0\xA2\xD0\x95\xD0\x9D\xD0\xAB (XQZ)";
    constexpr const char* RU_CHAMS_TEAM = "\xD0\xA2\xD0\x9E\xD0\x9B\xD0\xAC\xD0\x9A\xD0\x9E \xD0\x92\xD0\xA0\xD0\x90\xD0\x93\xD0\x98";
    constexpr const char* RU_CHAMS_STYLE = "\xD0\xA1\xD0\xA2\xD0\x98\xD0\x9B\xD0\xAC \xD0\x9C\xD0\x90\xD0\xA2\xD0\x95\xD0\xA0\xD0\x98\xD0\x90\xD0\x9B\xD0\x90";
    constexpr const char* RU_STYLE_FLAT = "\xD0\x97\xD0\x90\xD0\x9B\xD0\x98\xD0\x92\xD0\x9A\xD0\x90";
    constexpr const char* RU_STYLE_TEX = "\xD0\x9E\xD0\x91\xD0\xAA\xD0\x95\xD0\x9C";
    constexpr const char* RU_STYLE_WIRE = "\xD0\x9A\xD0\x90\xD0\xA0\xD0\x9A\xD0\x90\xD0\xA1";
    constexpr const char* RU_CHAMS_NOTE = "\xD0\x94\xD0\xB2\xD0\xB8\xD0\xB6\xD0\xBA\xD0\xBE\xD0\xB2\xD1\x8B\xD0\xB5 3D \xD1\x87\xD0\xB0\xD0\xBC\xD1\x81\xD1\x8B (CMaterial2 + DrawArray)";

    constexpr const char* RU_DBG_BONES = "ID \xD0\x9A\xD0\x9E\xD0\xA1\xD0\xA2\xD0\x95\xD0\x99 (\xD0\x9E\xD0\xA2\xD0\x9B\xD0\x90\xD0\x94\xD0\x9A\xD0\x90)";
    constexpr const char* RU_MISC_LANG = "\xD0\xAF\xD0\x97\xD0\xAB\xD0\x9A \xD0\x9C\xD0\x95\xD0\x9D\xD0\xAE";
    constexpr const char* RU_LANG_RU = "\xD0\xA0\xD0\xA3\xD0\xA1\xD0\xA1\xD0\x9A\xD0\x98\xD0\x99";
    constexpr const char* RU_MISC_DIST = "\xD0\x9C\xD0\x90\xD0\x9A\xD0\xA1. \xD0\x94\xD0\x98\xD0\xA1\xD0\xA2. \xD0\x9F\xD0\xA0\xD0\x9E\xD0\xA0\xD0\x98\xD0\xA1\xD0\x9E\xD0\x92\xD0\x9A\xD0\x98 (\xD0\x9C)";
    constexpr const char* RU_MISC_KEY = "\xD0\x9A\xD0\x9B\xD0\x90\xD0\x92\xD0\x98\xD0\xA8\xD0\x90 \xD0\x9C\xD0\x95\xD0\x9D\xD0\xAE: INSERT";
    constexpr const char* RU_MISC_UNLOAD = "\xD0\x92\xD0\xAB\xD0\x93\xD0\xA0\xD0\xA3\xD0\x97\xD0\x98\xD0\xA2\xD0\xAC DLL";

    constexpr const char* RU_SILENT_AIM = "\xD0\xA1\xD0\x90\xD0\x99\xD0\x9B\xD0\x95\xD0\x9D\xD0\xA2-\xD0\x90\xD0\x98\xD0\x9C \x28\xD0\x92\xD0\xAB\xD0\xA1\xD0\xA2\xD0\xA0\xD0\x95\xD0\x9B\x29";
    constexpr const char* RU_SILENT_KEY = "\xD0\x9A\xD0\x9B\xD0\x90\xD0\x92\xD0\x98\xD0\xA8\xD0\x90 \xD0\xA1\xD0\x90\xD0\x99\xD0\x9B\xD0\x95\xD0\x9D\xD0\xA2\xD0\x90";
    constexpr const char* RU_CAM_FOV = "\xD0\xA4\xD0\x9E\xD0\x92 \xD0\x9A\xD0\x90\xD0\x9C\xD0\x95\xD0\xA0\xD0\xAB";
    constexpr const char* RU_CAM_FOV_ON = "\xD0\x98\xD0\x97\xD0\x9C\xD0\x95\xD0\x9D\xD0\xAF\xD0\xA2\xD0\xAC FOV";
    constexpr const char* RU_CAM_TP = "\xD0\xA2\xD0\xA0\xD0\x95\xD0\xA2\xD0\xAC\xD0\x95 \xD0\x9B\xD0\x98\xD0\xA6\xD0\x9E";
    constexpr const char* RU_CAM_TP_DIST = "\xD0\x94\xD0\x98\xD0\xA1\xD0\xA2\xD0\x90\xD0\x9D\xD0\xA6\xD0\x98\xD0\xAF \xD0\xA2\xD0\x9F";
    constexpr const char* RU_CAM_ASPECT_ON = "\xD0\x98\xD0\x97\xD0\x9C\xD0\x95\xD0\x9D\xD0\xAF\xD0\xA2\xD0\xAC ASPECT";
    constexpr const char* RU_CFG_SAVE = "\xD0\xA1\xD0\x9E\xD0\xA5\xD0\xA0\xD0\x90\xD0\x9D\xD0\x98\xD0\xA2\xD0\xAC \xD0\x9A\xD0\x9E\xD0\x9D\xD0\xA4\xD0\x98\xD0\x93";
    constexpr const char* RU_CFG_LOAD = "\xD0\x97\xD0\x90\xD0\x93\xD0\xA0\xD0\xA3\xD0\x97\xD0\x98\xD0\xA2\xD0\xAC \xD0\x9A\xD0\x9E\xD0\x9D\xD0\xA4\xD0\x98\xD0\x93";
    constexpr const char* RU_CAMERA_TITLE = "\xD0\x9A\xD0\x90\xD0\x9C\xD0\x95\xD0\xA0\xD0\x90";
    constexpr const char* RU_GLOW = "GLOW (3D \xD0\xA1\xD0\x92\xD0\x95\xD0\xA7\xD0\x95\xD0\x9D\xD0\x98\xD0\x95)";
    constexpr const char* RU_GLOW_TEAM = "GLOW \xD0\xA1\xD0\x9E\xD0\xAE\xD0\x97\xD0\x9D\xD0\x98\xD0\x9A\xD0\x98";

    constexpr const char* RU_SOON_TITLE = "\xD0\xA0\xD0\x90\xD0\x97\xD0\x94\xD0\x95\xD0\x9B \xD0\x92 \xD0\xA0\xD0\x90\xD0\x97\xD0\xA0\xD0\x90\xD0\x91\xD0\x9E\xD0\xA2\xD0\x9A\xD0\x95";
    constexpr const char* RU_SOON_DESC = "\xD0\x98\xD1\x81\xD0\xBF\xD0\xBE\xD0\xBB\xD1\x8C\xD0\xB7\xD1\x83\xD0\xB9\xD1\x82\xD0\xB5 \xD0\xA1\xD1\x82\xD1\x80\xD0\xB5\xD0\xBB\xD1\x8C\xD0\xB1\xD1\x83, \xD0\x92\xD0\xB8\xD0\xB7\xD1\x83\xD0\xB0\xD0\xBB\xD1\x8B, \xD0\xA0\xD0\xB0\xD0\xB7\xD0\xBD\xD0\xBE\xD0\xB5 \xD0\xB8 \xD0\x94\xD0\xB8\xD0\xB0\xD0\xB3\xD0\xBD\xD0\xBE\xD1\x81\xD1\x82\xD0\xB8\xD0\xBA\xD1\x83 \xD0\xBD\xD0\xB0 \xD0\xBB\xD0\xB5\xD0\xB2\xD0\xBE\xD0\xB9 \xD0\xBF\xD0\xB0\xD0\xBD\xD0\xB5\xD0\xBB\xD0\xB8.";

    constexpr const char* RU_DIAG_FPS = "FPS: %.0f (\xD0\xBA\xD0\xB0\xD0\xB4\xD1\x80 = %.1f \xD0\xBC\xD1\x81)";
    constexpr const char* RU_DIAG_PL = "\xD0\x98\xD0\xB3\xD1\x80\xD0\xBE\xD0\xBA\xD0\xBE\xD0\xB2 \xD0\xB2 \xD0\xBA\xD1\x8D\xD1\x88\xD0\xB5: %d | \xD0\x9A\xD0\xBE\xD1\x81\xD1\x82\xD0\xB8 OK: %d";
    constexpr const char* RU_DIAG_SLOTS = "\xD0\xA1\xD0\xBB\xD0\xBE\xD1\x82\xD0\xBE\xD0\xB2 \xD0\xBF\xD1\x80\xD0\xBE\xD1\x81\xD0\xBA\xD0\xB0\xD0\xBD\xD0\xB8\xD1\x80\xD0\xBE\xD0\xB2\xD0\xB0\xD0\xBD\xD0\xBE: %d";
    constexpr const char* RU_DIAG_CHAMS = "\xD0\xA1\xD1\x82\xD0\xB0\xD1\x82\xD1\x83\xD1\x81 \xD1\x87\xD0\xB0\xD0\xBC\xD1\x81\xD0\xBE\xD0\xB2: %s";

    inline const char* TR(const char* en, const char* ru) {
        return g_Cfg.langRu ? ru : en;
    }
}

void InitMenuFonts() {
    ImGuiIO& io = ImGui::GetIO();
    io.Fonts->Clear();

    const char* candidates[] = {
        "C:\\Windows\\Fonts\\segoeui.ttf",
        "C:\\Windows\\Fonts\\arial.ttf",
        "C:\\Windows\\Fonts\\tahoma.ttf"
    };

    ImFont* loaded = nullptr;
    for (const char* path : candidates) {
        if (GetFileAttributesA(path) != INVALID_FILE_ATTRIBUTES) {
            ImFontConfig cfg{};
            cfg.OversampleH = 3;
            cfg.OversampleV = 2;
            cfg.PixelSnapH = false;
            loaded = io.Fonts->AddFontFromFileTTF(path, 15.5f, &cfg, io.Fonts->GetGlyphRangesCyrillic());
            if (loaded) break;
        }
    }

    if (!loaded) {
        io.Fonts->AddFontDefault();
    }
    else {
        io.FontDefault = loaded;
    }
}

namespace UI {
    static constexpr ImU32 ColBg = IM_COL32(6, 7, 10, 248);
    static constexpr ImU32 ColSidebar = IM_COL32(4, 5, 8, 255);
    static constexpr ImU32 ColCard = IM_COL32(12, 14, 19, 255);
    static constexpr ImU32 ColCardBorder = IM_COL32(28, 32, 44, 255);
    static constexpr ImU32 ColBlue = IM_COL32(16, 68, 224, 255);
    static constexpr ImU32 ColBlueDark = IM_COL32(12, 34, 96, 255);
    static constexpr ImU32 ColText = IM_COL32(242, 244, 250, 255);
    static constexpr ImU32 ColMuted = IM_COL32(140, 146, 165, 255);

    static void DrawChamferFrame(ImDrawList* dl, ImVec2 p0, ImVec2 p1, float cut, ImU32 fill, ImU32 border) {
        ImVec2 pts[8] = {
            { p0.x + cut, p0.y },
            { p1.x - cut, p0.y },
            { p1.x,       p0.y + cut },
            { p1.x,       p1.y - cut },
            { p1.x - cut, p1.y },
            { p0.x + cut, p1.y },
            { p0.x,       p1.y - cut },
            { p0.x,       p0.y + cut }
        };
        dl->AddConvexPolyFilled(pts, 8, fill);
        dl->AddPolyline(pts, 8, border, ImDrawFlags_Closed, 1.0f);
    }

    static void DrawChamferLeft(ImDrawList* dl, ImVec2 p0, ImVec2 p1, float cut, ImU32 fill) {
        ImVec2 pts[6] = {
            { p0.x + cut, p0.y },
            { p1.x,       p0.y },
            { p1.x,       p1.y },
            { p0.x + cut, p1.y },
            { p0.x,       p1.y - cut },
            { p0.x,       p0.y + cut }
        };
        dl->AddConvexPolyFilled(pts, 6, fill);
    }

    static void DrawToggleSwitch(ImDrawList* dl, ImVec2 pos, bool on) {
        const float w = 36.0f, h = 18.0f;
        ImU32 trackCol = on ? IM_COL32(248, 250, 255, 255) : IM_COL32(26, 29, 40, 255);
        ImU32 knobCol = on ? ColBlue : IM_COL32(130, 136, 154, 255);
        dl->AddRectFilled(pos, ImVec2(pos.x + w, pos.y + h), trackCol, 1.0f);
        float pad = 3.0f;
        float kw = 12.0f;
        float kx = on ? (pos.x + w - pad - kw) : (pos.x + pad);
        dl->AddRectFilled(ImVec2(kx, pos.y + pad), ImVec2(kx + kw, pos.y + h - pad), knobCol, 1.0f);
    }

    static void DrawCornerFrame(ImDrawList* dl, ImVec2 c, float r, float len, ImU32 col) {
        dl->AddLine(ImVec2(c.x - r, c.y - r), ImVec2(c.x - r + len, c.y - r), col, 1.4f);
        dl->AddLine(ImVec2(c.x - r, c.y - r), ImVec2(c.x - r, c.y - r + len), col, 1.4f);
        dl->AddLine(ImVec2(c.x + r, c.y - r), ImVec2(c.x + r - len, c.y - r), col, 1.4f);
        dl->AddLine(ImVec2(c.x + r, c.y - r), ImVec2(c.x + r, c.y - r + len), col, 1.4f);
        dl->AddLine(ImVec2(c.x - r, c.y + r), ImVec2(c.x - r + len, c.y + r), col, 1.4f);
        dl->AddLine(ImVec2(c.x - r, c.y + r), ImVec2(c.x - r, c.y + r - len), col, 1.4f);
        dl->AddLine(ImVec2(c.x + r, c.y + r), ImVec2(c.x + r - len, c.y + r), col, 1.4f);
        dl->AddLine(ImVec2(c.x + r, c.y + r), ImVec2(c.x + r, c.y + r - len), col, 1.4f);
    }

    static void DrawSidebarIcon(ImDrawList* dl, int idx, ImVec2 c, ImU32 col) {
        switch (idx) {
        case 0: // Shooting
            dl->AddCircle(c, 7.2f, col, 20, 1.5f);
            dl->AddCircleFilled(c, 2.0f, col);
            dl->AddLine(ImVec2(c.x - 10.0f, c.y), ImVec2(c.x - 4.2f, c.y), col, 1.5f);
            dl->AddLine(ImVec2(c.x + 4.2f, c.y), ImVec2(c.x + 10.0f, c.y), col, 1.5f);
            dl->AddLine(ImVec2(c.x, c.y - 10.0f), ImVec2(c.x, c.y - 4.2f), col, 1.5f);
            dl->AddLine(ImVec2(c.x, c.y + 4.2f), ImVec2(c.x, c.y + 10.0f), col, 1.5f);
            break;
        case 1: // Visuals
            dl->AddBezierQuadratic(ImVec2(c.x - 9.5f, c.y), ImVec2(c.x, c.y - 8.5f), ImVec2(c.x + 9.5f, c.y), col, 1.5f);
            dl->AddBezierQuadratic(ImVec2(c.x - 9.5f, c.y), ImVec2(c.x, c.y + 8.5f), ImVec2(c.x + 9.5f, c.y), col, 1.5f);
            dl->AddCircleFilled(c, 3.0f, col);
            break;
        case 2: // Player
            DrawCornerFrame(dl, c, 9.0f, 3.8f, col);
            dl->AddCircleFilled(ImVec2(c.x, c.y - 2.6f), 2.3f, col);
            dl->AddRectFilled(ImVec2(c.x - 3.0f, c.y + 0.8f), ImVec2(c.x + 3.0f, c.y + 5.6f), col, 1.0f);
            break;
        case 3: // World
            DrawCornerFrame(dl, c, 9.0f, 3.8f, col);
            dl->AddCircle(c, 4.5f, col, 16, 1.4f);
            dl->AddLine(ImVec2(c.x - 4.5f, c.y), ImVec2(c.x + 4.5f, c.y), col, 1.2f);
            break;
        case 4: // Effects
            DrawCornerFrame(dl, c, 9.0f, 3.8f, col);
            dl->AddTriangleFilled(ImVec2(c.x - 5.5f, c.y + 4.5f), ImVec2(c.x - 0.5f, c.y - 3.5f), ImVec2(c.x + 3.5f, c.y + 4.5f), col);
            dl->AddTriangleFilled(ImVec2(c.x + 0.5f, c.y + 4.5f), ImVec2(c.x + 3.5f, c.y - 1.0f), ImVec2(c.x + 6.5f, c.y + 4.5f), col);
            break;
        case 5: // Weapon
            dl->AddLine(ImVec2(c.x - 8.5f, c.y - 1.5f), ImVec2(c.x + 8.5f, c.y - 1.5f), col, 2.2f);
            dl->AddLine(ImVec2(c.x - 4.0f, c.y - 1.5f), ImVec2(c.x - 6.0f, c.y + 5.5f), col, 2.2f);
            dl->AddLine(ImVec2(c.x + 1.0f, c.y - 1.5f), ImVec2(c.x + 1.0f, c.y + 2.5f), col, 1.5f);
            break;
        case 6: // Misc
            for (int row = -1; row <= 1; ++row) {
                float y = c.y + row * 5.0f;
                dl->AddRectFilled(ImVec2(c.x - 8.0f, y - 1.0f), ImVec2(c.x - 5.5f, y + 1.0f), col);
                dl->AddLine(ImVec2(c.x - 3.0f, y), ImVec2(c.x + 8.0f, y), col, 1.6f);
            }
            break;
        case 7: // Diagnostics
            dl->AddCircle(c, 5.2f, col, 16, 1.6f);
            dl->AddCircleFilled(c, 1.8f, col);
            for (int k = 0; k < 8; ++k) {
                float a = k * (PI * 0.25f);
                dl->AddLine(
                    ImVec2(c.x + cosf(a) * 6.0f, c.y + sinf(a) * 6.0f),
                    ImVec2(c.x + cosf(a) * 8.6f, c.y + sinf(a) * 8.6f),
                    col, 1.8f
                );
            }
            break;
        default: break;
        }
    }

    static bool HeroBanner(const char* id, const char* title, bool* enabled, const char* badgeText, bool* badgeClicked) {
        ImGui::PushID(id);
        ImVec2 pos = ImGui::GetCursorScreenPos();
        float w = ImGui::GetContentRegionAvail().x;
        const float h = 44.0f;

        ImDrawList* dl = ImGui::GetWindowDrawList();
        ImU32 bg = *enabled ? ColBlue : ColBlueDark;
        dl->AddRectFilled(pos, ImVec2(pos.x + w, pos.y + h), bg, 1.0f);
        dl->AddRect(pos, ImVec2(pos.x + w, pos.y + h), IM_COL32(45, 105, 255, 145), 1.0f);

        dl->PushClipRect(pos, ImVec2(pos.x + w, pos.y + h), true);
        ImU32 meshCol = IM_COL32(255, 255, 255, *enabled ? 24 : 14);
        ImVec2 pts[6] = {
            { pos.x + w * 0.08f, pos.y + 8.0f },{ pos.x + w * 0.28f, pos.y + 36.0f },
            { pos.x + w * 0.45f, pos.y + 10.0f },{ pos.x + w * 0.64f, pos.y + 34.0f },
            { pos.x + w * 0.78f, pos.y + 12.0f },{ pos.x + w * 0.92f, pos.y + 32.0f }
        };
        for (int i = 0; i < 5; ++i) {
            dl->AddLine(pts[i], pts[i + 1], meshCol, 1.0f);
            dl->AddCircleFilled(pts[i], 2.0f, meshCol);
        }
        dl->PopClipRect();

        dl->AddText(ImVec2(pos.x + 14.0f, pos.y + (h - ImGui::GetTextLineHeight()) * 0.5f), ColText, title);

        float switchX = pos.x + w - 50.0f;
        float switchY = pos.y + (h - 18.0f) * 0.5f;
        DrawToggleSwitch(dl, ImVec2(switchX, switchY), *enabled);

        bool badgeHit = false;
        if (badgeText && badgeText[0]) {
            ImVec2 bsz = ImGui::CalcTextSize(badgeText);
            float bw = (std::max)(38.0f, bsz.x + 14.0f);
            float bh = 20.0f;
            float bx = switchX - bw - 10.0f;
            float by = pos.y + (h - bh) * 0.5f;
            dl->AddRectFilled(ImVec2(bx, by), ImVec2(bx + bw, by + bh), IM_COL32(8, 18, 56, 200), 1.0f);
            dl->AddRect(ImVec2(bx, by), ImVec2(bx + bw, by + bh), IM_COL32(90, 140, 255, 130), 1.0f);
            dl->AddText(ImVec2(bx + (bw - bsz.x) * 0.5f, by + (bh - bsz.y) * 0.5f), ColText, badgeText);

            ImGui::SetCursorScreenPos(ImVec2(bx, by));
            if (ImGui::InvisibleButton("##badge", ImVec2(bw, bh))) {
                badgeHit = true;
            }
        }

        ImGui::SetCursorScreenPos(pos);
        ImGui::InvisibleButton("##hero", ImVec2(w, h));
        bool toggled = false;
        if (ImGui::IsItemClicked() && !badgeHit) {
            *enabled = !(*enabled);
            toggled = true;
        }
        if (badgeClicked) *badgeClicked = badgeHit;

        ImGui::SetCursorScreenPos(ImVec2(pos.x, pos.y + h + 8.0f));
        ImGui::Dummy(ImVec2(0.0f, 0.0f));
        ImGui::PopID();
        return toggled;
    }

    static bool SliderCard(const char* id, const char* label, float* v, float vmin, float vmax,
        float step, const char* fmt, float cardWidth) {
        ImGui::PushID(id);
        ImVec2 pos = ImGui::GetCursorScreenPos();
        const float h = 64.0f;
        ImDrawList* dl = ImGui::GetWindowDrawList();

        dl->AddRectFilled(pos, ImVec2(pos.x + cardWidth, pos.y + h), ColCard, 1.0f);
        dl->AddRect(pos, ImVec2(pos.x + cardWidth, pos.y + h), ColCardBorder, 1.0f);

        dl->AddText(ImVec2(pos.x + 12.0f, pos.y + 10.0f), ColMuted, label);

        char valBuf[32];
        std::snprintf(valBuf, sizeof(valBuf), fmt, *v);
        ImVec2 vsz = ImGui::CalcTextSize(valBuf);
        dl->AddText(ImVec2(pos.x + cardWidth - 12.0f - vsz.x, pos.y + 10.0f), ColText, valBuf);

        float btnSz = 16.0f;
        float rowY = pos.y + 37.0f;
        float minusX = pos.x + 12.0f;
        float plusX = pos.x + cardWidth - 12.0f - btnSz;
        float barX0 = minusX + btnSz + 8.0f;
        float barX1 = plusX - 8.0f;
        float barW = (std::max)(20.0f, barX1 - barX0);

        dl->AddRectFilled(ImVec2(minusX, rowY), ImVec2(minusX + btnSz, rowY + btnSz), IM_COL32(26, 29, 40, 255), 1.0f);
        dl->AddLine(ImVec2(minusX + 4.0f, rowY + btnSz * 0.5f), ImVec2(minusX + btnSz - 4.0f, rowY + btnSz * 0.5f), ColText, 1.5f);

        dl->AddRectFilled(ImVec2(plusX, rowY), ImVec2(plusX + btnSz, rowY + btnSz), IM_COL32(26, 29, 40, 255), 1.0f);
        dl->AddLine(ImVec2(plusX + 4.0f, rowY + btnSz * 0.5f), ImVec2(plusX + btnSz - 4.0f, rowY + btnSz * 0.5f), ColText, 1.5f);
        dl->AddLine(ImVec2(plusX + btnSz * 0.5f, rowY + 4.0f), ImVec2(plusX + btnSz * 0.5f, rowY + btnSz - 4.0f), ColText, 1.5f);

        float t = ClampFloat((*v - vmin) / (vmax - vmin), 0.0f, 1.0f);
        float trackY = rowY + btnSz * 0.5f - 1.5f;
        dl->AddRectFilled(ImVec2(barX0, trackY), ImVec2(barX1, trackY + 3.0f), IM_COL32(34, 38, 52, 255), 1.0f);
        float fillX = barX0 + barW * t;
        dl->AddRectFilled(ImVec2(barX0, trackY), ImVec2(fillX, trackY + 3.0f), ColText, 1.0f);
        dl->AddRectFilled(ImVec2(fillX - 4.0f, rowY + 3.0f), ImVec2(fillX + 4.0f, rowY + btnSz - 3.0f), ColText, 1.0f);

        bool changed = false;
        ImGui::SetCursorScreenPos(ImVec2(minusX, rowY));
        if (ImGui::InvisibleButton("##minus", ImVec2(btnSz, btnSz))) {
            *v = ClampFloat(*v - step, vmin, vmax);
            changed = true;
        }
        ImGui::SetCursorScreenPos(ImVec2(plusX, rowY));
        if (ImGui::InvisibleButton("##plus", ImVec2(btnSz, btnSz))) {
            *v = ClampFloat(*v + step, vmin, vmax);
            changed = true;
        }
        ImGui::SetCursorScreenPos(ImVec2(barX0, rowY));
        ImGui::InvisibleButton("##track", ImVec2(barW, btnSz));
        if (ImGui::IsItemActive()) {
            float nt = ClampFloat((ImGui::GetIO().MousePos.x - barX0) / barW, 0.0f, 1.0f);
            *v = vmin + nt * (vmax - vmin);
            changed = true;
        }

        ImGui::SetCursorScreenPos(ImVec2(pos.x, pos.y + h + 8.0f));
        ImGui::Dummy(ImVec2(0.0f, 0.0f));
        ImGui::PopID();
        return changed;
    }

    static bool ToggleCard(const char* id, const char* label, bool* v, float cardWidth, float* color4 = nullptr) {
        ImGui::PushID(id);
        ImVec2 pos = ImGui::GetCursorScreenPos();
        const float h = 42.0f;
        ImDrawList* dl = ImGui::GetWindowDrawList();

        dl->AddRectFilled(pos, ImVec2(pos.x + cardWidth, pos.y + h), *v ? ColBlue : ColCard, 1.0f);
        dl->AddRect(pos, ImVec2(pos.x + cardWidth, pos.y + h), *v ? IM_COL32(55, 115, 255, 150) : ColCardBorder, 1.0f);

        dl->AddText(ImVec2(pos.x + 12.0f, pos.y + (h - ImGui::GetTextLineHeight()) * 0.5f),
            *v ? ColText : ColMuted, label);

        float switchX = pos.x + cardWidth - 48.0f;
        float switchY = pos.y + (h - 18.0f) * 0.5f;
        DrawToggleSwitch(dl, ImVec2(switchX, switchY), *v);

        bool swatchHit = false;
        if (color4) {
            float sw = 18.0f;
            float sx = switchX - sw - 8.0f;
            float sy = pos.y + (h - sw) * 0.5f;
            ImU32 sc = IM_COL32(
                static_cast<int>(ClampFloat(color4[0], 0.0f, 1.0f) * 255.0f),
                static_cast<int>(ClampFloat(color4[1], 0.0f, 1.0f) * 255.0f),
                static_cast<int>(ClampFloat(color4[2], 0.0f, 1.0f) * 255.0f),
                255
            );
            dl->AddRectFilled(ImVec2(sx, sy), ImVec2(sx + sw, sy + sw), sc, 1.0f);
            dl->AddRect(ImVec2(sx, sy), ImVec2(sx + sw, sy + sw), ColText, 1.0f);

            ImGui::SetCursorScreenPos(ImVec2(sx, sy));
            if (ImGui::InvisibleButton("##swatch", ImVec2(sw, sw))) {
                swatchHit = true;
                ImGui::OpenPopup("##colpop");
            }
        }

        if (ImGui::BeginPopup("##colpop")) {
            if (color4) {
                ImGui::ColorPicker4("##picker", color4, ImGuiColorEditFlags_NoSidePreview | ImGuiColorEditFlags_AlphaBar);
            }
            ImGui::EndPopup();
        }

        ImGui::SetCursorScreenPos(pos);
        ImGui::InvisibleButton("##card", ImVec2(cardWidth, h));
        bool changed = false;
        if (ImGui::IsItemClicked() && !swatchHit) {
            *v = !(*v);
            changed = true;
        }

        ImGui::SetCursorScreenPos(ImVec2(pos.x, pos.y + h + 8.0f));
        ImGui::Dummy(ImVec2(0.0f, 0.0f));
        ImGui::PopID();
        return changed;
    }

    static bool CycleCard(const char* id, const char* label, const char* valText, int* index, int count, float cardWidth) {
        ImGui::PushID(id);
        ImVec2 pos = ImGui::GetCursorScreenPos();
        const float h = 42.0f;
        ImDrawList* dl = ImGui::GetWindowDrawList();

        dl->AddRectFilled(pos, ImVec2(pos.x + cardWidth, pos.y + h), ColCard, 1.0f);
        dl->AddRect(pos, ImVec2(pos.x + cardWidth, pos.y + h), ColCardBorder, 1.0f);

        dl->AddText(ImVec2(pos.x + 12.0f, pos.y + (h - ImGui::GetTextLineHeight()) * 0.5f), ColMuted, label);

        float gearSz = 20.0f;
        float gx = pos.x + cardWidth - 12.0f - gearSz;
        float gy = pos.y + (h - gearSz) * 0.5f;
        dl->AddRectFilled(ImVec2(gx, gy), ImVec2(gx + gearSz, gy + gearSz), IM_COL32(28, 32, 44, 255), 1.0f);
        dl->AddCircle(ImVec2(gx + gearSz * 0.5f, gy + gearSz * 0.5f), 4.0f, ColText, 12, 1.4f);

        ImVec2 vsz = ImGui::CalcTextSize(valText);
        dl->AddText(ImVec2(gx - 8.0f - vsz.x, pos.y + (h - vsz.y) * 0.5f), ColText, valText);

        ImGui::SetCursorScreenPos(pos);
        bool clicked = ImGui::InvisibleButton("##cycle", ImVec2(cardWidth, h));
        if (clicked && count > 0) {
            *index = (*index + 1) % count;
        }

        ImGui::SetCursorScreenPos(ImVec2(pos.x, pos.y + h + 8.0f));
        ImGui::Dummy(ImVec2(0.0f, 0.0f));
        ImGui::PopID();
        return clicked;
    }
}

void RenderMenu(const ViewMatrix& vm, uintptr_t localPawn, uintptr_t localVTable, int localHp) {
    if (!g_MenuOpen) return;

    ImGui::SetNextWindowSize(ImVec2(720.0f, 520.0f), ImGuiCond_FirstUseEver);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);

    if (!ImGui::Begin("##GoywareMenu", &g_MenuOpen,
        ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
        ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoScrollbar |
        ImGuiWindowFlags_NoBackground)) {
        ImGui::End();
        ImGui::PopStyleVar(3);
        return;
    }

    ImVec2 winPos = ImGui::GetWindowPos();
    ImVec2 winSize = ImGui::GetWindowSize();
    ImVec2 winEnd(winPos.x + winSize.x, winPos.y + winSize.y);
    ImDrawList* dl = ImGui::GetWindowDrawList();

    const float cut = 14.0f;
    const float sideW = 68.0f;

    UI::DrawChamferFrame(dl, winPos, winEnd, cut, UI::ColBg, UI::ColCardBorder);
    UI::DrawChamferLeft(dl, winPos, ImVec2(winPos.x + sideW, winEnd.y), cut, UI::ColSidebar);
    dl->AddLine(ImVec2(winPos.x + sideW, winPos.y), ImVec2(winPos.x + sideW, winEnd.y), UI::ColCardBorder, 1.0f);

    ImVec2 logoC(winPos.x + sideW * 0.5f, winPos.y + 30.0f);
    dl->AddTriangleFilled(ImVec2(logoC.x - 12.0f, logoC.y - 7.0f), ImVec2(logoC.x - 2.5f, logoC.y + 7.0f), ImVec2(logoC.x - 1.5f, logoC.y - 1.5f), UI::ColText);
    dl->AddTriangleFilled(ImVec2(logoC.x + 12.0f, logoC.y - 7.0f), ImVec2(logoC.x + 2.5f, logoC.y + 7.0f), ImVec2(logoC.x + 1.5f, logoC.y - 1.5f), UI::ColText);
    dl->AddCircleFilled(ImVec2(logoC.x, logoC.y - 4.0f), 2.3f, UI::ColBlue);

    for (int t = 0; t < 8; ++t) {
        float bs = 38.0f;
        float bx = winPos.x + (sideW - bs) * 0.5f;
        float by = (t < 7) ? (winPos.y + 68.0f + t * 48.0f) : (winEnd.y - 54.0f);

        bool active = (s_ActiveTab == t);
        if (active) {
            dl->AddRectFilled(ImVec2(bx, by), ImVec2(bx + bs, by + bs), UI::ColBlue, 0.0f);
        }
        UI::DrawSidebarIcon(dl, t, ImVec2(bx + bs * 0.5f, by + bs * 0.5f), active ? UI::ColText : UI::ColMuted);

        ImGui::SetCursorScreenPos(ImVec2(bx, by));
        ImGui::PushID(100 + t);
        if (ImGui::InvisibleButton("##side", ImVec2(bs, bs))) {
            s_ActiveTab = t;
            s_ActiveSubTab = 0;
        }
        ImGui::PopID();
    }

    float contentX = winPos.x + sideW + 20.0f;
    float contentW = winSize.x - sideW - 40.0f;

    const char* tabTitlesEn[] = { "Shooting", "Visuals", "Player", "World", "Effects", "Weapon", "Misc", "Diagnostics" };
    const char* tabTitlesRu[] = { RU_TAB_SHOOTING, RU_TAB_VISUALS, RU_TAB_PLAYER, RU_TAB_WORLD, RU_TAB_EFFECTS, RU_TAB_WEAPON, RU_TAB_MISC, RU_TAB_DIAG };
    const char* curTitle = g_Cfg.langRu ? tabTitlesRu[s_ActiveTab] : tabTitlesEn[s_ActiveTab];

    float headerY = winPos.y + 18.0f;
    ImVec2 tsz = ImGui::CalcTextSize(curTitle);
    dl->AddText(ImVec2(contentX + (contentW - tsz.x) * 0.5f, headerY), UI::ColText, curTitle);

    ImVec2 closePos(contentX + contentW - 18.0f, headerY - 2.0f);
    dl->AddText(ImVec2(closePos.x + 5.0f, closePos.y + 2.0f), UI::ColMuted, "X");
    ImGui::SetCursorScreenPos(closePos);
    if (ImGui::InvisibleButton("##closebtn", ImVec2(18.0f, 18.0f))) {
        g_MenuOpen = false;
    }

    float subY = winPos.y + 52.0f;
    auto drawSubTabs = [&](const char** names, int count) {
        float sx = contentX;
        for (int i = 0; i < count; ++i) {
            ImVec2 sz = ImGui::CalcTextSize(names[i]);
            float bw = sz.x + 22.0f;
            float bh = 28.0f;
            bool act = (s_ActiveSubTab == i);
            if (act) {
                dl->AddRect(ImVec2(sx, subY), ImVec2(sx + bw, subY + bh), UI::ColCardBorder, 0.0f);
                dl->AddLine(ImVec2(sx, subY + bh), ImVec2(sx + bw, subY + bh), UI::ColText, 1.5f);
            }
            dl->AddText(ImVec2(sx + 11.0f, subY + (bh - sz.y) * 0.5f), act ? UI::ColText : UI::ColMuted, names[i]);

            ImGui::SetCursorScreenPos(ImVec2(sx, subY));
            ImGui::PushID(200 + i);
            if (ImGui::InvisibleButton("##sub", ImVec2(bw, bh))) {
                s_ActiveSubTab = i;
            }
            ImGui::PopID();
            sx += bw + 6.0f;
        }
        };

    if (s_ActiveTab == 0) {
        const char* subs[] = {
            TR("VECTOR AIMBOT", RU_SUB_VEC),
            TR("TRIGGERBOT", RU_SUB_TRIG),
            TR("CALIBRATION", RU_SUB_CALIB)
        };
        drawSubTabs(subs, 3);
    }
    else if (s_ActiveTab == 1) {
        const char* subs[] = {
            TR("ESP OVERLAY", RU_SUB_ESP),
            TR("CHAMS", RU_SUB_CHAMS),
            TR("DEBUG", RU_SUB_DEBUG)
        };
        drawSubTabs(subs, 3);
    }
    else if (s_ActiveTab == 6) {
        const char* subs[] = { TR("GENERAL", RU_SUB_GENERAL) };
        drawSubTabs(subs, 1);
    }
    else if (s_ActiveTab == 7) {
        const char* subs[] = { TR("SYSTEM INFO", RU_SUB_SYSINFO) };
        drawSubTabs(subs, 1);
    }
    else {
        const char* subs[] = { TR("GENERAL", RU_SUB_GENERAL) };
        drawSubTabs(subs, 1);
    }

    float bodyY = subY + 40.0f;
    ImGui::SetCursorScreenPos(ImVec2(contentX, bodyY));
    ImGui::BeginChild("##BodyScroll", ImVec2(contentW, winEnd.y - bodyY - 16.0f), false);

    float availW = ImGui::GetContentRegionAvail().x;
    float colGap = 12.0f;
    float colW = (availW - colGap) * 0.5f;

    auto setCol = [&](int colIdx, float yPos) {
        ImGui::SetCursorScreenPos(ImVec2(contentX + (colIdx ? (colW + colGap) : 0.0f), yPos));
        };

    const char* keyBadges[] = { "RMB", "LMB", "SHIFT", "ALT", "X1", "X2", TR("ALWAYS", RU_KEY_ALWAYS) };
    const char* boneLabels[] = { TR("HEAD (7)", RU_BONE_HEAD), TR("NECK (6)", RU_BONE_NECK), TR("CHEST (4)", RU_BONE_CHEST) };
    const char* trigHitLabels[] = { TR("ALL (BODY+HEAD)", RU_HB_ALL), TR("HEAD ONLY", RU_HB_HEAD) };
    const char* chamsStyles[] = { TR("FLAT", RU_STYLE_FLAT), TR("TEXTURED", RU_STYLE_TEX), TR("WIREFRAME", RU_STYLE_WIRE) };

    if (s_ActiveTab == 0) {
        if (s_ActiveSubTab == 0) {
            bool keyClicked = false;
            UI::HeroBanner("aim_hero",
                g_Cfg.aimEnabled ? TR("Enable: Vector aimbot", RU_ON_AIM) : TR("Disable: Vector aimbot", RU_OFF_AIM),
                &g_Cfg.aimEnabled, keyBadges[g_Cfg.aimKey], &keyClicked);
            if (keyClicked) {
                g_Cfg.aimKey = (g_Cfg.aimKey + 1) % IM_ARRAYSIZE(keyBadges);
            }

            float rowY = ImGui::GetCursorScreenPos().y;
            setCol(0, rowY);
            UI::SliderCard("dist", TR("DISTANCE (M)", RU_DIST_M), &g_Cfg.maxDistanceM, 10.0f, 150.0f, 5.0f, "%.0f", colW);
            setCol(1, rowY);
            UI::SliderCard("fov", TR("RADIUS (FOV)", RU_RAD_FOV), &g_Cfg.aimFov, 1.0f, 360.0f, 5.0f, "%.0f", colW);

            rowY += 72.0f;
            setCol(0, rowY);
            UI::SliderCard("smooth", TR("SMOOTH (1=LOCK, 10=SLOW)", RU_SMOOTH), &g_Cfg.aimSmooth, 1.0f, 10.0f, 0.5f, "%.1f", colW);
            setCol(1, rowY);
            UI::CycleCard("bone", TR("TARGET BONE", RU_BONES_SET), boneLabels[g_Cfg.aimBone], &g_Cfg.aimBone, 3, colW);

            rowY += 72.0f;
            setCol(0, rowY);
            UI::ToggleCard("draw_fov", TR("DRAW FOV (<85)", RU_DRAW_RAD), &g_Cfg.drawFovCircle, colW, g_Cfg.colFovCircle);
            setCol(1, rowY);
            UI::CycleCard("key", TR("AIM KEY", RU_AIM_KEY), keyBadges[g_Cfg.aimKey], &g_Cfg.aimKey, IM_ARRAYSIZE(keyBadges), colW);

            rowY += 50.0f;
            setCol(0, rowY);
            UI::ToggleCard("silent_aim", TR("SILENT AIM (SHOT)", RU_SILENT_AIM), &g_Cfg.silentAim, colW);
            setCol(1, rowY);
            UI::CycleCard("silent_key", TR("SILENT KEY", RU_SILENT_KEY), keyBadges[g_Cfg.silentKey], &g_Cfg.silentKey, IM_ARRAYSIZE(keyBadges), colW);
        }
        else if (s_ActiveSubTab == 1) {
            bool trigKeyClicked = false;
            UI::HeroBanner("trig_hero",
                g_Cfg.trigEnabled ? TR("Enable: Triggerbot", RU_ON_TRIG) : TR("Disable: Triggerbot", RU_OFF_TRIG),
                &g_Cfg.trigEnabled, keyBadges[g_Cfg.trigKey], &trigKeyClicked);
            if (trigKeyClicked) {
                g_Cfg.trigKey = (g_Cfg.trigKey + 1) % IM_ARRAYSIZE(keyBadges);
            }

            float rowY = ImGui::GetCursorScreenPos().y;
            setCol(0, rowY);
            UI::SliderCard("trig_delay", TR("REACTION DELAY (MS)", RU_TRIG_DELAY), &g_Cfg.trigDelayMs, 0.0f, 300.0f, 5.0f, "%.0f", colW);
            setCol(1, rowY);
            UI::SliderCard("trig_cd", TR("SHOT COOLDOWN (MS)", RU_TRIG_CD), &g_Cfg.trigCooldownMs, 50.0f, 500.0f, 10.0f, "%.0f", colW);

            rowY += 72.0f;
            setCol(0, rowY);
            UI::CycleCard("trig_hb", TR("HITBOX", RU_TRIG_HB), trigHitLabels[g_Cfg.trigHitbox], &g_Cfg.trigHitbox, 2, colW);
            setCol(1, rowY);
            UI::CycleCard("trig_key", TR("TRIGGER KEY", RU_TRIG_KEY), keyBadges[g_Cfg.trigKey], &g_Cfg.trigKey, IM_ARRAYSIZE(keyBadges), colW);
        }
        else {
            ImGui::TextColored(ImVec4(0.85f, 0.88f, 0.96f, 1.0f), "%s", TR("MEMORY VIEWANGLES CALIBRATION", RU_CALIB_TITLE));
            ImGui::Spacing();
            ImGui::TextWrapped("%s", TR("Aimbot uses direct Memory ViewAngles (no mouse sensitivity required). Stand on a map and move the mouse slightly when calibrating.", RU_CALIB_DESC));
            ImGui::Spacing();
            ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(16 / 255.0f, 68 / 255.0f, 224 / 255.0f, 1.0f));
            if (ImGui::Button(TR("AUTO-CALIBRATE MEMORY AIM", RU_CALIB_BTN), ImVec2(260.0f, 34.0f))) {
                StartViewAngleCalibration(vm);
            }
            ImGui::PopStyleColor();
            ImGui::Spacing();
            if (g_CalibState == CALIB_WAIT_MOVE) {
                ImGui::TextColored(ImVec4(0.95f, 0.80f, 0.30f, 1.0f), "%s",
                    TR("Move mouse slightly (>2.5 deg) to detect ViewAngles...", RU_CALIB_WAIT));
            }
            else if (g_CalibState == CALIB_TESTING) {
                ImGui::Text(TR("Testing candidate %zu / %zu...", RU_CALIB_TEST), g_CalibIndex + 1, g_CalibCands.size());
            }
            else if (g_CalibState == CALIB_OK && g_ViewAnglesAddr) {
                ImGui::TextColored(ImVec4(0.3f, 1.0f, 0.45f, 1.0f),
                    TR("Calibrated & Locked: 0x%llX", RU_CALIB_OK),
                    static_cast<unsigned long long>(g_ViewAnglesAddr));
            }
            else if (g_CalibState == CALIB_FAILED) {
                ImGui::TextColored(ImVec4(1.0f, 0.38f, 0.38f, 1.0f), "%s",
                    TR("Not found. Stand on a map and try again.", RU_CALIB_FAIL));
            }
            else {
                ImGui::TextColored(ImVec4(0.6f, 0.65f, 0.75f, 1.0f), "%s",
                    TR("Status: Not calibrated", RU_CALIB_IDLE));
            }
        }
    }
    else if (s_ActiveTab == 1) {
        if (s_ActiveSubTab == 0) {
            UI::HeroBanner("esp_hero",
                g_Cfg.espEnabled ? TR("Enable: Visuals ESP", RU_ON_ESP) : TR("Disable: Visuals ESP", RU_OFF_ESP),
                &g_Cfg.espEnabled, "ESP", nullptr);

            float rowY = ImGui::GetCursorScreenPos().y;
            setCol(0, rowY);
            UI::ToggleCard("box", TR("CORNER BOX", RU_ESP_BOX), &g_Cfg.espBox, colW, g_Cfg.colBox);
            setCol(1, rowY);
            UI::ToggleCard("skel", TR("SKELETON", RU_ESP_SKEL), &g_Cfg.espSkeleton, colW, g_Cfg.colSkeleton);

            rowY += 50.0f;
            setCol(0, rowY);
            UI::ToggleCard("hdot", TR("HEAD DOT", RU_ESP_HDOT), &g_Cfg.espHeadDot, colW, g_Cfg.colHeadDot);
            setCol(1, rowY);
            UI::ToggleCard("snap", TR("SNAPLINES", RU_ESP_SNAP), &g_Cfg.espSnaplines, colW, g_Cfg.colSnapline);

            rowY += 50.0f;
            setCol(0, rowY);
            UI::ToggleCard("hpbar", TR("HEALTH BAR", RU_ESP_HP), &g_Cfg.espHealthBar, colW);
            setCol(1, rowY);
            UI::ToggleCard("dist_hp", TR("DISTANCE & HP", RU_ESP_DIST), &g_Cfg.espDistance, colW);

            rowY += 50.0f;
            setCol(0, rowY);
            UI::SliderCard("thick", TR("SKELETON THICKNESS", RU_ESP_THICK), &g_Cfg.skelThickness, 1.0f, 3.5f, 0.1f, "%.1f", colW);
            setCol(1, rowY);
            UI::ToggleCard("glow", TR("PLAYER GLOW", RU_GLOW), &g_Cfg.glowEnabled, colW, g_Cfg.colGlow);

            rowY += 50.0f;
            setCol(0, rowY);
            UI::ToggleCard("glow_team", TR("GLOW TEAMMATES", RU_GLOW_TEAM), &g_Cfg.glowTeam, colW, g_Cfg.colGlow);
        }
        else if (s_ActiveSubTab == 1) {
            UI::HeroBanner("chams_hero",
                g_Cfg.espChams ? TR("Enable: Model Chams", RU_ON_CHAMS) : TR("Disable: Model Chams", RU_OFF_CHAMS),
                &g_Cfg.espChams, "3D", nullptr);

            float rowY = ImGui::GetCursorScreenPos().y;
            setCol(0, rowY);
            UI::ToggleCard("chams_vis", TR("VISIBLE CHAMS", RU_CHAMS_VIS), &g_Cfg.chamsVisible, colW, g_Cfg.colChams);
            setCol(1, rowY);
            UI::ToggleCard("chams_xqz", TR("THROUGH WALLS (XQZ)", RU_CHAMS_XQZ), &g_Cfg.chamsThroughWalls, colW, g_Cfg.colChamsXQZ);

            rowY += 50.0f;
            setCol(0, rowY);
            UI::ToggleCard("chams_team", TR("ENEMY ONLY", RU_CHAMS_TEAM), &g_Cfg.chamsTeamCheck, colW);
            setCol(1, rowY);
            UI::CycleCard("chams_style", TR("MATERIAL STYLE", RU_CHAMS_STYLE), chamsStyles[g_Cfg.chamsStyle], &g_Cfg.chamsStyle, 3, colW);

            rowY += 54.0f;
            setCol(0, rowY);
            ImGui::TextColored(ImVec4(0.60f, 0.66f, 0.78f, 1.0f), "%s",
                TR("Engine 3D Chams (CMaterial2 + DrawArray)", RU_CHAMS_NOTE));
        }
        else {
            float rowY = ImGui::GetCursorScreenPos().y;
            setCol(0, rowY);
            UI::ToggleCard("bone_ids", TR("SHOW BONE IDS (DEBUG)", RU_DBG_BONES), &g_Cfg.debugBoneIds, colW);
        }
    }
    else if (s_ActiveTab == 4) {
        ImGui::TextColored(ImVec4(0.85f, 0.88f, 0.96f, 1.0f), "%s", TR("CAMERA", RU_CAMERA_TITLE));
        ImGui::Spacing();

        float rowY = ImGui::GetCursorScreenPos().y;
        setCol(0, rowY);
        UI::ToggleCard("cam_on", TR("CAMERA OVERRIDE", RU_CAMERA_TITLE), &g_Cfg.camEnabled, colW);
        setCol(1, rowY);
        UI::ToggleCard("cam_fov_on", TR("CHANGE FOV", RU_CAM_FOV_ON), &g_Cfg.camChangeFov, colW);

        rowY += 50.0f;
        setCol(0, rowY);
        UI::SliderCard("cam_fov", TR("CAMERA FOV", RU_CAM_FOV), &g_Cfg.camFov, 60.0f, 140.0f, 1.0f, "%.0f", colW);
        setCol(1, rowY);
        UI::SliderCard("cam_asp", TR("ASPECT RATIO", RU_CAM_ASPECT_ON), &g_Cfg.camAspectValue, 1.0f, 2.4f, 0.01f, "%.2f", colW);

        rowY += 72.0f;
        setCol(0, rowY);
        UI::ToggleCard("cam_asp_on", TR("CHANGE ASPECT", RU_CAM_ASPECT_ON), &g_Cfg.camAspect, colW);
        setCol(1, rowY);
        UI::ToggleCard("cam_tp", TR("THIRD PERSON", RU_CAM_TP), &g_Cfg.camThirdPerson, colW);

        rowY += 50.0f;
        setCol(0, rowY);
        UI::SliderCard("cam_tp_dist", TR("THIRD PERSON DIST", RU_CAM_TP_DIST), &g_Cfg.camThirdPersonDist, 40.0f, 400.0f, 5.0f, "%.0f", colW);
    }
    else if (s_ActiveTab == 6) {
        int langIdx = g_Cfg.langRu ? 1 : 0;
        const char* langName = g_Cfg.langRu ? RU_LANG_RU : "ENGLISH";

        float rowY = ImGui::GetCursorScreenPos().y;
        setCol(0, rowY);
        if (UI::CycleCard("lang", TR("LANGUAGE", RU_MISC_LANG), langName, &langIdx, 2, colW)) {
            g_Cfg.langRu = (langIdx == 1);
        }
        setCol(1, rowY);
        UI::ToggleCard("misc_bones", TR("SHOW BONE IDS (DEBUG)", RU_DBG_BONES), &g_Cfg.debugBoneIds, colW);

        rowY += 50.0f;
        setCol(0, rowY);
        UI::SliderCard("misc_dist", TR("MAX DISTANCE (M)", RU_MISC_DIST), &g_Cfg.maxDistanceM, 10.0f, 150.0f, 5.0f, "%.0f", colW);

        rowY += 74.0f;
        setCol(0, rowY);
        ImGui::TextColored(ImVec4(0.65f, 0.70f, 0.80f, 1.0f), "%s", TR("MENU TOGGLE KEY: INSERT", RU_MISC_KEY));

        rowY += 28.0f;
        setCol(0, rowY);
        if (ImGui::Button(TR("SAVE CONFIG", RU_CFG_SAVE), ImVec2(170.0f, 30.0f))) {
            SaveConfigFile();
        }
        setCol(1, rowY);
        if (ImGui::Button(TR("LOAD CONFIG", RU_CFG_LOAD), ImVec2(170.0f, 30.0f))) {
            LoadConfigFile();
        }

        rowY += 46.0f;
        setCol(0, rowY);
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(180 / 255.0f, 45 / 255.0f, 55 / 255.0f, 1.0f));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(215 / 255.0f, 60 / 255.0f, 70 / 255.0f, 1.0f));
        if (ImGui::Button(TR("UNLOAD DLL", RU_MISC_UNLOAD), ImVec2(170.0f, 34.0f))) {
            g_UnloadRequested = true;
        }
        ImGui::PopStyleColor(2);
    }
    else if (s_ActiveTab == 7) {
        float p = 0.0f, y = 0.0f;
        ExtractCameraAnglesFromVM(vm, p, y);
        float sx = 0.0f, sy = 0.0f;
        float fps = (g_DeltaTime > 0.0001f) ? (1.0f / g_DeltaTime) : 0.0f;
        ImGuiIO& io = ImGui::GetIO();
        ExtractProjectionScalesFromVM(vm, io.DisplaySize.x, io.DisplaySize.y, sx, sy);

        ImGui::Text("GOYWARE // CS2 Build 14184");
        ImGui::Separator();
        ImGui::Text(TR("FPS: %.0f (dt = %.1f ms)", RU_DIAG_FPS), fps, g_DeltaTime * 1000.0f);
        ImGui::Text(TR("Players cached: %d | Bones OK: %d", RU_DIAG_PL), static_cast<int>(g_CachedPlayers.size()), g_LastBonesOk);
        ImGui::Text(TR("Slots scanned: %d", RU_DIAG_SLOTS), g_LastSlotsScanned);
        ImGui::Text("LocalPawn: 0x%llX | HP: %d", static_cast<unsigned long long>(localPawn), localHp);
        ImGui::Text("PawnVTable: 0x%llX", static_cast<unsigned long long>(localVTable));
        ImGui::Text("Camera (VM): Pitch = %.2f   Yaw = %.2f", p, y);
        ImGui::Text("Proj Scale: X = %.3f   Y = %.3f", sx, sy);
        ImGui::Text("Smooth step/frame: %.1f%%", ComputeSmoothStepFraction(g_Cfg.aimSmooth, g_DeltaTime) * 100.0f);
        ImGui::Text("Memory ViewAngles: 0x%llX", static_cast<unsigned long long>(g_ViewAnglesAddr));
        ImGui::Text(TR("Chams status: %s", RU_DIAG_CHAMS), GetChamsStatusText());
    }
    else {
        ImGui::TextColored(ImVec4(0.85f, 0.88f, 0.96f, 1.0f), "%s", TR("SECTION IN DEVELOPMENT", RU_SOON_TITLE));
        ImGui::Spacing();
        ImGui::TextWrapped("%s", TR("Use Shooting, Visuals, Misc and Diagnostics on the left panel.", RU_SOON_DESC));
    }

    ImGui::EndChild();
    ImGui::End();
    ImGui::PopStyleVar(3);
}