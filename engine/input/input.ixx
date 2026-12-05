// Copyright (c) 2026 Yoon-Seong Kim, Seong-Hyeon Cho. All rights reserved.

export module Input;

export struct Input
{
    int move_right = 0;
    int move_forward = 0;
    double orbit_x = 0.0;
    double orbit_y = 0.0;
    double scroll_y = 0.0;
    bool movement_held = false;
};
