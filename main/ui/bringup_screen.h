// Hardware bring-up screen: checks round-panel alignment, colour order,
// touch mapping, backlight and buzzer. Replaced by the real UI later.
#pragma once

#include "board/board.h"

namespace ui {

// Builds and loads the screen. Caller must hold gfx::Lock.
// brightness: the backlight level main will switch on to (it's still 0 while
// the first frame renders), so the slider starts at the right value.
void show_bringup_screen(board::Board& b, uint8_t brightness);

}  // namespace ui
