#pragma once
#include "core/logical_time.hpp"
#include "render/scene_compare.hpp"
#include <algorithm>
#include <cstddef>
#include <optional>
#include <stdexcept>
#include <vector>

namespace pre2::render {
// Keep game time in its original type. Palette or HUD updates can publish
// another picture of the same simulation view without restarting its motion.
class FrameHistory {
public:
    struct Record {
        Scene scene;
        LogicalTime shown_at{};
        LogicalTime view_at{};
    };
    struct Window {
        std::size_t index;
        std::size_t available;
        LogicalTime time;
    };

    void reset() {
        head_ = count_ = 0;
        clear_ahead();
    }
    void clear_ahead() { predicted_ = false; }
    std::size_t size() const { return count_; }
    const Record& at(std::size_t i) const {
        if (i < count_)
            return records_[(head_ + i) % records_.size()];
        if (i == count_ && predicted_)
            return ahead_;
        throw std::out_of_range("frame history");
    }
    const Record* latest() const { return count_ ? &at(count_ - 1) : nullptr; }

    void predict(const Scene& scene, LogicalTime time, LogicalTime view_time) {
        ahead_.scene = scene;
        ahead_.shown_at = time;
        ahead_.view_at = view_time;
        predicted_ = true;
    }

    // A repeat may refresh metadata without changing either timestamp.
    void publish(const Scene& scene, LogicalTime time, LogicalTime view_time) {
        clear_ahead();
        if (count_ && time < latest()->shown_at) {
            reset();
            view_time = time;
        }
        if (count_) {
            auto& last = records_[(head_ + count_ - 1) % records_.size()].scene;
            if (same_picture(last, scene)) {
                const auto change = last.palette_change;
                last = scene;
                last.palette_change = change;
                return;
            }
        }
        if (count_ == records_.size()) {
            head_ = (head_ + 1) % records_.size();
            --count_;
        }
        auto& next = records_[(head_ + count_) % records_.size()];
        next.scene = scene;
        next.shown_at = time;
        next.view_at = view_time;
        ++count_;
    }

    // A prediction can only be the later endpoint. Never show it as a committed frame.
    std::optional<Window> select(LogicalTime now, LogicalTime target, bool allow_prediction) const {
        std::size_t n = count_;
        while (n && now < at(n - 1).shown_at)
            --n;
        if (!n)
            return std::nullopt;
        if (allow_prediction && predicted_ && n == count_ && now < ahead_.shown_at)
            ++n;
        const LogicalTime t = std::clamp(target, at(0).shown_at, now);
        std::size_t i = 0;
        while (i + 1 < n && !(t < at(i + 1).shown_at))
            ++i;
        return Window{i, n, t};
    }

private:
    std::vector<Record> records_ = std::vector<Record>(32);
    std::size_t head_ = 0, count_ = 0;
    Record ahead_;
    bool predicted_ = false;
};
} // namespace pre2::render
