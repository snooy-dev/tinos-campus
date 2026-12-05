// Copyright (c) 2026 Yoon-Seong Kim, Seong-Hyeon Cho. All rights reserved.

export module CampusMenu;

import std;
import GameUi;

export namespace campus_ui
{
inline constexpr UiColor paper{ 1, .984f, .906f, 1 };
inline constexpr UiColor ink{ .42f, .30f, .21f, 1 };
inline constexpr UiColor panel{ 1, .984f, .906f, 1 };
inline constexpr UiColor teal{ 0, .69f, .66f, 1 };
inline constexpr UiColor honey{ 1, .94f, .64f, 1 };
inline constexpr UiColor alert{ 1, .64f, .48f, 1 };
inline constexpr UiColor shadow{ .20f, .16f, .11f, .28f };
inline constexpr UiColor shade{ .18f, .20f, .12f, .35f };
inline constexpr UiColor white{ 1, 1, 1, 1 };

inline constexpr UiColor hint_ink{ .53f, .51f, .41f, 1 };
inline constexpr UiColor key_side{ .83f, .68f, .43f, 1 };
inline constexpr UiColor empty{ .933f, .894f, .796f, 1 };

[[nodiscard]] inline std::expected<UiTextureHandle, const char*> CreateText(
    IUiAssets& assets, const std::filesystem::path& content, float size, std::wstring_view text)
{
    return assets.CreateUiText(L"Jua", size, text, content / L"ui" / L"fonts" / L"Jua-Regular.ttf");
}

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

struct Hint
{
    UiTextureHandle key;
    UiTextureHandle action;
    bool enabled = true;
};

[[nodiscard]] inline UiSize Desired(const Hint& hint)
{
    const auto key = hint.key->Size();
    const auto action = hint.action->Size();
    return { key.width + 16 + 6 + action.width + 20,
        std::max(key.height + 10, action.height) + 12 };
}

inline void DrawHint(UiFrame& frame, const Hint& hint, UiRect bounds, float scale)
{
    const auto key = hint.key->Size();
    const float width = (key.width + 16) * scale;
    const float height = (key.height + 10) * scale;
    const float x = bounds.x + 10 * scale;
    const float y = bounds.y + (bounds.height - height) / 2;
    const float radius = 8 * scale;
    Fill(frame, bounds, paper, bounds.height / 2);
    Fill(frame, { x, y, width, height }, ink, radius);
    Fill(frame, { x + scale, y + scale, width - 2 * scale, height - 2 * scale }, key_side, radius);
    Fill(frame, { x + 2 * scale, y + scale, width - 4 * scale, height - 5 * scale }, paper, radius);
    Text(frame, hint.key, { x + width / 2, y + height / 2 - scale }, scale, ink);
    Text(frame, hint.action, { x + width + (6 + hint.action->Size().width / 2) * scale,
        bounds.y + bounds.height / 2 }, scale, hint.enabled ? hint_ink : empty);
}

struct HintLayout
{
    UiRect bounds{};
    float scale = 0;
    std::vector<UiRect> items;
};

[[nodiscard]] inline HintLayout LayoutHints(UiSize window, std::span<const Hint> hints)
{
    HintLayout layout;
    if (hints.empty() || window.width <= 0 || window.height <= 0) return layout;
    float widest = 0;
    for (const auto& hint : hints) widest = std::max(widest, Desired(hint).width);
    layout.scale = std::min(Scale(window), window.width / (widest + 48));
    const float available = window.width / layout.scale - 48;
    float x = 0, y = 0, row_height = 0, width = widest;
    for (const auto& hint : hints)
    {
        const auto size = Desired(hint);
        if (x > 0 && x + size.width > available)
        {
            y += row_height + 8;
            x = row_height = 0;
        }
        layout.items.push_back({ x, y, size.width, size.height });
        width = std::max(width, x + size.width);
        row_height = std::max(row_height, size.height);
        x += size.width + 10;
    }
    const float height = y + row_height;
    layout.scale = std::min(layout.scale, window.height / (height + 48));
    layout.bounds = PlaceUi(window, { width * layout.scale, height * layout.scale },
        UiAnchor::BottomRight, { -24 * layout.scale, -24 * layout.scale });
    for (auto& item : layout.items)
        item = { layout.bounds.x + item.x * layout.scale, layout.bounds.y + item.y * layout.scale,
            item.width * layout.scale, item.height * layout.scale };
    return layout;
}

inline void DrawHints(UiFrame& frame, std::span<const Hint> hints, const HintLayout& layout)
{
    if (layout.scale <= 0) return;
    for (std::size_t index = 0; index < hints.size(); ++index)
        DrawHint(frame, hints[index], layout.items[index], layout.scale);
}

}

export class CampusMenu
{
public:
    enum class Action { None, ReturnToTitle };

    std::expected<void, const char*> Initialize(IUiAssets& assets, const std::filesystem::path& content)
    {
        auto logo = assets.LoadUiImage(content / L"ui" / L"campus.png");
        if (!logo) return std::unexpected(logo.error());
        logo_ = std::move(*logo);

        constexpr std::array labels{
            std::pair{ L"일시정지", 32.0f },
            std::pair{ L"설정", 32.0f },
            std::pair{ L"시작하기", 22.0f },
            std::pair{ L"계속하기", 22.0f },
            std::pair{ L"설정", 22.0f },
            std::pair{ L"타이틀 화면으로", 22.0f },
            std::pair{ L"실내 카메라 상하 반전 꺼짐", 18.0f },
            std::pair{ L"실내 카메라 상하 반전 켜짐", 18.0f },
            std::pair{ L"뒤로", 22.0f },
            std::pair{ L"Esc", 14.0f },
            std::pair{ L"Enter", 14.0f },
        };
        static_assert(labels.size() == LabelCount);
        for (std::size_t index = 0; index < labels.size(); ++index)
        {
            const auto& [text, size] = labels[index];
            auto label = campus_ui::CreateText(assets, content, size, text);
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
    [[nodiscard]] bool InvertRoomMouseY() const { return invert_room_mouse_y_; }

    [[nodiscard]] Action Update(const UiInput& input)
    {
        std::array<UiButton, 3> storage;
        const auto buttons = LayoutButtons(input.window, campus_ui::Scale(input.window), storage);
        if (!buttons.empty() && input.focused &&
            std::ranges::none_of(buttons, [&](const auto& button) { return interaction_.Focused(button.id); }))
            interaction_.Reset(buttons.front().id);
        const auto action = interaction_.Update(buttons, input);
        auto activated = action.button;
        if (action.escape)
        {
            switch (screen_)
            {
            case Screen::Start:
                break;
            case Screen::Play:
                screen_ = Screen::Pause;
                interaction_.Reset(Resume);
                break;
            case Screen::Pause:
                activated = Resume;
                break;
            case Screen::Settings:
                activated = Back;
                break;
            }
        }
        switch (activated)
        {
        case Start:
        case Resume:
            BeginPlay();
            break;
        case Settings:
            screen_ = Screen::Settings;
            interaction_.Reset(InvertRoomMouse);
            break;
        case Title:
            screen_ = Screen::Start;
            interaction_.Reset(Start);
            return Action::ReturnToTitle;
        case InvertRoomMouse:
            invert_room_mouse_y_ = !invert_room_mouse_y_;
            break;
        case Back:
            screen_ = Screen::Pause;
            interaction_.Reset(Settings);
            break;
        default:
            break;
        }
        return Action::None;
    }

    [[nodiscard]] UiFrame Draw(UiSize window) const
    {
        using namespace campus_ui;
        UiFrame frame{ window };
        if (!Paused()) return frame;

        const float scale = Scale(window);
        const bool starting = screen_ == Screen::Start;
        const bool settings = screen_ == Screen::Settings;
        const auto card = LayoutCard(window, scale);
        if (starting)
        {
            frame.quads.push_back({ { card.x, card.y, card.width, card.width * (176.0f / 512.0f) },
                white, logo_ });
        }
        else
        {
            Fill(frame, { 0, 0, window.width, window.height }, shade);
            Fill(frame, { card.x, card.y + 5 * scale, card.width, card.height }, shadow, 16 * scale);
            Fill(frame, card, panel, 16 * scale);
            Text(frame, labels_[settings ? SettingsTitle : PausedTitle],
                { card.x + card.width / 2, card.y + 34 * scale }, scale);
        }

        std::array<UiButton, 3> storage;
        const auto buttons = LayoutButtons(window, scale, storage);
        const UiButton* focused = &buttons.front();
        for (const auto& button : buttons)
        {
            DrawButton(frame, button, scale);
            if (interaction_.Focused(button.id)) focused = &button;
        }
        const std::array hints{ Hint{ labels_[EnterKey], focused->label },
            Hint{ labels_[EscKey], labels_[settings ? BackAction : ResumeAction] } };
        const auto visible = std::span{ hints }.first(starting ? 1 : 2);
        DrawHints(frame, visible, LayoutHints(window, visible));
        return frame;
    }

private:
    enum class Screen { Start, Play, Pause, Settings };
    enum Button : UiButtonId { Start = 1, Resume, Settings, Title, InvertRoomMouse, Back };
    enum Label : std::size_t
    {
        PausedTitle, SettingsTitle, StartAction, ResumeAction, SettingsAction, TitleAction,
        InvertRoomMouseOff, InvertRoomMouseOn, BackAction, EscKey, EnterKey, LabelCount
    };

    [[nodiscard]] UiRect LayoutCard(UiSize window, float scale) const
    {
        if (screen_ == Screen::Start)
            return { 28 * scale, window.height - 213 * scale, 378 * scale, 183 * scale };
        const float height = screen_ == Screen::Settings ? 190.0f : 250.0f;
        return PlaceUi(window, { 312 * scale, height * scale }, UiAnchor::Center);
    }

    [[nodiscard]] std::span<const UiButton> LayoutButtons(UiSize window, float scale,
        std::span<UiButton, 3> buttons) const
    {
        if (!Paused()) return {};
        const auto card = LayoutCard(window, scale);
        const bool starting = screen_ == Screen::Start;
        const float inset = (starting ? 54 : 24) * scale;
        const float top = (starting ? 131 : 66) * scale;
        const auto button = [&](Button id, Label label, int row) -> UiButton {
            return { id, { card.x + inset, card.y + top + row * 60 * scale,
                card.width - 2 * inset, 46 * scale }, labels_[label] };
        };
        if (starting)
        {
            buttons[0] = button(Start, StartAction, 0);
            return buttons.first<1>();
        }
        if (screen_ == Screen::Settings)
        {
            buttons[0] = button(InvertRoomMouse, invert_room_mouse_y_ ? InvertRoomMouseOn : InvertRoomMouseOff, 0);
            buttons[1] = button(Back, BackAction, 1);
            return buttons.first<2>();
        }
        buttons[0] = button(Resume, ResumeAction, 0);
        buttons[1] = button(Settings, SettingsAction, 1);
        buttons[2] = button(Title, TitleAction, 2);
        return buttons;
    }

    void DrawButton(UiFrame& frame, const UiButton& button, float scale) const
    {
        using namespace campus_ui;
        const auto rect = button.rect;
        const float radius = rect.height / 2;
        const bool pressed = interaction_.Pressed(button.id);
        const bool hovered = interaction_.Hovered(button.id);
        const float lift = (pressed ? 0 : 3) * scale;
        Fill(frame, { rect.x, rect.y + lift, rect.width, rect.height }, shadow, radius);

        if (interaction_.Focused(button.id))
        {
            const float gap = 3 * scale;
            Fill(frame, { rect.x - 2 * gap, rect.y - 2 * gap, rect.width + 4 * gap, rect.height + 4 * gap },
                teal, radius + 2 * gap);
            Fill(frame, { rect.x - gap, rect.y - gap, rect.width + 2 * gap, rect.height + 2 * gap },
                panel, radius + gap);
        }

        constexpr UiColor hover_sage{ .17f, .63f, .58f, 1 };
        const auto surface = pressed ? ink : hovered ? hover_sage : teal;
        const float center_y = rect.y + rect.height / 2;
        Fill(frame, rect, surface, rect.height / 2);
        Text(frame, button.label, { rect.x + rect.width / 2, center_y }, scale, paper);
    }

    Screen screen_ = Screen::Start;
    UiTextureHandle logo_;
    std::array<UiTextureHandle, LabelCount> labels_;
    UiInteraction interaction_;
    bool invert_room_mouse_y_ = false;
};
