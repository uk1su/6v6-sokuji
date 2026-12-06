#pragma once

#include "image.hpp"
#include <string>

namespace mk {

// The game shows this notification when the local player has finished in 12th.
// Keep the ASCII space: it is part of the text rendered by the game.
constexpr char twelfth_finish_notice[] = "順位が確定したので レースを終了しました";

// Accept line breaks and full-width spaces returned by platform OCR, while the
// canonical phrase above remains the exact in-game wording.
bool is_twelfth_finish_notice_text(const std::string& text);
bool has_twelfth_finish_notice(const Image& source);

}
