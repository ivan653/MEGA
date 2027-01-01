#include "game/GameWorld.hpp"
#include "core/Rng.hpp"
#include <algorithm>
#include <cmath>

namespace mega {

AABB WorldPipeHazard::valveBounds() const {
    constexpr float HALF = 0.22f;
    return {
        {valvePos.x - HALF, valvePos.y - HALF, valvePos.z - HALF},
        {valvePos.x + HALF, valvePos.y + HALF, valvePos.z + HALF}
    };
}

void GameWorld::emitAcousticStimulus(const Vec3& pos, float baseRadius,
                                     float loudness, AcousticStimulusKind kind) {
    if (baseRadius <= 0.1f || loudness <= 0.01f) return;
    AcousticStimulus ev;
    ev.pos = pos;
    ev.baseRadius = baseRadius;
    ev.loudness = loudness;
    ev.age = 0.0f;
    ev.maxAge = 2.0f;
    ev.kind = kind;
    if (acousticStimuli.size() >= 64) {
        acousticStimuli.erase(acousticStimuli.begin());
    }
    acousticStimuli.push_back(ev);
}

float GameWorld::querySteamAcousticMasking(const Vec3& pos) const {
    float bestMask = 0.0f;
    for (const auto& hz : pipeHazards) {
        if (!hz.active || hz.kind != PipeHazardKind::SteamLeak) continue;
        float r = std::max(0.5f, hz.soundMaskRadius);
        float dSq = lengthSq(pos - hz.leakPos);
        if (dSq >= r * r) continue;
        float d = std::sqrt(dSq);
        // Strong masking (up to 0.85) near the steam jet, fading smoothly to 0 at soundMaskRadius
        float factor = (1.0f - d / r);
        float mask = clampf(0.85f * std::pow(factor, 0.75f), 0.0f, 0.85f);
        bestMask = std::max(bestMask, mask);
    }
    return bestMask;
}

float GameWorld::effectiveAcousticRadius(const AcousticStimulus& ev, const Vec3& listenerPos) const {
    float srcMask = querySteamAcousticMasking(ev.pos);
    float dstMask = querySteamAcousticMasking(listenerPos);
    float combinedMask = std::max(srcMask, dstMask);
    return ev.baseRadius * (1.0f - combinedMask);
}

bool GameWorld::togglePipeValve(int hazardIdx, AudioEngine& audio) {
    if (hazardIdx < 0 || hazardIdx >= static_cast<int>(pipeHazards.size())) return false;
    auto& hz = pipeHazards[hazardIdx];
    if (!hz.hasValve) return false;

    bool newActive = !hz.active;
    hz.active = newActive;
    hz.valveAngle += newActive ? -PI : PI;
    audio.play3D(SoundId::ValveCreak, hz.valvePos, 0.90f, 0.5f, 0.5f);
    emitAcousticStimulus(hz.valvePos, hz.isMasterValve ? 15.0f : 11.0f,
                         hz.isMasterValve ? 0.90f : 0.75f, AcousticStimulusKind::ValveCreak);

    if (hz.isMasterValve && hz.circuitId != 0) {
        int affected = 0;
        for (auto& other : pipeHazards) {
            if (other.circuitId == hz.circuitId) {
                other.active = newActive;
                affected++;
            }
        }
        const char* kindName = (hz.kind == PipeHazardKind::GasLeak) ? "GAS" : "STEAM";
        char buf[64];
        std::snprintf(buf, sizeof(buf), "BOILER %s MAIN %s (%d LINES)",
                      kindName, newActive ? "OPENED" : "SHUT OFF", affected);
        hudNoticeText = buf;
    } else {
        hudNoticeText = newActive ? "BRANCH VALVE OPENED" : "BRANCH VALVE CLOSED";
    }
    hudNoticeTimer = 2.2f;
    return true;
}

void GameWorld::updatePipeHazards(float dt, AudioEngine& audio) {
    // Age and prune acoustic stimuli
    for (auto& ev : acousticStimuli) {
        ev.age += dt;
    }
    acousticStimuli.erase(
        std::remove_if(acousticStimuli.begin(), acousticStimuli.end(),
                       [](const AcousticStimulus& ev) { return ev.age >= ev.maxAge; }),
        acousticStimuli.end());

    if (playerCoughTimer > 0.0f) playerCoughTimer = std::max(0.0f, playerCoughTimer - dt);
    if (playerSteamBurnTimer > 0.0f) playerSteamBurnTimer = std::max(0.0f, playerSteamBurnTimer - dt);

    playerInGasCloud = false;
    playerInSteamMaskZone = false;

    Vec3 pBody = player.position + Vec3{0.0f, player.currentHeight * 0.55f, 0.0f};
    Vec3 pEye = player.eyePosition();
    Rng pRng(baseSeed ^ static_cast<uint64_t>(particles.size() * 2654435761ULL + pipeHazards.size() * 17ULL));

    for (auto& hz : pipeHazards) {
        if (!hz.active) continue;

        float distSq = lengthSq(pBody - hz.leakPos);
        if (distSq > 36.0f * 36.0f) continue;

        // Visual steam/gas cloud particles when within 26m of player
        hz.particleTimer -= dt;
        if (hz.particleTimer <= 0.0f && distSq < 26.0f * 26.0f && particles.size() < 420) {
            bool isDenseBarrier = (hz.kind == PipeHazardKind::GasLeak && hz.hazardRadius >= 2.8f);
            hz.particleTimer = (hz.kind == PipeHazardKind::SteamLeak) ? 0.07f
                             : (isDenseBarrier ? 0.05f : 0.14f);
            Particle pt;
            Vec3 jitter{(pRng.nextFloat() - 0.5f) * (isDenseBarrier ? 0.90f : 0.30f),
                        (pRng.nextFloat() - 0.5f) * (isDenseBarrier ? 0.50f : 0.20f),
                        (pRng.nextFloat() - 0.5f) * (isDenseBarrier ? 0.90f : 0.30f)};
            pt.pos = hz.leakPos + jitter;
            if (hz.kind == PipeHazardKind::SteamLeak) {
                pt.vel = hz.leakDir * (2.1f + pRng.nextFloat() * 1.0f) + jitter * 1.1f;
                pt.life = 0.72f + pRng.nextFloat() * 0.35f;
                pt.color = {0.72f, 0.78f, 0.84f};
                pt.size = 0.40f + pRng.nextFloat() * 0.20f;
                pt.gravity = -0.18f;
            } else {
                pt.vel = hz.leakDir * (isDenseBarrier ? (1.05f + pRng.nextFloat() * 0.45f)
                                                      : (0.45f + pRng.nextFloat() * 0.32f))
                       + Vec3{jitter.x * 0.35f, 0.0f, jitter.z * 0.35f};
                pt.life = isDenseBarrier ? (2.10f + pRng.nextFloat() * 0.70f)
                                         : (1.30f + pRng.nextFloat() * 0.55f);
                pt.color = isDenseBarrier ? Vec3{0.44f, 0.68f, 0.20f} : Vec3{0.48f, 0.66f, 0.24f};
                pt.size = isDenseBarrier ? (0.95f + pRng.nextFloat() * 0.35f)
                                         : (0.48f + pRng.nextFloat() * 0.22f);
                pt.gravity = isDenseBarrier ? 0.05f : 0.12f;
            }
            pt.sprite = SpriteType::SteamPuff;
            particles.push_back(pt);
        }

        if (hz.kind == PipeHazardKind::SteamLeak) {
            // Loud steam hiss masks footsteps within soundMaskRadius (horizontal + vertical reach)
            if (distSq <= hz.soundMaskRadius * hz.soundMaskRadius) {
                playerInSteamMaskZone = true;
            }
            hz.audioTimer -= dt;
            if (hz.audioTimer <= 0.0f && distSq < 20.0f * 20.0f) {
                hz.audioTimer = 0.42f;
                audio.play3D(SoundId::SteamHiss, hz.leakPos, 0.80f);
            }
            // Capsule/jet collision extruded along leakDir down to floor so overhead steam ACTUALLY burns standing players!
            Vec3 jetDir = normalize(hz.leakDir);
            float jetLen = 3.8f;
            Vec3 toBody = pBody - hz.leakPos;
            float proj = clampf(dot(toBody, jetDir), 0.0f, jetLen);
            Vec3 closestPt = hz.leakPos + jetDir * proj;
            float jetDistSq = lengthSq(pBody - closestPt);
            float burnR = 1.05f;
            if (!godMode && jetDistSq <= burnR * burnR) {
                health = std::max(0.0f, health - 14.0f * dt);
                damageFlash = std::max(damageFlash, 0.55f);
                if (playerSteamBurnTimer <= 0.0f) {
                    playerSteamBurnTimer = 0.65f;
                    audio.play(SoundId::PlayerHurt, 0.75f);
                    hudNoticeText = "STEAM BURN!";
                    hudNoticeTimer = 1.1f;
                }
                if (health <= 0.0f) gameOver = true;
            }
        } else {
            // GasLeak: floor-projected cylinder haze drains oxygen and triggers loud coughing (alerts fauna/Blind Predator)
            float hdx = pBody.x - hz.leakPos.x;
            float hdz = pBody.z - hz.leakPos.z;
            float horizDistSq = hdx * hdx + hdz * hdz;
            bool inVerticalBand = (pBody.y <= hz.leakPos.y + 0.8f && pBody.y >= hz.leakPos.y - 4.0f);
            if (inVerticalBand && horizDistSq <= hz.hazardRadius * hz.hazardRadius) {
                playerInGasCloud = true;
                if (!godMode) {
                    oxygen = std::max(0.0f, oxygen - 18.0f * dt);
                    if (oxygen <= 0.0f) {
                        health = std::max(0.0f, health - 10.0f * dt);
                        damageFlash = std::max(damageFlash, 0.45f);
                        if (health <= 0.0f) gameOver = true;
                    }
                    if (playerCoughTimer <= 0.0f) {
                        playerCoughTimer = 1.85f;
                        audio.play(SoundId::PlayerCough, 0.90f);
                        // Coughing is loud and carries far unless masked by nearby steam!
                        emitAcousticStimulus(pEye, 16.0f, 0.95f, AcousticStimulusKind::Cough);
                        hudNoticeText = hz.hasValve ? "TOXIC GAS - SHUT OFF VALVE" : "TOXIC GAS";
                        hudNoticeTimer = 1.5f;
                    }
                }
            }
        }
    }

    // Regenerate oxygen smoothly when outside gas clouds
    if (!playerInGasCloud && oxygen < 100.0f) {
        oxygen = std::min(100.0f, oxygen + 12.0f * dt);
    }
}

} // namespace mega
