// Copyright (c) 2026 Yoon-Seong Kim, Seong-Hyeon Cho. All rights reserved.

export module PocketInventory;

import std;
import GameUi;

export class PocketInventory
{
public:
    std::expected<void, const char*> Initialize(IUiAssets& assets, std::span<const std::wstring> blueprints)
    {
        constexpr std::array labels{
            std::pair{ L"빈 슬롯", 16.0f },
            std::pair{ L"지금은 배치할 수 없습니다", 15.0f },
            std::pair{ L"Enter   배치하기", 15.0f },
            std::pair{ L"← ↑ ↓ →   이동", 15.0f },
            std::pair{ L"Esc   닫기", 15.0f },
            std::pair{ L"I   포켓 열기", 16.0f },
        };
        const std::wstring font = L"Segoe UI";
        for (std::size_t index = 0; index < labels.size(); ++index)
        {
            const auto& [text, size] = labels[index];
            auto label = assets.CreateUiText(font, size, text);
            if (!label) return std::unexpected(label.error());
            labels_[index] = std::move(*label);
        }
        blueprints_.clear();
        for (const auto& name : blueprints.first(std::min(blueprints.size(), kCapacity)))
        {
            auto label = assets.CreateUiText(font, 17.0f, name.empty() ? L"설계도" : name.c_str());
            if (!label) return std::unexpected(label.error());
            blueprints_.push_back(std::move(*label));
        }
        return {};
    }

    [[nodiscard]] bool Open() const { return open_; }

    std::optional<std::size_t> Update(const UiInput& input, bool can_place)
    {
        if (!input.focused || !input.pointer_available) pressed_.reset();
        if (!input.focused) return std::nullopt;

        const Layout layout{ input.window };
        const auto hit = [&](UiPoint point) -> std::optional<std::size_t> {
            if (!input.pointer_available || layout.scale <= 0) return std::nullopt;
            if (!open_)
            {
                if (InsidePill(Launcher(input.window), point)) return kLauncher;
                return std::nullopt;
            }
            if (InsidePill(layout.close, point)) return kClose;
            if (can_place && selected_ < blueprints_.size() && InsidePill(layout.Action(selected_), point))
                return kAction;
            for (std::size_t index = 0; index < kCapacity; ++index)
                if (InsidePill(layout.Slot(index), point)) return index;
            return std::nullopt;
        };

        for (const auto& event : input.events)
        {
            if (event.type == UiEventType::Pocket)
            {
                open_ = !open_;
                pressed_.reset();
                return std::nullopt;
            }
            if (event.type == UiEventType::Escape)
            {
                pressed_.reset();
                open_ = false;
                return std::nullopt;
            }
            if (event.type == UiEventType::Cancel)
            {
                pressed_.reset();
                continue;
            }
            if (event.type == UiEventType::Press)
            {
                pressed_ = hit(event.cursor);
                continue;
            }

            bool activate = event.type == UiEventType::Activate;
            if (event.type == UiEventType::Release)
            {
                const auto pressed = std::exchange(pressed_, std::nullopt);
                if (!pressed || pressed != hit(event.cursor)) continue;
                if (*pressed == kLauncher)
                {
                    open_ = true;
                    return std::nullopt;
                }
                if (*pressed == kClose)
                {
                    open_ = false;
                    return std::nullopt;
                }
                if (*pressed != kAction)
                {
                    selected_ = *pressed;
                    continue;
                }
                activate = true;
            }
            if (!open_) continue;
            if (activate && can_place && selected_ < blueprints_.size())
            {
                open_ = false;
                pressed_.reset();
                return selected_;
            }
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
                if (selected_ < kCapacity - kColumns) selected_ += kColumns;
                break;
            case UiEventType::Next:
                selected_ = (selected_ + 1) % kCapacity;
                break;
            case UiEventType::Previous:
                selected_ = (selected_ + kCapacity - 1) % kCapacity;
                break;
            default:
                break;
            }
        }
        return std::nullopt;
    }

    [[nodiscard]] UiFrame Draw(UiSize window, bool can_place) const
    {
        UiFrame frame{ window };
        const Layout layout{ window };
        if (!open_ || layout.scale <= 0) return frame;

        const float scale = layout.scale;
        frame.quads.push_back({ layout.Rect(0, 6, kPanelWidth, kPanelHeight), { .16f, .14f, .09f, .30f }, {}, 82 * scale });
        frame.quads.push_back({ layout.panel, kPaper, {}, 82 * scale });

        for (std::size_t index = 0; index < kCapacity; ++index)
        {
            const auto slot = layout.Slot(index);
            const bool selected = index == selected_;
            frame.quads.push_back({ slot, selected ? kTeal : kSlot, {}, slot.width / 2 });
            if (selected)
            {
                const float inset = 2 * scale;
                frame.quads.push_back({ { slot.x + inset, slot.y + inset, slot.width - 2 * inset,
                    slot.height - 2 * inset }, kSlotSelected, {}, slot.width / 2 - inset });
            }
            if (index >= blueprints_.size()) continue;

            const float x = slot.x + (slot.width - 28 * scale) / 2;
            const float y = slot.y + (slot.height - 24 * scale) / 2;
            frame.quads.push_back({ { x, y, 28 * scale, 24 * scale }, kTeal, {}, 4 * scale });
            frame.quads.push_back({ { x + 4 * scale, y + 4 * scale, 20 * scale, 16 * scale }, kLight });
            frame.quads.push_back({ { x + 12 * scale, y + 4 * scale, 2 * scale, 11 * scale }, kTeal });
            frame.quads.push_back({ { x + 12 * scale, y + 13 * scale, 12 * scale, 2 * scale }, kTeal });
        }

        const bool occupied = selected_ < blueprints_.size();
        const auto& selected_label = occupied ? blueprints_[selected_] : labels_[Empty];
        const float label_width = selected_label
            ? std::clamp(selected_label->Size().width + 28, 82.0f, 220.0f) : 82.0f;
        const auto name = layout.Chip(selected_, -30, label_width);
        frame.quads.push_back({ name, kTeal, {}, name.height / 2 });
        DrawText(frame, selected_label, { name.x + 12 * scale, name.y, name.width - 24 * scale, name.height },
            scale, kLight);

        if (occupied)
        {
            const auto action = layout.Action(selected_);
            frame.quads.push_back({ action, can_place ? kOchre : kSlot, {}, action.height / 2 });
            DrawText(frame, labels_[can_place ? Place : Unavailable], action, scale, kInk);
        }

        const auto navigation = layout.Navigation(window);
        frame.quads.push_back({ navigation, kPaper, {}, navigation.height / 2 });
        DrawText(frame, labels_[Navigation], navigation, scale, kInk);
        frame.quads.push_back({ layout.close, kPaper, {}, layout.close.height / 2 });
        DrawText(frame, labels_[Close], layout.close, scale, kInk);
        return frame;
    }

    void DrawLauncher(UiFrame& frame) const
    {
        const float scale = LauncherScale(frame.window);
        if (open_ || scale <= 0) return;
        const auto bounds = Launcher(frame.window);
        frame.quads.push_back({ bounds, kTeal, {}, bounds.height / 2 });
        DrawText(frame, labels_[OpenPocket], bounds, scale, kLight);
    }

    [[nodiscard]] bool PointerOverLauncher(UiSize window, UiPoint cursor) const
    {
        return !open_ && InsidePill(Launcher(window), cursor);
    }

private:
    static constexpr std::size_t kColumns = 10, kRows = 4;
    static constexpr std::size_t kCapacity = kColumns * kRows;
    static constexpr std::size_t kLauncher = kCapacity, kAction = kCapacity + 1, kClose = kCapacity + 2;
    static constexpr float kPanelWidth = 890, kPanelHeight = 360;
    static constexpr UiColor kInk{ .24f, .23f, .18f, 1 };
    static constexpr UiColor kTeal{ .19f, .49f, .44f, 1 };
    static constexpr UiColor kPaper{ .99f, .96f, .86f, 1 };
    static constexpr UiColor kSlot{ .94f, .90f, .77f, 1 };
    static constexpr UiColor kSlotSelected{ .76f, .87f, .75f, 1 };
    static constexpr UiColor kLight{ 1, .99f, .95f, 1 };
    static constexpr UiColor kOchre{ .97f, .79f, .46f, 1 };

    enum Label { Empty, Unavailable, Place, Navigation, Close, OpenPocket, LabelCount };

    struct Layout
    {
        explicit Layout(UiSize window)
            : scale(std::clamp(std::min(window.width / 920, window.height / 526), 0.0f, 1.0f)),
              panel{ (window.width - kPanelWidth * scale) / 2, window.height * .065f,
                  kPanelWidth * scale, kPanelHeight * scale },
              close(PlaceUi(window, { 104 * scale, 34 * scale }, UiAnchor::BottomRight, { -18 * scale, -16 * scale }))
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
            const float arch = column - 4.5f;
            return Rect(65 + column * 80, 40 + row * 78 + arch * arch * .5f, 40, 40);
        }

        [[nodiscard]] UiRect Chip(std::size_t index, float offset_y, float width) const
        {
            const auto slot = Slot(index);
            const float scaled_width = width * scale;
            const float x = std::clamp(slot.x + (slot.width - scaled_width) / 2,
                panel.x + 40 * scale, panel.x + panel.width - scaled_width - 40 * scale);
            return { x, slot.y + offset_y * scale, scaled_width, 26 * scale };
        }

        [[nodiscard]] UiRect Action(std::size_t index) const { return Chip(index, 45, 186); }

        [[nodiscard]] UiRect Navigation(UiSize window) const
        {
            return PlaceUi(window, { 136 * scale, 34 * scale }, UiAnchor::BottomRight, { -130 * scale, -16 * scale });
        }

        float scale;
        UiRect panel;
        UiRect close;
    };

    static bool InsidePill(UiRect bounds, UiPoint point)
    {
        if (!bounds.Contains(point)) return false;
        const float radius = bounds.height / 2;
        const float center_x = std::clamp(point.x, bounds.x + radius, bounds.x + bounds.width - radius);
        const float x = point.x - center_x;
        const float y = point.y - bounds.y - radius;
        return x * x + y * y <= radius * radius;
    }

    static float LauncherScale(UiSize window)
    {
        return std::clamp(std::min(window.width / 160, window.height / 60), 0.0f, 1.0f);
    }

    static UiRect Launcher(UiSize window)
    {
        const auto scale = LauncherScale(window);
        return PlaceUi(window, { 136 * scale, 36 * scale }, UiAnchor::BottomRight, { -12 * scale, -12 * scale });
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

    std::array<UiTextureHandle, LabelCount> labels_;
    std::vector<UiTextureHandle> blueprints_;
    std::optional<std::size_t> pressed_;
    std::size_t selected_ = 0;
    bool open_ = false;
};
