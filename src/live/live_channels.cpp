// SPDX-License-Identifier: GPL-3.0-or-later
#include "live/live_channels.hpp"

#include <algorithm>
#include <stdexcept>
#include <utility>

namespace macha {
namespace {

size_t bytes_of(const LiveProgramme& programme) {
    return sizeof(programme) + programme.title.size() + programme.description.size() +
           programme.category.size() + programme.artwork_url.size() + programme.id.size() +
           programme.subtitle.size() + programme.episode.size();
}

size_t bytes_of(const LiveGraphic& graphic) {
    return sizeof(graphic) + graphic.id.size() + graphic.kind.size() + graphic.text.size() +
           graphic.image_url.size();
}

template <class Entry> size_t bytes_of(const std::vector<Entry>& entries) {
    size_t bytes = 0;
    for (const auto& entry : entries)
        bytes += bytes_of(entry);
    return bytes;
}

LiveChannelEntry entry_of(const std::string& source, bool available, const LiveChannel& channel) {
    return {source + ":" + channel.id, source, available, channel};
}

} // namespace

bool live_source_name(std::string_view name) noexcept {
    return !name.empty() && std::ranges::all_of(name, [](char c) {
        return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-';
    });
}

LiveChannels::LiveChannels(const std::vector<std::string>& sources, size_t detail_max_bytes)
    : detail_max_bytes_(detail_max_bytes) {
    const Lock lock(mutex_);
    for (const auto& name : sources) {
        if (!live_source_name(name))
            throw std::invalid_argument("a live source's name is letters a-z, digits and '-': " +
                                        name);
        if (std::ranges::find(sources_, name, &Source::name) != sources_.end())
            throw std::invalid_argument("two live sources are named " + name);
        Source source;
        source.name = name;
        source.channels = std::make_shared<const std::vector<LiveChannel>>();
        sources_.push_back(std::move(source));
    }
}

LiveChannels::Source& LiveChannels::source_named(std::string_view name) {
    const auto it = std::ranges::find(sources_, name, &Source::name);
    if (it == sources_.end())
        throw std::out_of_range("no live source is named " + std::string(name));
    return *it;
}

LiveChannels::Woken LiveChannels::move_on() {
    ++revision_;
    Woken woken;
    for (const auto& waiting : waiting_)
        if (auto one = waiting.lock())
            woken.push_back(std::move(one));
    waiting_.clear();
    return woken;
}

void LiveChannels::wake_all(const Woken& woken) {
    for (const auto& one : woken)
        (*one)();
}

std::shared_ptr<const LiveChannels::Wake> LiveChannels::wake_after(uint64_t revision,
                                                                   Wake wake) const {
    auto waiting = std::make_shared<const Wake>(std::move(wake));
    const Lock lock(mutex_);
    if (revision_ > revision)
        return nullptr;
    // Those that gave up go here, or they would gather while nothing changes.
    std::erase_if(waiting_, [](const auto& one) { return one.expired(); });
    waiting_.push_back(waiting);
    return waiting;
}

void LiveChannels::set_available(std::string_view source, bool available) {
    Woken woken;
    {
        const Lock lock(mutex_);
        auto& target = source_named(source);
        if (target.available == available)
            return;
        target.available = available;
        woken = move_on();
        list_changed_ = revision_;
    }
    wake_all(woken);
}

void LiveChannels::set_channels(std::string_view source, std::vector<LiveChannel> channels) {
    std::map<std::string, Place, std::less<>> places;
    for (size_t i = 0; i < channels.size(); ++i)
        places.emplace(channels[i].id, Place{i, 0, 0});
    auto kept = std::make_shared<const std::vector<LiveChannel>>(std::move(channels));

    Woken woken;
    {
        const Lock lock(mutex_);
        auto& target = source_named(source);
        if (*target.channels == *kept)
            return;
        woken = move_on();
        list_changed_ = revision_;
        for (auto& [id, place] : places) {
            const auto before = target.places.find(id);
            const bool known = before != target.places.end();
            place.guide_changed = known ? before->second.guide_changed : revision_;
            place.graphics_changed = known ? before->second.graphics_changed : revision_;
        }
        std::erase_if(target.detail, [&](const auto& entry) {
            if (places.contains(entry.first))
                return false;
            target.detail_bytes -= entry.second.guide_bytes + entry.second.graphics_bytes;
            return true;
        });
        target.channels = std::move(kept);
        target.places = std::move(places);
    }
    wake_all(woken);
}

bool LiveChannels::set_guide(std::string_view source, LiveGuideUpdate update) {
    const auto bytes = bytes_of(update.programmes);
    auto guide = std::make_shared<const Guide>(std::move(update.programmes));

    Woken woken;
    {
        const Lock lock(mutex_);
        auto& target = source_named(source);
        const auto place = target.places.find(update.channel);
        if (place == target.places.end())
            return false;
        const auto it = target.detail.find(update.channel);
        const size_t before = it == target.detail.end() ? 0 : it->second.guide_bytes;
        if (target.detail_bytes - before + bytes > detail_max_bytes_)
            return false;
        auto& detail = target.detail[update.channel];
        const bool same = detail.guide ? *detail.guide == *guide : guide->empty();
        if (!same) {
            woken = move_on();
            place->second.guide_changed = revision_;
        }
        detail.guide = std::move(guide);
        detail.guide_bytes = bytes;
        target.detail_bytes = target.detail_bytes - before + bytes;
    }
    wake_all(woken);
    return true;
}

bool LiveChannels::set_graphics(std::string_view source, LiveGraphicsUpdate update) {
    const auto bytes = bytes_of(update.graphics);
    auto graphics = std::make_shared<const Graphics>(std::move(update.graphics));

    Woken woken;
    {
        const Lock lock(mutex_);
        auto& target = source_named(source);
        const auto place = target.places.find(update.channel);
        if (place == target.places.end())
            return false;
        const auto it = target.detail.find(update.channel);
        const size_t before = it == target.detail.end() ? 0 : it->second.graphics_bytes;
        if (target.detail_bytes - before + bytes > detail_max_bytes_)
            return false;
        auto& detail = target.detail[update.channel];
        const bool same = detail.graphics ? *detail.graphics == *graphics : graphics->empty();
        if (!same) {
            woken = move_on();
            place->second.graphics_changed = revision_;
        }
        detail.graphics = std::move(graphics);
        detail.graphics_bytes = bytes;
        target.detail_bytes = target.detail_bytes - before + bytes;
    }
    wake_all(woken);
    return true;
}

std::vector<LiveChannelEntry> LiveChannels::list() const {
    return listing().channels;
}

uint64_t LiveChannels::revision() const {
    const Lock lock(mutex_);
    return revision_;
}

uint64_t LiveChannels::listing_changed() const {
    const Lock lock(mutex_);
    return list_changed_;
}

LiveListing LiveChannels::listing() const {
    struct Part {
        std::string source;
        bool available;
        std::shared_ptr<const std::vector<LiveChannel>> channels;
    };
    std::vector<Part> parts;
    LiveListing out;
    {
        const Lock lock(mutex_);
        out.revision = revision_;
        out.changed = list_changed_;
        for (const auto& source : sources_)
            parts.push_back({source.name, source.available, source.channels});
    }
    for (const auto& part : parts) {
        out.sources.push_back({part.source, part.available});
        for (const auto& channel : *part.channels)
            out.channels.push_back(entry_of(part.source, part.available, channel));
    }
    return out;
}

uint64_t LiveChannels::guide_changed(std::string_view id) const {
    const Lock lock(mutex_);
    const auto at = found(id);
    return at ? at->place.guide_changed : 0;
}

LiveChanges LiveChannels::changes_since(uint64_t revision,
                                        std::optional<std::span<const std::string>> ids) const {
    const Lock lock(mutex_);
    LiveChanges out;
    out.revision = revision_;
    out.channels = list_changed_ > revision;
    if (revision_ <= revision)
        return out;
    const auto tell = [&](const std::string& id, const Place& place) {
        if (place.guide_changed > revision)
            out.guides.push_back(id);
        if (place.graphics_changed > revision)
            out.graphics.push_back(id);
    };
    if (ids) {
        for (const auto& id : *ids)
            if (const auto at = found(id))
                tell(id, at->place);
        return out;
    }
    for (const auto& source : sources_)
        for (const auto& channel : *source.channels) {
            const auto& place = source.places.find(channel.id)->second;
            if (place.guide_changed > revision || place.graphics_changed > revision)
                tell(source.name + ":" + channel.id, place);
        }
    return out;
}

// A source's name holds no colon, so the first one ends it; a channel's own id
// may hold more.
std::optional<LiveChannels::Found> LiveChannels::found(std::string_view id) const {
    const auto colon = id.find(':');
    if (colon == std::string_view::npos)
        return std::nullopt;
    const auto source = std::ranges::find(sources_, id.substr(0, colon), &Source::name);
    if (source == sources_.end())
        return std::nullopt;
    const auto place = source->places.find(id.substr(colon + 1));
    if (place == source->places.end())
        return std::nullopt;
    return Found{*source, (*source->channels)[place->second.index], place->second};
}

const LiveChannels::Detail* LiveChannels::detail_of(const Found& found) const {
    const auto it = found.source.detail.find(found.channel.id);
    return it == found.source.detail.end() ? nullptr : &it->second;
}

std::optional<LiveChannelEntry> LiveChannels::find(std::string_view id) const {
    const Lock lock(mutex_);
    const auto at = found(id);
    if (!at)
        return std::nullopt;
    return entry_of(at->source.name, at->source.available, at->channel);
}

std::shared_ptr<const LiveChannels::Guide> LiveChannels::guide(std::string_view id) const {
    const Lock lock(mutex_);
    const auto at = found(id);
    if (!at)
        return nullptr;
    const auto* detail = detail_of(*at);
    return detail && detail->guide ? detail->guide : std::make_shared<const Guide>();
}

std::shared_ptr<const LiveChannels::Graphics> LiveChannels::graphics(std::string_view id) const {
    const Lock lock(mutex_);
    const auto at = found(id);
    if (!at)
        return nullptr;
    const auto* detail = detail_of(*at);
    return detail && detail->graphics ? detail->graphics : std::make_shared<const Graphics>();
}

} // namespace macha
