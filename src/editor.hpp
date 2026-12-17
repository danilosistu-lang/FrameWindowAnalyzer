#pragma once

// F3 tick & sub-step inspector / editor: scrub the simulated run, show window
// margins at the cursor tick, edit inputs, instant recount.

#include <Geode/Geode.hpp>

#include "sim/macro_ir.hpp"
#include "sim/window_counter.hpp"

namespace fwa {

class TickEditor : public geode::Popup {
public:
    static TickEditor* create();
    bool init();   // Geode 5.x: Popup has init(), not setup()

    void setContext(sim::MacroSequence macro, sim::WindowCountReport report);
    void setCursor(uint64_t tick);
    void stepCursor(int64_t deltaTicks);
    void subStepScrub(int direction);   // CBF alpha scrubbing

    void toggleInputAtCursor(bool player2);

private:
    void refreshLabels();
    void applyEditAndRecount();

    sim::MacroSequence macro_;
    sim::WindowCountReport report_;
    uint64_t cursor_ = 0;
    uint32_t subStepIndex_ = 0;
};

} // namespace fwa
