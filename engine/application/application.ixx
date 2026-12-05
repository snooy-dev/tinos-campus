// Copyright (c) 2026 Yoon-Seong Kim, Seong-Hyeon Cho. All rights reserved.

export module Application;

import <GLFW/glfw3.h>;
import std;
import Input;
import GameUi;

export struct ApplicationState
{
    int framebuffer_width = 0;
    int framebuffer_height = 0;
    bool focused = false;
    bool minimized = false;
    bool close_requested = true;
};

export enum class CursorMode { Free, Gameplay, EditorNavigation };

// Owned exclusively by Engine; only one Application may exist per process.
// Window lifecycle and events belong to the main thread; the renderer owns the context.
export class Application
{
public:
    Application() = default;
    ~Application();

    Application(const Application&) = delete;
    Application& operator=(const Application&) = delete;
    Application(Application&&) = delete;
    Application& operator=(Application&&) = delete;

    [[nodiscard]] std::expected<void, const char*> Initialize(bool enable_game_ui = false);
    void Shutdown();
    [[nodiscard]] GLFWwindow* Window() const { return window_; }
    // Requires successful initialization; called on the main thread.
    ApplicationState ProcessEvents();
    void SetCursorMode(CursorMode mode);
    [[nodiscard]] Input SampleInput(bool gameplay_paused = false);
    [[nodiscard]] UiInput SampleUiInput();
    void WaitEvents();
    [[nodiscard]] std::expected<void, const char*> ActivateContext();
    void ReleaseContext();
    // Requires successful initialization and this application's current context.
    void Present();

private:
    const std::thread::id owner_thread_{ std::this_thread::get_id() };
    GLFWwindow* window_ = nullptr;
    ApplicationState state_;
    struct CursorPosition { double x = 0.0, y = 0.0; };
    CursorMode cursor_mode_ = CursorMode::Free;
    std::optional<CursorPosition> last_orbit_position_;
    std::vector<UiEvent> ui_events_;
    bool key_pressed_ = false;
    double scroll_y_ = 0.0;
};
