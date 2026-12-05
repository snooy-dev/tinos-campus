// Copyright (c) 2026 Yoon-Seong Kim, Seong-Hyeon Cho. All rights reserved.

module Application;

import <cassert>;
import <GLFW/glfw3.h>;

import "core/log.hpp";

namespace
{
constexpr int kInitialWindowWidth = 1280;
constexpr int kInitialWindowHeight = 720;
constexpr char kWindowTitle[] = "Tino's Campus";
bool glfw_in_use = false;
}

Application::~Application()
{
    Shutdown();
}

std::expected<void, const char*> Application::Initialize(bool enable_game_ui)
{
    assert(std::this_thread::get_id() == owner_thread_);
    if (window_)
    {
        return {};
    }
    if (glfw_in_use)
    {
        return std::unexpected("Another Application already owns GLFW.");
    }

#ifdef _DEBUG
    glfwSetErrorCallback([](int error_code, const char* description)
        {
            LOG(Error, "GLFW error {}: {}", error_code, description);
        });
#endif

    if (!glfwInit())
    {
        return std::unexpected("GLFW initialization failed.");
    }

    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);

    window_ = glfwCreateWindow(kInitialWindowWidth, kInitialWindowHeight, kWindowTitle, nullptr, nullptr);
    if (!window_)
    {
        glfwTerminate();
        return std::unexpected("OpenGL 3.3 window creation failed.");
    }

    glfw_in_use = true;
    glfwSetWindowUserPointer(window_, this);
    glfwSetFramebufferSizeCallback(window_, [](GLFWwindow* window, int width, int height)
        {
            auto& state = static_cast<Application*>(glfwGetWindowUserPointer(window))->state_;
            state.framebuffer_width = width;
            state.framebuffer_height = height;
        });
    glfwSetWindowFocusCallback(window_, [](GLFWwindow* window, int focused)
        {
            auto& app = *static_cast<Application*>(glfwGetWindowUserPointer(window));
            app.state_.focused = focused == GLFW_TRUE;
            app.last_orbit_position_.reset();
            if (!app.state_.focused)
            {
                app.ui_events_.clear();
                app.key_pressed_ = false;
                app.ui_events_.push_back({ UiEventType::Cancel });
                app.scroll_y_ = 0.0;
            }
        });
    glfwSetWindowIconifyCallback(window_, [](GLFWwindow* window, int minimized)
        {
            auto& app = *static_cast<Application*>(glfwGetWindowUserPointer(window));
            app.state_.minimized = minimized == GLFW_TRUE;
            app.last_orbit_position_.reset();
            if (app.state_.minimized)
            {
                app.ui_events_.clear();
                app.key_pressed_ = false;
                app.ui_events_.push_back({ UiEventType::Cancel });
                app.scroll_y_ = 0.0;
            }
        });

    if (enable_game_ui)
    {
        glfwSetMouseButtonCallback(window_, [](GLFWwindow* window, int button, int action, int)
            {
                auto& app = *static_cast<Application*>(glfwGetWindowUserPointer(window));
                if (button != GLFW_MOUSE_BUTTON_LEFT || !app.state_.focused ||
                    app.state_.minimized || app.cursor_mode_ != CursorMode::Free)
                    return;
                double x = 0, y = 0;
                glfwGetCursorPos(window, &x, &y);
                app.ui_events_.push_back({ action == GLFW_PRESS ? UiEventType::Press : UiEventType::Release,
                    { static_cast<float>(x), static_cast<float>(y) } });
            });
        glfwSetKeyCallback(window_, [](GLFWwindow* window, int key, int, int action, int modifiers)
            {
                auto& app = *static_cast<Application*>(glfwGetWindowUserPointer(window));
                if (!app.state_.focused || app.state_.minimized)
                    return;
                if (key == GLFW_KEY_TAB && action == GLFW_RELEASE)
                {
                    double x = 0, y = 0;
                    glfwGetCursorPos(window, &x, &y);
                    app.ui_events_.push_back({ UiEventType::TabRelease,
                        { static_cast<float>(x), static_cast<float>(y) } });
                    return;
                }
                if (action != GLFW_PRESS) return;
                app.key_pressed_ = true;
                switch (key)
                {
                case GLFW_KEY_TAB:
                    app.ui_events_.push_back({ modifiers & GLFW_MOD_SHIFT ?
                        UiEventType::ShiftTabPress : UiEventType::TabPress });
                    break;
                case GLFW_KEY_ENTER:
                case GLFW_KEY_SPACE:
                    app.ui_events_.push_back({ UiEventType::Activate });
                    break;
                case GLFW_KEY_ESCAPE:
                    app.ui_events_.push_back({ UiEventType::Escape });
                    break;
                case GLFW_KEY_E:
                    app.ui_events_.push_back({ UiEventType::Interact });
                    break;
                case GLFW_KEY_LEFT:
                    app.ui_events_.push_back({ UiEventType::OrbitLeft });
                    break;
                case GLFW_KEY_RIGHT:
                    app.ui_events_.push_back({ UiEventType::OrbitRight });
                    break;
                case GLFW_KEY_UP:
                    app.ui_events_.push_back({ UiEventType::OrbitUp });
                    break;
                case GLFW_KEY_DOWN:
                    app.ui_events_.push_back({ UiEventType::OrbitDown });
                    break;
                case GLFW_KEY_B:
                    app.ui_events_.push_back({ UiEventType::BuildMode });
                    break;
                case GLFW_KEY_Q:
                    app.ui_events_.push_back({ UiEventType::RotateLeft });
                    break;
                case GLFW_KEY_R:
                    app.ui_events_.push_back({ UiEventType::NextBuilding });
                    break;
                case GLFW_KEY_X:
                    app.ui_events_.push_back({ UiEventType::DemolishMode });
                    break;
                case GLFW_KEY_I:
                    app.ui_events_.push_back({ UiEventType::Pocket });
                    break;
                }
            });
        glfwSetScrollCallback(window_, [](GLFWwindow* window, double, double y)
            {
                auto& app = *static_cast<Application*>(glfwGetWindowUserPointer(window));
                if (app.state_.focused && !app.state_.minimized)
                    app.scroll_y_ += y;
            });
    }
    glfwGetFramebufferSize(window_, &state_.framebuffer_width, &state_.framebuffer_height);
    state_.focused = glfwGetWindowAttrib(window_, GLFW_FOCUSED) == GLFW_TRUE;
    state_.minimized = glfwGetWindowAttrib(window_, GLFW_ICONIFIED) == GLFW_TRUE;
    state_.close_requested = false;
    return {};
}

void Application::Shutdown()
{
    assert(std::this_thread::get_id() == owner_thread_);
    if (!window_)
    {
        return;
    }

    // Engine must finish all rendering work before destroying the context.
    glfwDestroyWindow(window_);
    window_ = nullptr;
    glfwTerminate();
    glfw_in_use = false;
    state_ = {};
    cursor_mode_ = CursorMode::Free;
    last_orbit_position_.reset();
    ui_events_.clear();
    key_pressed_ = false;
    scroll_y_ = 0.0;
}

ApplicationState Application::ProcessEvents()
{
    assert(std::this_thread::get_id() == owner_thread_);
    assert(window_ != nullptr);

    glfwPollEvents();
    state_.close_requested = glfwWindowShouldClose(window_) == GLFW_TRUE;
    if (!state_.focused || state_.minimized || state_.close_requested ||
        state_.framebuffer_width == 0 || state_.framebuffer_height == 0)
        SetCursorMode(CursorMode::Free);

    return state_;
}

void Application::SetCursorMode(CursorMode mode)
{
    assert(std::this_thread::get_id() == owner_thread_ && window_);
    const bool active = state_.focused && !state_.minimized && !state_.close_requested &&
        state_.framebuffer_width > 0 && state_.framebuffer_height > 0;
    if (!active)
        mode = CursorMode::Free;
    if (mode == cursor_mode_)
        return;

    const auto previous = std::exchange(cursor_mode_, mode);
    const bool captured = mode != CursorMode::Free;
    glfwSetInputMode(window_, GLFW_CURSOR, captured ? GLFW_CURSOR_DISABLED : GLFW_CURSOR_NORMAL);
    last_orbit_position_.reset();
    if (captured)
    {
        auto& position = last_orbit_position_.emplace();
        glfwGetCursorPos(window_, &position.x, &position.y);
    }
    else if (active && previous == CursorMode::Gameplay)
    {
        int width = 0, height = 0;
        glfwGetWindowSize(window_, &width, &height);
        glfwSetCursorPos(window_, width * 0.5, height * 0.5);
    }
}

Input Application::SampleInput(bool gameplay_paused)
{
    assert(std::this_thread::get_id() == owner_thread_ && window_);
    Input input;
    const double scroll_y = std::exchange(scroll_y_, 0.0);
    const bool active = state_.focused && !state_.minimized && !state_.close_requested;
    if (active && cursor_mode_ != CursorMode::Free)
    {
        CursorPosition position;
        glfwGetCursorPos(window_, &position.x, &position.y);
        if (last_orbit_position_ && !gameplay_paused)
        {
            input.orbit_x = position.x - last_orbit_position_->x;
            input.orbit_y = position.y - last_orbit_position_->y;
        }
        last_orbit_position_ = position;
    }
    if (active)
    {
        const auto down = [this](int key) { return glfwGetKey(window_, key) == GLFW_PRESS; };
        const bool left = down(GLFW_KEY_A), right = down(GLFW_KEY_D);
        const bool forward = down(GLFW_KEY_W), backward = down(GLFW_KEY_S);
        input.movement_held = left || right || forward || backward;
        if (!gameplay_paused)
        {
            input.move_right = right - left;
            input.move_forward = forward - backward;
            input.scroll_y = scroll_y;
        }
    }
    return input;
}

UiInput Application::SampleUiInput()
{
    assert(std::this_thread::get_id() == owner_thread_ && window_);
    int width = 0, height = 0;
    double x = 0, y = 0;
    glfwGetWindowSize(window_, &width, &height);
    glfwGetCursorPos(window_, &x, &y);
    const bool focused = state_.focused && !state_.minimized && !state_.close_requested &&
        width > 0 && height > 0 && state_.framebuffer_width > 0 && state_.framebuffer_height > 0;
    return { { static_cast<float>(width), static_cast<float>(height) },
        { static_cast<float>(x), static_cast<float>(y) }, focused && cursor_mode_ == CursorMode::Free,
        focused, std::exchange(ui_events_, {}), std::exchange(key_pressed_, false) };
}

void Application::WaitEvents()
{
    assert(std::this_thread::get_id() == owner_thread_);
    assert(window_ != nullptr);
    glfwWaitEvents();
}

std::expected<void, const char*> Application::ActivateContext()
{
    assert(std::this_thread::get_id() != owner_thread_);
    assert(window_ != nullptr);
    glfwMakeContextCurrent(window_);
    if (glfwGetCurrentContext() != window_)
        return std::unexpected("OpenGL context activation failed.");

    glfwSwapInterval(1);
    return {};
}

void Application::ReleaseContext()
{
    assert(std::this_thread::get_id() != owner_thread_);
    assert(glfwGetCurrentContext() == window_);
    glfwMakeContextCurrent(nullptr);
}

void Application::Present()
{
    assert(window_ != nullptr);
    assert(glfwGetCurrentContext() == window_);
    glfwSwapBuffers(window_);
}
