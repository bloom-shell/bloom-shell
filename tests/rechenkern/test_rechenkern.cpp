// Rechenkern's replies as the launcher reads them (src/rechenkern.h).
#include "../../src/rechenkern.h"

#include <cstdio>

static int g_fail = 0, g_run = 0;
#define CHECK(c) do { g_run++; if (!(c)) { g_fail++; std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #c); } } while (0)

using namespace rechenkern;

int main() {
    Reply r;
    CHECK(parse(R"({"alternatives":[{"kind":"unit","text":"5,000 m"}],"answer":"3.106855961 mi","clock":false,"copy":"3.106855961 mi","error":null,"form":"conversion","input":"5 km in miles","source":{"label":"Kilometers","text":"5 km"},"target":{"label":"Miles","text":"3.106855961 mi"},"tokens":[{"end":1,"kind":"number","start":0,"text":"5"},{"end":4,"kind":"unit","start":2,"text":"km"},{"end":7,"kind":"converter","start":5,"text":"in"},{"end":13,"kind":"unit","start":8,"text":"miles"}]})", r));
    CHECK(r.answered() && r.answer == "3.106855961 mi" && r.form == "conversion" && !r.clock);
    CHECK(r.twoSided() && r.source.text == "5 km" && r.source.label == "Kilometers" && r.target.label == "Miles");
    CHECK(r.tokens.size() == 4 && r.tokens[2].kind == "converter" && r.tokens[2].start == 5);

    const auto p = pieces(r.input, r.tokens);  // "5 km " / "in" / " miles"
    CHECK(p.size() == 3 && p[0].text == "5 km " && !p[0].joiner && p[1].text == "in" && p[1].joiner && p[2].text == " miles");

    CHECK(parse(R"({"answer":"17 days","clock":true,"error":null,"form":"date_interval","input":"days until christmas","source":{"label":null,"text":"Tue, 8 Dec 2026"},"target":{"label":null,"text":"Fri, 25 Dec 2026"},"tokens":[]})", r));
    CHECK(r.clock && !r.twoSided() && r.hasSource && r.source.label.empty());

    CHECK(parse(R"({"answer":null,"clock":false,"error":"unknown place \"pariss\", did you mean \"Paris\"?","input":"time in pariss","tokens":[]})", r));
    CHECK(!r.answered() && r.error.find("pariss") != std::string::npos);
    CHECK(suggestionFix("time in PARISS", r.error) == "time in Paris");
    CHECK(suggestionFix("time in tokyo", r.error).empty());
    CHECK(suggestionFix("x", "division by zero").empty());

    CHECK(parse(R"({"answer":"€9.23","input":"10 € → $","tokens":[{"start":5,"end":6,"kind":"converter"}]})", r));  // characters, not bytes
    const auto u = pieces(r.input, r.tokens);
    CHECK(u.size() == 3 && u[0].text == "10 € " && u[1].text == "→" && u[1].joiner && u[2].text == " $");

    CHECK(!parse("not json", r));
    CHECK(!parse("[1,2]", r));

    std::printf("%d/%d checks passed\n", g_run - g_fail, g_run);
    return g_fail ? 1 : 0;
}
