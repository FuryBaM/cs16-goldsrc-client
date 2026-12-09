#pragma once

enum { CS16_MENU_PREVIEW_SIZE = 256 };

extern "C" int CS16MenuPreview_Enabled();
extern "C" void CS16MenuPreview_SetEnabled(bool enabled);
extern "C" void CS16MenuPreview_Reset();

// The result is a shared RGBA frame. Upload it when the revision changes.
extern "C" const unsigned char* CS16MenuPreview_Frame(
    const char* command, const char* playerClass, int wide, int tall, unsigned* revision);
