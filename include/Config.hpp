#pragma once

#include <string>

struct Config
{
    enum class MarkStyle
    {
        Header = 0,
        Background,
    };

    enum class SortStyle
    {
        None = 0,
        ModifiedTime,
        BirthTime,
        Extension,
        Alphabetical,
        Natural,
        Size,
    };

    bool doubleClickToOpen = true;
    bool showIcons         = true;
    bool showHiddenFiles   = false;
    bool showSymlinks      = false;
    int scrollOff          = 0;

    struct LineNumber
    {
        bool enabled  = false;
        bool relative = true;
    } line_number;

    struct Mark
    {
        MarkStyle style    = MarkStyle::Header;
        // RGBA, each channel in 0..1
        float markColor[4] = {0.0f, 0.0f, 1.0f, 0.25f};
        float moveColor[4] = {1.0f, 0.0f, 0.0f, 0.25f};
        float copyColor[4] = {0.0f, 1.0f, 0.0f, 0.25f};
    } mark;

    struct Sort
    {
        SortStyle style    = SortStyle::None;
        bool caseSensitive = false;
        bool reverseOrder  = false;
    } sort;

    struct Preview
    {
        bool visible         = true;
        bool wrapText        = true;
        int maxWidth         = -1;
        int maxHeight        = -1;
        int imageRenderDelay = 200; // milliseconds
        std::string font     = "";
        int fontSize         = -1;
        bool syntaxHighlight = true;
        int fileReadMaxBytes = 64 * 1024; // 64 KB
    } preview;

    struct PathBar
    {
        bool pathVisible          = true;
        bool backButtonVisible    = true;
        bool forwardButtonVisible = true;
        bool upButtonVisible      = true;
        bool refreshButtonVisible  = true;
    } pathBar;
};
