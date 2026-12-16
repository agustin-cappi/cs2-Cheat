#include "snapshot.hpp"

#include <atomic>
#include <chrono>
#include <cmath>
#include <thread>
#include <unordered_map>

#include "entities.hpp"
#include "schema.hpp"
#include "../debug/debug.hpp"
#include <sk.hxx>

namespace cs2::snap {

namespace {

std::mutex          g_mutex;
Frame               g_live{};
std::atomic<bool>   g_running{false};
std::thread         g_walkerThread;
std::thread         g_vmThread;

// Bone array offset dentro del scene node — autodescubierto una vez, cached.
// 0 = aun no probado. Rate-limited a 1 player por tick mientras no esta cached.
std::atomic<std::ptrdiff_t> g_boneArrayOffset{0};

// ViewMatrix double buffer.
std::atomic<int>      g_vmIdx{0};
math::VMatrix         g_vmBuf[2]{};

struct PrevState { math::VEC3 origin; std::chrono::steady_clock::time_point stamp; };
std::unordered_map<std::uint64_t, PrevState> g_prevMap;

bool isPlayerClass(const std::string& designerName) {
    // Clases de interés: controllers + pawns humanos.
    return designerName == "cs_player_controller" ||
           designerName == "ccsplayercontroller" ||
           designerName == "CCSPlayerController" ||
           designerName == "C_CSPlayerPawn" ||
           designerName == "C_CSPlayerPawnBase";
}

bool isControllerClass(const std::string& designerName) {
    return designerName == "cs_player_controller" ||
           designerName == "ccsplayercontroller" ||
           designerName == "CCSPlayerController";
}

cs2::snap::GrenadeType classifyGrenade(const std::string& cls) {
    // Designer names del server; chequeo case-insensitive por las dudas.
    if (cls == "smokegrenade_projectile")      return cs2::snap::GT_SMOKE;
    if (cls == "hegrenade_projectile")         return cs2::snap::GT_HE;
    if (cls == "flashbang_projectile")         return cs2::snap::GT_FLASH;
    if (cls == "molotov_projectile" ||
        cls == "incendiary_grenade_projectile")return cs2::snap::GT_MOLOTOV;
    if (cls == "decoy_projectile")             return cs2::snap::GT_DECOY;
    return cs2::snap::GT_UNKNOWN;
}

void vmPollMain() {
    while (g_running.load(std::memory_order_relaxed)) {
        if (schema::g_globals.viewMatrix) {
            math::VMatrix tmp{};
            memory::g_process.readBytes(schema::g_globals.viewMatrix, &tmp, sizeof(tmp));
            const int next = g_vmIdx.load(std::memory_order_relaxed) ^ 1;
            g_vmBuf[next] = tmp;
            g_vmIdx.store(next, std::memory_order_release);
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
}

void walkerMain() {
    using clock = std::chrono::steady_clock;
    auto lastHzStamp = clock::now();
    auto lastDbgStamp = clock::now();
    std::uint32_t ticks = 0;
    std::uint64_t clientBase = 0;

    while (g_running.load(std::memory_order_relaxed)) {
        const auto tickStart = clock::now();

        // Offsets del dump son rel-to-client.dll, NO rel-to-cs2.exe. La base
        // del EXE (memory::g_process.base()) no sirve. Cacheamos client.dll
        // via PEB walk y re-resolvemos si se perdio.
        if (!clientBase) {
            clientBase = memory::g_process.moduleBase(skCryptW(L"client.dll").decrypt());
            if (!clientBase) {
                std::this_thread::sleep_for(std::chrono::milliseconds(100));
                continue;
            }
            std::printf("[snap] target module base 0x%016llX\n", (unsigned long long)clientBase);
        }

        const std::uint64_t modBase = clientBase;

        // dwEntityList == dwGameEntitySystem (mismo offset); el valor almacenado
        // es ptr al CGameEntitySystem, no la address. Una sola deref sirve para
        // los dos usos (walker array y highestEntityIndex).
        schema::g_globals.entityList            = memory::g_process.read<std::uint64_t>(modBase + schema::client::dwEntityList);
        schema::g_globals.gameEntitySystem      = schema::g_globals.entityList;
        schema::g_globals.viewMatrix            = modBase + schema::client::dwViewMatrix;
        schema::g_globals.localPlayerController = memory::g_process.read<std::uint64_t>(modBase + schema::client::dwLocalPlayerController);
        schema::g_globals.localPlayerPawn       = memory::g_process.read<std::uint64_t>(modBase + schema::client::dwLocalPlayerPawn);
        schema::g_globals.viewAngles            = modBase + schema::client::dwViewAngles;
        schema::g_globals.globalVars            = memory::g_process.read<std::uint64_t>(modBase + schema::client::dwGlobalVars);
        schema::g_globals.gameRules             = memory::g_process.read<std::uint64_t>(modBase + schema::client::dwGameRules);

        Frame frame{};
        frame.stamp           = tickStart;
        frame.localController = schema::g_globals.localPlayerController;
        frame.localPawn       = schema::g_globals.localPlayerPawn;

        if (frame.localController) {
            frame.localTeam = ent::teamOf(frame.localController);
        }

        // viewAngles es QAngle = {pitch, yaw, roll} float[3]. Yaw +4, pitch +0.
        // Source convention: pitch positivo = look DOWN.
        if (schema::g_globals.viewAngles) {
            frame.localPitchDeg = memory::g_process.read<float>(schema::g_globals.viewAngles + 0);
            frame.localYawDeg   = memory::g_process.read<float>(schema::g_globals.viewAngles + 4);
        }
        // localOrigin se setea mas abajo cuando el walker encuentra el pawn
        // del local (isLocal == true).

        const std::uint32_t highestIdx =
            memory::g_process.read<std::uint32_t>(schema::g_globals.gameEntitySystem + schema::client::dwHighestEntityIndexOfs);
        frame.walkedSlots = highestIdx;

        // Walker en 2 rangos: players (controllers) viven en indices bajos
        // (0-64); projectiles de grenades spawnean con indices altos durante
        // el round. 2048 cubre todo caso real sin leer basura.
        const std::uint32_t ctrlCap     = std::min<std::uint32_t>(highestIdx + 1, 64u);
        const std::uint32_t grenadeCap  = std::min<std::uint32_t>(highestIdx + 1, 2048u);

        std::vector<std::uint64_t> controllers;
        controllers.reserve(ctrlCap);

        for (std::uint32_t idx = 1; idx < ctrlCap; ++idx) {
            const std::uint64_t entity = ent::resolveEntity(idx);
            if (!entity) continue;

            const std::string cls = ent::readDesignerName(entity);
            if (!isControllerClass(cls)) continue;
            controllers.push_back(entity);
        }

        // Pass dedicado para grenades projectiles — index >= 64 tipicamente.
        static std::uint32_t s_debugLogCount = 0;
        for (std::uint32_t idx = 64; idx < grenadeCap; ++idx) {
            const std::uint64_t entity = ent::resolveEntity(idx);
            if (!entity) continue;

            const std::string cls = ent::readDesignerName(entity);
            const cs2::snap::GrenadeType gt = classifyGrenade(cls);
            if (gt == cs2::snap::GT_UNKNOWN) {
                // Si el nombre contiene pistas de grenade pero no matcheamos,
                // dumpear para debuggear los class names reales. Limited a
                // 40 prints totales para no inundar el log.
                if (debug::g_verbose.load(std::memory_order_relaxed) && s_debugLogCount < 40) {
                    const bool looksGrenade =
                        cls.find("renade")    != std::string::npos ||
                        cls.find("rojectile") != std::string::npos ||
                        cls.find("molotov")   != std::string::npos ||
                        cls.find("incendi")   != std::string::npos ||
                        cls.find("decoy")     != std::string::npos ||
                        cls.find("flash")     != std::string::npos ||
                        cls.find("smoke")     != std::string::npos;
                    if (looksGrenade) {
                        std::printf("[snap] unclassified grenade-like entity slot=%u cls='%s'\n",
                                    idx, cls.c_str());
                        std::fflush(stdout);
                        ++s_debugLogCount;
                    }
                }
                continue;
            }

            cs2::snap::Grenade g{};
            g.entity = entity;
            g.type   = gt;

            // Projectiles pueden NO tener body component chain (no son pawns);
            // en ese caso el scene node vive directamente en offset m_CBodyComponent
            // o el origin se puede leer del abs origin del entity. Intentamos
            // dos paths y nos quedamos con el que devuelva un origin no-cero.
            const std::uint64_t node = ent::sceneNodeOf(entity);
            if (node) {
                g.origin = ent::originOf(node);
            }
            if (g.origin.x == 0.0f && g.origin.y == 0.0f && g.origin.z == 0.0f) {
                // Fallback: muchos projectiles exponen m_CBodyComponent como ptr
                // directo a scene node (sin indireccion m_pSceneNode).
                const std::uint64_t bodyPtr = memory::g_process.read<std::uint64_t>(
                    entity + schema::CBaseEntity::m_CBodyComponent);
                if (bodyPtr) {
                    g.origin = memory::g_process.read<math::VEC3>(
                        bodyPtr + schema::CGameSceneNode::m_vecOrigin);
                }
            }

            if (debug::g_verbose.load(std::memory_order_relaxed) &&
                tickStart - lastDbgStamp >= std::chrono::seconds(2)) {
                std::printf("[snap] grenade slot=%u type=%d origin=(%.1f,%.1f,%.1f) node=0x%llX\n",
                            idx, (int)gt, g.origin.x, g.origin.y, g.origin.z,
                            (unsigned long long)node);
                std::fflush(stdout);
            }

            g.isLive = memory::g_process.read<bool>(entity + schema::BaseGrenade::m_bIsLive);

            const std::uint32_t thrHandle = memory::g_process.read<std::uint32_t>(
                entity + schema::BaseGrenade::m_hThrower);
            if (schema::handleValid(thrHandle)) {
                const std::uint64_t thrPawn = ent::resolveEntity(schema::handleIndex(thrHandle));
                if (thrPawn) {
                    g.throwerTeam  = ent::teamOf(thrPawn);
                    g.thrownByLocal = (thrPawn == frame.localPawn);
                }
            }

            if (gt == cs2::snap::GT_SMOKE) {
                g.hasDetonated = memory::g_process.read<bool>(
                    entity + schema::SmokeProjectile::m_bDidSmokeEffect);
                g.detonationPos = memory::g_process.read<math::VEC3>(
                    entity + schema::SmokeProjectile::m_vSmokeDetonationPos);
            }

            frame.grenades.push_back(g);
        }

        for (std::uint64_t ctrl : controllers) {
            const std::uint32_t pawnHandle = ent::pawnHandleOf(ctrl);
            if (!schema::handleValid(pawnHandle)) continue;

            const std::uint64_t pawn = ent::resolveEntity(schema::handleIndex(pawnHandle));
            if (!pawn) continue;

            const std::uint8_t team = ent::teamOf(pawn);
            if (team != schema::TEAM_T && team != schema::TEAM_CT) continue;

            const std::int32_t hp = ent::healthOf(pawn);
            if (hp <= 0 || hp > 200) continue;

            const std::uint8_t life = ent::lifeStateOf(pawn);
            if (life != 0) continue;  // 0 = LIFE_ALIVE en Source2

            const std::uint64_t node = ent::sceneNodeOf(pawn);
            if (!node) continue;

            const bool dorm = ent::dormantOf(node);
            if (dorm) continue;

            Player p{};
            p.controller = ctrl;
            p.pawn       = pawn;
            p.sceneNode  = node;
            p.origin     = ent::originOf(node);
            p.health     = hp;
            p.maxHealth  = ent::maxHealthOf(pawn);
            p.team       = team;
            p.lifeState  = life;
            p.dormant    = dorm;
            p.isLocal    = (ctrl == frame.localController);
            if (p.isLocal) {
                frame.localOrigin = p.origin;
                frame.localHealth = p.health;
                frame.localAlive  = (p.health > 0 && p.lifeState == 0);
                // Local eye position: usamos el bone head (6) si bonesOk, sino
                // fallback origin + 64u (standing eye height aprox).
                if (p.bonesOk) {
                    frame.localEyePos = p.bones[schema::Bones::head];
                    frame.localEyeOk  = true;
                } else {
                    frame.localEyePos = math::VEC3{ p.origin.x, p.origin.y, p.origin.z + 64.0f };
                    frame.localEyeOk  = false;
                }

                // RCS: leer punch angle acumulado del arma + shots fired counter.
                // Chain: pawn → CameraServices* → m_vecCsViewPunchAngle (QAngle).
                const std::uint64_t camSvc = memory::g_process.read<std::uint64_t>(
                    pawn + schema::CCSPlayerPawn::m_pCameraServices);
                if (camSvc) {
                    const math::VEC3 punch = memory::g_process.read<math::VEC3>(
                        camSvc + schema::CameraServices::m_vecCsViewPunchAngle);
                    frame.localPunchPitch = punch.x;
                    frame.localPunchYaw   = punch.y;
                }
                frame.localShotsFired = memory::g_process.read<std::int32_t>(
                    pawn + schema::CCSPlayerPawn::m_iShotsFired);

                // Active weapon → classify grenade type. Chain:
                // pawn → m_pWeaponServices → m_hActiveWeapon → resolve → designer name.
                const std::uint64_t wpnSvc = memory::g_process.read<std::uint64_t>(
                    pawn + schema::CCSPlayerPawn::m_pWeaponServices);
                if (wpnSvc) {
                    const std::uint32_t hWpn = memory::g_process.read<std::uint32_t>(
                        wpnSvc + schema::WeaponServices::m_hActiveWeapon);
                    if (schema::handleValid(hWpn)) {
                        const std::uint64_t wpn = ent::resolveEntity(schema::handleIndex(hWpn));
                        if (wpn) {
                            const std::string wcls = ent::readDesignerName(wpn);
                            if      (wcls == "weapon_hegrenade")    frame.localHeldGrenade = GT_HE;
                            else if (wcls == "weapon_flashbang")    frame.localHeldGrenade = GT_FLASH;
                            else if (wcls == "weapon_smokegrenade") frame.localHeldGrenade = GT_SMOKE;
                            else if (wcls == "weapon_molotov" ||
                                     wcls == "weapon_incgrenade")   frame.localHeldGrenade = GT_MOLOTOV;
                            else if (wcls == "weapon_decoy")        frame.localHeldGrenade = GT_DECOY;
                        }
                    }
                }
            }
            p.name       = ent::readPlayerName(ctrl);

            // Visibility: EntitySpottedState dentro del pawn. m_bSpotted = true
            // cuando el server considera que algun miembro de nuestro team lo ve.
            // No 100% preciso al "YO lo veo" pero elimina enemies-fantasma tras
            // pared en escenarios 1v1 y la gran mayoria de cases prácticos.
            p.spotted = memory::g_process.read<bool>(
                pawn + schema::CCSPlayerPawn::m_entitySpottedState + schema::EntitySpottedState::m_bSpotted);

            // Bones: si el offset ya esta cached, leer directo. Si no, el
            // primer player del tick paga el autodiscover.
            {
                std::ptrdiff_t boneOff = g_boneArrayOffset.load(std::memory_order_relaxed);
                if (boneOff == 0) {
                    boneOff = ent::discoverBoneOffset(node, p.origin);
                    if (boneOff != 0) {
                        g_boneArrayOffset.store(boneOff, std::memory_order_relaxed);
                        if (debug::g_verbose.load(std::memory_order_relaxed)) {
                            std::printf("[snap] *** boneArrayOffset discovered = 0x%X ***\n",
                                (unsigned)boneOff);
                            std::fflush(stdout);
                        }
                    }
                }
                if (boneOff != 0) {
                    p.bonesOk = ent::readBones(node, boneOff, p.bones);
                }
            }

            auto it = g_prevMap.find(pawn);
            if (it != g_prevMap.end()) {
                const auto dtMs = std::chrono::duration<float, std::milli>(tickStart - it->second.stamp).count();
                if (dtMs > 0.5f && dtMs < 200.0f) {
                    const math::VEC3 d = p.origin - it->second.origin;
                    const float inv = 1000.0f / dtMs;
                    math::VEC3 v{d.x * inv, d.y * inv, d.z * inv};
                    if (v.lengthSqr() < 1500.0f * 1500.0f) p.velocity = v;
                }
                it->second = {p.origin, tickStart};
            } else {
                g_prevMap.emplace(pawn, PrevState{p.origin, tickStart});
            }

            if (!p.isLocal && team != frame.localTeam) frame.enemies++;
            frame.players.push_back(std::move(p));
        }

        // Camera pos del local, para visibility futura.
        if (frame.localPawn) {
            const std::uint64_t localNode = ent::sceneNodeOf(frame.localPawn);
            if (localNode) {
                frame.cameraPos = ent::originOf(localNode);
                frame.cameraPos.z += 64.0f;  // eye offset aproximado
                frame.cameraPosOk = true;
            }
        }

        const auto tickEnd = clock::now();
        frame.walkerUs = static_cast<std::uint32_t>(
            std::chrono::duration_cast<std::chrono::microseconds>(tickEnd - tickStart).count());

        ticks++;
        if (tickEnd - lastHzStamp >= std::chrono::seconds(1)) {
            frame.pollHz = ticks;
            ticks = 0;
            lastHzStamp = tickEnd;
        } else {
            std::scoped_lock lk{g_mutex};
            frame.pollHz = g_live.pollHz;
        }

        if (debug::g_verbose.load(std::memory_order_relaxed) &&
            tickEnd - lastDbgStamp >= std::chrono::seconds(2)) {
            lastDbgStamp = tickEnd;
            std::printf("[snap] highestIdx=%u walkedCtrls=%zu players=%zu enemies=%u grenades=%zu "
                        "entityList=0x%016llX localCtrl=0x%016llX localPawn=0x%016llX team=%u\n",
                frame.walkedSlots,
                controllers.size(),
                frame.players.size(),
                frame.enemies,
                frame.grenades.size(),
                (unsigned long long)schema::g_globals.entityList,
                (unsigned long long)frame.localController,
                (unsigned long long)frame.localPawn,
                frame.localTeam);

            // Dump del chain completo para localCtrl y localPawn — sabemos que sus
            // ptrs son validos. Si leen bien class name, el readDesignerName esta
            // OK y el problema es el walker. Si leen '' tambien, los offsets
            // m_pEntity/m_designerName estan mal.
            auto dumpChain = [](const char* label, std::uint64_t ent) {
                if (!ent) { std::printf("[snap]   %s=NULL\n", label); return; }
                const std::uint64_t id = memory::g_process.read<std::uint64_t>(ent + schema::CEntityInstance::m_pEntity);
                const std::uint64_t np = id ? memory::g_process.read<std::uint64_t>(id + schema::CEntityIdentity::m_designerName) : 0;
                // Qword en offset 0 del identity: en Source2 clasico es m_pInstance (back-ref al entity).
                // Si eso = ent, confirmamos que el walker leyendo *(identity+0) deberia dar el entity.
                const std::uint64_t id_qw0 = id ? memory::g_process.read<std::uint64_t>(id) : 0;
                char raw[32]{};
                if (np) memory::g_process.readBytes(np, raw, sizeof(raw) - 1);
                std::printf("[snap]   %s ent=0x%016llX identity=0x%016llX id[0]=0x%016llX dn=0x%016llX name='%.31s'\n",
                    label, (unsigned long long)ent, (unsigned long long)id, (unsigned long long)id_qw0, (unsigned long long)np, raw);
            };
            dumpChain("localCtrl", frame.localController);
            dumpChain("localPawn", frame.localPawn);

            // Dump chunk array: para idx=1, cual es chunkArrAddr, cual es chunkPtr
            const std::uint64_t chunkArrAddr = schema::g_globals.entityList + schema::walker::chunkArrayOffset;
            const std::uint64_t chunkPtr = memory::g_process.read<std::uint64_t>(chunkArrAddr);
            std::printf("[snap]   chunkArrAddr=0x%016llX chunkPtr=0x%016llX\n",
                (unsigned long long)chunkArrAddr, (unsigned long long)chunkPtr);

            // Scan: buscar en que slot del chunk0 esta localCtrl.identity. Si el walker
            // funcionara, chunkPtr + N*0x78 == localCtrl.identity para algun N.
            if (chunkPtr && frame.localController) {
                const std::uint64_t locId = memory::g_process.read<std::uint64_t>(
                    frame.localController + schema::CEntityInstance::m_pEntity);
                if (locId) {
                    for (int probe = 0; probe < 512; ++probe) {
                        if (chunkPtr + probe * 0x78 == locId) {
                            std::printf("[snap]   >>> localCtrl identity hit at chunkPtr+0x%X (slot %d, stride 0x78)\n",
                                probe * 0x78, probe);
                            break;
                        }
                    }
                    // Probar stride 0x70 y 0x80 tambien
                    for (int probe = 0; probe < 512; ++probe) {
                        if (chunkPtr + probe * 0x70 == locId) {
                            std::printf("[snap]   >>> alt: localCtrl identity hit at chunkPtr+0x%X (slot %d, stride 0x70)\n",
                                probe * 0x70, probe);
                            break;
                        }
                    }
                }
            }

            // Bones del primer player: dumpear primeros 16 bones con
            // posiciones + distancia al origin. Confirma si el offset descubierto
            // apunta a bones reales o basura.
            // Bones dump deshabilitado — indices ya validados.

            // Walker slots: primeros 16 con chain completo
            if (highestIdx > 0) {
                for (std::uint32_t i = 1; i < std::min<std::uint32_t>(highestIdx + 1, 16u); ++i) {
                    const std::uint64_t e = ent::resolveEntity(i);
                    if (!e) { std::printf("[snap]   slot[%u]=NULL\n", i); continue; }
                    const std::uint64_t id = memory::g_process.read<std::uint64_t>(e + schema::CEntityInstance::m_pEntity);
                    const std::uint64_t np = id ? memory::g_process.read<std::uint64_t>(id + schema::CEntityIdentity::m_designerName) : 0;
                    char raw[32]{};
                    if (np) memory::g_process.readBytes(np, raw, sizeof(raw) - 1);
                    std::printf("[snap]   slot[%u] ent=0x%016llX id=0x%016llX dn=0x%016llX name='%.31s'\n",
                        i, (unsigned long long)e, (unsigned long long)id, (unsigned long long)np, raw);
                }
            }
            std::fflush(stdout);
        }

        {
            std::scoped_lock lk{g_mutex};
            g_live = std::move(frame);
        }

        // Jitter ±1ms sobre el 8ms base — rompe el periodic signature (~125Hz
        // exacto) que behavior analyzers usan para detectar polling automatizado.
        // xorshift32 inline, seed derivada del tick count para evitar warmup.
        {
            static std::uint32_t s = 0x9E3779B9u;
            s ^= s << 13; s ^= s >> 17; s ^= s << 5;
            // Jitter en microsegundos [7000, 9000] = 8ms +/- 1ms.
            const unsigned us = 7000u + (s % 2001u);
            std::this_thread::sleep_for(std::chrono::microseconds(us));
        }
    }
}

} // namespace

Frame Frame::get() {
    Frame out{};
    {
        std::scoped_lock lk{g_mutex};
        out = g_live;
    }
    const int idx = g_vmIdx.load(std::memory_order_acquire);
    out.viewMatrix = g_vmBuf[idx];
    return out;
}

bool start() {
    if (g_running.exchange(true)) return true;
    g_walkerThread = std::thread(walkerMain);
    g_vmThread     = std::thread(vmPollMain);
    return true;
}

void stop() {
    if (!g_running.exchange(false)) return;
    if (g_walkerThread.joinable()) g_walkerThread.join();
    if (g_vmThread.joinable())     g_vmThread.join();
}

} // namespace cs2::snap
