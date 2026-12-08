// GameConfig: the declared reference configuration and the named deviations from it.
// Everything here is input to the simulation that the original took from the machine or the
// command line. Defaults are the reference configuration (ARCHITECTURE.md "Fidelity").
#pragma once

#include "core/int.hpp"

namespace pre2 {

struct GameConfig {
    // ClockYear (ds:0037), from ReadClockYear (RTC year). Gates the late-year screens
    // (ShowLateYearCredits from 1996, the keyed intro picture; input.md 6 "Late-year date bug").
    // Reference: 1995 (the date of the verification oracle: 1995-06-01), so neither screen appears.
    // The image value 07BCh (1980) is what the original keeps when the RTC read fails.
    u16 clock_year = 1995;

    // CpuClass (cs:0005), from the CPU test: password rotation (passwords.md), the world-map
    // wave (frontend.md), VScrollDirtyStepPtr = VScrollStepTable at game start when >= 3
    // (camera.md 3.5). Reference 3 (unresolved.md M1).
    u8 cpu_class = 3;

    // BiosSeed (ds:A333): the BIOS-ROM hash used by ComputePasswordCode. Reference 0020h
    // (unresolved.md M1); BiosSeedReady (A335) is not state: the seed is this constant.
    u16 password_seed = 0x0020;

    // OptionBits bit 01h (cs:0003, default set; /F clears): palette fades of the picture screens
    // (ShowMode13PictureFadeIn, FadeOutPaletteToBlack). Presentation only (game-loop.md 3.1).
    bool fades = true;

    // OptionBits bit 02h (/A clears): FRONT.SQZ loaded and DrawForegroundOverSprites enabled.
    // Presentation only.
    bool foreground_tiles = true;

    // SoundEnabledFlag (cs:0002, default FFh; /M = 0): no sound device, music or effects.
    bool sound = true;

    // ---- presentation records (no effect on the simulation) ----

    // Widescreen margin sources appended to the Scene after the regular sprites
    // (docs/WIDESCREEN.md). Nothing in the simulation reads them; the 320-column picture never
    // shows them. None: no margin records. SleepingTerrain: the reconstruction's allowlist
    // (pre2_recon native/enh_margin.c), kept to measure against. All: every class
    // docs/WIDESCREEN.md admits.
    enum class MarginSources : u8 { None, SleepingTerrain, All };
    MarginSources margin_sources = MarginSources::All;

    // ---- deviations (off by default; excluded from lockstep comparison) ----

    // Proximity-trap fill bug fix (unresolved.md D1 "optional enhanced mode"): leave the cells a
    // rising block vacates unchanged instead of the reference fill tables.
    bool trap_fill_bugfix = false;

    // File loads take no game time (DEVIATIONS.md "Timing"), so the key that brings up the MODE
    // or ENTER CODE screen is still the last scan code on that screen's first frame and is taken
    // as its first typed key. On the original machine the load of the screen outlasts the key
    // press: the screen starts after the key's break code. Set: the screen starts as after that
    // break code (the typed-key byte only; the held-key table is not touched). The program sets
    // it for live play; the reference configuration does not.
    bool load_outlasts_key = false;
};

}  // namespace pre2
