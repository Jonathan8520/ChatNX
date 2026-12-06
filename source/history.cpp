#include "history.h"

// A turn can absorb the next one, or be absorbed, only when it is plain text:
// anything holding an image is sent as a block array and cannot be concatenated.
static bool isPlainText(const Message& m) {
    return m.imageData.empty() && m.imagePath.empty();
}

static bool hasPicture(const Message& m) {
    return !m.imagePath.empty() || !m.imageData.empty();
}

int latestUserImage(const std::vector<Message>& history) {
    for (int i = (int)history.size() - 1; i >= 0; --i)
        if (history[i].role == "user" && hasPicture(history[i])) return i;
    return -1;
}

bool carriesImage(const std::vector<Message>& turns) {
    for (const Message& m : turns)
        if (m.role == "user" && !m.imageData.empty()) return true;
    return false;
}

std::vector<Message> apiHistory(const std::vector<Message>& history, size_t maxTurns) {
    // Order matters: drop and merge FIRST, window last, so maxTurns counts real
    // conversational turns. Windowing first let error bubbles eat the budget --
    // three failed sends in a row consumed half a six-turn window and pushed the
    // assistant's replies out of view entirely, which is how the image router
    // ended up judging a bare "oui" with no conversation around it.
    const int keep = latestUserImage(history);
    std::vector<Message> merged;
    std::vector<bool> isNote;   // per merged turn: a FAILED_TURN_NOTE
    bool failed = false;   // an error bubble since the last kept turn
    for (int i = 0; i < (int)history.size(); ++i) {
        if (history[i].role == "error") { failed = true; continue; }   // UI-only, not a valid API role
        Message m = history[i];
        // The user wrote again after a failure: close the failed turn so the
        // new message stays a turn of its own (see FAILED_TURN_NOTE).
        if (failed && m.role == "user" && !merged.empty() && merged.back().role == "user") {
            Message note;
            note.role = "assistant";
            note.text = FAILED_TURN_NOTE;
            note.timestamp = history[i - 1].timestamp;
            merged.push_back(note);
            isNote.push_back(true);
        }
        failed = false;
        // Older screenshots go as a note, BEFORE merging, so the turn becomes
        // plain text and joins its neighbours like any other.
        if (m.role == "user" && i != keep && hasPicture(m)) {
            m.text = m.text.empty() ? EARLIER_SCREENSHOT_NOTE : m.text + "\n" + EARLIER_SCREENSHOT_NOTE;
            m.imagePath.clear();
            m.imageData.clear();
        }

        if (!merged.empty() && merged.back().role == m.role
            && isPlainText(merged.back()) && isPlainText(m)
            && !merged.back().text.empty() && !m.text.empty()) {
            merged.back().text += "\n" + m.text;
            merged.back().timestamp = m.timestamp;   // the run is dated by its last turn
            continue;
        }
        merged.push_back(m);
        isNote.push_back(false);
    }

    // The notes ride along with the failed turn they close and do not count:
    // otherwise each failed send costs two of the maxTurns, as much as a whole
    // exchange, and a few in a row push the screenshot and the replies out.
    // At most 2 * maxTurns turns, since a note always follows a real one.
    size_t real = 0, start = merged.size();
    while (start > 0) {
        if (!isNote[start - 1]) {
            if (real == maxTurns) break;
            ++real;
        }
        --start;
    }
    while (start < merged.size() && isNote[start]) ++start;   // never open on a note cut from its turn
    return std::vector<Message>(merged.begin() + (long)start, merged.end());
}
