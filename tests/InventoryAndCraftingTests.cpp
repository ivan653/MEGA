#include <gtest/gtest.h>
#include "core/Config.hpp"
#include "game/GameWorld.hpp"
#include "game/Inventory3D.hpp"
#include <cmath>
#include <cstdio>

using namespace mega;

TEST(Inventory3DTest, VolumeRotationTopBlockingAndWorldGridPlacement) {
    Backpack3D bp;
    // Verify item 3D dimensions
    Int3 fSz = itemBaseGridSize(ItemType::Flashlight);
    EXPECT_EQ(fSz.x, 2); EXPECT_EQ(fSz.y, 2); EXPECT_EQ(fSz.z, 4);
    Int3 barSz = itemBaseGridSize(ItemType::Food);
    EXPECT_EQ(barSz.x, 1); EXPECT_EQ(barSz.y, 1); EXPECT_EQ(barSz.z, 2);

    // 3-axis rotation swaps dimensions accurately
    ItemOrientation ori;
    ori.rotateY(); // 2x2x4 -> 4x2x2
    Int3 rotY = ori.applyToSize(fSz);
    EXPECT_EQ(rotY.x, 4); EXPECT_EQ(rotY.y, 2); EXPECT_EQ(rotY.z, 2);
    ori.rotateX(); // 4x2x2 -> 4x2x2; test with Food (1x1x2)
    ItemOrientation barOri;
    barOri.rotateX(); // 1x1x2 -> 1x2x1 (standing upright!)
    Int3 barUp = barOri.applyToSize(barSz);
    EXPECT_EQ(barUp.x, 1); EXPECT_EQ(barUp.y, 2); EXPECT_EQ(barUp.z, 1);

    // Gravity/support inside 6x8x4 backpack: cannot float at gy=2 with nothing below!
    EXPECT_FALSE(bp.canPlaceAt(0, 2, 0, ItemType::Food, {}));
    int bottomId = bp.placeAt(0, 0, 0, ItemType::Flashlight, {}); // occupies x=[0..2), y=[0..2), z=[0..4)
    ASSERT_GT(bottomId, 0);
    EXPECT_FALSE(bp.isBlockedFromAbove(bottomId));

    // Stack a Food bar directly on top of the Flashlight at gy=2 -> now Flashlight IS blocked from above!
    int topId = bp.placeAt(0, 2, 0, ItemType::Food, {});
    ASSERT_GT(topId, 0);
    EXPECT_TRUE(bp.isBlockedFromAbove(bottomId));
    EXPECT_FALSE(bp.isBlockedFromAbove(topId));

    // Removing the top item unblocks the bottom Flashlight!
    EXPECT_TRUE(bp.removeById(topId));
    EXPECT_FALSE(bp.isBlockedFromAbove(bottomId));

    // Auto-pack fills cleanly and respects 6x8x4 volume limits
    int autoId = bp.tryAutoAdd(ItemType::Water);
    EXPECT_GT(autoId, 0);
    EXPECT_EQ(bp.countType(ItemType::Water), 1);

    // Diegetic backpack: LMB takes unblocked item into hand and returns backpack to back!
    AudioEngine audio;
    GameWorld gw;
    gw.startNewRun(7070ULL);
    int id1 = gw.backpack.placeAt(0, 0, 0, ItemType::Food, {});
    int id2 = gw.backpack.placeAt(0, 1, 0, ItemType::Battery, {});
    gw.syncInventoryCounts();
    gw.toggleBackpackInHands();
    EXPECT_EQ(gw.backpackMode, BackpackMode::InHands);

    // Attempting to consume bottom Food while Battery sits above it must fail!
    gw.hunger = 50.0f;
    EXPECT_FALSE(gw.useInventoryItem(ItemType::Food, audio));
    // Removing top Battery unblocks Food!
    EXPECT_TRUE(gw.backpack.removeById(id2));
    gw.syncInventoryCounts();
    EXPECT_FALSE(gw.backpack.isBlockedFromAbove(id1));
    EXPECT_TRUE(gw.useInventoryItem(ItemType::Food, audio));

    // Place backpack on the ground & verify mode switches cleanly
    EXPECT_TRUE(gw.togglePlaceBackpackOnGround(audio));
    EXPECT_EQ(gw.backpackMode, BackpackMode::OnGround);
    EXPECT_TRUE(gw.togglePlaceBackpackOnGround(audio));
    EXPECT_EQ(gw.backpackMode, BackpackMode::OnBack);

    // 3D world-grid snap places item cleanly on floor snapped to CELL_SIZE (0.05m)
    Vec3 snapped{};
    Vec3 downOrig = {58.0f, 2.2f, 58.0f};
    Vec3 downDir  = {0.0f, -1.0f, 0.0f};
    ASSERT_TRUE(gw.computeWorldGridSnap(downOrig, downDir, ItemType::Food, {}, snapped));
    EXPECT_NEAR(snapped.y, 1.0f, 0.02f);
    EXPECT_NEAR(snapped.x, std::round(snapped.x / Backpack3D::CELL_SIZE) * Backpack3D::CELL_SIZE, 0.001f);
}

TEST(BackSlotMeleeAndCraftingTest, RearStrapSlotBreakingWeaponsAndSurfaceSpearCraft) {
    // 1. Rear 2x30x6 strap slot accepts tall items (>= 20 cells) and rejects short items (< 20 cells)!
    Backpack3D bp;
    EXPECT_EQ(itemBaseGridSize(ItemType::Broom).x, 1);
    EXPECT_EQ(itemBaseGridSize(ItemType::Broom).z, 1);
    EXPECT_EQ(itemBaseGridSize(ItemType::Mop).x, 1);
    EXPECT_EQ(itemBaseGridSize(ItemType::Mop).z, 1);
    EXPECT_EQ(itemBaseGridSize(ItemType::Stick).x, 1);
    EXPECT_EQ(itemBaseGridSize(ItemType::Stick).z, 1);
    EXPECT_TRUE(Backpack3D::isEligibleForBackSlot(ItemType::Broom, {}));
    EXPECT_TRUE(Backpack3D::isEligibleForBackSlot(ItemType::Mop, {}));
    EXPECT_TRUE(Backpack3D::isEligibleForBackSlot(ItemType::Stick, {}));
    EXPECT_TRUE(Backpack3D::isEligibleForBackSlot(ItemType::Spear, {}));

    // Short items must be rejected from the rear strap slot
    EXPECT_FALSE(Backpack3D::isEligibleForBackSlot(ItemType::Knife, {}));      // 1x6x1 (< 20)
    EXPECT_FALSE(Backpack3D::isEligibleForBackSlot(ItemType::Tape, {}));       // 2x1x2 (< 20)
    EXPECT_FALSE(Backpack3D::isEligibleForBackSlot(ItemType::Flashlight, {})); // 2x2x4 (< 20)
    EXPECT_FALSE(bp.canPlaceInBackSlot(0, 0, 0, ItemType::Knife, {}));
    EXPECT_FALSE(bp.canPlaceInBackSlot(0, 0, 0, ItemType::Tape, {}));

    // Rotating Broom horizontally (rotX=1 -> 2x2x30) makes height 2 (< 20) -> rejected!
    ItemOrientation flatOri;
    flatOri.rotX = 1;
    EXPECT_FALSE(Backpack3D::isEligibleForBackSlot(ItemType::Broom, flatOri));

    // Upright Broom & Mop fit cleanly side-by-side inside the 6x30x2 rear strap slot!
    int broomId = bp.tryAutoAdd(ItemType::Broom, 2);
    int mopId = bp.tryAutoAdd(ItemType::Mop, 3);
    ASSERT_GT(broomId, 0);
    ASSERT_GT(mopId, 0);
    ASSERT_NE(bp.findById(broomId), nullptr);
    ASSERT_NE(bp.findById(mopId), nullptr);
    EXPECT_TRUE(bp.findById(broomId)->inBackSlot);
    EXPECT_TRUE(bp.findById(mopId)->inBackSlot);
    EXPECT_FALSE(bp.isBlockedFromAbove(broomId));
    EXPECT_FALSE(bp.isBlockedFromAbove(mopId));

    // 2. RMB-hold rotation changes backpackWorldMatrix cleanly
    AudioEngine audio;
    GameWorld gw;
    gw.startNewRun(9001ULL);
    gw.toggleBackpackInHands();
    EXPECT_EQ(gw.backpackMode, BackpackMode::InHands);
    Mat4 mBefore = gw.backpackWorldMatrix();
    gw.rotateBackpackView(180.0f, 40.0f);
    Mat4 mAfter = gw.backpackWorldMatrix();
    EXPECT_GT(std::abs(gw.backpackViewYaw), 0.5f);
    EXPECT_NE(mBefore.m[0], mAfter.m[0]);
    gw.toggleBackpackInHands(); // Closes backpack and resets rotation

    // 3. Melee combat: Broom/Mop damages robot and breaks after 1..3 hits into Stick!
    gw.player.position = {58.0f, 1.0f, 58.0f};
    gw.player.yaw = 0.0f; // Facing -Z
    gw.player.pitch = 0.0f;
    gw.enemies.clear();
    Enemy targetBot;
    targetBot.pos = {58.0f, 1.0f, 56.2f}; // 1.8m straight ahead (-Z)
    targetBot.hp = 100.0f;
    targetBot.alive = true;
    gw.enemies.push_back(targetBot);

    gw.hasHeldItem = true;
    gw.heldItemType = ItemType::Broom;
    gw.heldItemDurability = 2; // Breaks on 2nd hit
    gw.meleeCooldown = 0.0f;

    EXPECT_TRUE(gw.performMeleeAttack(audio));
    EXPECT_LT(gw.enemies[0].hp, 100.0f);
    EXPECT_EQ(gw.heldItemType, ItemType::Broom);
    EXPECT_EQ(gw.heldItemDurability, 1);

    gw.meleeCooldown = 0.0f;
    EXPECT_TRUE(gw.performMeleeAttack(audio));
    EXPECT_EQ(gw.heldItemType, ItemType::Stick); // Broom head snapped -> transformed into Stick!

    // 4. Surface Crafting: Stick + Tape + Knife placed near each other on a 3D surface crafts Spear!
    gw.hasHeldItem = false;
    gw.worldItems.clear();
    gw.doors.clear();
    // Place all 3 ingredients near each other on the starter room floor in front of player (y=1.0)
    gw.worldItems.push_back({{58.00f, 1.0f, 57.00f}, ItemType::Stick, false, 0, 0, {1, 0, 0}, 0});
    gw.worldItems.push_back({{58.15f, 1.0f, 57.05f}, ItemType::Tape,  false, 0, 0, {}, 0});
    gw.worldItems.push_back({{57.85f, 1.0f, 57.05f}, ItemType::Knife, false, 0, 0, {}, 0});

    // Aim directly down-forward at the Tape at (58.15, 1.025, 57.05) from (58.15, 2.58, 57.55)
    gw.player.position = {58.15f, 1.0f, 57.55f};
    Vec3 toTape = Vec3{58.15f, 1.025f, 57.05f} - gw.player.eyePosition();
    gw.player.yaw = std::atan2(toTape.x, -toTape.z);
    gw.player.pitch = std::atan2(toTape.y, std::hypot(toTape.x, toTape.z));

    gw.updateHover();
    ASSERT_GE(gw.hoveredItemIdx, 0);
    ASSERT_FALSE(gw.availableCrafts.empty());
    EXPECT_EQ(gw.availableCrafts[0].result, ItemType::Spear);

    size_t prevCount = gw.worldItems.size();
    EXPECT_TRUE(gw.performCraft(0, audio));
    EXPECT_TRUE(gw.worldItems[0].pickedUp); // Stick consumed
    EXPECT_TRUE(gw.worldItems[1].pickedUp); // Tape consumed
    EXPECT_TRUE(gw.worldItems[2].pickedUp); // Knife consumed
    ASSERT_EQ(gw.worldItems.size(), prevCount + 1);
    EXPECT_EQ(gw.worldItems.back().type, ItemType::Spear);
    EXPECT_FALSE(gw.worldItems.back().pickedUp);

    // 5. Held-item ground placement preview appears ONLY after pressing RMB (heldPlaceMode)!
    gw.hasHeldItem = true;
    gw.heldPlaceMode = false;
    gw.heldItemType = ItemType::Food;
    gw.heldItemOrient = {};
    gw.hoveredDoorIdx = -1;
    gw.hoveredItemIdx = -1;
    Vec3 downOrig{58.0f, 2.2f, 58.0f};
    Vec3 downDir{0.0f, -1.0f, 0.0f};

    // Before pressing RMB -> NO placement ghost preview on the floor!
    gw.updateCursorHover(downOrig, downDir);
    EXPECT_FALSE(gw.placementPreview.active);

    // Press RMB with item in hand -> enters heldPlaceMode and shows ground placement preview!
    EXPECT_TRUE(gw.handleSecondaryClick(downOrig, downDir, audio));
    EXPECT_TRUE(gw.heldPlaceMode);
    EXPECT_TRUE(gw.placementPreview.active);

    // Click LMB -> places item onto floor and exits heldPlaceMode!
    EXPECT_TRUE(gw.handlePrimaryClick(downOrig, downDir, audio));
    EXPECT_FALSE(gw.hasHeldItem);
    EXPECT_FALSE(gw.heldPlaceMode);
    EXPECT_FALSE(gw.placementPreview.active);
}

TEST(RealisticConsumptionAndFixedHandPoseTest, FixedHandGripWaterDrinkingAndFoodBitingWork) {
    AudioEngine audio;
    GameWorld gw;
    gw.startNewRun(4242ULL);
    gw.player.position = {58.0f, 1.0f, 58.0f};
    gw.player.yaw = 0.0f;
    gw.player.pitch = 0.0f;
    gw.worldItems.clear();
    gw.doors.clear();
    PlayerInput idle;

    // 1. Rotating placement orientation NEVER rotates the organic fixed grip in the player's hand!
    gw.hasHeldItem = true;
    gw.heldItemType = ItemType::Flashlight;
    gw.heldItemOrient = {};
    gw.heldPlaceMode = false;
    Mat4 handBefore = gw.heldItemWorldMatrix();
    gw.rotateActiveItem(1); // Ignored when !heldPlaceMode
    EXPECT_EQ(gw.heldItemOrient.rotY, 0);

    gw.heldPlaceMode = true;
    gw.rotateActiveItem(1); // Rotates placement ghost orient, NOT hand pose!
    EXPECT_EQ(gw.heldItemOrient.rotY, 1);
    Mat4 handAfter = gw.heldItemWorldMatrix();
    for (int i = 0; i < 16; ++i) {
        EXPECT_NEAR(handBefore.m[i], handAfter.m[i], 1e-5f);
    }
    gw.heldPlaceMode = false;

    // 2. Water Bottle: Hold LMB -> cap unscrews, bottle tilts, pours water droplets, drains fill & restores thirst slowly!
    gw.hasHeldItem = true;
    gw.heldItemType = ItemType::Water;
    gw.heldItemDurability = 100;
    gw.resetHeldConsumableState(true);
    gw.thirst = 30.0f;
    gw.particles.clear();
    gw.consumeLmbHeld = true;

    bool sawCapUnscrew = false;
    bool sawPouringAndDroplets = false;
    for (int f = 0; f < 100; ++f) { // ~1.67s -> unscrews + drinks ~35% of bottle
        gw.update(idle, false, cfg::FIXED_DT, audio);
        if (gw.consumeOpenProgress > 0.5f && gw.consumeCapSpin > 4.0f) sawCapUnscrew = true;
        if (gw.consumePouring && !gw.particles.empty()) sawPouringAndDroplets = true;
    }
    EXPECT_TRUE(sawCapUnscrew);
    EXPECT_TRUE(sawPouringAndDroplets);
    EXPECT_TRUE(gw.hasHeldItem); // Still partially full!
    EXPECT_LT(gw.consumeRemaining, 0.85f);
    EXPECT_GT(gw.consumeRemaining, 0.25f);
    EXPECT_GT(gw.thirst, 35.0f); // Gradually restored thirst!

    // Release LMB midway -> bottle stops pouring, returns upright, cap screws back on, partial fill preserved!
    gw.consumeLmbHeld = false;
    for (int f = 0; f < 90; ++f) {
        gw.update(idle, false, cfg::FIXED_DT, audio);
    }
    EXPECT_FALSE(gw.consumePouring);
    EXPECT_NEAR(gw.consumeTilt, 0.0f, 0.05f);
    EXPECT_NEAR(gw.consumeOpenProgress, 0.0f, 0.05f);
    EXPECT_LT(gw.heldItemDurability, 95);
    EXPECT_GT(gw.heldItemDurability, 20);

    // 3. Ration Bar (Food): Hold LMB -> wrapper peels open, discrete bites spawn crumbs & gradually restore hunger!
    gw.hasHeldItem = true;
    gw.heldItemType = ItemType::Food;
    gw.heldItemDurability = 100;
    gw.resetHeldConsumableState(true);
    gw.hunger = 30.0f;
    gw.particles.clear();
    gw.consumeLmbHeld = true;

    bool sawWrapperOpen = false;
    bool sawCrumbBurst = false;
    for (int f = 0; f < 260; ++f) { // ~4.3s -> peels wrapper + finishes all 5 bites!
        gw.update(idle, false, cfg::FIXED_DT, audio);
        if (gw.consumeOpenProgress > 0.8f) sawWrapperOpen = true;
        if (!gw.particles.empty()) sawCrumbBurst = true;
        if (!gw.hasHeldItem) break;
    }
    // Let residual chew recovery finish smoothly
    for (int f = 0; f < 40; ++f) gw.update(idle, false, cfg::FIXED_DT, audio);

    EXPECT_TRUE(sawWrapperOpen);
    EXPECT_TRUE(sawCrumbBurst);
    EXPECT_FALSE(gw.hasHeldItem); // Ration completely eaten!
    EXPECT_GT(gw.hunger, 55.0f);  // Hunger restored gradually!
}

TEST(GameplayUpgradesTest, ColumnPackingWorldDragBatteryLmbWeaponHotkeysAndSafePeekWork) {
    // 1. Column-first backpack packing: same item types stack vertically so EVERY type stays accessible!
    {
        Backpack3D bp;
        for (int i = 0; i < 3; ++i) EXPECT_GE(bp.tryAutoAdd(ItemType::Food, 100), 0);
        for (int i = 0; i < 3; ++i) EXPECT_GE(bp.tryAutoAdd(ItemType::Battery, 0), 0);
        for (int i = 0; i < 2; ++i) EXPECT_GE(bp.tryAutoAdd(ItemType::Water, 100), 0);
        for (int i = 0; i < 3; ++i) EXPECT_GE(bp.tryAutoAdd(ItemType::Lockpick, 0), 0);

        EXPECT_GE(bp.findFirstAccessible(ItemType::Food), 0);
        EXPECT_GE(bp.findFirstAccessible(ItemType::Battery), 0);
        EXPECT_GE(bp.findFirstAccessible(ItemType::Water), 0);
        EXPECT_GE(bp.findFirstAccessible(ItemType::Lockpick), 0);

        // Verify stacked Food items share the same (gx, gz) column!
        std::vector<const PackedItem*> foods;
        for (const auto& it : bp.items) {
            if (it.type == ItemType::Food) foods.push_back(&it);
        }
        ASSERT_EQ(foods.size(), 3u);
        EXPECT_EQ(foods[0]->gx, foods[1]->gx);
        EXPECT_EQ(foods[0]->gz, foods[1]->gz);
        EXPECT_EQ(foods[0]->gx, foods[2]->gx);
        EXPECT_EQ(foods[0]->gz, foods[2]->gz);
    }

    // 2. Fixed vs Random seed switching & Config settings
    {
        GameWorld gw;
        gw.settings.fixedSeed = 0x12345678ULL;
        gw.settings.useRandomSeed = false;
        EXPECT_EQ(gw.nextRunSeed(), 0x12345678ULL);
        EXPECT_EQ(gw.nextRunSeed(), 0x12345678ULL);

        gw.settings.useRandomSeed = true;
        uint64_t r1 = gw.nextRunSeed();
        uint64_t r2 = gw.nextRunSeed();
        EXPECT_NE(r1, r2);
    }

    // 3. LMB Battery recharge, Accessible Weapon Hotkeys, and RMB World-Item Dragging
    {
        GameWorld gw;
        gw.startNewRun(42ULL);
        AudioEngine audio;

        // LMB uses Battery when held in hand
        gw.inventory.hasFlashlight = true;
        gw.inventory.flashlightBattery = 35.0f;
        gw.hasHeldItem = true;
        gw.heldItemType = ItemType::Battery;
        gw.heldPlaceMode = false;
        // Aim South (+Z, blank wall, not hovering North cabinet doors or West table items!)
        gw.player.yaw = PI;
        gw.player.pitch = 0.0f;
        gw.player.position = {58.0f, 1.0f, 58.0f};
        Vec3 ro = gw.player.eyePosition();
        Vec3 rd = gw.player.forwardDir();
        gw.updateHover();
        EXPECT_TRUE(gw.handlePrimaryClick(ro, rd, audio));
        EXPECT_FALSE(gw.hasHeldItem);
        EXPECT_GT(gw.inventory.flashlightBattery, 75.0f);

        // Accessible weapon hotkeys: unblocked Knife equips on slot 0; blocked Knife is NOT accessible!
        gw.backpack.clear();
        int knifeId = gw.backpack.placeAt(0, 0, 0, ItemType::Knife, {0, 0, 0});
        ASSERT_GE(knifeId, 0);
        auto slots = gw.getAccessibleWeaponSlots();
        ASSERT_EQ(slots.size(), 1u);
        EXPECT_EQ(slots[0], ItemType::Knife);
        EXPECT_TRUE(gw.equipWeaponHotkey(0, audio));
        EXPECT_TRUE(gw.hasHeldItem);
        EXPECT_EQ(gw.heldItemType, ItemType::Knife);
        // Pressing hotkey again stows Knife back into backpack
        EXPECT_TRUE(gw.equipWeaponHotkey(0, audio));
        EXPECT_FALSE(gw.hasHeldItem);

        // Place an item directly on top of the Knife so it is blocked from above -> hotkey must NOT expose it!
        gw.backpack.clear();
        ASSERT_GE(gw.backpack.placeAt(0, 0, 0, ItemType::Knife, {0, 0, 0}), 0);
        ASSERT_GE(gw.backpack.placeAt(0, 6, 0, ItemType::Food, {0, 0, 0}), 0);
        EXPECT_TRUE(gw.getAccessibleWeaponSlots().empty());
        EXPECT_FALSE(gw.equipWeaponHotkey(0, audio));

        // RMB dragging a grounded world item across the 3D grid!
        gw.worldItems.clear();
        Vec3 origPos{58.0f, 1.0f, 57.0f};
        gw.worldItems.push_back({origPos, ItemType::Tape, false, 0, 0, {}, 0});
        gw.player.position = {58.0f, 1.0f, 58.0f};
        gw.player.yaw = 0.0f;   // Facing -Z toward (58, 1, 57)
        gw.player.pitch = -0.95f;
        gw.updateHover();
        ASSERT_EQ(gw.hoveredItemIdx, 0);
        EXPECT_TRUE(gw.handleSecondaryClick(gw.player.eyePosition(), gw.player.forwardDir(), audio));
        EXPECT_TRUE(gw.draggingItem);
        EXPECT_TRUE(gw.dragFromWorld);
        EXPECT_EQ(gw.dragItemType, ItemType::Tape);
        // Rotate & place on a shifted grid spot with LMB
        gw.rotateActiveItem(1);
        Vec3 newDir = normalize(Vec3{0.25f, -0.75f, -0.62f});
        EXPECT_TRUE(gw.handlePrimaryClick(gw.player.eyePosition(), newDir, audio));
        EXPECT_FALSE(gw.draggingItem);
        EXPECT_FALSE(gw.dragFromWorld);
        // Verify new placed Tape exists in worldItems at a shifted position
        bool foundMoved = false;
        for (const auto& wi : gw.worldItems) {
            if (!wi.pickedUp && wi.type == ItemType::Tape && length(wi.pos - origPos) > 0.05f) {
                foundMoved = true;
                break;
            }
        }
        EXPECT_TRUE(foundMoved);
    }

    // 4. Crouch & Q/E Corner Peek: camera shifts around corner, detectionEyePosition stays behind cover,
    //    so enemy around the corner does NOT get triggered!
    {
        GameWorld gw;
        gw.startNewRun(42ULL);
        AudioEngine audio;

        // Place player inside starter room just west of the open doorway wall corner (x=60.35, z=56.6)
        // Wall at x=61..62 is SOLID at z=56..57, doorway is at z=58!
        // Facing North (-Z, yaw=0) or East (+X, yaw=+PI/2):
        // Let's stand at (60.4, 1.0, 56.9) facing East (+X, yaw=+PI/2) so rightDir = +Z (toward open doorway z=58)!
        gw.doors[0].locked = false;
        gw.doors[0].angle = 1.6f; // Open starter exit door cleanly
        gw.player.position = {60.45f, 1.0f, 57.55f};
        gw.player.yaw = PI * 0.5f; // Looking East (+X); rightDir = (0, 0, +1) toward open doorway z=58.5!
        gw.player.pitch = 0.0f;

        // Place a patrolling robot in the corridor outside at (64.5, 1.0, 58.5) facing West toward doorway!
        gw.enemies.clear();
        Enemy bot;
        bot.pos = {64.5f, 1.0f, 58.5f};
        bot.dirX = 0; bot.dirZ = 1;
        bot.pendingDirX = 0; bot.pendingDirZ = 1;
        bot.yaw = -PI * 0.5f;
        bot.aiState = EnemyAIState::Patrol;
        bot.alerted = false;
        bot.regX = 0; bot.regZ = 0;
        gw.enemies.push_back(bot);

        // Hold E (leanInput = +1.0 -> lean right toward z=58.05) + crouch!
        PlayerInput peekCrouch;
        peekCrouch.leanInput = 1.0f;
        peekCrouch.crouch = true;

        Vec3 startPos = gw.player.position;
        for (int f = 0; f < 45; ++f) {
            gw.update(peekCrouch, false, cfg::FIXED_DT, audio);
        }

        // Verify crouch lowered height & eye Y
        EXPECT_TRUE(gw.player.crouched);
        EXPECT_NEAR(gw.player.currentHeight, cfg::PLAYER_CROUCH_HEIGHT, 0.02f);
        EXPECT_LT(gw.player.currentEyeY, 1.05f);

        // Verify camera eye shifted sideways (+Z) while body position & detectionEyePosition did NOT move laterally!
        EXPECT_GT(gw.player.eyePosition().z - gw.player.position.z, 0.35f);
        EXPECT_NEAR(gw.player.position.x, startPos.x, 0.01f);
        EXPECT_NEAR(gw.player.position.z, startPos.z, 0.01f);
        EXPECT_NEAR(gw.player.detectionEyePosition().x, gw.player.position.x, 1e-4f);
        EXPECT_NEAR(gw.player.detectionEyePosition().z, gw.player.position.z, 1e-4f);

        // Enemy must NOT trigger on the peeking player because detection collider stayed behind cover!
        ASSERT_GE(gw.enemies.size(), 1u);
        EXPECT_FALSE(gw.enemies[0].alerted);
        EXPECT_EQ(gw.enemies[0].aiState, EnemyAIState::Patrol);
    }

    // 5. Room-in-corridor overlap regression check across 6 seeds:
    //    Verify NO room door or hatch cell sits inside a non-parent corridor!
    {
        std::remove("/tmp/mega_test_defaults.cfg");
    GameSettings cfg = GameSettings::loadOrCreate("/tmp/mega_test_defaults.cfg");
        for (uint64_t seed : {101ULL, 202ULL, 303ULL, 404ULL, 505ULL, 606ULL}) {
            MegaResult res = MegaGenerator::generate(seed, cfg);
            for (const auto& hp : res.hatches) {
                // Every hatch cell is inside a 3x3 room, NEVER inside any corridor segment!
                for (const auto& c : res.corridors) {
                    int cMinX = c.alongX ? std::min(c.x0, c.x1) : c.x0;
                    int cMaxX = c.alongX ? std::max(c.x0, c.x1) : (c.x0 + c.width - 1);
                    int cMinZ = c.alongX ? c.z0 : std::min(c.z0, c.z1);
                    int cMaxZ = c.alongX ? (c.z0 + c.width - 1) : std::max(c.z0, c.z1);
                    bool insideCorridor = (hp.cellX >= cMinX && hp.cellX <= cMaxX &&
                                           hp.cellZ >= cMinZ && hp.cellZ <= cMaxZ);
                    EXPECT_FALSE(insideCorridor);
                }
            }
        }
    }
}
