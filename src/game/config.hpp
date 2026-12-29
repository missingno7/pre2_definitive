// GameConfig: the declared reference configuration and the named deviations from it.
// Everything here is input to the simulation that the original took from the machine or the
// command line. Defaults are the reference configuration (ARCHITECTURE.md "Fidelity").
#pragma once

#include "core/int.hpp"

namespace pre2 {

struct GameConfig {
    // ClockYear, from ReadClockYear (RTC year). Gates the late-year screens (ShowLateYearCredits
    // from 1996, the keyed intro picture; input.md 6 "Late-year date bug"). Reference: 1995 (the
    // date of the verification oracle: 1995-06-01), so neither screen appears. The image value
    // 0x07BC (1980) is what the original keeps when the RTC read fails.
    u16 clock_year = 1995;

    // CpuClass, from the CPU test: password rotation (passwords.md), the world-map wave
    // (frontend.md), VScrollDirtyStepPtr = VScrollStepTable at game start when >= 3 (camera.md
    // 3.5). Reference 3 (unresolved.md M1).
    u8 cpu_class = 3;

    // BiosSeed: the BIOS-ROM hash used by ComputePasswordCode. Reference 0x0020
    // (unresolved.md M1); BiosSeedReady is not state: the seed is this constant.
    u16 password_seed = 0x0020;

    // OptionBits bit 01h (default set; /F clears): palette fades of the picture screens
    // (ShowMode13PictureFadeIn, FadeOutPaletteToBlack). Presentation only (game-loop.md 3.1).
    bool fades = true;

    // OptionBits bit 02h (/A clears): FRONT.SQZ loaded and DrawForegroundOverSprites enabled.
    // Presentation only.
    bool foreground_tiles = true;

    // SoundEnabledFlag (default FFh; /M = 0): no sound device, music or effects.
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

    // The late-year credits wait (ShowLateYearCredits, ClockYear >= 1996) polls PollInputState
    // before any front end, so the original records its idle polls and the key over the head of
    // the shipped demo log; the first attract demo is then stage 0 in expert mode with a
    // misaligned or empty recording (input.md 6 "Late-year date bug"). Set: the demo log is as
    // shipped again when that screen ends. The program sets it; the reference configuration
    // (clock year 1995: no such screen) is not affected either way.
    bool late_year_wait_keeps_demo = false;

    // Skippable intro: a fire key held during the TITUS picture or the PRESENT title ends it and
    // goes on to the menu (the original reads no key on either; both run for their fixed time).
    // Changes the start-up's timing only: the menu is reached with the state it always has.
    bool skippable_intro = false;

    // Leaving the ENTER CODE screen without a code goes back to the menu with that screen's music:
    // the original starts the title music only before the front end, not when it begins again. Set:
    // the title music starts then, too. May change while the game runs (Game::request_menu_music).
    bool menu_music_returns = false;
};

// ReadClockYear: the RTC's four BCD year digits decoded with an 8-bit add, so a carry out of the
// low byte is lost (2048 and 2049 give 1792 and 1793); a result of 2067 or more is not stored and
// ClockYear keeps its image value, 1980. `year` is the calendar year (0..9999).
constexpr u16 read_clock_year(unsigned year) {
    const unsigned digits[4] = {year / 1000u % 10u, year / 100u % 10u, year / 10u % 10u, year % 10u};
    u16 decoded = 0;
    for (unsigned d : digits) {
        decoded = static_cast<u16>(decoded * 10u);
        decoded = static_cast<u16>((decoded & 0xFF00u) | ((decoded + d) & 0x00FFu));
    }
    return decoded < 0x0813 ? decoded : u16{0x07BC};
}

}  // namespace pre2
