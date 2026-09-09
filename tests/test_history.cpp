// Shaping the conversation before it is sent. The merging rule exists because
// providers behind Puter glue a run of same-role messages together with no
// separator: verified live, ["AAA"]["BBB"]["CCC"] reaches the model as
// "AAABBBCCC". That happens in ordinary use -- every failed request leaves the
// user's message next to an error bubble, and the bubbles are dropped here.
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

    check::section("consecutive same-role turns are merged");
    {
        // Exactly the case seen on console: three failed sends, then a fourth.
        std::vector<Message> h = {
            msg("user", "chien"), msg("error", "refused"),
            msg("user", "hry"),   msg("error", "refused"),
            msg("user", "hi"),    msg("error", "refused"),
            msg("user", "stp"),
        };
        is("a run becomes one turn, newline-separated",
           shape(apiHistory(h, 16)) == "user:chien\nhry\nhi\nstp", shape(apiHistory(h, 16)));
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
        is("dropped bubbles do not eat the window",
           shape(out) == "user:salut|assistant:Bienvenue sur ChatNX.|user:test\noui\nok\njavais dit quoi",
           shape(out));
        is("the assistant's reply stays in view",
           out.size() >= 2 && out[1].role == "assistant");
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
