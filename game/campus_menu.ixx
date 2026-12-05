// Copyright (c) 2026 Yoon-Seong Kim, Seong-Hyeon Cho. All rights reserved.

export module CampusMenu;

import std;
import GameUi;

export namespace campus_ui
{
inline constexpr UiColor paper{ .99f, .95f, .83f, 1 };
inline constexpr UiColor ink{ .22f, .20f, .14f, 1 };
inline constexpr UiColor panel{ .98f, .93f, .79f, 1 };
inline constexpr UiColor sage{ .29f, .40f, .27f, 1 };
inline constexpr UiColor honey{ .94f, .74f, .42f, 1 };
inline constexpr UiColor alert{ 1, .64f, .48f, 1 };
inline constexpr UiColor shadow{ .20f, .16f, .11f, .28f };
inline constexpr UiColor shade{ .18f, .20f, .12f, .35f };
inline constexpr UiColor white{ 1, 1, 1, 1 };

[[nodiscard]] inline float Scale(UiSize window)
{
    return std::min({ 1.0f, window.width / 480, window.height / 390 });
}

inline void Fill(UiFrame& frame, UiRect rect, UiColor color, float radius = 0)
{
    frame.quads.push_back({ rect, color, {}, radius });
}

inline void Text(UiFrame& frame, const UiTextureHandle& texture, UiPoint center,
    float scale, UiColor color = ink)
{
    const auto size = texture->Size();
    const float width = size.width * scale;
    const float height = size.height * scale;
    frame.quads.push_back({ { center.x - width / 2, center.y - height / 2, width, height },
        color, texture });
}
}

export class CampusMenu
{
public:
    std::expected<void, const char*> Initialize(IUiAssets& assets, const std::filesystem::path& content)
    {
        auto logo = assets.LoadUiImage(content / L"ui" / L"campus.png");
        if (!logo) return std::unexpected(logo.error());
        logo_ = std::move(*logo);

        constexpr std::array labels{
            std::pair{ L"일시정지", 32.0f },
            std::pair{ L"시작하기", 22.0f },
            std::pair{ L"일시정지", 16.0f },
            std::pair{ L"계속하기", 22.0f },
            std::pair{ L"Esc", 14.0f },
            std::pair{ L"Enter", 14.0f },
        };
        for (std::size_t index = 0; index < labels.size(); ++index)
        {
            const auto& [text, size] = labels[index];
            auto label = assets.CreateUiText(L"Segoe UI", size, text);
            if (!label) return std::unexpected(label.error());
            labels_[index] = std::move(*label);
        }

        screen_ = Screen::Start;
        interaction_.Reset(Start);
        return {};
    }

    void BeginPlay()
    {
        screen_ = Screen::Play;
        interaction_.Reset();
    }

    [[nodiscard]] bool Paused() const { return screen_ != Screen::Play; }

    [[nodiscard]] bool PointerOverControl(UiSize window, UiPoint cursor) const
    {
        return screen_ == Screen::Play && LayoutButton(window, campus_ui::Scale(window)).rect.Contains(cursor);
    }

    void Update(const UiInput& input)
    {
        const auto button = LayoutButton(input.window, campus_ui::Scale(input.window));
        if (Paused() && input.focused && !interaction_.Focused(button.id))
            interaction_.Reset(button.id);
        const auto action = interaction_.Update(std::span{ &button, 1 }, input);
        if (action.button == Start || action.button == Resume ||
            (action.escape && screen_ == Screen::Pause))
        {
            BeginPlay();
        }
        else if (action.button == Pause || (action.escape && screen_ == Screen::Play))
        {
            screen_ = Screen::Pause;
            interaction_.Reset(Resume);
        }
    }

    [[nodiscard]] UiFrame Draw(UiSize window) const
    {
        using namespace campus_ui;
        UiFrame frame{ window };
        const float scale = Scale(window);
        const auto button = LayoutButton(window, scale);
        if (Paused())
        {
            const bool starting = screen_ == Screen::Start;
            if (!starting)
                Fill(frame, { 0, 0, window.width, window.height }, shade);
            const auto card = LayoutCard(window, scale);
            if (starting)
            {
                frame.quads.push_back({ { card.x, card.y, card.width, card.width * (176.0f / 512.0f) },
                    white, logo_ });
            }
            else
            {
                Fill(frame, { card.x, card.y + 5 * scale, card.width, card.height }, shadow, 16 * scale);
                Fill(frame, card, panel, 16 * scale);
                const float center = card.x + card.width / 2;
                for (const float x : { -8.0f, 3.0f })
                    Fill(frame, { center + x * scale, card.y + 33 * scale, 5 * scale, 17 * scale }, sage, scale);
                Text(frame, labels_[PausedTitle], { center, card.y + 76 * scale }, scale);
            }
        }

        DrawButton(frame, button, scale);
        return frame;
    }

private:
    enum class Screen { Start, Play, Pause };
    enum Button : UiButtonId { Start = 1, Pause, Resume };
    enum Label : std::size_t { PausedTitle, StartAction, PauseAction, ResumeAction, EscKey, EnterKey, LabelCount };

    [[nodiscard]] UiRect LayoutCard(UiSize window, float scale) const
    {
        if (screen_ == Screen::Start)
            return { 28 * scale, window.height - 213 * scale, 378 * scale, 183 * scale };
        return PlaceUi(window, { 312 * scale, 168 * scale }, UiAnchor::Center);
    }

    [[nodiscard]] UiButton LayoutButton(UiSize window, float scale) const
    {
        if (screen_ == Screen::Play)
            return { Pause, PlaceUi(window, { 140 * scale, 42 * scale }, UiAnchor::TopRight,
                { -24 * scale, 24 * scale }), labels_[PauseAction] };

        const bool starting = screen_ == Screen::Start;
        const auto card = LayoutCard(window, scale);
        const float inset = (starting ? 54 : 24) * scale;
        const float gap = (starting ? 52 : 68) * scale;
        return { starting ? Start : Resume,
            { card.x + inset, card.y + card.height - gap, card.width - 2 * inset, 46 * scale },
            labels_[starting ? StartAction : ResumeAction] };
    }

    void DrawButton(UiFrame& frame, const UiButton& button, float scale) const
    {
        using namespace campus_ui;
        const auto rect = button.rect;
        const float radius = 10 * scale;
        const bool hud = button.id == Pause;
        const bool pressed = interaction_.Pressed(button.id);
        const bool hovered = interaction_.Hovered(button.id);
        const float lift = (pressed ? 0 : 3) * scale;
        Fill(frame, { rect.x, rect.y + lift, rect.width, rect.height }, shadow, radius);

        if (interaction_.Focused(button.id))
        {
            const float gap = 3 * scale;
            Fill(frame, { rect.x - 2 * gap, rect.y - 2 * gap, rect.width + 4 * gap, rect.height + 4 * gap },
                sage, radius + 2 * gap);
            Fill(frame, { rect.x - gap, rect.y - gap, rect.width + 2 * gap, rect.height + 2 * gap },
                panel, radius + gap);
        }

        constexpr UiColor hover_sage{ .36f, .46f, .29f, 1 };
        const auto surface = hud ? (pressed ? honey : hovered ? white : panel)
            : (pressed ? ink : hovered ? hover_sage : sage);
        const auto label = hud ? ink : paper;
        const float center_y = rect.y + rect.height / 2;
        const float key_width = (hud ? 36 : 54) * scale;
        const float key_x = rect.x + rect.width - 9 * scale - key_width;
        Fill(frame, rect, surface, radius);
        Fill(frame, { key_x, center_y - 12 * scale, key_width, 24 * scale }, hud ? honey : paper, radius);
        Text(frame, labels_[hud ? EscKey : EnterKey], { key_x + key_width / 2, center_y }, scale,
            ink);
        Text(frame, button.label, { (rect.x + key_x) / 2, center_y }, scale, label);
    }

    Screen screen_ = Screen::Start;
    UiTextureHandle logo_;
    std::array<UiTextureHandle, LabelCount> labels_;
    UiInteraction interaction_;
};
