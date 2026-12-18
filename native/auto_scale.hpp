#pragma once
#include <chrono>

// A short window reacts to sustained misses, not a single loading pause.
// Once a scale falls behind, keep the lower ceiling for the rest of play.
struct AutoScale {
    bool enabled=false;
    using Clock=std::chrono::steady_clock;
    Clock::time_point last{};
    int samples=0,late=0;
    int next(int scale, bool model, Clock::time_point now=Clock::now()) {
        auto elapsed=now-last;
        last=now;
        if(!enabled || scale<=1 || !model || elapsed>std::chrono::milliseconds(500)) {
            samples=late=0;
            return scale;
        }
        if(elapsed>std::chrono::milliseconds(24)) ++late;
        if(++samples<16) return scale;
        bool reduce=late>=10;
        samples=late=0;
        return reduce ? scale-1 : scale;
    }
};
