#pragma once
#include <string>
/* General/background: what the game does while another program is in front. */
void background_mode(const std::string& value);         /* run, mute or pause; at once */
bool background_poll(bool leave_running);               /* on the frame clock's thread. True: the game stands still, hand out no time */
