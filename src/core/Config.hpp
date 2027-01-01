#pragma once

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

namespace mega::cfg {

// Native 1280x720 resolution
inline constexpr int WINDOW_WIDTH  = 1280;
inline constexpr int WINDOW_HEIGHT = 720;
inline constexpr int RETRO_WIDTH   = 1280;
inline constexpr int RETRO_HEIGHT  = 720;

// World & Chunk dimensions (1 unit = 1 meter)
inline constexpr int CHUNK_SIZE  = 16;
inline constexpr int REGION_SIZE = 128; // 128x128m streaming region
inline constexpr int WORLD_MIN_Y = -16; // -1 chunk (Corrosion Sewers)
inline constexpr int WORLD_MAX_Y = 160; // 10 chunks (Downtown ceiling at 150m + slab)

// Physics & Player defaults
inline constexpr float FIXED_DT        = 1.0f / 60.0f;
inline constexpr float GRAVITY         = 20.0f;
inline constexpr float JUMP_SPEED      = 6.8f;
inline constexpr float MOVE_SPEED      = 4.6f;
inline constexpr float SPRINT_MULT     = 1.45f;
inline constexpr float GROUND_ACCEL    = 12.0f;
inline constexpr float AIR_ACCEL       = 3.5f;
inline constexpr float GROUND_FRICTION = 10.0f;
inline constexpr float STEP_HEIGHT     = 0.52f;

inline constexpr float PLAYER_RADIUS        = 0.30f;
inline constexpr float PLAYER_HEIGHT        = 1.75f;
inline constexpr float PLAYER_EYE_Y         = 1.56f;
inline constexpr float PLAYER_CROUCH_HEIGHT = 1.05f;
inline constexpr float PLAYER_CROUCH_EYE_Y  = 0.88f;
inline constexpr float PLAYER_LEAN_MAX_OFFSET = 0.52f;
inline constexpr float PLAYER_LEAN_MAX_ROLL   = 0.19f;

inline constexpr float MOUSE_SENS      = 0.0020f;
inline constexpr float FOV_DEGREES     = 70.0f;
inline constexpr float NEAR_PLANE      = 0.08f;
inline constexpr float FAR_PLANE       = 140.0f;

} // namespace mega::cfg

namespace mega {

struct BiomeFogConfig {
    float start   = 4.0f;
    float end     = 120.0f;
    float density = 0.032f;
};

struct GameSettings {
    // --- Lighting & Object Glow ---
    float ambientBrightness     = 0.036f;
    float lampIntensity         = 1.45f;
    float lampRadius            = 18.0f;
    float lampColorR            = 0.72f;
    float lampColorG            = 0.88f;
    float lampColorB            = 1.00f;
    // --- Downtown Streetlamp & Courtyard Lighting ---
    float streetLampIntensity      = 1.70f;
    float streetLampRadius         = 34.0f;
    float streetLampColorR         = 0.78f;
    float streetLampColorG         = 0.90f;
    float streetLampColorB         = 1.00f;
    float courtyardLampIntensity   = 1.30f;
    float courtyardLampRadius      = 20.0f;
    float streetLampSpacing        = 30.0f;
    float streetLampFlickerChance  = 0.05f; // 1/20 flickering lamps
    float windowLightChance        = 0.05f; // 1/20 lit building windows
    float flashlightIntensity   = 1.50f;
    float flashlightRadius      = 28.0f;
    float flashlightColorR      = 0.88f;
    float flashlightColorG      = 0.93f;
    float flashlightColorB      = 1.00f;
    float fogDensity            = 0.032f;
    float fogStart              = 4.0f;
    float fogEnd                = 120.0f;
    // Per-biome fog configurations (start, end, density)
    BiomeFogConfig fogUtility       {4.0f,  95.0f,  0.032f};
    BiomeFogConfig fogFoundry       {6.0f,  110.0f, 0.028f};
    BiomeFogConfig fogReactor       {8.0f,  120.0f, 0.025f};
    BiomeFogConfig fogHabitation    {4.0f,  90.0f,  0.032f};
    BiomeFogConfig fogSewers        {3.0f,  65.0f,  0.042f};
    BiomeFogConfig fogBioRift       {4.0f,  80.0f,  0.036f};
    BiomeFogConfig fogAtrium        {15.0f, 180.0f, 0.014f};
    BiomeFogConfig fogDowntown      {20.0f, 210.0f, 0.011f};
    float objectEmissiveScale   = 1.00f;

    // Robot LED light & visual glow settings
    float robotLedIntensity       = 0.90f;
    float robotLedRadius          = 7.0f;
    float robotLedColorR          = 0.25f;
    float robotLedColorG          = 0.80f;
    float robotLedColorB          = 1.00f;
    float robotAlertLedIntensity  = 1.35f;
    float robotAlertLedRadius     = 9.5f;
    float robotAlertLedColorR     = 1.00f;
    float robotAlertLedColorG     = 0.12f;
    float robotAlertLedColorB     = 0.10f;
    float robotLedGlowBoost       = 1.85f;

    // --- Pixelated Lighting Effect ---
    float lightTexelSnap      = 32.0f; // Snaps lighting calculation to 32x32 texture pixels
    float lightSteps          = 14.0f; // Quantized lighting bands (0 = smooth)
    float lightDitherStrength = 0.35f; // Ordered 2x2 dither between lighting bands

    // --- Player Characteristics (Max, Drain, Restore, Movement) ---
    float maxHealth             = 100.0f;
    float maxHunger             = 100.0f;
    float maxThirst             = 100.0f;
    float maxEnergy             = 100.0f;
    float maxBattery            = 100.0f;
    float hungerDrainRate       = 0.16f;
    float thirstDrainRate       = 0.24f;
    float thirstSprintDrainRate = 0.42f;
    float starvationDamageRate  = 1.50f;
    float dehydrationDamageRate = 2.00f;
    float energySprintDrainRate = 18.0f;
    float energyRegenRate       = 13.0f;
    float energyJumpCost        = 10.0f;
    float batteryDrainRate      = 1.15f;
    float foodRestore           = 35.0f;
    float waterRestore          = 40.0f;
    float batteryRestore        = 45.0f;
    float moveSpeed             = cfg::MOVE_SPEED;
    float sprintMult            = cfg::SPRINT_MULT;
    float jumpSpeed             = cfg::JUMP_SPEED;
    float enemyPatrolSpeed      = 0.44f;
    float enemyChaseSpeed       = 4.40f;
    float lockpickBreakChance   = 0.05f;

    // --- 3D Audio & Per-Sound Volumes ---
    float masterVolume       = 1.00f;
    float ambientVolume      = 0.32f;
    float echoStrength       = 0.50f;
    float occlusionStrength  = 1.00f;
    float soundMaxDist       = 85.0f;
    float soundDistanceAtten = 0.026f; // Distance rolloff coefficient (audible up to 80m straight line)
    float soundObstacleAtten = 0.22f;  // Obstacle & corner attenuation per meter (audible ~50m in perp tunnel)
    float soundObstacleLpf   = 0.45f;  // Obstacle low-pass muffling coefficient

    float volPlayerStep     = 0.75f;
    float volRobotStep      = 0.95f;
    float volRobotAlert     = 0.85f;
    float volDoorCreak      = 0.80f;
    float volDoorImpact     = 0.90f;
    float volFlashlight     = 0.80f;
    float volPickup         = 0.70f;
    float volPlayerHurt     = 0.85f;
    float volLockPinSet     = 0.80f;
    float volLockBreak      = 0.85f;
    float volLockOpen       = 0.90f;
    float volLockpickSnap   = 0.95f;
    float volWeapon         = 0.85f;
    float volCreature       = 0.85f;

    // --- Controls, Display & World Seed ---
    float mouseSensitivity    = cfg::MOUSE_SENS;
    bool fullscreen           = false;
    bool thirdPersonCamera    = false;
    float thirdPersonDistance = 2.15f;
    bool useRandomSeed        = false;
    uint64_t fixedSeed        = 0x4D4547410001ULL;
    float sewerMossSpawnChance = 0.38f; // Chance for scrapeable moss patches on sewer tunnel walls (0.0..1.0)
    float ratBurrowSpawnChance = 0.11f; // Chance for rat burrows along corridor & sewer walls (0.0..1.0)
    int   maxRatsPerBurrow     = 1;     // Max living rats spawned per burrow (1..5)
    float ratRespawnTime       = 40.0f; // Seconds for a killed rat to respawn from its burrow
    float ratHideDuration      = 24.0f; // Seconds a frightened rat stays hidden inside a burrow

    // --- Saber Stag Predator Balance (Corrosion Sewers) ---
    int   saberStagMinPerRegion    = 1;     // Min stags spawned per 128x128m sewer region
    int   saberStagMaxPerRegion    = 2;     // Max stags spawned per 128x128m sewer region
    float saberStagTerritoryRadius = 150.0f;// Home patrol radius (m) so neighboring territories overlap
    float saberStagMaxHp           = 85.0f; // Base health pool
    float saberStagAttackDamage    = 22.0f; // Fang & antler lunge damage
    float saberStagRunSpeed        = 4.8f;  // Chase/charge gallop speed (m/s)
    float saberStagPatrolSpeed     = 1.65f; // Territorial patrol walk speed (m/s)
    float saberStagFleeHpRatio     = 0.30f; // HP ratio threshold for potential flight
    float saberStagFleeChance      = 0.40f; // Probability of fleeing once HP drops <= threshold
    float saberStagSleepStartChance = 0.30f;// Fraction of stags initially sleeping on spawn
    float saberStagSleepCycleSec   = 95.0f; // Active seconds before getting fatigued and sleeping
    float saberStagSleepDurationSec = 32.0f;// Seconds spent asleep per cycle
    int   saberStagButcherMeatCount = 6;    // Meat chunks yielded when butchered with Knife

    // --- UtilityComplex Checkpoint Gating & Rat Stalker Balance ---
    float utilityGasGateChance      = 0.30f; // Chance an outgoing checkpoint tunnel is gas-blocked
    float utilityStalkerGateChance  = 0.25f; // Chance an outgoing checkpoint tunnel has a solitary rat_stalker patrol
    float ratStalkerMaxHp           = 95.0f; // Solitary blind predator health pool
    float ratStalkerAttackDamage    = 26.0f; // Heavy bite/claw damage
    float ratStalkerBleedChance     = 0.75f; // Probability an attack inflicts bleeding
    float ratStalkerHearRadius      = 24.0f; // Max acoustic listening radius (m)
    float ratStalkerSmellRadius     = 5.5f;  // Close-range scent/proximity detection radius (m)
    float ratStalkerPatrolSpeed     = 1.45f; // Stalking patrol walk speed (m/s)
    float ratStalkerChaseSpeed      = 4.55f; // Pursuit speed (m/s)
    float ratStalkerRetreatHpRatio  = 0.35f; // HP ratio below which wounded stalker retreats into darkness
    float playerBleedDamageRate     = 1.80f; // HP/sec lost while bleeding
    float bandageHealAmount         = 22.0f; // Instant HP restored when applying a Bandage

    // --- Corridor Generation & Streaming ---
    int corridorMinLen        = 30;
    int corridorMaxLen        = 80;
    int corridorMinWidth      = 2;
    int corridorMaxWidth      = 4;
    int minConnections        = 2;
    int maxConnections        = 3;
    int minParallelSpacing    = 22;
    int streamRadius          = 1;
    std::string startBiome    = "utility"; // "utility" or "downtown"
    std::string worldGenConfigPath = "";   // Optional JSON TileSetConfig path for modular generation

    static void writeDefaultFile(const std::string& path) {
        std::ofstream out(path);
        if (!out) return;
        out << "# MEGA // Configuration File\n"
            << "# Press F5 in-game to hot-reload lighting, player & audio settings, or R to regenerate world.\n\n"
            << "# --- Lighting & Object Glow ---\n"
            << "ambient_brightness = 0.036\n"
            << "lamp_intensity = 1.45\n"
            << "lamp_radius = 18.0\n"
            << "lamp_color_r = 0.72\n"
            << "lamp_color_g = 0.88\n"
            << "lamp_color_b = 1.00\n"
            << "flashlight_intensity = 1.50\n"
            << "flashlight_radius = 28.0\n"
            << "flashlight_color_r = 0.88\n"
            << "flashlight_color_g = 0.93\n"
            << "flashlight_color_b = 1.00\n"
            << "fog_density = 0.032\n"
            << "fog_start = 4.0\n"
            << "fog_end = 120.0\n"
            << "object_emissive_scale = 1.00\n\n"
            << "# --- Downtown Streetlamps & Per-Biome Fog ---\n"
            << "street_lamp_intensity = 1.70\n"
            << "street_lamp_radius = 34.0\n"
            << "street_lamp_color_r = 0.78\n"
            << "street_lamp_color_g = 0.90\n"
            << "street_lamp_color_b = 1.00\n"
            << "courtyard_lamp_intensity = 1.30\n"
            << "courtyard_lamp_radius = 20.0\n"
            << "street_lamp_spacing = 30.0\n"
            << "street_lamp_flicker_chance = 0.05\n"
            << "window_light_chance = 0.05\n"
            << "utility_fog_start = 4.0\n"
            << "utility_fog_end = 95.0\n"
            << "utility_fog_density = 0.032\n"
            << "foundry_fog_start = 6.0\n"
            << "foundry_fog_end = 110.0\n"
            << "foundry_fog_density = 0.028\n"
            << "reactor_fog_start = 8.0\n"
            << "reactor_fog_end = 120.0\n"
            << "reactor_fog_density = 0.025\n"
            << "habitation_fog_start = 4.0\n"
            << "habitation_fog_end = 90.0\n"
            << "habitation_fog_density = 0.032\n"
            << "sewers_fog_start = 3.0\n"
            << "sewers_fog_end = 65.0\n"
            << "sewers_fog_density = 0.042\n"
            << "biorift_fog_start = 4.0\n"
            << "biorift_fog_end = 80.0\n"
            << "biorift_fog_density = 0.036\n"
            << "atrium_fog_start = 15.0\n"
            << "atrium_fog_end = 180.0\n"
            << "atrium_fog_density = 0.014\n"
            << "downtown_fog_start = 20.0\n"
            << "downtown_fog_end = 210.0\n"
            << "downtown_fog_density = 0.011\n\n"
            << "# --- Robot LED Glow & Light ---\n"
            << "robot_led_intensity = 0.90\n"
            << "robot_led_radius = 7.0\n"
            << "robot_led_color_r = 0.25\n"
            << "robot_led_color_g = 0.80\n"
            << "robot_led_color_b = 1.00\n"
            << "robot_alert_led_intensity = 1.35\n"
            << "robot_alert_led_radius = 9.5\n"
            << "robot_alert_led_color_r = 1.00\n"
            << "robot_alert_led_color_g = 0.12\n"
            << "robot_alert_led_color_b = 0.10\n"
            << "robot_led_glow_boost = 1.85\n\n"
            << "# --- Pixelated 3D Lighting Effect ---\n"
            << "light_texel_snap = 32.0\n"
            << "light_steps = 14.0\n"
            << "light_dither_strength = 0.35\n\n"
            << "# --- Player Characteristics ---\n"
            << "max_health = 100.0\n"
            << "max_hunger = 100.0\n"
            << "max_thirst = 100.0\n"
            << "max_energy = 100.0\n"
            << "max_battery = 100.0\n"
            << "hunger_drain_rate = 0.16\n"
            << "thirst_drain_rate = 0.24\n"
            << "thirst_sprint_drain_rate = 0.42\n"
            << "starvation_damage_rate = 1.50\n"
            << "dehydration_damage_rate = 2.00\n"
            << "energy_sprint_drain_rate = 18.0\n"
            << "energy_regen_rate = 13.0\n"
            << "energy_jump_cost = 10.0\n"
            << "battery_drain_rate = 1.15\n"
            << "food_restore = 35.0\n"
            << "water_restore = 40.0\n"
            << "battery_restore = 45.0\n"
            << "move_speed = 4.6\n"
            << "sprint_mult = 1.45\n"
            << "jump_speed = 6.8\n"
            << "enemy_patrol_speed = 0.44\n"
            << "enemy_chase_speed = 4.40\n"
            << "lockpick_break_chance = 0.05\n\n"
            << "# --- 3D Audio & Volumes ---\n"
            << "master_volume = 1.00\n"
            << "ambient_volume = 0.32\n"
            << "echo_strength = 0.50\n"
            << "occlusion_strength = 1.00\n"
            << "sound_max_dist = 85.0\n"
            << "sound_distance_atten = 0.026\n"
            << "sound_obstacle_atten = 0.22\n"
            << "sound_obstacle_lpf = 0.45\n"
            << "vol_player_step = 0.75\n"
            << "vol_robot_step = 0.95\n"
            << "vol_robot_alert = 0.85\n"
            << "vol_door_creak = 0.80\n"
            << "vol_door_impact = 0.90\n"
            << "vol_flashlight = 0.80\n"
            << "vol_pickup = 0.70\n"
            << "vol_player_hurt = 0.85\n"
            << "vol_lock_pin_set = 0.80\n"
            << "vol_lock_break = 0.85\n"
            << "vol_lock_open = 0.90\n"
            << "vol_lockpick_snap = 0.95\n"
            << "vol_weapon = 0.85\n"
            << "vol_creature = 0.85\n\n"
            << "# --- Controls, Display & World Seed ---\n"
            << "mouse_sensitivity = 0.0020\n"
            << "fullscreen = 0\n"
            << "third_person_camera = 0\n"
            << "third_person_distance = 2.15\n"
            << "use_random_seed = 0\n"
            << "fixed_seed = 84960079216641\n"
            << "sewer_moss_spawn_chance = 0.38\n"
            << "rat_burrow_spawn_chance = 0.11\n"
            << "max_rats_per_burrow = 1\n"
            << "rat_respawn_time = 40.0\n"
            << "rat_hide_duration = 24.0\n"
            << "saber_stag_min_per_region = 1\n"
            << "saber_stag_max_per_region = 2\n"
            << "saber_stag_territory_radius = 150.0\n"
            << "saber_stag_max_hp = 85.0\n"
            << "saber_stag_attack_damage = 22.0\n"
            << "saber_stag_run_speed = 4.8\n"
            << "saber_stag_patrol_speed = 1.65\n"
            << "saber_stag_flee_hp_ratio = 0.30\n"
            << "saber_stag_flee_chance = 0.40\n"
            << "saber_stag_sleep_start_chance = 0.30\n"
            << "saber_stag_sleep_cycle_sec = 95.0\n"
            << "saber_stag_sleep_duration_sec = 32.0\n"
            << "saber_stag_butcher_meat_count = 6\n"
            << "utility_gas_gate_chance = 0.30\n"
            << "utility_stalker_gate_chance = 0.25\n"
            << "rat_stalker_max_hp = 95.0\n"
            << "rat_stalker_attack_damage = 26.0\n"
            << "rat_stalker_bleed_chance = 0.75\n"
            << "rat_stalker_hear_radius = 24.0\n"
            << "rat_stalker_smell_radius = 5.5\n"
            << "rat_stalker_patrol_speed = 1.45\n"
            << "rat_stalker_chase_speed = 4.55\n"
            << "rat_stalker_retreat_hp_ratio = 0.35\n"
            << "player_bleed_damage_rate = 1.80\n"
            << "bandage_heal_amount = 22.0\n\n"
            << "# --- Utility Complex Corridor Generator ---\n"
            << "corridor_min_len = 30\n"
            << "corridor_max_len = 80\n"
            << "corridor_min_width = 2\n"
            << "corridor_max_width = 4\n"
            << "min_connections = 2\n"
            << "max_connections = 3\n"
            << "min_parallel_spacing = 22\n"
            << "stream_radius = 1\n"
            << "start_biome = utility\n";
    }

    static GameSettings loadOrCreate(const std::string& path = "mega.cfg") {
        GameSettings s;
        std::ifstream in(path);
        if (!in.good()) {
            writeDefaultFile(path);
            return s;
        }

        std::string line;
        while (std::getline(in, line)) {
            auto hashPos = line.find('#');
            if (hashPos != std::string::npos) line = line.substr(0, hashPos);
            auto eqPos = line.find('=');
            if (eqPos == std::string::npos) continue;

            auto trim = [](std::string str) {
                size_t a = str.find_first_not_of(" \t\r\n");
                if (a == std::string::npos) return std::string{};
                size_t b = str.find_last_not_of(" \t\r\n");
                return str.substr(a, b - a + 1);
            };

            std::string key = trim(line.substr(0, eqPos));
            std::string val = trim(line.substr(eqPos + 1));
            if (key.empty() || val.empty()) continue;

            try {
                // Lighting & Object Glow
                if (key == "ambient_brightness") s.ambientBrightness = std::max(0.0f, std::stof(val));
                else if (key == "lamp_intensity") s.lampIntensity = std::max(0.0f, std::stof(val));
                else if (key == "lamp_radius") s.lampRadius = std::max(0.5f, std::stof(val));
                else if (key == "lamp_color_r") s.lampColorR = std::max(0.0f, std::stof(val));
                else if (key == "lamp_color_g") s.lampColorG = std::max(0.0f, std::stof(val));
                else if (key == "lamp_color_b") s.lampColorB = std::max(0.0f, std::stof(val));
                else if (key == "flashlight_intensity") s.flashlightIntensity = std::max(0.0f, std::stof(val));
                else if (key == "flashlight_radius") s.flashlightRadius = std::max(0.5f, std::stof(val));
                else if (key == "flashlight_color_r") s.flashlightColorR = std::max(0.0f, std::stof(val));
                else if (key == "flashlight_color_g") s.flashlightColorG = std::max(0.0f, std::stof(val));
                else if (key == "flashlight_color_b") s.flashlightColorB = std::max(0.0f, std::stof(val));
                else if (key == "fog_density") s.fogDensity = std::max(0.0f, std::stof(val));
                else if (key == "fog_start") s.fogStart = std::max(0.0f, std::stof(val));
                else if (key == "fog_end") s.fogEnd = std::max(1.0f, std::stof(val));
                else if (key == "object_emissive_scale") s.objectEmissiveScale = std::max(0.0f, std::stof(val));

                // Downtown Streetlamps & Per-Biome Fog
                else if (key == "street_lamp_intensity") s.streetLampIntensity = std::max(0.0f, std::stof(val));
                else if (key == "street_lamp_radius") s.streetLampRadius = std::max(1.0f, std::stof(val));
                else if (key == "street_lamp_color_r") s.streetLampColorR = std::max(0.0f, std::stof(val));
                else if (key == "street_lamp_color_g") s.streetLampColorG = std::max(0.0f, std::stof(val));
                else if (key == "street_lamp_color_b") s.streetLampColorB = std::max(0.0f, std::stof(val));
                else if (key == "courtyard_lamp_intensity") s.courtyardLampIntensity = std::max(0.0f, std::stof(val));
                else if (key == "courtyard_lamp_radius") s.courtyardLampRadius = std::max(1.0f, std::stof(val));
                else if (key == "street_lamp_spacing") s.streetLampSpacing = std::clamp(std::stof(val), 8.0f, 100.0f);
                else if (key == "street_lamp_flicker_chance") s.streetLampFlickerChance = std::clamp(std::stof(val), 0.0f, 1.0f);
                else if (key == "window_light_chance") s.windowLightChance = std::clamp(std::stof(val), 0.0f, 1.0f);
                else if (key == "utility_fog_start") s.fogUtility.start = std::max(0.0f, std::stof(val));
                else if (key == "utility_fog_end") s.fogUtility.end = std::max(1.0f, std::stof(val));
                else if (key == "utility_fog_density") s.fogUtility.density = std::max(0.0f, std::stof(val));
                else if (key == "foundry_fog_start") s.fogFoundry.start = std::max(0.0f, std::stof(val));
                else if (key == "foundry_fog_end") s.fogFoundry.end = std::max(1.0f, std::stof(val));
                else if (key == "foundry_fog_density") s.fogFoundry.density = std::max(0.0f, std::stof(val));
                else if (key == "reactor_fog_start") s.fogReactor.start = std::max(0.0f, std::stof(val));
                else if (key == "reactor_fog_end") s.fogReactor.end = std::max(1.0f, std::stof(val));
                else if (key == "reactor_fog_density") s.fogReactor.density = std::max(0.0f, std::stof(val));
                else if (key == "habitation_fog_start") s.fogHabitation.start = std::max(0.0f, std::stof(val));
                else if (key == "habitation_fog_end") s.fogHabitation.end = std::max(1.0f, std::stof(val));
                else if (key == "habitation_fog_density") s.fogHabitation.density = std::max(0.0f, std::stof(val));
                else if (key == "sewers_fog_start") s.fogSewers.start = std::max(0.0f, std::stof(val));
                else if (key == "sewers_fog_end") s.fogSewers.end = std::max(1.0f, std::stof(val));
                else if (key == "sewers_fog_density") s.fogSewers.density = std::max(0.0f, std::stof(val));
                else if (key == "biorift_fog_start") s.fogBioRift.start = std::max(0.0f, std::stof(val));
                else if (key == "biorift_fog_end") s.fogBioRift.end = std::max(1.0f, std::stof(val));
                else if (key == "biorift_fog_density") s.fogBioRift.density = std::max(0.0f, std::stof(val));
                else if (key == "atrium_fog_start") s.fogAtrium.start = std::max(0.0f, std::stof(val));
                else if (key == "atrium_fog_end") s.fogAtrium.end = std::max(1.0f, std::stof(val));
                else if (key == "atrium_fog_density") s.fogAtrium.density = std::max(0.0f, std::stof(val));
                else if (key == "downtown_fog_start") s.fogDowntown.start = std::max(0.0f, std::stof(val));
                else if (key == "downtown_fog_end") s.fogDowntown.end = std::max(1.0f, std::stof(val));
                else if (key == "downtown_fog_density") s.fogDowntown.density = std::max(0.0f, std::stof(val));

                // Robot LED
                else if (key == "robot_led_intensity") s.robotLedIntensity = std::max(0.0f, std::stof(val));
                else if (key == "robot_led_radius") s.robotLedRadius = std::max(0.5f, std::stof(val));
                else if (key == "robot_led_color_r") s.robotLedColorR = std::max(0.0f, std::stof(val));
                else if (key == "robot_led_color_g") s.robotLedColorG = std::max(0.0f, std::stof(val));
                else if (key == "robot_led_color_b") s.robotLedColorB = std::max(0.0f, std::stof(val));
                else if (key == "robot_alert_led_intensity") s.robotAlertLedIntensity = std::max(0.0f, std::stof(val));
                else if (key == "robot_alert_led_radius") s.robotAlertLedRadius = std::max(0.5f, std::stof(val));
                else if (key == "robot_alert_led_color_r") s.robotAlertLedColorR = std::max(0.0f, std::stof(val));
                else if (key == "robot_alert_led_color_g") s.robotAlertLedColorG = std::max(0.0f, std::stof(val));
                else if (key == "robot_alert_led_color_b") s.robotAlertLedColorB = std::max(0.0f, std::stof(val));
                else if (key == "robot_led_glow_boost") s.robotLedGlowBoost = std::max(0.1f, std::stof(val));

                // Pixelated lighting
                else if (key == "light_texel_snap") s.lightTexelSnap = std::stof(val);
                else if (key == "light_steps") s.lightSteps = std::stof(val);
                else if (key == "light_dither_strength") s.lightDitherStrength = std::stof(val);

                // Player characteristics
                else if (key == "max_health") s.maxHealth = std::max(1.0f, std::stof(val));
                else if (key == "max_hunger") s.maxHunger = std::max(1.0f, std::stof(val));
                else if (key == "max_thirst") s.maxThirst = std::max(1.0f, std::stof(val));
                else if (key == "max_energy") s.maxEnergy = std::max(1.0f, std::stof(val));
                else if (key == "max_battery") s.maxBattery = std::max(1.0f, std::stof(val));
                else if (key == "hunger_drain_rate") s.hungerDrainRate = std::max(0.0f, std::stof(val));
                else if (key == "thirst_drain_rate") s.thirstDrainRate = std::max(0.0f, std::stof(val));
                else if (key == "thirst_sprint_drain_rate") s.thirstSprintDrainRate = std::max(0.0f, std::stof(val));
                else if (key == "starvation_damage_rate") s.starvationDamageRate = std::max(0.0f, std::stof(val));
                else if (key == "dehydration_damage_rate") s.dehydrationDamageRate = std::max(0.0f, std::stof(val));
                else if (key == "energy_sprint_drain_rate") s.energySprintDrainRate = std::max(0.0f, std::stof(val));
                else if (key == "energy_regen_rate") s.energyRegenRate = std::max(0.0f, std::stof(val));
                else if (key == "energy_jump_cost") s.energyJumpCost = std::max(0.0f, std::stof(val));
                else if (key == "battery_drain_rate") s.batteryDrainRate = std::max(0.0f, std::stof(val));
                else if (key == "food_restore") s.foodRestore = std::max(0.0f, std::stof(val));
                else if (key == "water_restore") s.waterRestore = std::max(0.0f, std::stof(val));
                else if (key == "battery_restore") s.batteryRestore = std::max(0.0f, std::stof(val));
                else if (key == "move_speed") s.moveSpeed = std::clamp(std::stof(val), 1.0f, 16.0f);
                else if (key == "sprint_mult") s.sprintMult = std::clamp(std::stof(val), 1.0f, 3.0f);
                else if (key == "jump_speed") s.jumpSpeed = std::clamp(std::stof(val), 1.0f, 20.0f);
                else if (key == "enemy_patrol_speed") s.enemyPatrolSpeed = std::clamp(std::stof(val), 0.1f, 8.0f);
                else if (key == "enemy_chase_speed") s.enemyChaseSpeed = std::clamp(std::stof(val), 0.5f, 16.0f);
                else if (key == "lockpick_break_chance") s.lockpickBreakChance = std::clamp(std::stof(val), 0.0f, 1.0f);

                // Audio
                else if (key == "master_volume") s.masterVolume = std::clamp(std::stof(val), 0.0f, 2.0f);
                else if (key == "ambient_volume") s.ambientVolume = std::clamp(std::stof(val), 0.0f, 2.0f);
                else if (key == "echo_strength") s.echoStrength = std::clamp(std::stof(val), 0.0f, 2.0f);
                else if (key == "occlusion_strength") s.occlusionStrength = std::clamp(std::stof(val), 0.0f, 3.0f);
                else if (key == "sound_max_dist") s.soundMaxDist = std::clamp(std::stof(val), 6.0f, 150.0f);
                else if (key == "sound_distance_atten") s.soundDistanceAtten = std::clamp(std::stof(val), 0.001f, 1.0f);
                else if (key == "sound_obstacle_atten") s.soundObstacleAtten = std::clamp(std::stof(val), 0.0f, 3.0f);
                else if (key == "sound_obstacle_lpf") s.soundObstacleLpf = std::clamp(std::stof(val), 0.0f, 3.0f);
                else if (key == "vol_player_step") s.volPlayerStep = std::clamp(std::stof(val), 0.0f, 2.0f);
                else if (key == "vol_robot_step") s.volRobotStep = std::clamp(std::stof(val), 0.0f, 2.0f);
                else if (key == "vol_robot_alert") s.volRobotAlert = std::clamp(std::stof(val), 0.0f, 2.0f);
                else if (key == "vol_door_creak") s.volDoorCreak = std::clamp(std::stof(val), 0.0f, 2.0f);
                else if (key == "vol_door_impact") s.volDoorImpact = std::clamp(std::stof(val), 0.0f, 2.0f);
                else if (key == "vol_flashlight") s.volFlashlight = std::clamp(std::stof(val), 0.0f, 2.0f);
                else if (key == "vol_pickup") s.volPickup = std::clamp(std::stof(val), 0.0f, 2.0f);
                else if (key == "vol_player_hurt") s.volPlayerHurt = std::clamp(std::stof(val), 0.0f, 2.0f);
                else if (key == "vol_lock_pin_set") s.volLockPinSet = std::clamp(std::stof(val), 0.0f, 2.0f);
                else if (key == "vol_lock_break") s.volLockBreak = std::clamp(std::stof(val), 0.0f, 2.0f);
                else if (key == "vol_lock_open") s.volLockOpen = std::clamp(std::stof(val), 0.0f, 2.0f);
                else if (key == "vol_lockpick_snap") s.volLockpickSnap = std::clamp(std::stof(val), 0.0f, 2.0f);
                else if (key == "vol_weapon") s.volWeapon = std::clamp(std::stof(val), 0.0f, 2.0f);
                else if (key == "vol_creature") s.volCreature = std::clamp(std::stof(val), 0.0f, 2.0f);

                // Controls, display & world seed
                else if (key == "mouse_sensitivity") s.mouseSensitivity = std::clamp(std::stof(val), 0.0003f, 0.0100f);
                else if (key == "fullscreen") s.fullscreen = (std::stoi(val) != 0);
                else if (key == "third_person_camera") s.thirdPersonCamera = (std::stoi(val) != 0);
                else if (key == "third_person_distance") s.thirdPersonDistance = std::clamp(std::stof(val), 0.8f, 6.0f);
                else if (key == "use_random_seed") s.useRandomSeed = (std::stoi(val) != 0);
                else if (key == "fixed_seed") s.fixedSeed = std::stoull(val);
                else if (key == "sewer_moss_spawn_chance") s.sewerMossSpawnChance = std::clamp(std::stof(val), 0.0f, 1.0f);
                else if (key == "rat_burrow_spawn_chance") s.ratBurrowSpawnChance = std::clamp(std::stof(val), 0.0f, 1.0f);
                else if (key == "max_rats_per_burrow") s.maxRatsPerBurrow = std::clamp(std::stoi(val), 1, 5);
                else if (key == "rat_respawn_time") s.ratRespawnTime = std::clamp(std::stof(val), 2.0f, 600.0f);
                else if (key == "rat_hide_duration") s.ratHideDuration = std::clamp(std::stof(val), 1.0f, 120.0f);
                else if (key == "saber_stag_min_per_region") s.saberStagMinPerRegion = std::clamp(std::stoi(val), 0, 4);
                else if (key == "saber_stag_max_per_region") s.saberStagMaxPerRegion = std::clamp(std::stoi(val), 0, 6);
                else if (key == "saber_stag_territory_radius") s.saberStagTerritoryRadius = std::clamp(std::stof(val), 20.0f, 400.0f);
                else if (key == "saber_stag_max_hp") s.saberStagMaxHp = std::clamp(std::stof(val), 20.0f, 400.0f);
                else if (key == "saber_stag_attack_damage") s.saberStagAttackDamage = std::clamp(std::stof(val), 5.0f, 100.0f);
                else if (key == "saber_stag_run_speed") s.saberStagRunSpeed = std::clamp(std::stof(val), 1.5f, 12.0f);
                else if (key == "saber_stag_patrol_speed") s.saberStagPatrolSpeed = std::clamp(std::stof(val), 0.5f, 6.0f);
                else if (key == "saber_stag_flee_hp_ratio") s.saberStagFleeHpRatio = std::clamp(std::stof(val), 0.05f, 0.80f);
                else if (key == "saber_stag_flee_chance") s.saberStagFleeChance = std::clamp(std::stof(val), 0.0f, 1.0f);
                else if (key == "saber_stag_sleep_start_chance") s.saberStagSleepStartChance = std::clamp(std::stof(val), 0.0f, 1.0f);
                else if (key == "saber_stag_sleep_cycle_sec") s.saberStagSleepCycleSec = std::clamp(std::stof(val), 10.0f, 600.0f);
                else if (key == "saber_stag_sleep_duration_sec") s.saberStagSleepDurationSec = std::clamp(std::stof(val), 5.0f, 300.0f);
                else if (key == "saber_stag_butcher_meat_count") s.saberStagButcherMeatCount = std::clamp(std::stoi(val), 1, 12);
                else if (key == "utility_gas_gate_chance") s.utilityGasGateChance = std::clamp(std::stof(val), 0.0f, 1.0f);
                else if (key == "utility_stalker_gate_chance") s.utilityStalkerGateChance = std::clamp(std::stof(val), 0.0f, 1.0f);
                else if (key == "rat_stalker_max_hp") s.ratStalkerMaxHp = std::clamp(std::stof(val), 20.0f, 500.0f);
                else if (key == "rat_stalker_attack_damage") s.ratStalkerAttackDamage = std::clamp(std::stof(val), 5.0f, 100.0f);
                else if (key == "rat_stalker_bleed_chance") s.ratStalkerBleedChance = std::clamp(std::stof(val), 0.0f, 1.0f);
                else if (key == "rat_stalker_hear_radius") s.ratStalkerHearRadius = std::clamp(std::stof(val), 4.0f, 60.0f);
                else if (key == "rat_stalker_smell_radius") s.ratStalkerSmellRadius = std::clamp(std::stof(val), 1.0f, 20.0f);
                else if (key == "rat_stalker_patrol_speed") s.ratStalkerPatrolSpeed = std::clamp(std::stof(val), 0.4f, 6.0f);
                else if (key == "rat_stalker_chase_speed") s.ratStalkerChaseSpeed = std::clamp(std::stof(val), 1.5f, 10.0f);
                else if (key == "rat_stalker_retreat_hp_ratio") s.ratStalkerRetreatHpRatio = std::clamp(std::stof(val), 0.05f, 0.80f);
                else if (key == "player_bleed_damage_rate") s.playerBleedDamageRate = std::clamp(std::stof(val), 0.1f, 20.0f);
                else if (key == "bandage_heal_amount") s.bandageHealAmount = std::clamp(std::stof(val), 0.0f, 100.0f);

                // World generation
                else if (key == "corridor_min_len") s.corridorMinLen = std::clamp(std::stoi(val), 16, 120);
                else if (key == "corridor_max_len") s.corridorMaxLen = std::clamp(std::stoi(val), 20, 120);
                else if (key == "corridor_min_width") s.corridorMinWidth = std::clamp(std::stoi(val), 2, 6);
                else if (key == "corridor_max_width") s.corridorMaxWidth = std::clamp(std::stoi(val), 2, 6);
                else if (key == "min_connections") s.minConnections = std::clamp(std::stoi(val), 1, 5);
                else if (key == "max_connections") s.maxConnections = std::clamp(std::stoi(val), 2, 6);
                else if (key == "min_parallel_spacing") s.minParallelSpacing = std::clamp(std::stoi(val), 10, 50);
                else if (key == "stream_radius") s.streamRadius = std::clamp(std::stoi(val), 1, 3);
                else if (key == "start_biome") s.startBiome = val;
                else if (key == "world_gen_config") s.worldGenConfigPath = val;
            } catch (...) {
            }
        }
        return s;
    }

    // Persists in-game user preferences into `path` in-place while preserving all comments and custom config keys!
    bool saveUserPreferences(const std::string& path = "mega.cfg") const {
        std::vector<std::string> lines;
        {
            std::ifstream in(path);
            if (!in.good()) {
                writeDefaultFile(path);
            }
        }
        {
            std::ifstream in(path);
            if (!in.good()) return false;
            std::string l;
            while (std::getline(in, l)) {
                lines.push_back(l);
            }
        }

        auto trim = [](std::string str) {
            size_t a = str.find_first_not_of(" \t\r\n");
            if (a == std::string::npos) return std::string{};
            size_t b = str.find_last_not_of(" \t\r\n");
            return str.substr(a, b - a + 1);
        };

        auto fmtFloat = [](float v, const char* fmt) {
            char buf[64];
            std::snprintf(buf, sizeof(buf), fmt, v);
            return std::string(buf);
        };

        struct KV {
            const char* key;
            std::string val;
            bool found = false;
        };
        std::string seedStr = std::to_string(fixedSeed);
        KV prefs[] = {
            {"master_volume",           fmtFloat(masterVolume, "%.2f"), false},
            {"mouse_sensitivity",       fmtFloat(mouseSensitivity, "%.4f"), false},
            {"fullscreen",              fullscreen ? "1" : "0", false},
            {"third_person_camera",     thirdPersonCamera ? "1" : "0", false},
            {"third_person_distance",   fmtFloat(thirdPersonDistance, "%.2f"), false},
            {"use_random_seed",         useRandomSeed ? "1" : "0", false},
            {"fixed_seed",              seedStr, false},
            {"sewer_moss_spawn_chance", fmtFloat(sewerMossSpawnChance, "%.2f"), false},
            {"rat_burrow_spawn_chance", fmtFloat(ratBurrowSpawnChance, "%.2f"), false},
            {"max_rats_per_burrow",     std::to_string(maxRatsPerBurrow), false},
            {"rat_respawn_time",        fmtFloat(ratRespawnTime, "%.1f"), false},
            {"rat_hide_duration",       fmtFloat(ratHideDuration, "%.1f"), false},
            {"world_gen_config",        worldGenConfigPath, false}
        };

        for (auto& line : lines) {
            std::string code = line;
            std::string comment;
            auto hashPos = line.find('#');
            if (hashPos != std::string::npos) {
                code = line.substr(0, hashPos);
                comment = " " + line.substr(hashPos);
            }
            auto eqPos = code.find('=');
            if (eqPos == std::string::npos) continue;
            std::string k = trim(code.substr(0, eqPos));
            for (auto& p : prefs) {
                if (k == p.key) {
                    line = std::string(p.key) + " = " + p.val + comment;
                    p.found = true;
                    break;
                }
            }
        }

        bool anyMissing = false;
        for (const auto& p : prefs) {
            if (!p.found) { anyMissing = true; break; }
        }
        if (anyMissing) {
            lines.push_back("");
            lines.push_back("# --- Saved In-Game Preferences ---");
            for (const auto& p : prefs) {
                if (!p.found) {
                    lines.push_back(std::string(p.key) + " = " + p.val);
                }
            }
        }

        std::ofstream out(path, std::ios::trunc);
        if (!out.good()) return false;
        for (const auto& l : lines) {
            out << l << "\n";
        }
        return true;
    }
};

} // namespace mega
