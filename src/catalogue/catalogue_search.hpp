// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "catalogue/catalogue.hpp"

#include <functional>
#include <string_view>
#include <vector>

namespace macha {

// The items of `view` that `query` finds and `keep` keeps, best first: a title
// that is the query, then one that begins with it, then an alias, a provider's
// id, a title that holds it, and a synopsis. Equal matches go by title and id.
// Case, accents and punctuation do not count, and a title is found with or
// without its leading article, however the query writes it.
std::vector<const CatalogueItem*>
search_catalogue(const CatalogueView& view, std::string_view query,
                 const std::function<bool(const CatalogueItem&)>& keep = {});

} // namespace macha
