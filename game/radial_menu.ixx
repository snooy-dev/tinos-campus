// Copyright (c) 2026 Yoon-Seong Kim, Seong-Hyeon Cho. All rights reserved.

export module RadialMenu;

import std;
import GameUi;
import CampusMenu;

export class RadialMenu
{
public:
    enum class Action { Build, Pocket };

    struct UpdateResult
    {
        bool captured = false;
        std::optional<Action> action;
    };

    std::expected<void, const char*> Initialize(IUiAssets& assets, const std::filesystem::path& content)
    {
        const auto ui = content / L"ui";
        for (std::size_t index = 0; index < kArtworkSources.size(); ++index)
        {
            const auto& [text, file] = kArtworkSources[index];
            auto label = campus_ui::CreateText(assets, content, 27.0f, text);
            if (!label) return std::unexpected(label.error());
            auto icon = assets.LoadUiImage(ui / file);
            if (!icon) return std::unexpected(icon.error());
            artwork_[index] = { std::move(*label), std::move(*icon) };
        }
        constexpr std::array captions{ L"Tab", L"놓아 선택", L"Esc", L"닫기" };
        for (std::size_t index = 0; index < captions.size(); ++index)
        {
            auto label = campus_ui::CreateText(assets, content, index % 2 == 0 ? 14.0f : 16.0f,
                captions[index]);
            if (!label) return std::unexpected(label.error());
            hint_labels_[index] = std::move(*label);
        }
        tooltip_pointer_ = MakeTooltipPointer();
        return {};
    }

    [[nodiscard]] bool Open() const { return open_.has_value(); }

    [[nodiscard]] UpdateResult Update(const UiInput& input, bool can_build)
    {
        if (!input.focused) return Close();

        const Layout layout{ input.window };
        for (const auto& event : input.events)
        {
            switch (event.type)
            {
            case UiEventType::Cancel:
            case UiEventType::Escape:
                return Close();
            case UiEventType::TabPress:
            case UiEventType::ShiftTabPress:
                if (!open_) open_.emplace();
                break;
            case UiEventType::TabRelease:
                if (open_)
                {
                    const auto hovered = input.pointer_available ? layout.HoverAt(event.cursor) : std::nullopt;
                    const auto action = hovered ? kSlots[*hovered].action : std::nullopt;
                    open_.reset();
                    return { true, action && Enabled(*action, can_build) ? action : std::nullopt };
                }
                break;
            default:
                break;
            }
        }

        if (!open_) return {};
        open_->hovered = input.pointer_available ? layout.HoverAt(input.cursor) : std::nullopt;
        return { true };
    }

    [[nodiscard]] UiFrame Draw(UiSize window, bool can_build) const
    {
        using namespace campus_ui;
        UiFrame frame{ window };
        const Layout layout{ window };
        const auto scale = layout.scale;
        if (!open_ || scale <= 0) return frame;

        const float hovered_radius = 63.0f * scale;
        for (std::size_t index = 0; index < kSlots.size(); ++index)
        {
            const auto& slot = kSlots[index];
            const auto center = layout.SlotCenter(slot.direction);
            const bool hovered = open_->hovered == index;
            const float radius = hovered ? hovered_radius : 54.0f * scale;
            const UiRect disk{ center.x - radius, center.y - radius, 2 * radius, 2 * radius };
            Fill(frame, { disk.x, disk.y + 4 * scale, disk.width, disk.height }, shadow, radius);
            Fill(frame, disk, hovered ? honey : paper, radius);

            if (slot.action)
            {
                auto tint = white;
                if (!Enabled(*slot.action, can_build)) tint[3] = .4f;
                const auto& icon = artwork_[static_cast<std::size_t>(*slot.action)].icon;
                const auto icon_size = icon->Size();
                const float icon_scale = (hovered ? 90.0f : 78.0f) * scale /
                    std::max(icon_size.width, icon_size.height);
                Text(frame, icon, center, icon_scale, tint);
            }
        }

        if (open_->hovered)
        {
            const auto& slot = kSlots[*open_->hovered];
            if (slot.action)
            {
                const auto center = layout.SlotCenter(slot.direction);
                const auto& label = artwork_[static_cast<std::size_t>(*slot.action)].label;
                const float width = std::max(112.0f, label->Size().width + 32.0f) * scale;
                const UiRect pill{ center.x - width / 2, center.y - hovered_radius - 59 * scale,
                    width, 42 * scale };
                const UiRect pointer{ center.x - 12 * scale, pill.y + pill.height - scale,
                    24 * scale, 12 * scale };
                frame.quads.push_back({ pointer, teal, tooltip_pointer_ });
                Fill(frame, pill, teal, pill.height / 2);
                Text(frame, label, { center.x, pill.y + pill.height / 2 }, scale, white);
            }
        }
        const std::array hints{ Hint{ hint_labels_[0], hint_labels_[1] },
            Hint{ hint_labels_[2], hint_labels_[3] } };
        DrawHints(frame, hints, LayoutHints(window, hints));
        return frame;
    }

private:
    struct Slot
    {
        UiPoint direction;
        std::optional<Action> action;
    };

    static constexpr float kDiagonal = .70710678f;
    static constexpr std::array<Slot, 8> kSlots{{
        { { 0, -1 }, Action::Pocket },
        { { kDiagonal, -kDiagonal }, Action::Build },
        // The remaining slots are reserved for future actions.
        { { 1, 0 }, {} },
        { { kDiagonal, kDiagonal }, {} },
        { { 0, 1 }, {} },
        { { -kDiagonal, kDiagonal }, {} },
        { { -1, 0 }, {} },
        { { -kDiagonal, -kDiagonal }, {} },
    }};

    struct Artwork
    {
        UiTextureHandle label;
        UiTextureHandle icon;
    };

    static constexpr std::array kArtworkSources{
        std::pair{ L"건축", L"construction.png" },
        std::pair{ L"가방", L"pocket.png" },
    };

    [[nodiscard]] static bool Enabled(Action action, bool can_build)
    {
        return action != Action::Build || can_build;
    }

    struct Layout
    {
        explicit Layout(UiSize window)
            : center{ window.width / 2, window.height / 2 },
              scale(std::min(window.width / 640, window.height / 1080))
        {
        }

        [[nodiscard]] UiPoint SlotCenter(UiPoint direction) const
        {
            return { center.x + direction.x * 195 * scale, center.y + direction.y * 195 * scale };
        }

        [[nodiscard]] std::optional<std::size_t> HoverAt(UiPoint point) const
        {
            if (scale <= 0 || !UiRect{ 0, 0, 2 * center.x, 2 * center.y }.Contains(point))
                return std::nullopt;
            const float x = point.x - center.x, y = point.y - center.y;
            const float dead_zone = 88 * scale;
            if (x * x + y * y <= dead_zone * dead_zone) return std::nullopt;
            const auto nearest = std::ranges::max_element(kSlots, {}, [&](const Slot& slot) {
                return x * slot.direction.x + y * slot.direction.y;
            });
            return static_cast<std::size_t>(nearest - kSlots.begin());
        }

        UiPoint center;
        float scale;
    };

    [[nodiscard]] UpdateResult Close()
    {
        const bool was_open = Open();
        open_.reset();
        return { was_open };
    }

    static UiTextureHandle MakeTooltipPointer()
    {
        constexpr unsigned width = 32, height = 16;
        std::vector<std::byte> pixels(width * height * 4);
        for (unsigned y = 0; y < height; ++y)
        {
            for (unsigned x = 0; x < width; ++x)
            {
                const float distance = height - y - std::abs(x + .5f - width / 2.0f);
                const auto alpha = static_cast<std::byte>(
                    static_cast<unsigned>(std::clamp(distance, 0.0f, 1.0f) * 255));
                std::fill_n(pixels.data() + (y * width + x) * 4, 4, alpha);
            }
        }
        return std::make_shared<UiTexture>(UiSize{ width, height }, width, height, std::move(pixels));
    }

    struct OpenState { std::optional<std::size_t> hovered; };
    std::optional<OpenState> open_;
    std::array<Artwork, kArtworkSources.size()> artwork_;
    UiTextureHandle tooltip_pointer_;
    std::array<UiTextureHandle, 4> hint_labels_;
};
