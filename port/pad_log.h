#pragma once
#include "cellPad.h"
#include <string>
#include <vector>
/* What the log says about a controller in use, so that a report shows whether it works: the first press of each button, the first time
 * each stick moves, the motion sensor's first reading and its first movement. Each once in a session, whatever is bound to it. */
struct PadFirsts {
    unsigned pressed = 0; bool left = false, right = false, read = false, moved = false; float rest[3] = {};
    std::vector<std::string> look(const CellPadHostPad& p);
};
