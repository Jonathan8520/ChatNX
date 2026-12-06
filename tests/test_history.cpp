// Shaping the conversation before it is sent. The merging rule exists because
// providers behind Puter glued a run of same-role messages together with no
// separator: verified live, ["AAA"]["BBB"]["CCC"] reached the model as
// "AAABBBCCC". Error bubbles are dropped here; a failed turn the user wrote
// after is closed with a short assistant note instead of being merged.
#include "check.h"
#include "suites.h"
#include "history.h"
#include <string>
#include <vector>

using check::is;

static Message msg(const char* role, const std::string& text,
                   const std::string& imagePath = "", const std::string& imageData = "") {
    Message m;
    m.role = role;
    m.text = text;
    m.timestamp = "2026-01-01 00:00";
    m.imagePath = imagePath;
    m.imageData = imageData;
    return m;
}

// Renders the turns compactly as "role:text|role:text" for readable assertions.
static std::string shape(const std::vector<Message>& turns) {
    std::string s;
    for (const Message& m : turns) {
        if (!s.empty()) s += "|";
        s += m.role + ":" + m.text;
    }
    return s;
}

int run_history() {
    check::reset();

    check::section("error bubbles never reach the API");
    {
        // The API rejects role "error" outright, so it must not survive.
        std::vector<Message> h = {msg("user", "hi"), msg("error", "network error"),
                                  msg("assistant", "hello")};
        is("error turn dropped", shape(apiHistory(h, 16)) == "user:hi|assistant:hello",
           shape(apiHistory(h, 16)));
    }

    check::section("a failed turn is closed before the next message");
    {
        // Three failed sends, then a fourth: each failure becomes a short
        // assistant turn, so no message is glued to the one that failed.
        std::vector<Message> h = {
            msg("user", "chien"), msg("error", "refused"),
            msg("user", "hry"),   msg("error", "refused"),
            msg("user", "hi"),    msg("error", "refused"),
            msg("user", "stp"),
        };
        std::string n = std::string("assistant:") + FAILED_TURN_NOTE;
        is("each failure closes its turn",
           shape(apiHistory(h, 16)) == "user:chien|" + n + "|user:hry|" + n + "|user:hi|" + n + "|user:stp",
           shape(apiHistory(h, 16)));
    }
    {
        // Measured live: merged into "draw me a cat", the question made the
        // model draw again 2 times out of 4 instead of answering it.
        std::vector<Message> h = {msg("user", "draw me a cat wearing a hat"), msg("error", "Next free image in 31 s."),
                                  msg("user", "what is the capital of Australia?")};
        std::vector<Message> out = apiHistory(h, 16);
        is("a failed drawing does not absorb the next question",
           out.size() == 3 && out[1].role == "assistant" && out[1].text == FAILED_TURN_NOTE
           && out[2].text == "what is the capital of Australia?", shape(out));
    }
    {
        std::vector<Message> h = {msg("user", "hi"), msg("error", "e1"), msg("error", "e2"), msg("user", "again")};
        is("two bubbles in a row -> one note",
           shape(apiHistory(h, 16)) == std::string("user:hi|assistant:") + FAILED_TURN_NOTE + "|user:again",
           shape(apiHistory(h, 16)));
    }
    {
        std::vector<Message> h = {msg("user", "hi"), msg("error", "e1")};
        is("a trailing bubble adds nothing", shape(apiHistory(h, 16)) == "user:hi", shape(apiHistory(h, 16)));
    }

    check::section("consecutive same-role turns are merged");
    {
        std::vector<Message> h = {msg("user", "one"), msg("user", "two"), msg("user", "three")};
        is("a run becomes one turn, newline-separated",
           shape(apiHistory(h, 16)) == "user:one\ntwo\nthree", shape(apiHistory(h, 16)));
    }
    {
        std::vector<Message> h = {msg("assistant", "one"), msg("assistant", "two")};
        is("assistant runs merge too", shape(apiHistory(h, 16)) == "assistant:one\ntwo");
    }
    {
        std::vector<Message> h = {msg("user", "a"), msg("assistant", "b"), msg("user", "c")};
        is("a properly alternating history is untouched",
           shape(apiHistory(h, 16)) == "user:a|assistant:b|user:c");
    }

    check::section("image turns keep their own slot");
    {
        // Their content is a block array, which cannot concatenate with a string.
        std::vector<Message> h = {msg("user", "look"), msg("user", "at this", "/img/a.png", "BYTES"),
                                  msg("user", "and this")};
        is("a turn carrying image bytes is not merged",
           shape(apiHistory(h, 16)) == "user:look|user:at this|user:and this",
           shape(apiHistory(h, 16)));
    }
    {
        // A generated-image assistant turn has an imagePath and no text; merging
        // it away would lose the picture.
        std::vector<Message> h = {msg("assistant", "here you go"),
                                  msg("assistant", "", "/img/gen.png")};
        is("a generated-image turn survives",
           apiHistory(h, 16).size() == 2 && apiHistory(h, 16)[1].imagePath == "/img/gen.png");
    }

    check::section("only the latest screenshot is sent");
    {
        // kilo-auto/free rejects the whole request if any message holds an
        // image, so an early screenshot must not ride along with every later
        // question as bytes.
        std::vector<Message> h = {
            msg("user", "what is this?", "/img/old.jpg", "OLD"),
            msg("assistant", "A menu."),
            msg("user", "and this one?", "/img/new.jpg", "NEW"),
            msg("assistant", "A map."),
            msg("user", "thanks"),
        };
        std::vector<Message> out = apiHistory(h, 16);
        is("one image left", carriesImage(out));
        int withBytes = 0;
        for (const Message& m : out) if (!m.imageData.empty()) ++withBytes;
        is("exactly one turn carries bytes", withBytes == 1);
        is("it is the latest", out.size() == 5 && out[2].imageData == "NEW" && out[2].imagePath == "/img/new.jpg");
        is("older one becomes a note",
           out[0].text == "what is this?\n[screenshot sent earlier]" && out[0].imageData.empty()
           && out[0].imagePath.empty(), out[0].text);
        is("latestUserImage finds it", latestUserImage(h) == 2);
    }
    {
        // A screenshot asked about earlier, then a text follow-up: the picture
        // is still the latest one, so it is still sent (to a vision model).
        std::vector<Message> h = {msg("user", "translate", "/img/jp.jpg", "JP"),
                                  msg("assistant", "It says hello."), msg("user", "and the second line?")};
        std::vector<Message> out = apiHistory(h, 16);
        is("follow-up keeps the screenshot", carriesImage(out) && out[0].imageData == "JP");
    }
    {
        std::vector<Message> h = {msg("user", "", "/img/a.jpg", "A"), msg("assistant", "ok"),
                                  msg("user", "", "/img/b.jpg", "B")};
        std::vector<Message> out = apiHistory(h, 16);
        is("image without text -> the note alone", out[0].text == "[screenshot sent earlier]", out[0].text);
    }
    {
        // Once it is plain text, an older image turn merges with its neighbour
        // instead of leaving two user turns in a row.
        std::vector<Message> h = {msg("user", "look", "/img/a.jpg", "A"), msg("user", "hello?"),
                                  msg("assistant", "hi"),
                                  msg("user", "now this", "/img/b.jpg", "B")};
        std::vector<Message> out = apiHistory(h, 16);
        is("note turn merges with the next one",
           shape(out) == "user:look\n[screenshot sent earlier]\nhello?|assistant:hi|user:now this", shape(out));
    }
    {
        // Pictures the assistant generated are never bytes in a request, and
        // do not count as "the latest screenshot".
        std::vector<Message> h = {msg("user", "draw a cat"), msg("assistant", "", "/img/gen.jpg"),
                                  msg("user", "nice")};
        std::vector<Message> out = apiHistory(h, 16);
        is("generated image: no bytes, no note", !carriesImage(out) && latestUserImage(h) == -1
           && out[1].imagePath == "/img/gen.jpg" && out[1].text.empty());
    }
    {
        // Path known but the file could not be read: nothing to embed, so the
        // request is a text one (no 400 from the text model).
        std::vector<Message> h = {msg("user", "this?", "/img/gone.jpg", "")};
        is("unreadable latest image -> text request", !carriesImage(apiHistory(h, 16)));
        is("no history -> no image", latestUserImage({}) == -1 && !carriesImage({}));
    }

    check::section("windowing");
    {
        std::vector<Message> h;
        for (int i = 0; i < 30; ++i)
            h.push_back(msg(i % 2 ? "assistant" : "user", std::to_string(i)));
        std::vector<Message> out = apiHistory(h, 16);
        is("keeps at most maxTurns", out.size() <= 16, std::to_string(out.size()));
        is("keeps the MOST RECENT turns", out.back().text == "29", out.back().text);
        is("empty history stays empty", apiHistory({}, 16).empty());
        is("maxTurns 0 yields nothing", apiHistory(h, 0).empty());
    }
    {
        // Merging happens BEFORE windowing, so a run counts as the single turn it
        // becomes rather than being clipped in the middle.
        std::vector<Message> h = {msg("user", "1"), msg("user", "2"), msg("user", "3")};
        is("a run counts as one turn against the budget",
           shape(apiHistory(h, 2)) == "user:1\n2\n3", shape(apiHistory(h, 2)));
    }
    {
        // The bug this ordering fixes: error bubbles used to be windowed in and
        // then dropped, so three failed sends spent three of six slots and pushed
        // the assistant's replies out of view. The image router then judged a bare
        // "oui" with no conversation around it, and drew a picture unasked.
        std::vector<Message> h = {
            msg("user", "salut"), msg("assistant", "Bienvenue sur ChatNX."),
            msg("user", "test"), msg("error", "network error"),
            msg("user", "oui"),  msg("error", "network error"),
            msg("user", "ok"),   msg("error", "network error"),
            msg("user", "javais dit quoi"),
        };
        std::vector<Message> out = apiHistory(h, 6);
        std::string n = std::string("assistant:") + FAILED_TURN_NOTE;
        is("bubbles become notes, the assistant's reply stays in view",
           shape(out) == "user:salut|assistant:Bienvenue sur ChatNX.|user:test|" + n + "|user:oui|" + n
                         + "|user:ok|" + n + "|user:javais dit quoi",
           shape(out));
        is("a bare 'oui' follows a failure note, not an offer to draw",
           out.size() == 9 && out[5].text == FAILED_TURN_NOTE);
    }
    {
        // A screenshot, its answer, then seven sends lost in a Wi-Fi outage:
        // the follow-up question must still carry the picture.
        std::vector<Message> h = {msg("user", "translate this", "/img/s.jpg", "SHOT"),
                                  msg("assistant", "It says: welcome.")};
        for (int i = 0; i < 7; ++i) {
            h.push_back(msg("user", "try " + std::to_string(i)));
            h.push_back(msg("error", "network error"));
        }
        h.push_back(msg("user", "and the second line?"));
        std::vector<Message> out = apiHistory(h, 16);
        is("failure notes do not push the screenshot out", carriesImage(out) && out[0].imageData == "SHOT",
           std::to_string(out.size()));
    }
    {
        // Cut right after a note: the note goes with the turn it closes.
        std::vector<Message> h = {msg("user", "a"), msg("error", "e"), msg("user", "b"),
                                  msg("assistant", "c"), msg("user", "d")};
        is("the window never opens on a note", shape(apiHistory(h, 3)) == "user:b|assistant:c|user:d",
           shape(apiHistory(h, 3)));
    }

    check::section("no empty content is produced by merging");
    {
        // An empty-text turn must not silently swallow, or be swallowed by, a
        // neighbour: the API rejects empty content, so buildRequest substitutes
        // for it and needs the turn intact.
        std::vector<Message> h = {msg("user", "hi"), msg("user", ""), msg("user", "there")};
        std::vector<Message> out = apiHistory(h, 16);
        bool noEmpty = true;
        for (const Message& m : out) if (m.text.empty() && m.imagePath.empty()) noEmpty = false;
        is("empty turn kept separate, not merged into text",
           out.size() == 3 || noEmpty, shape(out));
    }

    return check::report("history");
}
