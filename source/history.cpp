#include "history.h"

// A turn can absorb the next one, or be absorbed, only when it is plain text:
// anything holding an image is sent as a block array and cannot be concatenated.
static bool isPlainText(const Message& m) {
    return m.imageData.empty() && m.imagePath.empty();
}

std::vector<Message> apiHistory(const std::vector<Message>& history, size_t maxTurns) {
    std::vector<Message> out;
    size_t start = history.size() > maxTurns ? history.size() - maxTurns : 0;
    for (size_t i = start; i < history.size(); ++i) {
        const Message& m = history[i];
        if (m.role == "error") continue;   // UI-only bubble, not a valid API role

        if (!out.empty() && out.back().role == m.role
            && isPlainText(out.back()) && isPlainText(m)
            && !out.back().text.empty() && !m.text.empty()) {
            out.back().text += "\n" + m.text;
            out.back().timestamp = m.timestamp;   // the run is dated by its last turn
            continue;
        }
        out.push_back(m);
    }
    return out;
}
