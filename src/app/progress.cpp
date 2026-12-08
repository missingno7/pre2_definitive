#include "app/progress.hpp"

#include <algorithm>
#include <fstream>
#include <system_error>

namespace pre2::app {

namespace {

constexpr std::size_t kMaxBytes = 4096;

int clamp_level(long long v, bool expert) { return static_cast<int>(std::clamp<long long>(v, -1, level_count(expert) - 1)); }

// A flat JSON object whose values are scalars: what this file holds. Anything else is damaged.
struct Reader {
    std::string_view text;
    std::size_t pos = 0;

    void ws() {
        while (pos < text.size() && (text[pos] == ' ' || text[pos] == '\t' || text[pos] == '\n' || text[pos] == '\r')) ++pos;
    }
    bool take(char c) {
        ws();
        if (pos >= text.size() || text[pos] != c) return false;
        ++pos;
        return true;
    }
    // A string without escapes beyond \" and \\ (keys and values here are plain words).
    bool string(std::string& out) {
        if (!take('"')) return false;
        out.clear();
        while (pos < text.size()) {
            const char c = text[pos++];
            if (c == '"') return true;
            if (static_cast<unsigned char>(c) < 0x20) return false;
            if (c == '\\') {
                if (pos >= text.size()) return false;
                out += text[pos++];
            } else {
                out += c;
            }
        }
        return false;
    }
    // A scalar value. `integer` is set for an integer number (saturated to +-1e9).
    bool value(bool& is_integer, long long& integer) {
        ws();
        is_integer = false;
        if (pos >= text.size()) return false;
        const char c = text[pos];
        if (c == '"') {
            std::string ignored;
            return string(ignored);
        }
        for (const std::string_view word : {std::string_view("true"), std::string_view("false"), std::string_view("null")}) {
            if (text.substr(pos, word.size()) == word) {
                pos += word.size();
                return true;
            }
        }
        const bool negative = c == '-';
        if (negative) ++pos;
        const std::size_t digits = pos;
        long long v = 0;
        while (pos < text.size() && text[pos] >= '0' && text[pos] <= '9') {
            v = std::min<long long>(v * 10 + (text[pos] - '0'), 1'000'000'000);
            ++pos;
        }
        if (pos == digits) return false;
        bool fraction = false;
        if (pos < text.size() && (text[pos] == '.' || text[pos] == 'e' || text[pos] == 'E')) {
            fraction = true;
            ++pos;
            while (pos < text.size() && ((text[pos] >= '0' && text[pos] <= '9') || text[pos] == '+' || text[pos] == '-' ||
                                         text[pos] == 'e' || text[pos] == 'E'))
                ++pos;
        }
        is_integer = !fraction;
        integer = negative ? -v : v;
        return true;
    }
};

}  // namespace

bool record_reached(Progress& p, int level, bool expert) {
    if (level < 0 || level >= level_count(expert)) return false;
    int& furthest = expert ? p.expert : p.beginner;
    if (level <= furthest) return false;
    furthest = level;
    return true;
}

std::string serialize_progress(const Progress& p) {
    return "{\n  \"version\": " + std::to_string(kProgressVersion) + ",\n  \"beginner\": " + std::to_string(p.beginner) +
           ",\n  \"expert\": " + std::to_string(p.expert) + "\n}\n";
}

bool parse_progress(std::string_view json, Progress& out) {
    out = Progress{};
    if (json.size() > kMaxBytes) return false;
    Reader r{json};
    Progress p;
    if (!r.take('{')) return false;
    r.ws();
    if (r.pos < json.size() && json[r.pos] == '}') {
        ++r.pos;
    } else {
        for (;;) {
            std::string key;
            bool is_integer = false;
            long long v = 0;
            r.ws();
            if (!r.string(key) || !r.take(':') || !r.value(is_integer, v)) return false;
            // A value of the wrong type counts as not reached; its sibling survives.
            if (key == "beginner") p.beginner = is_integer ? clamp_level(v, false) : -1;
            else if (key == "expert") p.expert = is_integer ? clamp_level(v, true) : -1;
            if (r.take('}')) break;
            if (!r.take(',')) return false;
        }
    }
    r.ws();
    if (r.pos != json.size()) return false;
    out = p;
    return true;
}

void ProgressStore::load() {
    progress_ = Progress{};
    if (path_.empty()) return;
    std::ifstream f(path_, std::ios::binary);
    if (!f) return;   // missing (or unreadable): nothing reached
    std::string text;
    char buf[1024];
    while (f.read(buf, sizeof buf) || f.gcount() > 0) {
        text.append(buf, static_cast<std::size_t>(f.gcount()));
        if (text.size() > kMaxBytes) return;
    }
    parse_progress(text, progress_);
}

bool ProgressStore::record(int level, bool expert) {
    if (!record_reached(progress_, level, expert)) return false;
    std::string error;
    save_problem_ = save(error) ? std::string() : error;
    return true;
}

bool ProgressStore::save(std::string& error) const {
    if (path_.empty()) return true;
    std::filesystem::path tmp = path_;
    tmp += ".tmp";
    const std::string text = serialize_progress(progress_);
    {
        std::ofstream f(tmp, std::ios::binary | std::ios::trunc);
        if (!f) {
            error = "cannot create the progress file";
            return false;
        }
        f.write(text.data(), static_cast<std::streamsize>(text.size()));
        f.flush();
        if (!f) {
            error = "cannot write the progress file";
            f.close();
            std::error_code ec;
            std::filesystem::remove(tmp, ec);
            return false;
        }
    }
    std::error_code ec;
    std::filesystem::rename(tmp, path_, ec);   // replaces the old file in one step
    if (ec) {
        error = "cannot replace the progress file: " + ec.message();
        std::filesystem::remove(tmp, ec);
        return false;
    }
    return true;
}

}  // namespace pre2::app
