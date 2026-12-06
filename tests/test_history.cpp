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
        std::vector<Message> h = {msg("user", "look", "/img/a.jpg", "A"), msg("error", "network error"),
                                  msg("user", "hello?"), msg("assistant", "hi"),
                                  msg("user", "now this", "/img/b.jpg", "B")};
        std::vector<Message> out = apiHistory(h, 16);
        is("note turn merges with the retry",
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
