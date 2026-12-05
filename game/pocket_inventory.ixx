// Copyright (c) 2026 Yoon-Seong Kim, Seong-Hyeon Cho. All rights reserved.

export module PocketInventory;

import std;
import GameUi;
import CampusMenu;

export struct PocketBlueprint
{
    std::wstring name;
    std::filesystem::path icon;
};

export class PocketInventory
{
public:
    std::expected<void, const char*> Initialize(IUiAssets& assets, const std::filesystem::path& content,
        std::span<const PocketBlueprint> blueprints)
    {
        constexpr std::array labels{
            std::pair{ L"닫기", 34.0f },
            std::pair{ L"선택", 34.0f },
            std::pair{ L"I   포켓 열기", 16.0f },
            std::pair{ L"0", 54.0f },
            std::pair{ L"Esc", 28.0f },
            std::pair{ L"뒤로", 34.0f },
            std::pair{ L"사용", 44.0f },
            std::pair{ L"버리기", 44.0f },
        };
        static_assert(labels.size() == LabelCount);
        const std::wstring font = L"Jua";
        const auto font_file = content / L"ui" / L"fonts" / L"Jua-Regular.ttf";
        for (std::size_t index = 0; index < labels.size(); ++index)
        {
            const auto& [text, size] = labels[index];
            auto label = assets.CreateUiText(font, size, text, font_file);
            if (!label) return std::unexpected(label.error());
            labels_[index] = std::move(*label);
        }
        auto money = assets.LoadUiImage(content / L"ui" / L"money_bundle.png");
        if (!money) return std::unexpected(money.error());
        money_icon_ = std::move(*money);
        panel_shape_ = MakePanelShape();
        key_shape_ = MakeShape({ 112, 64 }, { 22, 3 }, {
            {{ 44, 0 }, { 79, 0 }, { 95, 4 }},
            {{ 106, 6 }, { 110, 10 }, { 110, 23 }},
            {{ 113, 33 }, { 112, 46 }, { 106, 54 }},
            {{ 104, 60 }, { 90, 62 }, { 74, 62 }},
            {{ 52, 65 }, { 24, 63 }, { 13, 59 }},
            {{ 4, 57 }, { 1, 50 }, { 1, 39 }},
            {{ -1, 28 }, { 1, 12 }, { 7, 8 }},
            {{ 10, 5 }, { 16, 4 }, { 22, 3 }},
        });
        wallet_shape_ = MakeShape({ 240, 124 }, { 80, 8 }, {
            {{ 110, 0 }, { 180, -4 }, { 211, 11 }},
            {{ 252, 33 }, { 244, 89 }, { 204, 105 }},
            {{ 158, 118 }, { 89, 128 }, { 50, 120 }},
            {{ 5, 115 }, { -8, 72 }, { 8, 43 }},
            {{ 20, 22 }, { 49, 15 }, { 80, 8 }},
        });
        tooltip_shape_ = MakeShape({ 400, 116 }, { 195, 0 }, {
            {{ 320, 0 }, { 400, -5 }, { 400, 49 }},
            {{ 400, 103 }, { 331, 100 }, { 222, 100 }},
            {{ 211, 100 }, { 204, 114 }, { 197, 114 }},
            {{ 190, 114 }, { 184, 100 }, { 174, 100 }},
            {{ 66, 100 }, { 0, 106 }, { 0, 51 }},
            {{ 0, -3 }, { 77, 0 }, { 195, 0 }},
        });
        action_menu_shape_ = MakeShape({ kMenuWidth, kMenuHeight }, { 206, 5 }, {
            {{ 289, 2 }, { 402, 0 }, { 451, 36 }},
            {{ 479, 54 }, { 485, 102 }, { 472, 142 }},
            {{ 447, 207 }, { 352, 220 }, { 269, 226 }},
            {{ 194, 231 }, { 106, 229 }, { 50, 202 }},
            {{ 5, 179 }, { -9, 143 }, { 9, 100 }},
            {{ 32, 46 }, { 110, 12 }, { 206, 5 }},
        });
        action_underline_shape_ = MakeShape({ 144, 24 }, { 8, 9 }, {
            {{ 27, 4 }, { 101, 2 }, { 132, 5 }},
            {{ 145, 6 }, { 146, 15 }, { 135, 17 }},
            {{ 101, 22 }, { 54, 19 }, { 17, 22 }},
            {{ 1, 24 }, { -3, 14 }, { 8, 9 }},
        });
        mouse_shape_ = MakeShape({ 34, 46 }, { 17, 0 }, {
            {{ 29, 0 }, { 34, 7 }, { 34, 17 }},
            {{ 34, 33 }, { 33, 45 }, { 17, 46 }},
            {{ 4, 46 }, { 0, 36 }, { 0, 22 }},
            {{ 0, 8 }, { 6, 0 }, { 17, 0 }},
        });
        mouse_left_shape_ = MakeShape({ 14, 17 }, { 14, 0 }, {
            {{ 5, 0 }, { 0, 6 }, { 0, 15 }},
            {{ 0, 16 }, { 1, 17 }, { 2, 17 }},
            {{ 8, 17 }, { 14, 17 }, { 14, 17 }},
            {{ 14, 12 }, { 14, 5 }, { 14, 0 }},
        });
        blueprints_.clear();
        for (std::size_t index = 0; index < std::min(blueprints.size(), kCapacity); ++index)
        {
            const auto& blueprint = blueprints[index];
            auto label = assets.CreateUiText(font, 44.0f,
                blueprint.name.empty() ? L"설계도" : blueprint.name, font_file);
            if (!label) return std::unexpected(label.error());
            auto icon = assets.LoadUiImage(content / L"ui" / L"blueprints" / blueprint.icon);
            blueprints_.push_back({ std::move(*label), icon ? std::move(*icon) : UiTextureHandle{}, index });
        }
        selected_ = std::min(selected_, SlotCount() - 1);
        view_ = View::Closed;
        pressed_.reset();
        return {};
    }

    [[nodiscard]] bool Open() const { return view_ != View::Closed; }

    void Show()
    {
        view_ = View::Grid;
        pressed_.reset();
    }

    std::optional<std::size_t> Update(const UiInput& input, bool can_place)
    {
        if (!input.focused)
        {
            DismissActions();
            return std::nullopt;
        }
        if (!input.pointer_available) pressed_.reset();

        const Layout layout{ input.window, SlotCount() };
        const auto hit = [&](UiPoint point) -> std::optional<std::size_t> {
            if (!input.pointer_available || layout.scale <= 0) return std::nullopt;
            if (!Open())
            {
                if (InsidePill(Launcher(input.window), point)) return LauncherButton;
                return std::nullopt;
            }
            if (view_ == View::Actions)
            {
                const auto menu = layout.Actions(input.window, selected_);
                if (menu.discard.Contains(point)) return DiscardAction;
                if (menu.use.Contains(point))
                {
                    if (can_place) return UseAction;
                    return std::nullopt;
                }
                if (InsideShape(menu.bounds, point, *action_menu_shape_)) return std::nullopt;
                if (InsidePill(layout.close, point)) return CloseButton;
                return OutsideMenu;
            }
            if (InsidePill(layout.close, point)) return CloseButton;
            if (selected_ < blueprints_.size() && InsidePill(layout.SelectionHint(), point))
                return SelectButton;
            return layout.SlotAt(point);
        };

        for (const auto& event : input.events)
        {
            if (event.type == UiEventType::Pocket)
            {
                if (Open())
                {
                    view_ = View::Closed;
                    pressed_.reset();
                }
                else
                    Show();
                return std::nullopt;
            }
            if (event.type == UiEventType::Escape)
            {
                Back();
                return std::nullopt;
            }
            if (event.type == UiEventType::Cancel)
            {
                DismissActions();
                return std::nullopt;
            }
            if (event.type == UiEventType::Press)
            {
                pressed_ = hit(event.cursor);
                if (pressed_ == OutsideMenu)
                {
                    DismissActions();
                    return std::nullopt;
                }
                continue;
            }
            if (event.type == UiEventType::Release)
            {
                const auto pressed = std::exchange(pressed_, std::nullopt);
                if (!pressed || pressed != hit(event.cursor)) continue;
                switch (*pressed)
                {
                case LauncherButton:
                    Show();
                    return std::nullopt;
                case CloseButton:
                    Back();
                    return std::nullopt;
                case SelectButton:
                    view_ = View::Actions;
                    return std::nullopt;
                case UseAction:
                    view_ = View::Closed;
                    return blueprints_[selected_].source_index;
                case DiscardAction:
                    blueprints_.erase(blueprints_.begin() + static_cast<std::ptrdiff_t>(selected_));
                    selected_ = blueprints_.empty() ? 0 : std::min(selected_, blueprints_.size() - 1);
                    view_ = View::Grid;
                    return std::nullopt;
                default:
                    selected_ = *pressed;
                    if (selected_ < blueprints_.size())
                    {
                        view_ = View::Actions;
                        return std::nullopt;
                    }
                    continue;
                }
            }
            if (view_ != View::Grid) continue;
            switch (event.type)
            {
            case UiEventType::OrbitLeft:
                if (selected_ % kColumns != 0) --selected_;
                break;
            case UiEventType::OrbitRight:
                if (selected_ % kColumns != kColumns - 1) ++selected_;
                break;
            case UiEventType::OrbitUp:
                if (selected_ >= kColumns) selected_ -= kColumns;
                break;
            case UiEventType::OrbitDown:
                if (selected_ + kColumns < layout.slot_count) selected_ += kColumns;
                break;
            case UiEventType::TabPress:
                selected_ = (selected_ + 1) % layout.slot_count;
                break;
            case UiEventType::ShiftTabPress:
                selected_ = (selected_ + layout.slot_count - 1) % layout.slot_count;
                break;
            default:
                break;
            }
        }
        return std::nullopt;
    }

    [[nodiscard]] UiFrame Draw(const UiInput& input, bool can_place) const
    {
        UiFrame frame{ input.window };
        const Layout layout{ input.window, SlotCount() };
        if (!Open() || layout.scale <= 0) return frame;

        using namespace campus_ui;
        const float scale = layout.scale;
        const bool pointer = input.focused && input.pointer_available;
        const auto hovered = view_ == View::Grid && pointer ? layout.SlotAt(input.cursor) : std::nullopt;
        const auto focus = hovered.value_or(selected_);
        frame.quads.push_back({ layout.panel, kPaper, panel_shape_ });

        for (std::size_t index = 0; index < layout.slot_count; ++index)
        {
            const auto slot = layout.Slot(index);
            const bool occupied = index < blueprints_.size();
            if (index == focus)
                Fill(frame, slot, kTeal, slot.width / 2);
            else if (!occupied)
                Fill(frame, { slot.x + 23 * scale, slot.y + 23 * scale, 42 * scale, 42 * scale },
                    kEmptyMarker, 21 * scale);
            if (occupied && blueprints_[index].icon)
                DrawText(frame, blueprints_[index].icon, slot, scale * .88f, white);
        }

        const auto wallet = layout.Rect(102, layout.footer_top, 240, 124);
        frame.quads.push_back({ wallet, kPaper, wallet_shape_ });
        frame.quads.push_back({ { wallet.x + 8 * scale, wallet.y + 8 * scale,
            wallet.width - 16 * scale, wallet.height - 16 * scale }, kGold, wallet_shape_ });
        DrawText(frame, labels_[Balance], layout.Rect(182, layout.footer_top + 30, 80, 64), scale, kPaper);
        frame.quads.push_back({ layout.Rect(166, layout.footer_top - 65, 112, 112), white, money_icon_ });

        Fill(frame, layout.close, kPaper, layout.close.height / 2);
        DrawKey(frame, labels_[KeyClose], { layout.close.x + 10 * scale, layout.close.y + 7 * scale,
            80 * scale, 50 * scale }, scale);
        DrawText(frame, labels_[view_ == View::Actions ? BackLabel : Close], { layout.close.x + 98 * scale,
            layout.close.y, layout.close.width - 110 * scale, layout.close.height }, scale, kHintInk);
        const auto action = layout.SelectionHint();
        const bool available = view_ == View::Grid && selected_ < blueprints_.size();
        Fill(frame, action, kPaper, action.height / 2);
        DrawMouse(frame, { action.x + 92 * scale, action.y + 9 * scale,
            34 * scale, 46 * scale }, scale, available);
        DrawText(frame, labels_[Select], { action.x + 134 * scale, action.y,
            85 * scale, action.height }, scale, available ? kHintInk : kEmptyMarker);

        if (view_ == View::Actions)
        {
            const auto menu = layout.Actions(input.window, selected_);
            const bool hover_discard = pointer && menu.discard.Contains(input.cursor);
            frame.quads.push_back({ menu.bounds, kMenuPaper, action_menu_shape_ });
            DrawAction(frame, menu.use, UseLabel, scale, can_place, can_place && !hover_discard);
            DrawAction(frame, menu.discard, DiscardLabel, scale, true, hover_discard);
        }
        else if (hovered && *hovered < blueprints_.size() && blueprints_[*hovered].label)
        {
            const auto slot = layout.Slot(*hovered);
            const auto& label = blueprints_[*hovered].label;
            const float width = std::clamp(label->Size().width + 64, 200.0f, 560.0f) * scale;
            const float center = slot.x + slot.width / 2;
            const float x = std::clamp(center - width / 2, 8 * scale, input.window.width - width - 8 * scale);
            const UiRect tooltip{ x, slot.y - 114 * scale, width, 116 * scale };
            frame.quads.push_back({ tooltip, kTooltip, tooltip_shape_ });
            DrawText(frame, label, { x + 28 * scale, tooltip.y + 8 * scale,
                width - 56 * scale, 84 * scale }, scale, kPaper);
        }
        return frame;
    }

    void DrawLauncher(UiFrame& frame) const
    {
        const float scale = LauncherScale(frame.window);
        if (Open() || scale <= 0) return;
        const auto bounds = Launcher(frame.window);
        campus_ui::Fill(frame, bounds, kTeal, bounds.height / 2);
        DrawText(frame, labels_[OpenPocket], bounds, scale, campus_ui::white);
    }

    [[nodiscard]] bool PointerOverLauncher(UiSize window, UiPoint cursor) const
    {
        return !Open() && InsidePill(Launcher(window), cursor);
    }

private:
    static constexpr std::size_t kColumns = 10, kMinimumRows = 2, kMaximumRows = 4;
    static constexpr std::size_t kCapacity = kColumns * kMaximumRows;
    enum class View { Closed, Grid, Actions };
    enum Target : std::size_t { LauncherButton = kCapacity, SelectButton, CloseButton, UseAction,
        DiscardAction, OutsideMenu };
    static constexpr float kPanelWidth = 1194, kPanelBaseHeight = 382, kRowStep = 118;
    static constexpr float kMenuWidth = 480, kMenuHeight = 230;
    static constexpr UiColor kPaper{ 1, .984f, .906f, 1 };
    static constexpr UiColor kTeal{ 0, .69f, .66f, 1 };
    static constexpr UiColor kTooltip{ .22f, .69f, .65f, 1 };
    static constexpr UiColor kEmptyMarker{ .933f, .894f, .796f, 1 };
    static constexpr UiColor kGold{ .72f, .64f, .23f, 1 };
    static constexpr UiColor kHintInk{ .53f, .51f, .41f, 1 };

    static constexpr UiColor kKeyOutline{ .42f, .30f, .21f, 1 };
    static constexpr UiColor kKeySide{ .83f, .68f, .43f, 1 };

    static constexpr UiColor kMenuPaper{ 1, 238.0f / 255, 160.0f / 255, 1 };
    static constexpr UiColor kMenuHighlight{ 1, .8f, 0, 1 };
    static constexpr UiColor kMenuDisabled{ .57f, .48f, .29f, 1 };

    enum Label { Close, Select, OpenPocket, Balance, KeyClose, BackLabel, UseLabel, DiscardLabel, LabelCount };

    void Back()
    {
        view_ = view_ == View::Actions ? View::Grid : View::Closed;
        pressed_.reset();
    }

    void DismissActions()
    {
        if (view_ == View::Actions) view_ = View::Grid;
        pressed_.reset();
    }

    [[nodiscard]] std::size_t SlotCount() const
    {
        const std::size_t rows = (blueprints_.size() + kColumns - 1) / kColumns;
        return std::max(rows, kMinimumRows) * kColumns;
    }

    struct ActionMenuLayout { UiRect bounds, use, discard; };

    struct Layout
    {
        Layout(UiSize window, std::size_t slots)
            : slot_count(slots),
              footer_top(kPanelBaseHeight + static_cast<float>(slots / kColumns - kMinimumRows) * kRowStep + 12),
              scale(std::max(0.0f, std::min({ window.width / 1920, window.height / 1080,
                  window.height * .76f / (footer_top + 124) }))),
              panel{ (window.width - kPanelWidth * scale) / 2, window.height * (137.0f / 1080),
                  kPanelWidth * scale, (footer_top - 12) * scale },
              close{ window.width - 608 * scale, window.height - 74 * scale, 240 * scale, 64 * scale }
        {
        }

        [[nodiscard]] UiRect Rect(float x, float y, float width, float height) const
        {
            return { panel.x + x * scale, panel.y + y * scale, width * scale, height * scale };
        }

        [[nodiscard]] UiRect Slot(std::size_t index) const
        {
            const auto column = static_cast<float>(index % kColumns);
            const auto row = static_cast<float>(index / kColumns);
            const float side = (column - 4.5f) / 4.5f;
            const float curve = 60 * side * side;
            return Rect(101 + column * 100.5f, 59 + row * kRowStep + curve, 88, 88);
        }

        [[nodiscard]] std::optional<std::size_t> SlotAt(UiPoint point) const
        {
            for (std::size_t index = 0; index < slot_count; ++index)
                if (InsidePill(Slot(index), point)) return index;
            return std::nullopt;
        }

        [[nodiscard]] UiRect SelectionHint() const
        {
            return { close.x + 252 * scale, close.y, 300 * scale, close.height };
        }

        [[nodiscard]] ActionMenuLayout Actions(UiSize window, std::size_t selected) const
        {
            const auto slot = Slot(selected);
            const float width = kMenuWidth * scale, height = kMenuHeight * scale;
            const float margin = 8 * scale;
            const float x = std::clamp(slot.x + (slot.width - width) / 2, margin, window.width - width - margin);
            const float y = std::clamp(slot.y - height - margin, margin, window.height - height - margin);
            return { { x, y, width, height },
                { x + 120 * scale, y + 40 * scale, 240 * scale, 70 * scale },
                { x + 120 * scale, y + 118 * scale, 240 * scale, 70 * scale } };
        }

        std::size_t slot_count;
        float footer_top;
        float scale;
        UiRect panel;
        UiRect close;
    };

    struct Curve { UiPoint first, second, end; };

    static UiTextureHandle MakeShape(UiSize size, UiPoint start, std::initializer_list<Curve> curves)
    {
        std::vector<UiPoint> outline{ start };
        for (const auto& curve : curves)
        {
            for (unsigned step = 1; step <= 32; ++step)
            {
                const float t = step / 32.0f, u = 1 - t;
                outline.push_back({ u * u * u * start.x + 3 * u * u * t * curve.first.x +
                    3 * u * t * t * curve.second.x + t * t * t * curve.end.x,
                    u * u * u * start.y + 3 * u * u * t * curve.first.y +
                    3 * u * t * t * curve.second.y + t * t * t * curve.end.y });
            }
            start = curve.end;
        }
        const auto width = static_cast<unsigned>(size.width);
        const auto height = static_cast<unsigned>(size.height);
        std::vector<std::byte> pixels(std::size_t{ width } * height * 4);
        std::vector<float> coverage(width);
        std::vector<float> intersections;
        for (unsigned y = 0; y < height; ++y)
        {
            std::ranges::fill(coverage, 0.0f);
            for (unsigned sample = 0; sample < 4; ++sample)
            {
                const float scan = y + (sample + .5f) / 4;
                intersections.clear();
                for (std::size_t i = 0; i < outline.size(); ++i)
                {
                    const auto a = outline[i], b = outline[(i + 1) % outline.size()];
                    if ((a.y <= scan && b.y > scan) || (b.y <= scan && a.y > scan))
                        intersections.push_back(a.x + (scan - a.y) * (b.x - a.x) / (b.y - a.y));
                }
                std::ranges::sort(intersections);
                for (std::size_t i = 0; i + 1 < intersections.size(); i += 2)
                {
                    const float left = std::clamp(intersections[i], 0.0f, size.width);
                    const float right = std::clamp(intersections[i + 1], 0.0f, size.width);
                    for (unsigned x = static_cast<unsigned>(left);
                        x < std::min(width, static_cast<unsigned>(std::ceil(right))); ++x)
                        coverage[x] += std::max(0.0f, std::min(right, x + 1.0f) - std::max(left, float(x))) / 4;
                }
            }
            for (unsigned x = 0; x < width; ++x)
            {
                const auto alpha = static_cast<std::byte>(
                    static_cast<unsigned>(std::clamp(coverage[x], 0.0f, 1.0f) * 255));
                std::fill_n(pixels.data() + (std::size_t{ y } * width + x) * 4, 4, alpha);
            }
        }
        return std::make_shared<UiTexture>(size, width, height, std::move(pixels));
    }

    static UiTextureHandle MakePanelShape()
    {
        return MakeShape({ kPanelWidth, kPanelBaseHeight }, { 250, 22 }, {
            {{ 500, -16 }, { 850, -9 }, { 1023, 44 }},
            {{ 1120, 72 }, { 1179, 130 }, { 1191, 188 }},
            {{ 1210, 274 }, { 1165, 350 }, { 1090, 369 }},
            {{ 1000, 397 }, { 912, 359 }, { 756, 350 }},
            {{ 568, 325 }, { 420, 350 }, { 263, 371 }},
            {{ 139, 391 }, { 64, 380 }, { 28, 337 }},
            {{ -16, 282 }, { -7, 199 }, { 27, 152 }},
            {{ 75, 86 }, { 150, 38 }, { 250, 22 }},
        });
    }

    static bool InsidePill(UiRect bounds, UiPoint point)
    {
        if (!bounds.Contains(point)) return false;
        const float radius = bounds.height / 2;
        const float center_x = bounds.width <= bounds.height ? bounds.x + bounds.width / 2 :
            std::clamp(point.x, bounds.x + radius, bounds.x + bounds.width - radius);
        const float x = point.x - center_x;
        const float y = point.y - bounds.y - radius;
        return x * x + y * y <= radius * radius;
    }

    static bool InsideShape(UiRect bounds, UiPoint point, const UiTexture& shape)
    {
        if (!bounds.Contains(point)) return false;
        const auto width = shape.PixelWidth(), height = shape.PixelHeight();
        const auto x = std::min(static_cast<unsigned>((point.x - bounds.x) * width / bounds.width), width - 1);
        const auto y = std::min(static_cast<unsigned>((point.y - bounds.y) * height / bounds.height), height - 1);
        return shape.Pixels()[(std::size_t{ y } * width + x) * 4 + 3] != std::byte{};
    }

    static float LauncherScale(UiSize window)
    {
        return std::clamp(std::min(window.width / 340, window.height / 150), 0.0f, 1.0f);
    }

    static UiRect Launcher(UiSize window)
    {
        const auto scale = LauncherScale(window);
        return PlaceUi(window, { 136 * scale, 36 * scale }, UiAnchor::TopLeft, { 24 * scale, 24 * scale });
    }

    void DrawKey(UiFrame& frame, const UiTextureHandle& label, UiRect bounds, float scale) const
    {
        frame.quads.push_back({ bounds, kKeyOutline, key_shape_ });
        frame.quads.push_back({ { bounds.x + 2 * scale, bounds.y + 2 * scale,
            bounds.width - 4 * scale, bounds.height - 4 * scale }, kKeySide, key_shape_ });
        frame.quads.push_back({ { bounds.x + 3 * scale, bounds.y + 2 * scale,
            bounds.width - 6 * scale, bounds.height - 10 * scale }, kPaper, key_shape_ });
        DrawText(frame, label, { bounds.x + 8 * scale, bounds.y + 2 * scale,
            bounds.width - 16 * scale, bounds.height - 10 * scale }, scale, kKeyOutline);
    }

    void DrawMouse(UiFrame& frame, UiRect bounds, float scale, bool available) const
    {
        using campus_ui::Fill;
        const auto outline = available ? kKeyOutline : kEmptyMarker;
        frame.quads.push_back({ bounds, outline, mouse_shape_ });
        frame.quads.push_back({ { bounds.x + 2 * scale, bounds.y + 2 * scale,
            bounds.width - 4 * scale, bounds.height - 4 * scale }, kPaper, mouse_shape_ });
        frame.quads.push_back({ { bounds.x + 3 * scale, bounds.y + 3 * scale,
            14 * scale, 17 * scale }, available ? kMenuHighlight : kEmptyMarker, mouse_left_shape_ });
        Fill(frame, { bounds.x + 16 * scale, bounds.y + 2 * scale, 2 * scale, 18 * scale }, outline, 0);
        Fill(frame, { bounds.x + 2 * scale, bounds.y + 19 * scale, 30 * scale, 2 * scale }, outline, 0);
    }

    void DrawAction(UiFrame& frame, UiRect row, Label label, float scale, bool enabled, bool highlighted) const
    {
        if (highlighted)
        {
            const float width = (label == UseLabel ? 104 : 144) * scale;
            frame.quads.push_back({ { row.x + (row.width - width) / 2, row.y + 43 * scale,
                width, 24 * scale }, kMenuHighlight, action_underline_shape_ });
        }
        DrawText(frame, labels_[label], row, scale, enabled ? kKeyOutline : kMenuDisabled);
    }

    static void DrawText(UiFrame& frame, const UiTextureHandle& texture, UiRect bounds, float scale,
        UiColor color)
    {
        if (!texture) return;
        const auto size = texture->Size();
        scale = std::min({ scale, bounds.width / size.width, bounds.height / size.height });
        const float width = size.width * scale;
        const float height = size.height * scale;
        const auto x = bounds.x + (bounds.width - width) / 2;
        frame.quads.push_back({ { x, bounds.y + (bounds.height - height) / 2, width, height }, color, texture });
    }

    UiTextureHandle panel_shape_, tooltip_shape_, wallet_shape_, money_icon_, key_shape_;
    UiTextureHandle action_menu_shape_, action_underline_shape_, mouse_shape_, mouse_left_shape_;
    std::array<UiTextureHandle, LabelCount> labels_;
    struct Entry
    {
        UiTextureHandle label;
        UiTextureHandle icon;
        std::size_t source_index;
    };
    std::vector<Entry> blueprints_;
    std::optional<std::size_t> pressed_;
    std::size_t selected_ = 0;
    View view_ = View::Closed;
};
