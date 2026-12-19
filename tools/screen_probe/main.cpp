// pre2-screen-probe: development aid for the screens (runtime/screens*.cpp + render/screens.cpp).
// Runs the real screen machines on a fresh GameState with scripted key events and an
// approximate clock, and writes the rendered Scene at chosen steps as PNG files.
//
//   pre2-screen-probe <game folder> <out folder> [scenario...]
//   scenarios: titus present mode code worldmap credits gameover attract intro castle ending
//              (default: all)
//
// The screens' calls into the simulation (present, input, sound, player, password) link the
// real pre2-game library.
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "assets/source.hpp"
#include "assets/store.hpp"
#include "core/keys.hpp"
#include "game/effects.hpp"
#include "game/input.hpp"
#include "game/present.hpp"
#include "game/scene.hpp"
#include "game/sim.hpp"
#include "game/tables/level.hpp"
#include "game/tables/palettes.hpp"
#include "render/faithful.hpp"
#include "runtime/screens.hpp"

using namespace pre2;

// ---- PNG ------------------------------------------------------------------------------------------

namespace {

u32 crc32(const u8* p, std::size_t n, u32 c = 0) {
    c = ~c;
    for (std::size_t i = 0; i < n; ++i) {
        c ^= p[i];
        for (int k = 0; k < 8; ++k) c = (c >> 1) ^ (0xEDB88320u & (0u - (c & 1u)));
    }
    return ~c;
}
void put32(std::vector<u8>& v, u32 x) {
    for (int s = 24; s >= 0; s -= 8) v.push_back(static_cast<u8>(x >> s));
}
void chunk(std::vector<u8>& out, const char* type, const std::vector<u8>& data) {
    put32(out, static_cast<u32>(data.size()));
    std::vector<u8> body(type, type + 4);
    body.insert(body.end(), data.begin(), data.end());
    out.insert(out.end(), body.begin(), body.end());
    put32(out, crc32(body.data(), body.size()));
}
bool write_png(const std::string& path, int w, int h, const std::vector<u32>& xrgb) {
    std::vector<u8> raw;
    for (int y = 0; y < h; ++y) {
        raw.push_back(0);
        for (int x = 0; x < w; ++x) {
            const u32 c = xrgb[static_cast<std::size_t>(y * w + x)];
            raw.push_back(static_cast<u8>(c >> 16));
            raw.push_back(static_cast<u8>(c >> 8));
            raw.push_back(static_cast<u8>(c));
        }
    }
    std::vector<u8> z = {0x78, 0x01};
    for (std::size_t at = 0; at < raw.size();) {
        const std::size_t n = raw.size() - at < 65535 ? raw.size() - at : 65535;
        z.push_back(at + n == raw.size() ? 1 : 0);
        z.push_back(static_cast<u8>(n));
        z.push_back(static_cast<u8>(n >> 8));
        z.push_back(static_cast<u8>(~n));
        z.push_back(static_cast<u8>(~n >> 8));
        z.insert(z.end(), raw.begin() + static_cast<std::ptrdiff_t>(at), raw.begin() + static_cast<std::ptrdiff_t>(at + n));
        at += n;
    }
    u32 a = 1, b = 0;
    for (u8 v : raw) {
        a = (a + v) % 65521;
        b = (b + a) % 65521;
    }
    put32(z, (b << 16) | a);
    std::vector<u8> png = {0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A};
    std::vector<u8> ihdr;
    put32(ihdr, static_cast<u32>(w));
    put32(ihdr, static_cast<u32>(h));
    ihdr.insert(ihdr.end(), {8, 2, 0, 0, 0});
    chunk(png, "IHDR", ihdr);
    chunk(png, "IDAT", z);
    chunk(png, "IEND", {});
    FILE* f = std::fopen(path.c_str(), "wb");
    if (!f) return false;
    const bool ok = std::fwrite(png.data(), 1, png.size(), f) == png.size();
    return std::fclose(f) == 0 && ok;
}

// ---- the driver ---------------------------------------------------------------------------------

struct Probe {
    const assets::GameAssets& game;
    const render::SpriteSource& sprites;
    std::string out_dir;
    std::unique_ptr<GameState> st = std::make_unique<GameState>();
    SimAssets sa{};
    GameConfig cfg{};
    StepOutput out{};
    long long now_us = 0;       // approximate logical time (probe only)
    long long ticks = 0;
    long long retraces = 0;
    int steps = 0;

    Sim sim() { return Sim{*st, sa, cfg, out}; }

    void tick_to(long long t) {
        Sim g = sim();
        while ((ticks + 1) * 13731 <= t) {
            ++ticks;
            timer_tick(g);
        }
        now_us = t;
    }
    void wait(Pace p) {
        switch (p) {
        case Pace::Retrace: {
            ++retraces;
            long long t = retraces * 14268;
            if (t <= now_us) {
                retraces = now_us / 14268 + 1;
                t = retraces * 14268;
            }
            tick_to(t);
            break;
        }
        case Pace::Frame: tick_to((ticks + 3) * 13731); break;
        case Pace::Turn: tick_to((ticks + 1) * 13731); break;
        default: break;
        }
    }
    void key(Key k, bool down) {
        Sim g = sim();
        keyboard_byte(g, static_cast<u8>(static_cast<u8>(k) | (down ? 0 : 0x80)));
    }
    void shot(const std::string& name) {
        render::IndexedFrame frame;
        render::RenderAssets ra{&game, nullptr, &sprites};
        render::render_faithful(out.scene, ra, frame);
        std::vector<u32> px(static_cast<std::size_t>(frame.width) * static_cast<std::size_t>(frame.height));
        render::to_xrgb(frame, px);
        const std::string path = out_dir + "/" + name + ".png";
        if (!write_png(path, frame.width, frame.height, px)) std::fprintf(stderr, "cannot write %s\n", path.c_str());
        std::printf("%s  step %d  %dx%d  kind %d  t=%.3fs\n", path.c_str(), steps, frame.width, frame.height,
                    static_cast<int>(out.scene.screen.kind), static_cast<double>(now_us) / 1e6);
    }
    // Steps a machine to Done; `each` runs before every step with the step index (keys, shots).
    void run(const std::function<Pace(Sim&)>& step, const std::function<void(int)>& each, int limit = 200000) {
        for (int i = 0; i < limit; ++i) {
            each(i);
            Sim g = sim();
            const Pace p = step(g);
            ++steps;
            if (p == Pace::Done) return;
            wait(p);
        }
        std::fprintf(stderr, "step limit reached\n");
    }
};

void scenario(Probe& p, const std::string& name) {
    Sim g = p.sim();
    if (name == "titus") {
        begin_show_titus_screen(g);
        p.run(step_show_titus_screen, [&](int i) {
            if (i == 1) p.shot("titus_0_black");
            if (i == 8) p.shot("titus_1_fading_in");
            if (i == 60) p.shot("titus_2_hold");
            if (i == 140) p.shot("titus_3_fading_out");
        });
    } else if (name == "present") {
        begin_show_present_title(g);
        p.run(step_show_present_title, [&](int i) {
            if (i == 30) p.shot("present_0_fade_in");
            if (i == 60) p.shot("present_1_morph");
        });
        p.shot("present_2_end");
    } else if (name == "mode") {
        begin_run_front_end(g);
        int frame0 = -1, menu = -1;
        p.run(step_run_front_end, [&](int i) {
            if (menu < 0 && p.st->frontend.front_end.phase == FrontEndPhase::MenuWait) menu = i;   // the menu wait
            if (menu >= 0 && i == menu + 2) {
                p.shot("menu_0");
                p.key(Key::N1, true);
            }
            if (menu >= 0 && i == menu + 3) {
                p.key(Key::N1, false);
                frame0 = i;
            }
            if (frame0 >= 0) {
                const int f = i - frame0;
                if (f == 2) p.shot("mode_0_first_frame_blank");
                if (f == 3) p.shot("mode_1_second_frame");
                if (f == 60) p.shot("mode_2_frame60");
                if (f == 70) p.key(Key::Right, true);
                if (f == 71) p.key(Key::Right, false);
                if (f == 90) p.shot("mode_3_expert");
                if (f == 333) p.shot("mode_4_frame333");
                if (f == 400) p.key(Key::Enter, true);
                if (f == 403) p.key(Key::Enter, false);
                if (f == 404) p.shot("mode_5_exit_fade");
            }
        });
        std::printf("mode: level %u expert %u demo_start %u\n", p.st->game.current_level, p.st->game.expert_mode,
                    p.st->input_log.demo_start_level);
    } else if (name == "code") {
        const u16 code = compute_password_code(g, 3);   // level 3, beginner
        const char hex[] = "0123456789ABCDEF";
        std::printf("code for level 3: %04X\n", code);
        auto scan_of = [](char c) -> Key {
            const char* t = "--1234567890----A-E-----------A-DF------------C-B";
            for (int k = 0; t[k]; ++k)
                if (t[k] == c) return static_cast<Key>(k);
            return Key::Space;
        };
        begin_run_front_end(g);
        int frame0 = -1, menu = -1;
        p.run(step_run_front_end, [&](int i) {
            if (menu < 0 && p.st->frontend.front_end.phase == FrontEndPhase::MenuWait) menu = i;
            if (menu >= 0 && i == menu + 2) p.key(Key::N2, true);
            if (menu >= 0 && i == menu + 3) {
                p.key(Key::N2, false);
                frame0 = i;
            }
            if (frame0 < 0) return;
            const int f = i - frame0;
            if (f == 30) p.shot("code_0_empty");
            for (int d = 0; d < 4; ++d) {
                const char c = hex[(code >> (12 - 4 * d)) & 15];
                if (f == 40 + 10 * d) p.key(scan_of(c), true);
                if (f == 41 + 10 * d) p.key(scan_of(c), false);
            }
            if (f == 71) p.shot("code_1_three_digits");
            if (f == 72) p.shot("code_2_four_digits");
        });
        std::printf("code: level %u expert %u\n", p.st->game.current_level, p.st->game.expert_mode);
    } else if (name == "wrongcode") {
        begin_run_front_end(g);
        int frame0 = -1, menu = -1;
        p.run(step_run_front_end, [&](int i) {
            if (menu < 0 && p.st->frontend.front_end.phase == FrontEndPhase::MenuWait) menu = i;
            if (menu >= 0 && i == menu + 2) p.key(Key::N2, true);
            if (menu >= 0 && i == menu + 3) {
                p.key(Key::N2, false);
                frame0 = i;
            }
            if (frame0 < 0) return;
            const int f = i - frame0;
            const Key keys[4] = {Key::N1, Key::N1, Key::N1, Key::N1};
            for (int d = 0; d < 4; ++d) {
                if (f == 40 + 10 * d) p.key(keys[d], true);
                if (f == 41 + 10 * d) p.key(keys[d], false);
            }
            if (f == 100) p.shot("wrongcode_0");
            if (f == 300) p.key(Key::Space, true);
            if (f == 302) p.key(Key::Space, false);
            if (f == 303) p.shot("wrongcode_1_cancel_fade");
            if (f == 600) p.key(Key::Enter, true);   // the restarted front end: MODE, then out
            if (f == 603) p.key(Key::Enter, false);
            if (f == 640) p.key(Key::Enter, true);
            if (f == 643) p.key(Key::Enter, false);
        });
    } else if (name == "worldmap") {
        p.st->game.current_level = 4;
        set_level_video_mode(g);
        begin_show_world_map_scroll_in(g);
        p.run(step_show_world_map_scroll_in, [&](int i) {
            if (i == 2) p.shot("worldmap_0_start");
            if (i == 160) p.shot("worldmap_1_x160");
            if (i == 330) p.shot("worldmap_2_x330");
            if (i == 632) p.shot("worldmap_3_end");
            if (i == 680) p.shot("worldmap_4_hold");
        });
    } else if (name == "credits") {
        p.cfg.clock_year = 1996;
        Sim g2 = p.sim();
        if (begin_show_late_year_credits(g2)) {
            p.shot("credits_0_late_year");
            p.run(step_show_late_year_credits, [&](int i) {
                if (i == 5) p.key(Key::Space, true);
                if (i == 8) p.key(Key::Space, false);
            });
        }
        p.key(Key::Ctrl, true);
        p.key(Key::Alt, true);
        p.key(Key::W, true);
        Sim g3 = p.sim();
        if (begin_try_show_credits(g3)) {
            p.shot("credits_1_ingame");
            p.key(Key::Ctrl, false);
            p.key(Key::Alt, false);
            p.key(Key::W, false);
            p.run(step_try_show_credits, [&](int i) {
                if (i == 5) p.key(Key::Space, true);
                if (i == 8) p.key(Key::Space, false);
            });
            p.shot("credits_2_after");
        }
    } else if (name == "gameover") {
        set_level_video_mode(g);
        p.st->game.current_level = 2;
        begin_run_game_over_screen(g);
        p.run(step_run_game_over_screen, [&](int i) {
            if (i == 3) p.shot("gameover_0");
            if (i == 120) p.shot("gameover_1");
            if (i == 300) p.shot("gameover_2");
            if (i == 900) p.shot("gameover_3");
            if (i == 1203) p.shot("gameover_4");
        });
    } else if (name == "attract") {
        begin_run_front_end(g);
        p.run(step_run_front_end, [&](int i) {
            if (i == 4000) p.shot("attract_0");
            if (p.out.scene.kind == SceneKind::Screen && p.out.scene.screen.kind == ScreenKind::IntroScene) {
                static int n = 0;
                if (n == 10 || n == 40 || n == 90 || n == 140) p.shot("attract_intro_" + std::to_string(n));
                ++n;
            }
        });
        std::printf("attract: demo %u level %u expert %u\n", p.st->input_log.demo_playback, p.st->game.current_level,
                    p.st->game.expert_mode);
    } else if (name == "intro") {
        p.key(Key::Ctrl, true);
        p.key(Key::Alt, true);
        p.key(Key::E, true);
        if (begin_try_show_intro_keyed(g)) {
            p.shot("intro_0");
            p.key(Key::Ctrl, false);
            p.key(Key::Alt, false);
            p.key(Key::E, false);
            p.run(step_try_show_intro_keyed, [&](int i) {
                if (i == 5) p.key(Key::Space, true);
                if (i == 8) p.key(Key::Space, false);
            });
        }
    } else if (name == "castle") {
        begin_show_castle_picture(g);
        p.run(step_show_castle_picture, [&](int i) {
            static int pressed = -1;
            if (pressed < 0 && p.st->frontend.castle.phase == PictureWaitPhase::Button && p.st->frontend.button_wait.phase == ButtonWaitPhase::WaitPress) {
                p.shot("castle_0");
                p.key(Key::Space, true);
                pressed = i;
            }
            if (pressed >= 0 && i == pressed + 2) p.key(Key::Space, false);
        });
    } else if (name == "ending") {
        begin_show_ending_picture(g);
        p.run(step_show_ending_picture, [&](int i) {
            static int pressed = -1;
            if (pressed < 0 && p.st->frontend.ending.phase == PictureWaitPhase::Button && p.st->frontend.button_wait.phase == ButtonWaitPhase::WaitPress) {
                p.shot("ending_0");
                p.key(Key::Space, true);
                pressed = i;
            }
            if (pressed >= 0 && i == pressed + 2) p.key(Key::Space, false);
            if (i == pressed + 20) p.shot("ending_1_fade");
        });
    } else {
        std::fprintf(stderr, "unknown scenario %s\n", name.c_str());
    }
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 3) {
        std::fprintf(stderr, "usage: pre2-screen-probe <game folder> <out folder> [scenario...]\n");
        return 2;
    }
    try {
        assets::FolderSource source(argv[1]);
        assets::AssetStore store(source);
        const render::SpriteSource sprites(store.assets().sprites);
        std::vector<std::string> names;
        for (int i = 3; i < argc; ++i) names.emplace_back(argv[i]);
        if (names.empty())
            names = {"titus", "present", "mode", "code", "wrongcode", "worldmap", "credits", "gameover", "attract", "intro", "castle", "ending"};
        for (const std::string& n : names) {
            Probe p{store.assets(), sprites, argv[2]};
            p.sa.game = &store.assets();
            // A plausible start-up state: the KEYB.SQZ demo log (level 0, expert 1 in the seed).
            const std::vector<u8>& seed = store.assets().input_log_seed;
            for (std::size_t k = 0; k + 1 < 0x7FC && k / 2 < kInputLogEntries; k += 2)
                p.st->input_log.entries[k / 2] = InputLogEntry{seed[k], seed[k + 1]};
            p.st->input_log.demo_expert_flag = seed[0x7FE];
            p.st->input_log.demo_start_level = seed[0x7FF];
            p.st->slots.player.frame = 0x000D;
            scenario(p, n);
        }
    } catch (const std::exception& e) {
        std::fprintf(stderr, "error: %s\n", e.what());
        return 1;
    }
    return 0;
}
