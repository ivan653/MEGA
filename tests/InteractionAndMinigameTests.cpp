#include <gtest/gtest.h>
#include "core/Config.hpp"
#include "core/LootTable.hpp"
#include "game/GameWorld.hpp"
#include "game/LockpickMinigame.hpp"
#include <cstdio>
#include <fstream>

using namespace mega;

TEST(LockpickTest, SlowPushOverforceBreakAndGentleTapPhysics) {
    AudioEngine audio;
    LockpickMinigame lp;
    lp.open(0, 777ULL, 0.0f);

    // 1. Slow push up to max pick height (0.20) then drop -> NEVER reaches target (0.44..0.82), falls back to 0
    lp.pins[0].target = 0.55f;
    lp.pickX = 0.5f;
    lp.pickY = -0.05f;
    for (int i = 0; i < 30; ++i) {
        lp.handleMouseMove(0.0f, -2.0f); // Very slow push
        lp.update(cfg::FIXED_DT, audio);
    }
    lp.pickY = -0.05f;
    for (int i = 0; i < 60; ++i) lp.update(cfg::FIXED_DT, audio);
    EXPECT_FALSE(lp.pins[0].pinned);
    EXPECT_LT(lp.pins[0].pos, 0.1f);

    // 2. Detailed physical flick sweep (dy = -4 .. -44 px) to verify pure physics usability & accessibility
    std::printf("=== LOCKPICK PURE PHYSICS SWEEP (target=0.60) ===\n");
    int pinnedCount = 0;
    int brokeCount = 0;
    int shortCount = 0;
    for (int dy = 4; dy <= 44; dy += 2) {
        lp.open(0, 777ULL, 0.0f);
        lp.pins[0].target = 0.60f;
        lp.pickX = 0.5f;
        lp.pickY = 0.0f;
        // Simulate 5 high-polling USB mouse packets in a single 60Hz frame
        for (int pkt = 0; pkt < 5; ++pkt) {
            lp.handleMouseMove(0.0f, -static_cast<float>(dy) / 5.0f);
        }
        float maxH = 0.0f;
        bool broke = false;
        for (int f = 0; f < 80; ++f) {
            lp.update(cfg::FIXED_DT, audio);
            lp.pickY = -0.05f; // Natural release after flick
            maxH = std::max(maxH, lp.pins[0].pos);
            if (lp.pins[0].brokenTimer > 0.0f) broke = true;
        }
        const char* status = lp.pins[0].pinned ? "PINNED!" : (broke ? "CEILING_BREAK" : "FELL_SHORT");
        if (lp.pins[0].pinned) pinnedCount++;
        else if (broke) brokeCount++;
        else shortCount++;
        std::printf("dy=-%2dpx/frame (%4.0f px/s) | maxH=%.2f | %s\n", dy, dy * 60.0f, maxH, status);
    }
    // Verify all 3 physical regimes emerge naturally AND there is a comfortable human window to pin!
    EXPECT_GT(shortCount, 0);
    EXPECT_GE(pinnedCount, 3); // At least 6px+ wide sweet spot for human mouse flicks!
    EXPECT_GT(brokeCount, 0);

    // 3. Verify EVERY target height in [0.44 .. 0.82] is reliably reachable & pinnable!
    for (float tgt : {0.44f, 0.55f, 0.68f, 0.82f}) {
        bool reachable = false;
        for (int dy = 4; dy <= 35; ++dy) {
            lp.open(0, 777ULL, 0.0f);
            lp.pins[0].target = tgt;
            lp.pickX = 0.5f;
            lp.pickY = 0.0f;
            lp.handleMouseMove(0.0f, static_cast<float>(-dy));
            for (int f = 0; f < 80; ++f) {
                lp.update(cfg::FIXED_DT, audio);
                lp.pickY = -0.05f;
            }
            if (lp.pins[0].pinned) {
                reachable = true;
                break;
            }
        }
        EXPECT_TRUE(reachable) << "Target height " << tgt << " was not reachable!";
    }

    // 4. Pick wall collision: cannot lift between chambers, cannot exceed 20% height, and cannot exit chamber walls
    lp.open(0, 777ULL);
    lp.pickX = 1.0f;
    lp.pickY = -0.05f;
    lp.handleMouseMove(0.0f, -100.0f);
    EXPECT_LE(lp.pickY, 0.025f);

    lp.pickX = 0.5f;
    lp.pickY = 0.15f;
    lp.handleMouseMove(200.0f, -200.0f);
    EXPECT_LE(lp.pickX, 0.70f);
    EXPECT_LE(lp.pickY, 0.205f);
}

TEST(LockpickItemAndExitDoorTest, FivePercentBreakChanceAndSafeExitDoor) {
    AudioEngine audio;
    GameWorld gw;
    gw.startNewRun(424242ULL);

    // Starter room spawns lockpicks on the table and locks the 2m steel exit door
    int tableLockpicks = 0;
    for (const auto& it : gw.worldItems) {
        if (it.type == ItemType::Lockpick) tableLockpicks++;
    }
    EXPECT_GE(tableLockpicks, 3);
    ASSERT_FALSE(gw.doors.empty());
    EXPECT_TRUE(gw.doors[0].isExitDoor);
    EXPECT_TRUE(gw.doors[0].locked);

    // Cannot open lockpick minigame with 0 lockpicks
    gw.inventory.lockpicks = 0;
    gw.player.position = {59.8f, 1.0f, 58.5f};
    gw.player.yaw = PI * 0.5f; // Face East (+X) toward exit door
    gw.player.pitch = 0.0f;
    gw.beginInteract(audio);
    EXPECT_FALSE(gw.lockpick.active);

    // With lockpicks, exit door opens with 0% break chance
    gw.inventory.lockpicks = 2;
    gw.beginInteract(audio);
    ASSERT_TRUE(gw.lockpick.active);
    EXPECT_FLOAT_EQ(gw.lockpick.breakChance, 0.0f);

    // 500 pin contacts on exit door (0% break chance) -> ZERO snaps
    for (int k = 0; k < 500; ++k) {
        gw.lockpick.pickX = 0.5f;
        gw.lockpick.pickY = -0.05f;
        gw.lockpick.pins[0].pos = 0.0f;
        gw.lockpick.pins[0].vel = 0.0f;
        gw.lockpick.pins[0].pinned = false;
        gw.lockpick.update(cfg::FIXED_DT, audio);
        gw.lockpick.handleMouseMove(0.0f, -12.0f); // contact pin
        gw.lockpick.update(cfg::FIXED_DT, audio);
        EXPECT_FALSE(gw.lockpick.pickSnappedJustNow);
    }

    // 500 gentle contacts (< 5% lift) on regular 5%-break lock -> ZERO snaps!
    LockpickMinigame gentleLock;
    gentleLock.open(1, 55555ULL, 0.05f);
    for (int k = 0; k < 500; ++k) {
        gentleLock.pickX = 0.5f;
        gentleLock.pickY = 0.02f; // Lifts pin by only 2% (< 5%)
        gentleLock.pins[0].pos = 0.0f;
        gentleLock.pins[0].vel = 0.0f;
        gentleLock.pins[0].pinned = false;
        gentleLock.pins[0].wasTouchingPick = false;
        gentleLock.pins[0].strikeBreakRolled = false;
        gentleLock.update(cfg::FIXED_DT, audio);
        EXPECT_FALSE(gentleLock.pickSnappedJustNow);
        EXPECT_FALSE(gentleLock.snapped);
    }

    // 2000 pin strikes lifting >= 5% on a regular lock (5% break chance) -> ~5% snaps (within 2.5%..8%)
    LockpickMinigame regLock;
    regLock.open(1, 99999ULL, 0.05f);
    int snaps = 0;
    for (int k = 0; k < 2000; ++k) {
        regLock.pickSnappedJustNow = false;
        regLock.snapped = false;
        regLock.snapTimer = 0.0f;
        regLock.pickX = 0.5f;
        regLock.pickY = -0.05f;
        regLock.pins[0].pos = 0.0f;
        regLock.pins[0].vel = 0.0f;
        regLock.pins[0].pinned = false;
        regLock.pins[0].wasTouchingPick = false;
        regLock.pins[0].strikeBreakRolled = false;
        regLock.handleMouseMove(0.0f, -15.0f);
        regLock.update(cfg::FIXED_DT, audio);
        regLock.update(cfg::FIXED_DT, audio);
        if (regLock.pickSnappedJustNow) snaps++;
    }
    EXPECT_GT(snaps, 50);
    EXPECT_LT(snaps, 160);
    std::printf("[LOCKPICK BREAK TEST] 5%% chance over 2000 >=5%% strikes -> %d snaps (%.2f%%)\n",
                snaps, (snaps * 100.0f) / 2000.0f);

    // Visual snap & 1.5s replacement check: force 100% break chance -> snapped=true, tip falls, replaced after 1.5s!
    LockpickMinigame snapAnim;
    snapAnim.open(1, 77777ULL, 1.0f);
    snapAnim.pickX = 0.5f;
    snapAnim.pickY = -0.05f;
    snapAnim.handleMouseMove(0.0f, -15.0f);
    snapAnim.update(cfg::FIXED_DT, audio);
    snapAnim.update(cfg::FIXED_DT, audio);
    ASSERT_TRUE(snapAnim.snapped);
    float tipStart = snapAnim.brokenTipY;
    for (int f = 0; f < 30; ++f) snapAnim.update(cfg::FIXED_DT, audio); // 0.5s
    EXPECT_TRUE(snapAnim.snapped);
    EXPECT_LT(snapAnim.brokenTipY, tipStart); // Detached tip fell downward
    for (int f = 0; f < 65; ++f) snapAnim.update(cfg::FIXED_DT, audio); // > 1.5s total
    EXPECT_FALSE(snapAnim.snapped); // Automatically replaced by new lockpick!

    // Break-chance seed must mutate after every failure (snap, ceiling slam, or failed flick)
    // and persist on the door across close/reopen without altering pin targets!
    {
        GameWorld gw2;
        gw2.startNewRun(77777ULL);
        int lockedIdx = -1;
        for (size_t i = 0; i < gw2.doors.size(); ++i) {
            if (gw2.doors[i].locked && !gw2.doors[i].isExitDoor) {
                lockedIdx = static_cast<int>(i);
                break;
            }
        }
        ASSERT_GE(lockedIdx, 0);
        auto& door = gw2.doors[lockedIdx];
        uint64_t initialBreakSeed = door.lockSeed ^ 0xB7E151628AED2A6BULL;
        gw2.inventory.lockpicks = 3;
        gw2.lockpick.open(lockedIdx, door.lockSeed, 1.0f, nullptr, initialBreakSeed);
        float origTarget0 = gw2.lockpick.pins[0].target;

        // Trigger a snap failure
        gw2.lockpick.pickX = 0.5f;
        gw2.lockpick.pickY = -0.05f;
        gw2.lockpick.handleMouseMove(0.0f, -15.0f);
        gw2.update(PlayerInput{}, false, cfg::FIXED_DT, audio);
        gw2.update(PlayerInput{}, false, cfg::FIXED_DT, audio);
        EXPECT_NE(door.lockBreakSeed, initialBreakSeed);
        uint64_t afterSnapSeed = door.lockBreakSeed;

        // Reopen same door: pin target remains identical, but break seed is different!
        gw2.lockpick.close();
        gw2.lockpick.open(lockedIdx, door.lockSeed, 0.0f, nullptr, door.lockBreakSeed);
        EXPECT_FLOAT_EQ(gw2.lockpick.pins[0].target, origTarget0);
        // Trigger a ceiling-slam failure -> break seed mutates again
        gw2.lockpick.pickX = 0.5f;
        gw2.lockpick.pickY = -0.05f;
        gw2.lockpick.handleMouseMove(0.0f, -40.0f);
        for (int f = 0; f < 10; ++f) gw2.update(PlayerInput{}, false, cfg::FIXED_DT, audio);
        EXPECT_NE(door.lockBreakSeed, afterSnapSeed);
    }
}

TEST(DoubleDoorAndLootTableTest, Lockers90PercentOpenMetalCabinetsAlwaysLockedAndLootTablesWork) {
    // 1. Custom loot_tables.cfg parsing
    const std::string tmpLoot = "/tmp/mega_test_loot.cfg";
    {
        std::ofstream out(tmpLoot);
        out << "crate.spawn_chance = 1.0\n"
            << "crate.max_items = 2\n"
            << "crate.weight_lockpick = 1.0\n"
            << "crate.weight_flashlight = 0.0\n"
            << "crate.weight_battery = 0.0\n"
            << "crate.weight_food = 0.0\n"
            << "crate.weight_water = 0.0\n"
            << "crate.weight_broom = 0.0\n"
            << "crate.weight_mop = 0.0\n"
            << "crate.weight_tape = 0.0\n"
            << "crate.weight_knife = 0.0\n";
    }
    LootTables lt = LootTables::loadOrCreate(tmpLoot);
    EXPECT_FLOAT_EQ(lt.get(LootSource::Crate).spawnChance, 1.0f);
    EXPECT_EQ(lt.get(LootSource::Crate).maxItems, 2);
    Rng r(123ULL);
    EXPECT_EQ(lt.get(LootSource::Crate).rollItem(r), ItemType::Lockpick);

    // 2. Starter room double doors + metal corridor cabinets (always locked, paired leaves) + 90% open lockers
    GameWorld gw;
    gw.lootTables = lt;
    gw.startNewRun(8888ULL);

    // Starter room cabinet has double doors (indices 1 & 2 linked together)
    ASSERT_GE(gw.doors.size(), 3u);
    EXPECT_TRUE(gw.doors[1].isCabinet);
    EXPECT_TRUE(gw.doors[2].isCabinet);
    EXPECT_EQ(gw.doors[1].linkedDoorIdx, 2);
    EXPECT_EQ(gw.doors[2].linkedDoorIdx, 1);

    // Metal corridor cabinets (linked double doors beyond starter room) MUST ALWAYS be locked
    int metalCabinetLeaves = 0;
    int lockersTotal = 0;
    int lockersOpen = 0;
    for (size_t i = 3; i < gw.doors.size(); ++i) {
        const auto& d = gw.doors[i];
        if (d.isLocker) {
            lockersTotal++;
            if (!d.locked) lockersOpen++;
        } else if (d.isCabinet && d.linkedDoorIdx >= 0) {
            metalCabinetLeaves++;
            EXPECT_TRUE(d.locked);
            EXPECT_EQ(gw.doors[d.linkedDoorIdx].linkedDoorIdx, static_cast<int>(i));
        }
    }
    EXPECT_GT(metalCabinetLeaves, 0);
    EXPECT_GT(lockersTotal, 0);
    float openPct = static_cast<float>(lockersOpen) / std::max(1, lockersTotal);
    std::printf("[LOCKERS & CABINETS] lockers=%d open=%.1f%% | metalCabinetLeaves=%d | lootSurfaces=%zu | items=%zu\n",
                lockersTotal, openPct * 100.0f, metalCabinetLeaves, gw.map.lootSurfaces.size(), gw.worldItems.size());
    EXPECT_GT(openPct, 0.70f); // Statistically ~90% open
    EXPECT_GT(gw.map.lootSurfaces.size(), 10u);
    EXPECT_GT(gw.worldItems.size(), 15u);
}

TEST(SewerMossAndSettingsSaveTest, SettingsPersistConfigurableMossSpawnAndKnifeScrapingWork) {
    // 1. Settings persistence across restarts (preserves custom keys & comments while updating saved preferences!)
    {
        const std::string tmpCfg = "/tmp/mega_test_persist_prefs.cfg";
        {
            std::ofstream out(tmpCfg, std::ios::trunc);
            out << "# Custom user config\n"
                << "lamp_intensity = 2.15 # keep me\n"
                << "master_volume = 1.00\n"
                << "mouse_sensitivity = 0.0020\n"
                << "fullscreen = 0\n";
        }
        GameSettings s = GameSettings::loadOrCreate(tmpCfg);
        EXPECT_NEAR(s.lampIntensity, 2.15f, 0.001f);

        s.masterVolume = 0.60f;
        s.mouseSensitivity = 0.0036f;
        s.fullscreen = true;
        s.useRandomSeed = true;
        s.fixedSeed = 987654321ULL;
        s.sewerMossSpawnChance = 0.72f;
        EXPECT_TRUE(s.saveUserPreferences(tmpCfg));

        GameSettings reloaded = GameSettings::loadOrCreate(tmpCfg);
        EXPECT_NEAR(reloaded.lampIntensity, 2.15f, 0.001f); // Custom untouched key preserved!
        EXPECT_NEAR(reloaded.masterVolume, 0.60f, 0.01f);
        EXPECT_NEAR(reloaded.mouseSensitivity, 0.0036f, 0.0001f);
        EXPECT_TRUE(reloaded.fullscreen);
        EXPECT_TRUE(reloaded.useRandomSeed);
        EXPECT_EQ(reloaded.fixedSeed, 987654321ULL);
        EXPECT_NEAR(reloaded.sewerMossSpawnChance, 0.72f, 0.01f);
        std::remove(tmpCfg.c_str());
    }

    // 2. Configurable Sewer Wall Moss spawn frequency (0% vs 25% vs 100%)
    {
        GameSettings sZero;
        sZero.sewerMossSpawnChance = 0.0f;
        MegaResult rZero = MegaGenerator::generate(303ULL, sZero);
        EXPECT_EQ(rZero.mossPatches.size(), 0u);

        GameSettings sLow;
        sLow.sewerMossSpawnChance = 0.25f;
        MegaResult rLow = MegaGenerator::generate(303ULL, sLow);
        EXPECT_GT(rLow.mossPatches.size(), 0u);

        GameSettings sFull;
        sFull.sewerMossSpawnChance = 1.0f;
        MegaResult rFull = MegaGenerator::generate(303ULL, sFull);
        EXPECT_GT(rFull.mossPatches.size(), rLow.mossPatches.size());
    }

    // 3. ItemType::Moss is 2x1x2, requires a Knife to scrape, spawns falling chunks & 3D particles on Hold-LMB,
    //    and adds 2x1x2 Moss into the backpack when fully scraped!
    {
        Int3 mossSz = itemBaseGridSize(ItemType::Moss);
        EXPECT_EQ(mossSz.x, 2);
        EXPECT_EQ(mossSz.y, 1);
        EXPECT_EQ(mossSz.z, 2);

        GameWorld gw;
        gw.settings.sewerMossSpawnChance = 0.85f;
        gw.startNewRun(303ULL);
        ASSERT_GT(gw.mossPatches.size(), 0u);
        AudioEngine audio;
        PlayerInput idle;

        // Stand in front of the first sewer moss patch looking straight at it
        const auto& mp = gw.mossPatches[0];
        Vec3 outN{static_cast<float>(mp.normalX), 0.0f, static_cast<float>(mp.normalZ)};
        gw.player.position = {
            mp.pos.x + outN.x * 1.15f,
            mp.pos.y - cfg::PLAYER_EYE_Y,
            mp.pos.z + outN.z * 1.15f
        };
        gw.player.yaw = std::atan2(-outN.x, outN.z);
        gw.player.pitch = 0.0f;
        gw.backpack.clear();
        gw.hasHeldItem = false;

        // Without a Knife -> cannot open MossMinigame!
        gw.updateHover();
        ASSERT_EQ(gw.hoveredMossIdx, 0);
        EXPECT_TRUE(gw.beginInteract(audio));
        EXPECT_FALSE(gw.mossMinigame.active);

        // Equip a Knife in hand -> interacting opens MossMinigame!
        gw.hasHeldItem = true;
        gw.heldItemType = ItemType::Knife;
        EXPECT_TRUE(gw.beginInteract(audio));
        ASSERT_TRUE(gw.mossMinigame.active);
        int initCells = gw.mossMinigame.remainingMossCells;
        ASSERT_GT(initCells, 200);

        // Moving mouse WITHOUT holding LMB does NOT scrape any moss!
        gw.mossMinigame.scrapingHeld = false;
        gw.mossMinigame.handleMouseMove(-120.0f, -80.0f);
        for (int f = 0; f < 15; ++f) gw.update(idle, false, cfg::FIXED_DT, audio);
        EXPECT_EQ(gw.mossMinigame.remainingMossCells, initCells);

        // Hold LMB and sweep the knife methodically in horizontal passes across [0.05..0.95] x [0.05..0.95]
        gw.mossMinigame.scrapingHeld = true;
        gw.particles.clear();
        bool saw2DChunks = false;
        bool saw3DParticles = false;

        for (int row = 0; row <= 8 && gw.mossMinigame.active; ++row) {
            float ty = 0.08f + row * 0.105f;
            float txStart = (row % 2 == 0) ? 0.05f : 0.95f;
            float txEnd   = (row % 2 == 0) ? 0.95f : 0.05f;
            gw.mossMinigame.targetX = txStart;
            gw.mossMinigame.targetY = ty;
            for (int f = 0; f < 25 && gw.mossMinigame.active; ++f) {
                gw.update(idle, false, cfg::FIXED_DT, audio);
                if (!gw.mossMinigame.chunks.empty()) saw2DChunks = true;
                if (!gw.particles.empty()) saw3DParticles = true;
            }
            gw.mossMinigame.targetX = txEnd;
            gw.mossMinigame.targetY = ty;
            for (int f = 0; f < 45 && gw.mossMinigame.active; ++f) {
                gw.update(idle, false, cfg::FIXED_DT, audio);
                if (!gw.mossMinigame.chunks.empty()) saw2DChunks = true;
                if (!gw.particles.empty()) saw3DParticles = true;
            }
        }
        // Allow brief finishing crumble timer (0.28s) to complete
        for (int f = 0; f < 30 && gw.mossMinigame.active; ++f) {
            gw.update(idle, false, cfg::FIXED_DT, audio);
        }

        EXPECT_TRUE(saw2DChunks);
        EXPECT_TRUE(saw3DParticles);
        EXPECT_FALSE(gw.mossMinigame.active);
        EXPECT_TRUE(gw.mossPatches[0].scraped);
        EXPECT_EQ(gw.backpack.countType(ItemType::Moss), 1);
    }
}
