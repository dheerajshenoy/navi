#pragma once

struct Config
{
    enum class MarkStyle
    {
        Header = 0,
        Background,
    };
    struct Mark
    {
        MarkStyle style = MarkStyle::Header;
    } mark;
};
