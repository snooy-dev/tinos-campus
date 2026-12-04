// Copyright (c) 2026 Yoon-Seong Kim, Seong-Hyeon Cho. All rights reserved.

export module CampusMenu;

import std;
import GameUi;

export namespace campus_ui
{
inline constexpr UiColor paper{ .99f, .965f, .89f, 1 };
inline constexpr UiColor ink{ .12f, .23f, .19f, 1 };
inline constexpr UiColor green{ .19f, .37f, .30f, 1 };
inline constexpr UiColor mint{ .86f, .91f, .79f, 1 };
inline constexpr UiColor gold{ .99f, .77f, .39f, 1 };
inline constexpr UiColor shadow{ .10f, .22f, .17f, .32f };
inline constexpr UiColor shade{ .10f, .19f, .16f, .48f };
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
            std::pair{ L"Tino’s Campus", 39.0f },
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
            screen_ = Screen::Play;
            interaction_.Reset();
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
            Fill(frame, { 0, 0, window.width, window.height }, shade);
            const bool starting = screen_ == Screen::Start;
            const auto card = PlaceUi(window, { 424 * scale, (starting ? 324 : 208) * scale }, UiAnchor::Center);
            Fill(frame, { card.x, card.y + 8 * scale, card.width, card.height }, shadow, 34 * scale);
            Fill(frame, card, paper, 34 * scale);

            const float center = window.width / 2;
            const float badge_size = (starting ? 128 : 48) * scale;
            Fill(frame, { center - badge_size / 2, card.y + 22 * scale, badge_size, badge_size },
                mint, badge_size * .36f);
            if (starting)
                frame.quads.push_back({ { center - 45 * scale, card.y + 41 * scale, 90 * scale, 90 * scale },
                    white, logo_ });
            else
                for (const float x : { -9.0f, 3.0f })
                    Fill(frame, { center + x * scale, card.y + 36 * scale, 6 * scale, 20 * scale },
                        green, 3 * scale);

            Text(frame, labels_[starting ? Title : PausedTitle],
                { center, card.y + (starting ? 184 : 92) * scale }, scale);
        }

        DrawButton(frame, button, scale);
        return frame;
    }

private:
    enum class Screen { Start, Play, Pause };
    enum Button : UiButtonId { Start = 1, Pause, Resume };
    enum Label : std::size_t { Title, PausedTitle, StartAction, PauseAction, ResumeAction, EscKey, EnterKey, LabelCount };

    [[nodiscard]] UiButton LayoutButton(UiSize window, float scale) const
    {
        switch (screen_)
        {
        case Screen::Start:
            return { Start, PlaceUi(window, { 244 * scale, 62 * scale }, UiAnchor::Center, { 0, 99 * scale }),
                labels_[StartAction] };
        case Screen::Play:
            return { Pause, PlaceUi(window, { 130 * scale, 44 * scale }, UiAnchor::TopRight,
                { -24 * scale, 24 * scale }), labels_[PauseAction] };
        case Screen::Pause:
            return { Resume, PlaceUi(window, { 244 * scale, 56 * scale }, UiAnchor::Center, { 0, 50 * scale }),
                labels_[ResumeAction] };
        }
        std::unreachable();
    }

    void DrawButton(UiFrame& frame, const UiButton& button, float scale) const
    {
        using namespace campus_ui;
        const auto rect = button.rect;
        const float radius = rect.height / 2;
        const bool hud = button.id == Pause;
        const bool pressed = interaction_.Pressed(button.id);
        const bool hovered = interaction_.Hovered(button.id);
        const float lift = (pressed ? 0 : 3) * scale;
        Fill(frame, { rect.x, rect.y + lift, rect.width, rect.height }, shadow, radius);

        if (interaction_.Focused(button.id))
        {
            const float border = 3 * scale;
            Fill(frame, { rect.x - border, rect.y - border, rect.width + 2 * border, rect.height + 2 * border },
                gold, radius + border);
        }

        const auto color = hud ? (pressed ? gold : hovered ? mint : paper)
            : pressed ? ink : hovered ? UiColor{ .24f, .43f, .34f, 1 } : green;
        Fill(frame, rect, color, radius);
        const float center_y = rect.y + radius;
        const float key_width = (hud ? 34 : 46) * scale;
        const float key_height = (hud ? 26 : 30) * scale;
        const float key_x = rect.x + rect.width - (hud ? 10 : 17) * scale - key_width;
        Fill(frame, { key_x, center_y - key_height / 2, key_width, key_height },
            hud ? green : mint, key_height / 2);
        Text(frame, labels_[hud ? EscKey : EnterKey], { key_x + key_width / 2, center_y }, scale,
            hud ? paper : ink);
        Text(frame, button.label, { (rect.x + key_x) / 2 + 4 * scale, center_y }, scale, hud ? ink : paper);
    }

    Screen screen_ = Screen::Start;
    UiTextureHandle logo_;
    std::array<UiTextureHandle, LabelCount> labels_;
    UiInteraction interaction_;
};
