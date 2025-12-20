// Copyright (c) ZeniMax Media Inc.
// Licensed under the GNU General Public License 2.0.
//
// Nightmare Mod - Monster Features
// Extension layer for nightmare-mode-like features

#ifndef NM_MONSTERS_H
#define NM_MONSTERS_H

#include "../g_local.h"

// [NM] Fast monsters - applies speed multiplier to movement
float NM_ApplyFastMonsters(edict_t *self, float dist);

// [NM] Fast monsters - applies speed multiplier to attack cooldowns
gtime_t NM_ApplyFastMonstersAttack(gtime_t wait_time);

// [NM] Store spawn info when monster spawns (called from monster_start)
void NM_StoreMonsterSpawnInfo(edict_t *self);

// [NM] Schedule monster respawn after death
void NM_ScheduleMonsterRespawn(edict_t *self);

// [NM] Check and process pending respawns (called each frame)
void NM_CheckRespawns();

// [NM] Initialize extension system
void NM_Init();

// [NM] Shutdown extension system
void NM_Shutdown();

#endif // NM_MONSTERS_H







