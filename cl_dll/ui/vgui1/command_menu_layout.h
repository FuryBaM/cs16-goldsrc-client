#pragma once
#ifndef CS16_COMMAND_MENU_LAYOUT_H
#define CS16_COMMAND_MENU_LAYOUT_H

struct CS16CommandMenuBox
{
    int x;
    int y;
    int wide;
    int tall;
};

inline int CS16_ComputeCommandMenuRowStep(int visibleRows, int preferredStep,
    int minStep, int screenHeight, int edgeMargin = 4)
{
    const int safeMin = minStep > 1 ? minStep : 1;
    const int safePreferred = preferredStep >= safeMin ? preferredStep : safeMin;
    const int maxTall = screenHeight - edgeMargin * 2;
    if (visibleRows <= 0 || maxTall <= 1 ||
        visibleRows * safePreferred + 1 <= maxTall)
        return safePreferred;

    const int fitStep = (maxTall - 1) / visibleRows;
    return fitStep > safeMin ? fitStep : safeMin;
}

inline CS16CommandMenuBox CS16_PlaceRootCommandMenu(int anchorY, int wide,
    int tall, int screenWidth, int screenHeight, int edgeMargin = 4)
{
    CS16CommandMenuBox box = { 0, anchorY, wide, tall };
    if (box.y + box.tall > screenHeight - edgeMargin)
        box.y = screenHeight - edgeMargin - box.tall;
    if (box.y < edgeMargin)
        box.y = edgeMargin;
    if (box.x + box.wide > screenWidth - edgeMargin)
        box.x = screenWidth - edgeMargin - box.wide;
    if (box.x < 0)
        box.x = 0;
    return box;
}

inline CS16CommandMenuBox CS16_PlaceSubCommandMenu(
    const CS16CommandMenuBox& parent, int anchorRow, int parentRowStep,
    int wide, int tall, int screenWidth, int screenHeight, int edgeMargin = 4)
{
    const int clampedRow = anchorRow < 0 ? 0 : anchorRow;
    CS16CommandMenuBox box = {
        parent.x + parent.wide - 1,
        parent.y + clampedRow * parentRowStep,
        wide,
        tall
    };
    if (box.y + box.tall > screenHeight - edgeMargin)
        box.y = screenHeight - edgeMargin - box.tall;
    if (box.y < edgeMargin)
        box.y = edgeMargin;

    if (box.x + box.wide > screenWidth - edgeMargin)
    {
        const int leftX = parent.x - box.wide + 1;
        if (leftX >= edgeMargin)
        {
            box.x = leftX;
        }
        else
        {
            box.x = screenWidth - edgeMargin - box.wide;
            if (box.x < 0)
                box.x = 0;
        }
    }
    if (box.x < 0)
        box.x = 0;
    return box;
}

#endif // CS16_COMMAND_MENU_LAYOUT_H
