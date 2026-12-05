export module CampusDialogue;

import std;
import CampusMenu;
import GameUi;

export enum class RestorationStage
{
    Meet, InspectLibrary, ReportLibrary, PlaceKiosk, ReportKiosk, PlantCedar, ReportCedar, Complete, Count
};

export class CampusDialogue
{
public:
    std::expected<void, const char*> Initialize(IUiAssets& assets, const std::filesystem::path& content)
    {
        const auto folder = content / L"ui" / L"dialogue";
        for (const auto& [file, target] : std::array{
            std::pair{ L"bubble.png", &bubble_ }, std::pair{ L"name-tab.png", &name_tab_ },
            std::pair{ L"choice-panel.png", &choice_panel_ }, std::pair{ L"arrow.png", &arrow_ } })
        {
            auto texture = assets.LoadUiImage(folder / file);
            if (!texture) return std::unexpected(texture.error());
            *target = std::move(*texture);
        }

        auto speaker = campus_ui::CreateText(assets, content, 27.0f, L"총장님");
        if (!speaker) return std::unexpected(speaker.error());
        speaker_ = std::move(*speaker);

        for (std::size_t page = 0; page < nodes_.size(); ++page)
        {
            const auto& node = nodes_[page];
            const auto& lines = node.lines;
            for (std::size_t line = 0; line < lines.size() && !lines[line].empty(); ++line)
            {
                auto texture = campus_ui::CreateText(assets, content, 38.0f, lines[line]);
                if (!texture) return std::unexpected(texture.error());
                lines_[page][line] = std::move(*texture);
            }
            if (!node.objective.empty())
            {
                auto texture = campus_ui::CreateText(assets, content, 22.0f, node.objective);
                if (!texture) return std::unexpected(texture.error());
                objectives_[page] = std::move(*texture);
            }
        }
        for (std::size_t i = 0; i < choices_.size(); ++i)
        {
            auto texture = campus_ui::CreateText(assets, content, 30.0f, choices_[i]);
            if (!texture) return std::unexpected(texture.error());
            labels_[i] = std::move(*texture);
        }
        return {};
    }

    [[nodiscard]] bool Open() const { return page_.has_value(); }
    void Begin(RestorationStage stage) { SetPage(stage); }
    void Close() { SetPage(std::nullopt); }

    [[nodiscard]] std::optional<RestorationStage> Update(const UiInput& input)
    {
        if (!input.focused)
        {
            interaction_.Reset(1);
            cursor_.reset();
            return {};
        }
        if (std::ranges::contains(input.events, UiEventType::Escape, &UiEvent::type))
        {
            Close();
            return {};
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
        const auto& node = nodes_[Index(*page_)];
        const bool offer = *page_ == RestorationStage::Meet;
        const auto buttons = std::span{ layout.buttons }.first(offer ? choices_.size() : 1);
        if (input.pointer_available)
        {
            const bool moved = cursor_ && (cursor_->x != input.cursor.x || cursor_->y != input.cursor.y);
            cursor_ = input.cursor;
            if (offer && moved)
            {
                const auto hovered = std::ranges::find_if(buttons,
                    [&](const auto& button) { return button.rect.Contains(input.cursor); });
                if (hovered != buttons.end() && !interaction_.Focused(hovered->id))
                    interaction_.Reset(hovered->id);
            }
        }
        else cursor_.reset();
        const auto action = interaction_.Update(buttons, controls);
        if (action.button)
        {
            Close();
            if (action.button == 1) return node.next;
        }
        else if (std::ranges::contains(controls.events, UiEventType::Cancel, &UiEvent::type))
            interaction_.Reset(1);
        return {};
    }

    void DrawObjective(UiFrame& frame, RestorationStage stage) const
    {
        using namespace campus_ui;
        const auto& label = objectives_[Index(stage)];
        const float scale = Scale(frame.window);
        if (!label || scale <= 0) return;
        const auto width = (label->Size().width + 32) * scale;
        const auto height = (label->Size().height + 16) * scale;
        const UiRect box{ 24 * scale, 24 * scale, width, height };
        Fill(frame, { box.x, box.y + 3 * scale, width, height }, shadow, 12 * scale);
        Fill(frame, box, paper, 12 * scale);
        Text(frame, label, { box.x + width / 2, box.y + height / 2 }, scale);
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
        for (const auto& line : lines_[Index(*page_)])
        {
            if (!line) break;
            const float fit = std::min(scale, (width - 122 * scale) / line->Size().width);
            Text(frame, line, { text_x + line->Size().width * fit / 2, text_y }, fit, dialogue_ink);
            text_y += 55 * scale;
        }

        if (*page_ == RestorationStage::Meet)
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
    struct Node
    {
        std::array<std::wstring_view, 3> lines;
        std::wstring_view objective;
        std::optional<RestorationStage> next = std::nullopt;
    };

    static constexpr std::array nodes_{
        Node{ { L"티노, 어서 와. 나는 이 학교 총장이야.",
                L"캠퍼스를 다시 일으키는 데 네 도움이 필요해.",
                L"먼저 도서관에 들어가 자리에 앉아 봐 줄래?" },
            L"정문 앞 총장님과 대화하기", RestorationStage::InspectLibrary },
        Node{ { L"정문 너머가 도서관이야. 문 앞에서 E를 눌러 봐.",
                L"안에 들어가면 자리에 앉아 보고 알려 줘." },
            L"도서관에 들어가 자리에 앉기" },
        Node{ { L"도서관에서 쉴 자리를 확인했구나!",
                L"다음은 학생들이 간식을 사 먹을 매점이야.",
                L"I로 가방을 열고 매점 설계도를 골라 설치해 줘." },
            L"총장님께 도서관 확인 결과 보고하기", RestorationStage::PlaceKiosk },
        Node{ { L"캠퍼스 빈터에 매점을 설치해 줘.",
                L"I로 가방을 열면 매점 설계도가 있어." },
            L"가방(I)에서 매점 설계도를 골라 설치하기" },
        Node{ { L"매점이 생겼구나! 이제 쉴 그늘도 있으면 좋겠어.",
                L"가방에서 어린 삼나무 설계도를 골라 심어 줘." },
            L"총장님께 매점 설치 보고하기", RestorationStage::PlantCedar },
        Node{ { L"캠퍼스 빈터에 어린 삼나무 한 그루를 심어 줘.",
                L"I로 가방을 열면 어린 삼나무 설계도가 있어." },
            L"가방(I)에서 어린 삼나무 설계도를 골라 심기" },
        Node{ { L"티노, 고마워! 덕분에 캠퍼스에 다시 활기가 돌아왔어.",
                L"앞으로도 캠퍼스를 네 마음대로 꾸며 봐." },
            L"총장님께 어린 삼나무를 심었다고 보고하기", RestorationStage::Complete },
        Node{ { L"오늘은 어디를 꾸며 볼까? 편하게 둘러봐, 티노." }, {} }
    };

    static constexpr std::array choices_{ L"도와드릴게요!", L"나중에 할게요." };

    static_assert(nodes_.size() == static_cast<std::size_t>(RestorationStage::Count));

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
        if (*page_ == RestorationStage::Meet)
        {
            for (std::size_t i = 0; i < choices_.size(); ++i)
                layout.buttons[i] = { static_cast<UiButtonId>(i + 1),
                    { panel.x + 26 * scale, panel.y + (60 + 54 * static_cast<float>(i)) * scale,
                        panel.width - 48 * scale, 54 * scale }, labels_[i] };
        }
        else
        {
            layout.buttons[0] = { 1, bubble };
            layout.buttons[0].rect.height += 9 * scale;
        }
        return layout;
    }

    [[nodiscard]] static std::size_t Index(RestorationStage stage) { return static_cast<std::size_t>(stage); }

    void SetPage(std::optional<RestorationStage> page)
    {
        page_ = page;
        interaction_.Reset(1);
        cursor_.reset();
    }

    std::optional<RestorationStage> page_;
    UiInteraction interaction_;
    std::optional<UiPoint> cursor_;
    UiTextureHandle bubble_, name_tab_, choice_panel_, arrow_, speaker_;
    std::array<std::array<UiTextureHandle, 3>, nodes_.size()> lines_;
    std::array<UiTextureHandle, nodes_.size()> objectives_;
    std::array<UiTextureHandle, choices_.size()> labels_;
};
