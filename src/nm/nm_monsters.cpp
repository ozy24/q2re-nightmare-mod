// Copyright (c) ZeniMax Media Inc.
// Licensed under the GNU General Public License 2.0.
//
// Nightmare Mod - Monster Features Implementation

#include "nm_monsters.h"

extern cvar_t *nm_fast_monsters;
extern cvar_t *nm_respawn_monsters;
extern cvar_t *nm_respawn_effect;
extern cvar_t *nm_respawn_time;

// [NM] Respawn data structure
struct nm_respawn_info_t
{
	edict_t *entity; // The entity to revive (like medic does)
	const char *classname; // Original classname (needed for gibbed monsters)
	vec3_t death_origin; // Original death location (entity might move after death)
	vec3_t death_angles; // Original death angles
	gtime_t respawn_time;
	bool active;
	
	// [NM] Alert state - preserve enemy and last known position
	edict_t *enemy; // Store enemy entity (usually a player)
	vec3_t last_sighting; // Last known position of enemy
	bool had_enemy; // Whether monster had an enemy when it died

	// Default constructor
	nm_respawn_info_t() : entity(nullptr), classname(nullptr), respawn_time(0_ms), active(false), 
		enemy(nullptr), last_sighting{}, had_enemy(false), death_origin{}, death_angles{} {}
};

// [NM] Respawn queue (max 256 pending respawns)
constexpr size_t MAX_RESPAWNS = 256;
static nm_respawn_info_t respawn_queue[MAX_RESPAWNS];
static size_t respawn_count = 0;

// [NM] Fast monsters - applies speed multiplier to movement
float NM_ApplyFastMonsters(edict_t *self, float dist)
{
	if (!self)
		return dist;
	
	extern cvar_t *skill;
	
	// Enable if cvar is set OR if skill is 4 (Nightmare Speed) or 6 (Ultra Nightmare)
	bool fast_enabled = (nm_fast_monsters && nm_fast_monsters->integer) ||
	                    (skill && (skill->integer == 4 || skill->integer == 6));
	
	if (!fast_enabled)
		return dist;

	// Double movement speed (like Doom nightmare mode)
	return dist * 2.0f;
}

// [NM] Fast monsters - applies speed multiplier to attack cooldowns (halves wait times)
gtime_t NM_ApplyFastMonstersAttack(gtime_t wait_time)
{
	extern cvar_t *skill;
	
	// Enable if cvar is set OR if skill is 4 (Nightmare Speed) or 6 (Ultra Nightmare)
	bool fast_enabled = (nm_fast_monsters && nm_fast_monsters->integer) ||
	                    (skill && (skill->integer == 4 || skill->integer == 6));
	
	if (!fast_enabled)
		return wait_time;

	// Halve attack wait times (like Doom nightmare mode - attack state durations are halved)
	return wait_time / 2;
}

// [NM] Store spawn info when monster spawns
// Note: Currently unused - spawn info is stored when monster dies instead
// This function is kept for potential future use
void NM_StoreMonsterSpawnInfo(edict_t *self)
{
	if (!self || !self->inuse)
		return;
	
	extern cvar_t *skill;
	
	// Enable if cvar is set OR if skill is 5 (Nightmare Endurance) or 6 (Ultra Nightmare)
	bool respawn_enabled = (nm_respawn_monsters && nm_respawn_monsters->integer) ||
	                       (skill && (skill->integer == 5 || skill->integer == 6));
	
	if (!respawn_enabled)
		return;

	// Only store for monsters that count (not good guys, not spawned monsters, etc.)
	if (self->monsterinfo.aiflags & AI_DO_NOT_COUNT)
		return;

	// Store spawn info in a custom field - we'll use a hack to store it
	// Since we can't modify edict_t easily, we'll store it in the respawn queue
	// when the monster dies instead
}

// [NM] Schedule monster respawn after death
void NM_ScheduleMonsterRespawn(edict_t *self)
{
	if (!self || !self->inuse)
		return;
	
	extern cvar_t *skill;
	
	// Enable if cvar is set OR if skill is 5 (Nightmare Endurance) or 6 (Ultra Nightmare)
	bool respawn_enabled = (nm_respawn_monsters && nm_respawn_monsters->integer) ||
	                       (skill && (skill->integer == 5 || skill->integer == 6));
	
	if (!respawn_enabled)
		return;

	// Only respawn monsters that count
	if (self->monsterinfo.aiflags & AI_DO_NOT_COUNT)
		return;

	// Check if entity is already in the respawn queue (prevent duplicates)
	for (size_t i = 0; i < MAX_RESPAWNS; i++)
	{
		if (respawn_queue[i].active && respawn_queue[i].entity == self)
		{
			// Already scheduled, don't add again
			return;
		}
	}

	// Check if we have room in the queue
	if (respawn_count >= MAX_RESPAWNS)
		return;

	// Find empty slot
	for (size_t i = 0; i < MAX_RESPAWNS; i++)
	{
		if (!respawn_queue[i].active)
		{
			// Store the entity to revive (like medic does)
			respawn_queue[i].entity = self;
			// Store original classname (needed for gibbed monsters - classname changes to "gib")
			respawn_queue[i].classname = self->classname;
			// Store original death location (entity might move after death)
			respawn_queue[i].death_origin = self->s.origin;
			respawn_queue[i].death_angles = self->s.angles;
			// Respawn after configured time (default 8 seconds, like Doom nightmare mode)
			float respawn_delay = (nm_respawn_time && nm_respawn_time->value > 0) ? nm_respawn_time->value : 8.0f;
			respawn_queue[i].respawn_time = level.time + gtime_t::from_sec(respawn_delay);
		
			// [NM] Store alert state - preserve enemy and last known position
			respawn_queue[i].had_enemy = (self->enemy != nullptr && self->enemy->inuse);
			if (respawn_queue[i].had_enemy && self->enemy->client)
			{
				// Store the enemy (player) - we'll validate it's still valid on respawn
				respawn_queue[i].enemy = self->enemy;
				// Store last known position
				if (self->monsterinfo.last_sighting.x != 0 || self->monsterinfo.last_sighting.y != 0 || self->monsterinfo.last_sighting.z != 0)
					respawn_queue[i].last_sighting = self->monsterinfo.last_sighting;
				else
					respawn_queue[i].last_sighting = self->enemy->s.origin;
			}
			else
			{
				respawn_queue[i].enemy = nullptr;
				respawn_queue[i].last_sighting = {};
			}
			
			respawn_queue[i].active = true;
			if (respawn_count < MAX_RESPAWNS)
				respawn_count++;
			return;
		}
	}
}

// [NM] Check and process pending respawns (called each frame)
void NM_CheckRespawns()
{
	extern cvar_t *skill;
	
	// Enable if cvar is set OR if skill is 5 (Nightmare Endurance) or 6 (Ultra Nightmare)
	bool respawn_enabled = (nm_respawn_monsters && nm_respawn_monsters->integer) ||
	                       (skill && (skill->integer == 5 || skill->integer == 6));
	
	if (!respawn_enabled)
		return;

	extern spawn_temp_t st;

	// Check each respawn in queue
	for (size_t i = 0; i < MAX_RESPAWNS; i++)
	{
		if (!respawn_queue[i].active)
			continue;

		edict_t *entity = respawn_queue[i].entity;

		// [NM] Prevent gib from being freed if it's scheduled for respawn
		// Check this BEFORE checking respawn time, so we prevent freeing while waiting
		// Gibs are freed after 10-20 seconds, but respawn time might be longer
		if (entity && entity->inuse && entity->classname)
		{
			// Check if entity is a gib (scheduled for cleanup)
			// If it's in our respawn queue, prevent it from being freed
			if (strcmp(entity->classname, "gib") == 0 && entity->think == G_FreeEdict)
			{
				// This is a gib that's scheduled to be freed, but we need it for respawn
				// Clear the think function to prevent it from being freed
				entity->think = nullptr;
				entity->nextthink = 0_ms;
			}
		}

		// Check if it's time to respawn
		if (level.time < respawn_queue[i].respawn_time)
			continue;

		// Check if entity is still valid
		// Note: Gibbed monsters become gibs (lose SVF_MONSTER flag) but are still inuse
		if (!entity || !entity->inuse)
		{
			// Entity was freed, skip this respawn
			respawn_queue[i].active = false;
			if (respawn_count > 0)
				respawn_count--;
			continue;
		}

		// Check if entity is a gib (needs special handling)
		// Gibs don't have valid monsterinfo, so we need to restore classname first
		bool is_gib = (entity->classname && strcmp(entity->classname, "gib") == 0);
		
		// Check if spawn location is clear (using entity's actual size)
		// Note: We check BEFORE setting origin to avoid stuck detection during ED_CallSpawn
		// For gibs, use default monster size since gibs have mins/maxs = {}
		vec3_t maxs;
		vec3_t mins;
		if (is_gib)
		{
			// Gibs have zero size, use default monster bounding box for trace
			mins = { -16, -16, -24 };
			maxs = { 16, 16, 56 };
		}
		else
		{
			mins = entity->mins;
			maxs = entity->maxs;
		}
		maxs[2] += 48; // compensate for change when they die (like medic does)

		trace_t tr = gi.trace(respawn_queue[i].death_origin, mins, maxs, respawn_queue[i].death_origin, entity, MASK_MONSTERSOLID);

		if (tr.startsolid || tr.allsolid || tr.ent != world)
		{
			// Location blocked, check again next frame
			// In Doom, it checks periodically, so we'll check every second
			if ((level.time - respawn_queue[i].respawn_time) > 1_sec)
			{
				// Give up after 1 second of being blocked
				respawn_queue[i].active = false;
				if (respawn_count > 0)
					respawn_count--;
			}
			continue;
		}

		// [NM] Restore original classname FIRST if entity is a gib
		// This is needed before accessing monsterinfo (gibs don't have valid monsterinfo)
		if (is_gib && respawn_queue[i].classname)
		{
			entity->classname = respawn_queue[i].classname;
		}

		// [NM] Revive the entity (like medic commander does)
		// Set resurrecting flag to prevent issues during respawn
		// Note: If entity was a gib, classname is now restored, but monsterinfo still needs ED_CallSpawn
		// We can safely access basic fields, but full monsterinfo will be restored by ED_CallSpawn
		if (!is_gib)
		{
			// Only set flags if entity is not a gib (gibs don't have valid monsterinfo yet)
			entity->monsterinfo.aiflags |= AI_RESURRECTING;
		}
		entity->takedamage = false;

		// Clear death flags before respawning (entity is currently a corpse)
		entity->deadflag = false;
		entity->svflags &= ~SVF_DEADMONSTER;

		// Backup important state (only if not a gib - gibs don't have valid state)
		int32_t old_max_health = 0;
		item_id_t old_power_armor_type = IT_NULL;
		int32_t old_power_armor_power = 0;
		int32_t old_base_health = 0;
		int32_t old_health_scaling = 0;
		int32_t old_gib_health = 0;
		reinforcement_list_t old_reinforcements = {};
		int32_t old_monster_slots = 0;
		int32_t old_monster_used = 0;
		
		if (!is_gib)
		{
			old_max_health = entity->max_health;
			old_power_armor_type = entity->monsterinfo.initial_power_armor_type;
			old_power_armor_power = entity->monsterinfo.max_power_armor_power;
			old_base_health = entity->monsterinfo.base_health;
			old_health_scaling = entity->monsterinfo.health_scaling;
			old_gib_health = entity->gib_health;
			old_reinforcements = entity->monsterinfo.reinforcements;
			old_monster_slots = entity->monsterinfo.monster_slots;
			old_monster_used = entity->monsterinfo.monster_used;
		}

		// Clear spawn flags and reset AI flags (like medic does)
		entity->spawnflags = SPAWNFLAG_NONE;
		if (!is_gib)
		{
			// Only modify AI flags if not a gib (gibs don't have valid monsterinfo yet)
			entity->monsterinfo.aiflags &= AI_STINKY | AI_SPAWNED_MASK;
		}
		entity->target = nullptr;
		entity->targetname = nullptr;
		entity->combattarget = nullptr;
		entity->deathtarget = nullptr;
		entity->healthtarget = nullptr;
		entity->itemtarget = nullptr;

		// Restore original classname (gibbed monsters have classname changed to "gib")
		// Note: We may have already done this above if entity was a gib
		if (!is_gib && respawn_queue[i].classname)
		{
			entity->classname = respawn_queue[i].classname;
		}
		else if (!entity->classname)
		{
			// Entity has no classname, can't respawn
			respawn_queue[i].active = false;
			if (respawn_count > 0)
				respawn_count--;
			continue;
		}

		// Set spawn_temp to prevent unwanted spawn behavior
		st = {};
		st.keys_specified.emplace("reinforcements");
		st.reinforcements = "";

		// Reinitialize the entity (like medic does)
		ED_CallSpawn(entity);

		// Check if entity is still valid (ED_CallSpawn might have freed it)
		// Note: After ED_CallSpawn, the entity should be a valid monster again
		// (even if it was gibbed, ED_CallSpawn should restore it)
		if (!entity->inuse)
		{
			// Entity was freed, skip this respawn
			respawn_queue[i].active = false;
			if (respawn_count > 0)
				respawn_count--;
			continue;
		}
		
		// Check if entity is a valid monster after respawn
		// If it's not a monster, something went wrong during ED_CallSpawn
		if (!(entity->svflags & SVF_MONSTER))
		{
			// Entity is not a monster after respawn, skip this respawn
			respawn_queue[i].active = false;
			if (respawn_count > 0)
				respawn_count--;
			continue;
		}

		// Restore original death location (ED_CallSpawn might have changed them)
		// We do this AFTER ED_CallSpawn to avoid stuck detection during monster_start_go
		entity->s.origin = respawn_queue[i].death_origin;
		entity->s.angles = respawn_queue[i].death_angles;
		gi.linkentity(entity); // Link entity at correct position

		// Restore health and other important state
		// Note: For gibs, ED_CallSpawn will set default values, so we only restore if not a gib
		if (!is_gib)
		{
			// Restore reinforcements, monster_slots, and monster_used (like medic does)
			entity->monsterinfo.reinforcements = old_reinforcements;
			entity->monsterinfo.monster_slots = old_monster_slots;
			entity->monsterinfo.monster_used = old_monster_used;
			
			entity->gib_health = old_gib_health / 2; // Like medic - gib health is halved after revive
			entity->health = entity->max_health = old_max_health;
			entity->monsterinfo.power_armor_power = entity->monsterinfo.max_power_armor_power = old_power_armor_power;
			entity->monsterinfo.power_armor_type = entity->monsterinfo.initial_power_armor_type = old_power_armor_type;
			entity->monsterinfo.base_health = old_base_health;
			entity->monsterinfo.health_scaling = old_health_scaling;
		}
		// For gibs, ED_CallSpawn will have set default health values, which is fine

		// Update skin/effects
		if (entity->monsterinfo.setskin)
			entity->monsterinfo.setskin(entity);

		// [NM] Apply visual effects (red shell) if respawn effect is enabled
		// Must be called while AI_RESURRECTING flag is still set
		if (nm_respawn_effect && nm_respawn_effect->integer)
		{
			extern void M_SetEffects(edict_t *ent);
			M_SetEffects(entity);
		}

		// Reinitialize think function (check if it's still valid)
		if (entity->think)
		{
			entity->nextthink = level.time;
			entity->think(entity);
		}

		// Remove corpse effects (like medic does)
		entity->s.effects &= ~EF_FLIES;
		// Clear AI_RESURRECTING flag
		// Note: After ED_CallSpawn, entity is a valid monster, so we can always clear this
		entity->monsterinfo.aiflags &= ~AI_RESURRECTING;
		entity->takedamage = true; // Restore damage taking

		// Play monster spawn sound (like medic commander)
		gi.sound(entity, CHAN_AUTO, gi.soundindex("medic_commander/monsterspawn1.wav"), 1, ATTN_NORM, 0);

		// [NM] Restore alert state if monster had an enemy when it died
		if (respawn_queue[i].had_enemy && entity->inuse && (entity->svflags & SVF_MONSTER))
		{
			// Check if stored enemy is still valid
			if (respawn_queue[i].enemy && respawn_queue[i].enemy->inuse && respawn_queue[i].enemy->client && respawn_queue[i].enemy->health > 0)
			{
				// Restore enemy
				entity->enemy = respawn_queue[i].enemy;
				
				// Restore last known position
				if (respawn_queue[i].last_sighting.x != 0 || respawn_queue[i].last_sighting.y != 0 || respawn_queue[i].last_sighting.z != 0)
				{
					entity->monsterinfo.last_sighting = respawn_queue[i].last_sighting;
					entity->monsterinfo.saved_goal = respawn_queue[i].last_sighting;
				}
				else
				{
					entity->monsterinfo.last_sighting = respawn_queue[i].enemy->s.origin;
					entity->monsterinfo.saved_goal = respawn_queue[i].enemy->s.origin;
				}
				
				// Set search/trail time to make monster active immediately
				entity->monsterinfo.search_time = level.time + 5_sec;
				entity->monsterinfo.trail_time = level.time;
				
				// Set goal to enemy position to make it chase
				entity->goalentity = respawn_queue[i].enemy;
				
				// Wake up the enemy to alert other monsters
				if (entity->enemy->client)
					entity->enemy->show_hostile = level.time + 1_sec;
				
				// Make monster start running/hunting immediately
				if (entity->monsterinfo.run)
					entity->monsterinfo.run(entity);
			}
			else
			{
				// Enemy no longer valid, try to find a new target
				extern bool FindTarget(edict_t *self);
				if (!FindTarget(entity))
				{
					// No valid enemy found immediately, but don't pause forever
					// Let the monster's normal AI behavior handle target acquisition
					// Clear pausetime so it can search naturally
					entity->monsterinfo.pausetime = 0_ms;
					// Set a reasonable search time so it will look for targets
					entity->monsterinfo.search_time = level.time + 1_sec;
					if (entity->monsterinfo.stand)
						entity->monsterinfo.stand(entity);
				}
			}
		}
		else
		{
			// No enemy stored, try to find a target
			extern bool FindTarget(edict_t *self);
			if (!FindTarget(entity))
			{
				// No valid enemy found immediately, but don't pause forever
				// Let the monster's normal AI behavior handle target acquisition
				// Clear pausetime so it can search naturally
				entity->monsterinfo.pausetime = 0_ms;
				// Set a reasonable search time so it will look for targets
				entity->monsterinfo.search_time = level.time + 1_sec;
				if (entity->monsterinfo.stand)
					entity->monsterinfo.stand(entity);
			}
		}

		// Clear this respawn entry
		respawn_queue[i].active = false;
		if (respawn_count > 0)
			respawn_count--;
	}
}

// [NM] Initialize extension system
void NM_Init()
{
	// Clear respawn queue
	memset(respawn_queue, 0, sizeof(respawn_queue));
	respawn_count = 0;
}

// [NM] Shutdown extension system
void NM_Shutdown()
{
	// Clear respawn queue
	memset(respawn_queue, 0, sizeof(respawn_queue));
	respawn_count = 0;
}



