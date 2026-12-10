#pragma once

void CS16Discord_Init(void);
void CS16Discord_Frame(double time);
void CS16Discord_Shutdown(void);
bool CS16Discord_HasValidAppId(void);
const char* CS16Discord_Status(void);
