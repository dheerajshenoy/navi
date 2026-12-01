#pragma once

enum class Conflict
{
    Ask,
    Overwrite,
    Skip,
    Rename,
    Cancel
};

enum class Operation
{
    None = 0,
    Copy,
    Move,
};
