// SPDX-License-Identifier: GPL-3.0-or-later
#include "live/live_channels.hpp"

#include <algorithm>
#include <stdexcept>
#include <utility>

namespace macha {
namespace {

size_t bytes_of(const LiveProgramme& programme) {
    return sizeof(programme) + programme.title.size() + programme.description.size() +
           programme.category.size() + programme.artwork_url.size();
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

void LiveChannels::set_available(std::string_view source, bool available) {
    const Lock lock(mutex_);
    source_named(source).available = available;
}

void LiveChannels::set_channels(std::string_view source, std::vector<LiveChannel> channels) {
    std::map<std::string, size_t, std::less<>> position;
    for (size_t i = 0; i < channels.size(); ++i)
        position.emplace(channels[i].id, i);
    auto kept = std::make_shared<const std::vector<LiveChannel>>(std::move(channels));

    const Lock lock(mutex_);
    auto& target = source_named(source);
    std::erase_if(target.detail, [&](const auto& entry) {
        if (position.contains(entry.first))
            return false;
        target.detail_bytes -= entry.second.guide_bytes + entry.second.graphics_bytes;
        return true;
    });
    target.channels = std::move(kept);
    target.position = std::move(position);
}

bool LiveChannels::set_guide(std::string_view source, LiveGuideUpdate update) {
    const auto bytes = bytes_of(update.programmes);
    auto guide = std::make_shared<const Guide>(std::move(update.programmes));

    const Lock lock(mutex_);
    auto& target = source_named(source);
    if (!target.position.contains(update.channel))
        return false;
    const auto it = target.detail.find(update.channel);
    const size_t before = it == target.detail.end() ? 0 : it->second.guide_bytes;
    if (target.detail_bytes - before + bytes > detail_max_bytes_)
        return false;
    auto& detail = target.detail[update.channel];
    detail.guide = std::move(guide);
    detail.guide_bytes = bytes;
    target.detail_bytes = target.detail_bytes - before + bytes;
    return true;
}

bool LiveChannels::set_graphics(std::string_view source, LiveGraphicsUpdate update) {
    const auto bytes = bytes_of(update.graphics);
    auto graphics = std::make_shared<const Graphics>(std::move(update.graphics));

    const Lock lock(mutex_);
    auto& target = source_named(source);
    if (!target.position.contains(update.channel))
        return false;
    const auto it = target.detail.find(update.channel);
    const size_t before = it == target.detail.end() ? 0 : it->second.graphics_bytes;
    if (target.detail_bytes - before + bytes > detail_max_bytes_)
        return false;
    auto& detail = target.detail[update.channel];
    detail.graphics = std::move(graphics);
    detail.graphics_bytes = bytes;
    target.detail_bytes = target.detail_bytes - before + bytes;
    return true;
}

std::vector<LiveChannelEntry> LiveChannels::list() const {
    struct Part {
        std::string source;
        bool available;
        std::shared_ptr<const std::vector<LiveChannel>> channels;
    };
    std::vector<Part> parts;
    {
        const Lock lock(mutex_);
        for (const auto& source : sources_)
            parts.push_back({source.name, source.available, source.channels});
    }
    std::vector<LiveChannelEntry> out;
    for (const auto& part : parts)
        for (const auto& channel : *part.channels)
            out.push_back(entry_of(part.source, part.available, channel));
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
    const auto position = source->position.find(id.substr(colon + 1));
    if (position == source->position.end())
        return std::nullopt;
    return Found{*source, (*source->channels)[position->second]};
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
