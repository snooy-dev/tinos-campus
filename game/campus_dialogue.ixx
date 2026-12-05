export module CampusDialogue;

import std;
import CampusMenu;
import GameUi;

export class CampusDialogue
{
public:
    std::expected<void, const char*> Initialize(IUiAssets& assets, const std::filesystem::path& content)
    {
        const auto folder = content / L"ui" / L"dialogue";
        for (const auto& [file, target] : std::array{
            std::pair{ L"bubble.png", &bubble_ }, std::pair{ L"name-tab.png", &name_tab_ },
            std::pair{ L"choice-panel.png", &choice_panel_ }, std::pair{ L"arrow.png", &arrow_ },
            std::pair{ L"hand.png", &hand_ } })
        {
            auto texture = assets.LoadUiImage(folder / file);
            if (!texture) return std::unexpected(texture.error());
            *target = std::move(*texture);
        }

        auto speaker = campus_ui::CreateText(assets, content, 27.0f, L"하루");
        if (!speaker) return std::unexpected(speaker.error());
        speaker_ = std::move(*speaker);

        for (std::size_t page = 0; page < nodes_.size(); ++page)
        {
            const auto& lines = nodes_[page].lines;
            for (std::size_t line = 0; line < lines.size() && !lines[line].empty(); ++line)
            {
                auto texture = campus_ui::CreateText(assets, content, 38.0f, lines[line]);
                if (!texture) return std::unexpected(texture.error());
                lines_[page][line] = std::move(*texture);
            }
        }
        for (std::size_t i = 0; i < choices_.size(); ++i)
        {
            auto texture = campus_ui::CreateText(assets, content, 30.0f, choices_[i].label);
            if (!texture) return std::unexpected(texture.error());
            labels_[i] = std::move(*texture);
        }
        return {};
    }

    [[nodiscard]] bool Open() const { return page_ != Page::End; }
    void Begin() { SetPage(Page::Welcome); }
    void Close() { SetPage(Page::End); }

    void Update(const UiInput& input)
    {
        if (!input.focused)
        {
            interaction_.Reset(1);
            cursor_.reset();
            return;
        }
        auto controls = input;
        for (auto& event : controls.events)
        {
            switch (event.type)
            {
            case UiEventType::Interact: event.type = UiEventType::Activate; break;
            case UiEventType::OrbitUp: event.type = UiEventType::ShiftTabPress; break;
            case UiEventType::OrbitDown: event.type = UiEventType::TabPress; break;
            default: break;
            }
        }

        const auto layout = Layout(input.window);
        const auto& node = nodes_[Index()];
        const auto buttons = std::span{ layout.buttons }.first(node.ask ? choices_.size() : 1);
        if (input.pointer_available)
        {
            const bool moved = cursor_ && (cursor_->x != input.cursor.x || cursor_->y != input.cursor.y);
            cursor_ = input.cursor;
            if (node.ask && moved)
            {
                const auto hovered = std::ranges::find_if(buttons,
                    [&](const auto& button) { return button.rect.Contains(input.cursor); });
                if (hovered != buttons.end() && !interaction_.Focused(hovered->id))
                    interaction_.Reset(hovered->id);
            }
        }
        else cursor_.reset();
        const auto action = interaction_.Update(buttons, controls);
        if (action.escape) Close();
        else if (action.button) SetPage(node.ask ? choices_[action.button - 1].next : node.next);
        else if (std::ranges::contains(controls.events, UiEventType::Cancel, &UiEvent::type))
            interaction_.Reset(1);
    }

    [[nodiscard]] UiFrame Draw(UiSize window) const
    {
        using namespace campus_ui;
        UiFrame frame{ window };
        const auto layout = Layout(window);
        const auto [x, y, width, height] = layout.bubble;
        const float scale = layout.scale;
        if (scale <= 0) return frame;
        constexpr UiColor dialogue_ink{ .47f, .39f, .29f, 1 };
        constexpr UiColor gold{ 1, .73f, .04f, 1 };
        frame.quads.push_back({ layout.bubble, white, bubble_ });
        frame.quads.push_back({ { x + 19 * scale, y - 25 * scale, 146 * scale, 58 * scale }, white, name_tab_ });
        Text(frame, speaker_, { x + 92 * scale, y + 4 * scale }, scale, paper);
        const float text_x = x + 61 * scale;
        float text_y = y + 60 * scale;
        for (const auto& line : lines_[Index()])
        {
            if (!line) break;
            const float fit = std::min(scale, (width - 122 * scale) / line->Size().width);
            Text(frame, line, { text_x + line->Size().width * fit / 2, text_y }, fit, dialogue_ink);
            text_y += 55 * scale;
        }

        if (nodes_[Index()].ask)
        {
            frame.quads.push_back({ layout.choice_panel, white, choice_panel_ });
            for (const auto& button : layout.buttons)
            {
                const auto row = button.rect;
                const float label_x = row.x + 37 * scale;
                const float center_y = row.y + row.height / 2;
                const float label_width = button.label->Size().width * scale;
                if (interaction_.Focused(button.id))
                {
                    Fill(frame, { label_x - 9 * scale, center_y - 2 * scale, label_width + 18 * scale, 18 * scale },
                        gold, 9 * scale);
                    frame.quads.push_back({ { row.x - 25 * scale, center_y - 15 * scale,
                        54 * scale, 42 * scale }, white, hand_ });
                }
                Text(frame, button.label, { label_x + label_width / 2, center_y }, scale, dialogue_ink);
            }
        }
        else
            frame.quads.push_back({ { x + width / 2 - 17 * scale, y + height - 13 * scale,
                34 * scale, 22 * scale }, white, arrow_ });
        return frame;
    }

private:
    enum class Page { Welcome, Questions, Library, Workshop, Goodbye, End };

    struct Node
    {
        std::array<std::wstring_view, 3> lines;
        Page next = Page::End;
        bool ask = false;
    };

    struct Choice
    {
        std::wstring_view label;
        Page next;
    };

    static constexpr std::array nodes_{
        Node{ { L"티노 캠퍼스에 온 걸 환영해!",
                L"나는 정문에서 길을 안내하는 하루야." }, Page::Questions },
        Node{ { L"어디부터 둘러볼까?",
                L"궁금한 게 있으면 물어봐." }, Page::End, true },
        Node{ { L"바로 뒤에 있는 정문이 도서관 입구야.",
                L"문 앞에서 E를 누르면 들어갈 수 있어.",
                L"안쪽에 앉아서 쉴 자리도 있어." }, Page::Questions },
        Node{ { L"바깥에서는 B를 눌러 건물을 배치할 수 있어.",
                L"I로 가방을 열고 원하는 설계도를 골라 봐." }, Page::Questions },
        Node{ { L"좋아, 천천히 둘러봐.",
                L"궁금한 게 생기면 또 찾아와!" } }
    };

    static constexpr std::array choices_{
        Choice{ L"도서관은 어디야?", Page::Library },
        Choice{ L"건물은 어떻게 놔?", Page::Workshop },
        Choice{ L"이따 봐!", Page::Goodbye }
    };

    static_assert(nodes_.size() == static_cast<std::size_t>(Page::End));

    struct LayoutData
    {
        float scale;
        UiRect bubble;
        UiRect choice_panel;
        std::array<UiButton, choices_.size()> buttons;
    };

    [[nodiscard]] LayoutData Layout(UiSize window) const
    {
        const float scale = std::min(window.width / 1280, window.height / 720);
        const auto bubble = PlaceUi(window, { 836 * scale, 234 * scale }, UiAnchor::BottomLeft,
            { (window.width - 836 * scale) / 2, -48 * scale });
        const UiRect panel{ bubble.x + 661 * scale, bubble.y - 184 * scale, 357 * scale, 228 * scale };
        LayoutData layout{ scale, bubble, panel, {} };
        if (nodes_[Index()].ask)
        {
            for (std::size_t i = 0; i < choices_.size(); ++i)
                layout.buttons[i] = { static_cast<UiButtonId>(i + 1),
                    { panel.x + 26 * scale, panel.y + (34 + 54 * static_cast<float>(i)) * scale,
                        panel.width - 48 * scale, 54 * scale }, labels_[i] };
        }
        else
        {
            layout.buttons[0] = { 1, bubble };
            layout.buttons[0].rect.height += 9 * scale;
        }
        return layout;
    }

    [[nodiscard]] std::size_t Index() const { return static_cast<std::size_t>(page_); }

    void SetPage(Page page)
    {
        page_ = page;
        interaction_.Reset(1);
        cursor_.reset();
    }

    Page page_ = Page::End;
    UiInteraction interaction_;
    std::optional<UiPoint> cursor_;
    UiTextureHandle bubble_, name_tab_, choice_panel_, arrow_, hand_, speaker_;
    std::array<std::array<UiTextureHandle, 3>, nodes_.size()> lines_;
    std::array<UiTextureHandle, choices_.size()> labels_;
};
