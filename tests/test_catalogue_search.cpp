// SPDX-License-Identifier: GPL-3.0-or-later
#include "catalogue/catalogue_search.hpp"
#include "test_framework.hpp"

#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using namespace macha;

namespace {

using Ids = std::vector<std::string>;

CatalogueItem item(std::string id, std::string title) {
    CatalogueItem out;
    out.id = std::move(id);
    out.kind = CatalogueKind::movie;
    out.title = std::move(title);
    return out;
}

CatalogueView view_of(const std::vector<CatalogueItem>& items) {
    CatalogueSnapshot snapshot;
    for (const auto& entry : items)
        snapshot.items.emplace(entry.id, entry);
    return CatalogueView::of(snapshot);
}

Ids found(const CatalogueView& view, std::string_view query) {
    Ids out;
    for (const auto* match : search_catalogue(view, query))
        out.push_back(match->id);
    return out;
}

} // namespace

MACHA_FAST_TEST("catalogue_search", test_search_ranks_the_closest_match_first) {
    auto alias = item("alias", "Quite Otherwise");
    alias.aliases = {"Harbour"};
    auto alias_within = item("alias-within", "Another Name");
    alias_within.aliases = {"Old Harbour Days"};
    auto external = item("external", "Numbered");
    external.external_ids["provider"] = "harbour";
    auto synopsis = item("synopsis", "Unrelated");
    synopsis.synopsis = "They leave the harbour at dawn.";
    const auto view = view_of({synopsis, external, alias_within, alias,
                               item("within", "Cold Harbour"), item("begins", "Harbour Lights"),
                               item("exact", "Harbour"), item("none", "Mountain")});
    CHECK((found(view, "harbour") ==
           Ids{"exact", "begins", "alias", "external", "within", "alias-within", "synopsis"}));
    CHECK(found(view, "").empty());
    CHECK(found(view, " ...").empty());
}

MACHA_FAST_TEST("catalogue_search", test_search_ignores_case_accents_and_punctuation) {
    const auto view = view_of({item("accent", "\u00c9lan Caf\u00e9"), // composed
                               item("mark", "Cafe\u0301 Noir"),       // a combining accent
                               item("cyrillic", "\u041b\u0423\u041d\u0410"),
                               item("sharp", "Gro\u00dfe Fahrt"), item("quote", "Mara\u2019s Tide"),
                               item("wide", "\uff21\uff22"), item("symbol", "\u2605")});
    CHECK((found(view, "elan cafe") == Ids{"accent"}));
    CHECK((found(view, "\u00c9LAN") == Ids{"accent"}));
    CHECK((found(view, "caf\u00e9 noir") == Ids{"mark"}));
    CHECK((found(view, "\u043b\u0443\u043d\u0430") == Ids{"cyrillic"}));
    CHECK((found(view, "GROSSE") == Ids{"sharp"}));
    CHECK((found(view, "mara's tide") == Ids{"quote"}));
    CHECK((found(view, "ab") == Ids{"wide"}));
    CHECK((found(view, "\u2605") == Ids{"symbol"}));
    // What is not UTF-8 parts words and is never an error.
    CHECK((found(view, "elan\xff"
                       "cafe") == Ids{"accent"}));
}

MACHA_FAST_TEST("catalogue_search", test_search_looks_past_a_leading_article) {
    const auto view = view_of({item("with", "The Salt Road"), item("without", "Salt Road"),
                               item("longer", "Salt Road Home"), item("only", "The"),
                               item("inside", "Lost Salt Road")});
    const Ids all{"without", "with", "longer", "inside"};
    CHECK((found(view, "salt road") == all));
    // The query's own article finds the titles without it, at their start.
    CHECK((found(view, "the salt road") == Ids{"without", "with", "longer"}));
    CHECK((found(view, "the") == Ids{"only", "with"}));
    CHECK((found(view, "a r") == Ids{}));
}

MACHA_FAST_TEST("catalogue_search", test_search_settles_equal_matches_by_title_and_id) {
    const auto view = view_of(
        {item("b", "Ember"), item("a", "Ember"), item("d", "Ember Two"), item("c", "Ember One")});
    CHECK((found(view, "ember") == Ids{"a", "b", "c", "d"}));
    Ids kept;
    for (const auto* match : search_catalogue(
             view, "ember", [](const CatalogueItem& candidate) { return candidate.id != "a"; }))
        kept.push_back(match->id);
    CHECK((kept == Ids{"b", "c", "d"}));
}
