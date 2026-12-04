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
        for (const auto& blueprint : blueprints.first(std::min(blueprints.size(), kCapacity)))
        {
            auto label = assets.CreateUiText(font, 17.0f, blueprint.name.empty() ? L"설계도" : blueprint.name);
            if (!label) return std::unexpected(label.error());
            auto icon = assets.LoadUiImage(content / L"ui" / L"blueprints" / blueprint.icon);
            blueprints_.push_back({ std::move(*label), icon ? std::move(*icon) : UiTextureHandle{} });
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
            if (can_place && selected_ < blueprints_.size() && InsidePill(layout.Action(), point))
                return kAction;
            for (std::size_t index = 0; index < kCapacity; ++index)
                if (layout.Slot(index).Contains(point)) return index;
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

        using namespace campus_ui;
        const float scale = layout.scale;
        Fill(frame, layout.Rect(0, 5, kPanelWidth, kPanelHeight), shadow, 34 * scale);
        Fill(frame, layout.panel, paper, 34 * scale);

        for (std::size_t index = 0; index < kCapacity; ++index)
        {
            const auto slot = layout.Slot(index);
            const bool selected = index == selected_;
            const bool occupied = index < blueprints_.size();
            Fill(frame, slot, selected ? sage : kSlot, 13 * scale);
            if (selected)
            {
                const float inset = 2 * scale;
                Fill(frame, { slot.x + inset, slot.y + inset, slot.width - 2 * inset,
                    slot.height - 2 * inset }, kSlotSelected, 11 * scale);
            }
            if (occupied && blueprints_[index].icon)
            {
                DrawText(frame, blueprints_[index].icon, { slot.x + 1 * scale, slot.y,
                    slot.width - 2 * scale, slot.height }, scale * .4f, white);
            }
            else if (occupied)
            {
                Fill(frame, { slot.x + 12 * scale, slot.y + 8 * scale, 24 * scale, 19 * scale }, sage, 4 * scale);
                Fill(frame, { slot.x + 16 * scale, slot.y + 12 * scale, 16 * scale, 11 * scale }, paper, 2 * scale);
            }
        }

        Fill(frame, layout.Rect(25, 204, kPanelWidth - 50, 1), kSlot);
        const bool occupied = selected_ < blueprints_.size();
        const auto& selection = occupied ? blueprints_[selected_].label : labels_[Empty];
        DrawText(frame, selection, layout.Rect(24, 213, 166, 34), scale, occupied ? ink : sage);
        DrawText(frame, labels_[Navigation], layout.Rect(390, 213, 154, 34), scale, sage);
        if (occupied)
        {
            const auto action = layout.Action();
            Fill(frame, action, can_place ? honey : kSlot, 17 * scale);
            DrawText(frame, labels_[can_place ? Place : Unavailable], action, scale, ink);
        }
        Fill(frame, layout.close, kSlot, 15 * scale);
        DrawText(frame, labels_[Close], layout.close, scale, ink);
        return frame;
    }

    void DrawLauncher(UiFrame& frame) const
    {
        const float scale = LauncherScale(frame.window);
        if (open_ || scale <= 0) return;
        const auto bounds = Launcher(frame.window);
        frame.quads.push_back({ bounds, campus_ui::sage, {}, bounds.height / 2 });
        DrawText(frame, labels_[OpenPocket], bounds, scale, campus_ui::paper);
    }

    [[nodiscard]] bool PointerOverLauncher(UiSize window, UiPoint cursor) const
    {
        return !open_ && InsidePill(Launcher(window), cursor);
    }

private:
    static constexpr std::size_t kColumns = 10, kRows = 4;
    static constexpr std::size_t kCapacity = kColumns * kRows;
    static constexpr std::size_t kLauncher = kCapacity, kAction = kCapacity + 1, kClose = kCapacity + 2;
    static constexpr float kPanelWidth = 690, kPanelHeight = 260;
    static constexpr UiColor kSlot{ .94f, .88f, .73f, 1 };
    static constexpr UiColor kSlotSelected{ .80f, .87f, .71f, 1 };

    enum Label { Empty, Unavailable, Place, Navigation, Close, OpenPocket, LabelCount };

    struct Layout
    {
        explicit Layout(UiSize window)
            : scale(std::clamp(std::min(window.width / 730, window.height / 390), 0.0f, 1.0f)),
              panel{ (window.width - kPanelWidth * scale) / 2, 25 * scale,
                  kPanelWidth * scale, kPanelHeight * scale },
              close(Rect(553, 213, 110, 34))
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
            return Rect(42 + column * 62, 25 + row * 44, 48, 36);
        }

        [[nodiscard]] UiRect Action() const { return Rect(195, 213, 188, 34); }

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
        return std::clamp(std::min(window.width / 340, window.height / 150), 0.0f, 1.0f);
    }

    static UiRect Launcher(UiSize window)
    {
        const auto scale = LauncherScale(window);
        return PlaceUi(window, { 136 * scale, 36 * scale }, UiAnchor::TopLeft, { 24 * scale, 24 * scale });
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
    struct Entry
    {
        UiTextureHandle label;
        UiTextureHandle icon;
    };
    std::vector<Entry> blueprints_;
    std::optional<std::size_t> pressed_;
    std::size_t selected_ = 0;
    bool open_ = false;
};
