#include "history.h"

// A turn can absorb the next one, or be absorbed, only when it is plain text:
// anything holding an image is sent as a block array and cannot be concatenated.
static bool isPlainText(const Message& m) {
    return m.imageData.empty() && m.imagePath.empty();
}

std::vector<Message> apiHistory(const std::vector<Message>& history, size_t maxTurns) {
    // Order matters: drop and merge FIRST, window last, so maxTurns counts real
    // conversational turns. Windowing first let error bubbles eat the budget --
    // three failed sends in a row consumed half a six-turn window and pushed the
    // assistant's replies out of view entirely, which is how the image router
    // ended up judging a bare "oui" with no conversation around it.
    std::vector<Message> merged;
    for (const Message& m : history) {
        if (m.role == "error") continue;   // UI-only bubble, not a valid API role

        if (!merged.empty() && merged.back().role == m.role
            && isPlainText(merged.back()) && isPlainText(m)
            && !merged.back().text.empty() && !m.text.empty()) {
            merged.back().text += "\n" + m.text;
            merged.back().timestamp = m.timestamp;   // the run is dated by its last turn
            continue;
        }
        merged.push_back(m);
    }

    if (merged.size() <= maxTurns) return merged;
    return std::vector<Message>(merged.end() - (long)maxTurns, merged.end());
}
