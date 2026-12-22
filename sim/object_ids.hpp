#pragma once

// Geometry Dash 2.2081 object IDs relevant to the deterministic simulator.
// Values are the canonical GJ object IDs used by the level format.

#include <cstdint>

namespace sim::ids {

// ---------------------------------------------------------------------------
// Solid blocks
// ---------------------------------------------------------------------------
inline constexpr int kBlockDefault   = 1;
inline constexpr int kBlockSlope1    = 2;   // 45 deg  "/"
inline constexpr int kBlockSlope2    = 3;   // 45 deg  "\"
inline constexpr int kBlockHalf      = 4;   // half block (hazard band)
inline constexpr int kBlockSmall     = 467; // 0.5x block
inline constexpr int kBlockSmall2    = 468;
inline constexpr int kBlockPillar    = 683;
inline constexpr int kBlockOutline   = 1329;

// ---------------------------------------------------------------------------
// Hazards
// ---------------------------------------------------------------------------
inline constexpr int kSpike         = 8;
inline constexpr int kSpikeShort    = 9;
inline constexpr int kSpikeBig      = 39;
inline constexpr int kSpikeThin     = 103;
inline constexpr int kSpikeCrystal  = 397;
inline constexpr int kSaw           = 88;
inline constexpr int kSawBig        = 89;
inline constexpr int kSawSmall      = 98;
inline constexpr int kSpikesGround  = 1946;

inline bool isHazard(int id) noexcept {
    switch (id) {
        case kSpike: case kSpikeShort: case kSpikeBig: case kSpikeThin:
        case kSpikeCrystal: case kSaw: case kSawBig: case kSawSmall:
        case kSpikesGround:
            return true;
        default:
            return false;
    }
}

// ---------------------------------------------------------------------------
// Slopes (cubes 2-6, 57-60, 68-70, 90-92 are the canonical angle set)
// ---------------------------------------------------------------------------
inline constexpr int kSlope45L   = 2;
inline constexpr int kSlope45R   = 3;
inline constexpr int kSlope30L   = 5;
inline constexpr int kSlope30R   = 6;
inline constexpr int kSlope60L   = 57;
inline constexpr int kSlope60R   = 58;

inline bool isSlope(int id) noexcept {
    switch (id) {
        case 2: case 3: case 4: case 5: case 6:
        case 57: case 58: case 59: case 60:
        case 68: case 69: case 70:
        case 90: case 91: case 92:
            return true;
        default:
            return false;
    }
}

// ---------------------------------------------------------------------------
// Portals (mode / size / speed / gravity / dual / mirror / teleport)
// ---------------------------------------------------------------------------
inline constexpr int kPortalCube      = 12;
inline constexpr int kPortalShip      = 13;
inline constexpr int kPortalBall      = 47;
inline constexpr int kPortalUfo       = 111;
inline constexpr int kPortalWave      = 660;
inline constexpr int kPortalRobot     = 745;
inline constexpr int kPortalSpider    = 1331;
inline constexpr int kPortalSwing     = 1933;
inline constexpr int kPortalMini      = 101;
inline constexpr int kPortalNormal    = 99;
inline constexpr int kPortalGravityUp = 10;
inline constexpr int kPortalGravityDn = 11;
inline constexpr int kPortalMirror    = 45;
inline constexpr int kPortalUnmirror  = 46;
inline constexpr int kPortalDualOn    = 286;
inline constexpr int kPortalDualOff   = 287;
inline constexpr int kPortalTeleport  = 747;

inline constexpr int kSpeedSlow    = 200;
inline constexpr int kSpeedNormal  = 201;
inline constexpr int kSpeedFast    = 202;
inline constexpr int kSpeedFaster  = 203;
inline constexpr int kSpeedFastest = 1334;

inline bool isPortal(int id) noexcept {
    switch (id) {
        case kPortalCube: case kPortalShip: case kPortalBall: case kPortalUfo:
        case kPortalWave: case kPortalRobot: case kPortalSpider: case kPortalSwing:
        case kPortalMini: case kPortalNormal: case kPortalGravityUp:
        case kPortalGravityDn: case kPortalMirror: case kPortalUnmirror:
        case kPortalDualOn: case kPortalDualOff: case kPortalTeleport:
        case kSpeedSlow: case kSpeedNormal: case kSpeedFast: case kSpeedFaster:
        case kSpeedFastest:
            return true;
        default:
            return false;
    }
}

// ---------------------------------------------------------------------------
// Orbs
// ---------------------------------------------------------------------------
inline constexpr int kOrbYellow = 36;
inline constexpr int kOrbPink   = 141;
inline constexpr int kOrbRed    = 1333;
inline constexpr int kOrbBlue   = 84;
inline constexpr int kOrbGreen  = 1022;
inline constexpr int kOrbBlack  = 1330;
inline constexpr int kOrbDashOrange = 1704;
inline constexpr int kOrbDashBlack  = 1751;
inline constexpr int kOrbSpider     = 1594;
inline constexpr int kOrbToggle     = 1595;

inline bool isOrb(int id) noexcept {
    switch (id) {
        case kOrbYellow: case kOrbPink: case kOrbRed: case kOrbBlue:
        case kOrbGreen: case kOrbBlack: case kOrbDashOrange:
        case kOrbDashBlack: case kOrbSpider: case kOrbToggle:
            return true;
        default:
            return false;
    }
}

// ---------------------------------------------------------------------------
// Pads
// ---------------------------------------------------------------------------
inline constexpr int kPadYellow = 35;
inline constexpr int kPadPink   = 140;
inline constexpr int kPadRed    = 1332;
inline constexpr int kPadBlue   = 67;
inline constexpr int kPadSpider = 1595 + 100; // 1695 = spider pad

inline bool isPad(int id) noexcept {
    switch (id) {
        case kPadYellow: case kPadPink: case kPadRed: case kPadBlue:
        case 1695:
            return true;
        default:
            return false;
    }
}

// ---------------------------------------------------------------------------
// Triggers
// ---------------------------------------------------------------------------
inline constexpr int kTrigMove         = 901;
inline constexpr int kTrigRotate       = 1346;
inline constexpr int kTrigFollow       = 1347;
inline constexpr int kTrigPlayerFollow = 1348;
inline constexpr int kTrigAdvFollow    = 3033;
inline constexpr int kTrigAlpha        = 1007;
inline constexpr int kTrigToggle       = 1049;
inline constexpr int kTrigSpawn        = 1268;
inline constexpr int kTrigStop         = 1611;
inline constexpr int kTrigPause        = 1614;
inline constexpr int kTrigResume       = 1615;
inline constexpr int kTrigPulse        = 1006;
inline constexpr int kTrigCount        = 1616;
inline constexpr int kTrigInstantCount = 1815;
inline constexpr int kTrigPickup       = 1817;
inline constexpr int kTrigItemEdit     = 3640;
inline constexpr int kTrigItemCompare  = 3641;
inline constexpr int kTrigCollision    = 1819;
inline constexpr int kTrigInstantCol   = 3608;
inline constexpr int kTrigTouch        = 1591;
inline constexpr int kTrigAreaMove     = 3006;
inline constexpr int kTrigAreaRotate   = 3007;
inline constexpr int kTrigAreaScale    = 3008;
inline constexpr int kTrigAreaStop     = 3009;
inline constexpr int kTrigAreaFade     = 3010;
inline constexpr int kTrigAreaTint     = 3011;
inline constexpr int kTrigCamStatic    = 1913;
inline constexpr int kTrigCamZoom      = 1914;
inline constexpr int kTrigCamOffset    = 1916;
inline constexpr int kTrigCamMode      = 2924;
inline constexpr int kTrigTimeWarp    = 1932;
inline constexpr int kTrigRandom       = 2062;
inline constexpr int kTrigSequence     = 3607;
inline constexpr int kTrigEvent3604    = 3604;
inline constexpr int kTrigEnd          = 1931;

inline bool isTrigger(int id) noexcept {
    switch (id) {
        case kTrigMove: case kTrigRotate: case kTrigFollow:
        case kTrigPlayerFollow: case kTrigAdvFollow: case kTrigAlpha:
        case kTrigToggle: case kTrigSpawn: case kTrigStop:
        case kTrigPause: case kTrigResume: case kTrigPulse:
        case kTrigCount: case kTrigInstantCount: case kTrigPickup:
        case kTrigItemEdit: case kTrigItemCompare: case kTrigCollision:
        case kTrigInstantCol: case kTrigTouch: case kTrigAreaMove:
        case kTrigAreaRotate: case kTrigAreaScale: case kTrigAreaStop:
        case kTrigAreaFade: case kTrigAreaTint: case kTrigCamStatic:
        case kTrigCamZoom: case kTrigCamOffset: case kTrigCamMode:
        case kTrigTimeWarp: case kTrigRandom: case kTrigSequence:
        case kTrigEvent3604: case kTrigEnd:
            return true;
        default:
            return false;
    }
}

// ---------------------------------------------------------------------------
// Special
// ---------------------------------------------------------------------------
inline constexpr int kEndWall = 31;

} // namespace sim::ids
